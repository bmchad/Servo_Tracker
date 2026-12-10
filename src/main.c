/* CONTROLE DO EIXO DA PLACA - tracker solar real.

   Logica explicada:     mega_context/main.md
   Decisoes (ADR):       mega_context/main_adr.md
   Duvidas em aberto:    mega_context/duvidas.md

   O potenciometro mede o angulo da placa (lib/potenciometro); o motor e
   comandado por reles (lib/motor_rele). Este arquivo faz o boot e guarda os
   PARAMETROS DA MONTAGEM. Quem trabalha e um dos dois modos (MODO_BANCADA):
     1  modo bancada (src/bancada.c): comandos na serial para os testes das
        etapas 1 e 2 (pulsos curtos e reles).
     0  modo tracker (src/tracker.c): pede a data e a hora e acompanha o sol
        sozinho (lib/angulo_solar). Sem calibracao medida, o motor fica
        travado e o modo so mostra.

   ANGULO: R, o giro da placa a partir da horizontal, em decimos de grau;
   + = face para o OESTE. Eixo horizontal norte-sul.

   LIGACOES (FRDM-KL25Z):
       potenciometro:    pontas em 3V3 e GND, cursor em A4 = PTC2
       modulo B (controladora): IN1 = R1 (LIGA)        em D2  = PTD4 (conector J1)
                                IN2 solto
       modulo A (motor):        IN1 e IN2 = R2 e R3    em D11 = PTD2 (conector J2)
                                (SENTIDO, os dois juntos)
       GND dos modulos no GND da placa. ⚠️ PTD3 (D12) NAO e usado: era do
       codigo antigo (mega_context/duvidas.md, DV-18).
   ⛔ NUNCA 5 V no potenciometro.

   LED DA PLACA:
       cor do recibo, 2 s   boot: prova que ESTE firmware subiu (pisca_led.h)
       amarelo              modo bancada: esperando comando, reles soltos
                            modo tracker: esperando a hora, motor travado ou pausa
       verde                modo tracker: parado, acompanhando o sol
       azul                 motor girando (modo bancada: algum rele acionado)
       vermelho             falha: motor desligado ate apertar reset */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <pisca_led.h>
#include <potenciometro.h>
#include <motor_rele.h>
#include "bancada.h"
#include "falha.h"
#include "tracker.h"

/* ========================== PARAMETROS DA MONTAGEM ==========================
   Mudam quando o potenciometro e reacoplado ou a mecanica muda. Preencha na
   ordem de main.md, secao "Colocando para rodar". */

/* 0. MODO: 1 = bancada (src/bancada.c), 0 = tracker (src/tracker.c). Tambem
      da para escolher no build, sem editar aqui:
        west build ... --cmake-opt=-DEXTRA_CFLAGS=-DMODO_BANCADA=0 */
#ifndef MODO_BANCADA
#define MODO_BANCADA        1
#endif

/* 1. Calibracao do potenciometro (angulo.md 3.2), em decimos de grau de R.
      Medida em 2026-12-09 e 2026-12-10 (T18g):
        - o zero e a leitura N com a placa na horizontal. Em 2026-12-10, com a
          placa "exatamente reta" (usuario): 1884. Em 2026-12-09 tinha dado
          2318, ~29 graus de diferenca: o potenciometro pode ter escorregado
          no eixo. A premissa inicial era a metade da tensao (N = 2048);
        - a escala e a de um potenciometro de 270 graus: 4095 contagens / 270
          graus = 15,17 por grau, 90 graus = 1365 contagens. Conferida no
          inclinometro so em 10 graus ("gira a 10": "certinho");
        - o sinal: N SUBINDO e o LESTE ("gira a 10" virou a placa para o
          leste). Como + = oeste no projeto, d10_b e negativo.
      Com CALIBRACAO_MEDIDA = 0 o modo tracker fica com o motor travado. */
#define CALIBRACAO_MEDIDA   1
#define N_HORIZONTAL        1884    /* 2026-12-10, placa reta (era 2318 em 2026-12-09) */
#define CONTAGENS_90_GRAUS  1365

static const pot_calibracao_t calibracao = {
    .n_a = N_HORIZONTAL,                        .d10_a = 0,
    .n_b = N_HORIZONTAL + CONTAGENS_90_GRAUS,   .d10_b = -900,  /* N sobe = leste */
};

BUILD_ASSERT((N_HORIZONTAL + CONTAGENS_90_GRAUS) <= 4095,
             "o ponto de -90 graus (leste) passa do fim da escala do ADC");
BUILD_ASSERT((N_HORIZONTAL - CONTAGENS_90_GRAUS) >= 0,
             "o ponto de +90 graus (oeste) passa do comeco da escala do ADC");

/* 2. Limites de giro. O usuario pediu para manter +-90 graus a partir da
      horizontal (2026-12-08): passar disso girando PARA FORA e falha. O alvo
      do sol fica 5 graus antes, para o embalo do motor (a medir no T18b) nao
      chegar la. */
#define LIMITE_FISICO_D10   900
#define LIMITE_ALVO_D10     850

/* 3. Onde a placa fica com o sol abaixo do horizonte: na horizontal. */
#define ESTACIONAR_D10      0

/* 4. Qual sentido do motor AUMENTA R (vira a face para o oeste). T18g
      (2026-12-09): o A vira a placa para o leste, entao o B vira para o
      oeste. Se estiver errado, a protecao de sentido desliga o motor depois
      de ~1 grau e manda trocar aqui (MOTOR_SENTIDO_A <-> B). */
#define SENTIDO_AUMENTA     MOTOR_SENTIDO_B

/* ========================== PARAMETROS DO CONTROLE ========================== */

/* Liga o motor so se o erro passar disto. Com a parada NO alvo, e a
   histerese: tem de ser maior que o embalo, senao a placa oscila em volta do
   alvo. O sol anda 0,25 grau por minuto: com 3 graus a placa move a cada
   ~12 min, ~60 vezes por dia, e o rele R1 (~10^5 manobras) dura ~4 anos. Com
   1 grau seriam ~180 manobras por dia (~1,5 ano). */
#define LIMIAR_PARTIDA_D10        30      /* 3,0 graus */

/* Desliga quando faltar isto ou menos para o alvo. 0 = desliga ao chegar.
   Aumente se a placa passar muito do alvo (embalo, T18b). */
#define ANTECIPACAO_D10           0

/* Espera minima entre o fim de um movimento e o comeco do proximo: deixa a
   placa assentar antes de decidir de novo e poupa R1 (circuito.md 3.2). */
#define INTERVALO_MOVIMENTOS_MS   5000

/* ========================== PROTECOES ==========================
   Nao ha fim de curso por hardware (circuito.md, item 7): estas protecoes
   (lib/controle/controle.c) sao a unica barreira contra o motor girar ate quebrar
   algo. Todas desligam o motor e TRAVAM o firmware em falha ate o reset. */

/* Sentido errado: o angulo andou isto AO CONTRARIO do pedido desde a partida.
   Acima do ruido de leitura (~0,3 grau, angulo.md 3.6). */
#define SENTIDO_ERRADO_D10        10      /* 1,0 grau */

/* Sem movimento: a cada janela, o angulo tem de avancar pelo menos isto no
   sentido pedido. Pega motor travado, peca do eixo quebrada e potenciometro
   patinando. */
#define JANELA_PROGRESSO_MS       1000
#define PROGRESSO_MIN_D10         5       /* 0,5 grau por segundo */

/* Tempo maximo com o motor ligado num movimento so. O maior movimento e o
   da noite para o nascer do sol (0 -> -85 graus): ajuste depois do T18b para
   pelo menos 1,5 vez o tempo dele. */
#define TEMPO_MAX_MOVIMENTO_MS    30000

/* Vigia com o motor DESLIGADO (T-C3, depois do incidente de 2026-12-09: o
   firmware desligou e o usuario viu o motor continuar). Depois de cada parada:
   ASSENTAR_MS de embalo (passar de +-limite + FOLGA_EMBALO e falha), ESTAVEL_MS
   de conferencia, e dai em diante andar mais que DERIVA_MAX da posicao parada
   e falha (rele colado, fiacao ou placa caindo). O firmware nao consegue
   parar um rele colado: a falha manda TIRAR O FUSIVEL. */
#define DERIVA_MAX_D10            30      /* 3,0 graus: acima do vento na folga */
#define FOLGA_EMBALO_D10          50      /* 5,0 graus */
#define ASSENTAR_MS               1000
#define ESTAVEL_MS                300

BUILD_ASSERT(ASSENTAR_MS + ESTAVEL_MS <= INTERVALO_MOVIMENTOS_MS,
             "a vigia tem de conferir a placa dentro da espera entre movimentos");
BUILD_ASSERT((LIMITE_ALVO_D10 > 0) && (LIMITE_ALVO_D10 < LIMITE_FISICO_D10),
             "o alvo tem de ficar dentro do limite fisico");
BUILD_ASSERT((ESTACIONAR_D10 >= -LIMITE_ALVO_D10) && (ESTACIONAR_D10 <= LIMITE_ALVO_D10),
             "a posicao da noite tem de estar no curso do alvo");
BUILD_ASSERT(LIMIAR_PARTIDA_D10 > ANTECIPACAO_D10,
             "sem histerese: a placa religaria logo depois de parar");

#define TEMPO_RECIBO_MS           2000

static const tracker_param_t parametros = {
    .calibrado = CALIBRACAO_MEDIDA,
    .limite_alvo_d10 = LIMITE_ALVO_D10,
    .estacionar_d10 = ESTACIONAR_D10,
    .sentido_aumenta = SENTIDO_AUMENTA,
    .controle = {
        .limiar_partida_d10 = LIMIAR_PARTIDA_D10,
        .antecipacao_d10 = ANTECIPACAO_D10,
        .sentido_errado_d10 = SENTIDO_ERRADO_D10,
        .progresso_min_d10 = PROGRESSO_MIN_D10,
        .limite_fisico_d10 = LIMITE_FISICO_D10,
        .intervalo_ms = INTERVALO_MOVIMENTOS_MS,
        .janela_ms = JANELA_PROGRESSO_MS,
        .tempo_max_ms = TEMPO_MAX_MOVIMENTO_MS,
        .deriva_max_d10 = DERIVA_MAX_D10,
        .folga_embalo_d10 = FOLGA_EMBALO_D10,
        .assentar_ms = ASSENTAR_MS,
        .estavel_ms = ESTAVEL_MS,
    },
};

int main(void)
{
    /* Reles PRIMEIRO: antes de qualquer outra coisa o motor fica desligado. */
    int err = motor_rele_inicializar();
    if (err < 0) {
        falhar("os reles nao inicializaram", err);
    }

    /* O texto desta linha fica igual: tools/bancada.py reconhece o boot por ele. */
    printk("\n=== TRACKER: EIXO VERTICAL POR POTENCIOMETRO E RELES (v1) ===\n");

    /* Recibo de gravacao (pisca_led.h): se a cor nao mudar, o upload nao
       chegou a placa. */
    led(COR_DESTA_GRAVACAO);
    k_msleep(TEMPO_RECIBO_MS);

    err = pot_inicializar(&calibracao);
    if (err < 0) {
        falhar("o potenciometro nao inicializou", err);
    }

    /* Nenhum dos dois retorna. Os reles ja estao soltos (primeira linha). */
    if (MODO_BANCADA) {
        modo_bancada(&parametros);
    }
    modo_tracker(&parametros);

    return 0;
}
