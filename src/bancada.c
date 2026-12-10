/* MODO BANCADA - testes por comando na serial (MODO_BANCADA = 1 em main.c).

   Para que serve: as etapas 1 e 2 do plano de testes
   (mega_context/relatorio_bancada.md). O modo tracker nao aciona um rele de
   proposito nem da um pulso curto no motor: sem calibracao o motor nunca
   liga, e com ela so anda guiado pelo potenciometro calibrado. Aqui cada
   acionamento e um COMANDO digitado, sempre com tempo maximo.

   Como usar: monitor serial a 115200, digite o comando e aperte Enter.
   ⭐ Um Enter DURANTE um comando solta todos os reles na hora.

   COMANDOS
     ajuda            a lista de comandos
     estado           R1 e uma leitura do potenciometro
     ver              N e o angulo a cada 250 ms, ate um Enter (T09)
     pulso a [ms]     motor no sentido A (SENTIDO solto), padrao 200 ms
     pulso b [ms]     motor no sentido B (SENTIDO acionado)
     sem12v           libera os tres comandos abaixo, ate o reset
     liga [s]         segura so o R1 (LIGA), com SENTIDO solto; padrao 5 s
     sentido [s]      segura so R2 e R3 (SENTIDO), com R1 aberto
     tudo [s]         segura SENTIDO e R1: o motor no sentido B

   ⛔ OS TRES COMANDOS DE SEGURAR SAO PARA O MULTIMETRO (T11 a T15), SEM 12 V
   NOS BORNES. Com 12 V, "liga 30" e o motor girando 30 s sem protecao
   nenhuma. Por isso ficam travados ate o comando sem12v, que precisa ser
   digitado de novo a cada reset.

   O QUE PROTEGE UM PULSO
     - o tempo maximo, PULSO_MAX_MS, contado aqui no firmware;
     - o Enter, que corta em ate PERIODO_PULSO_MS;
     - a leitura do potenciometro: tem de ser valida para partir, e e repetida
       a cada PERIODO_PULSO_MS; colado no trilho ou erro de leitura corta. Com
       o potenciometro acoplado (etapa 2), o trilho e a ponta do curso dele;
     - a sequencia segura de lib/motor_rele (so R1 abre ou fecha com corrente).
   O que NAO protege: sentido errado e falta de movimento. Essas protecoes
   dependem da calibracao (main.c). Na etapa 1 o motor gira DESACOPLADO, e o
   potenciometro nem se mexe.

   LED: amarelo = esperando comando, nenhum rele acionado (o mesmo do modo
   calibracao, para o T08 de tools/bancada.py continuar valendo); azul = algum
   rele acionado; vermelho = falha, so o reset sai. */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <pisca_led.h>
#include <potenciometro.h>
#include <motor_rele.h>
#include "bancada.h"
#include <gira.h>
#include <terminal.h>
#include <texto.h>

/* ========================== PARAMETROS ========================== */

/* Pulsos no motor (etapas 1 e 2). O teto de 1 s, no eixo da placa a ~24
   graus/s (angulo.md 3.5), da ~24 graus. Comece pelo padrao. */
#define PULSO_PADRAO_MS      200
#define PULSO_MIN_MS         50      /* o rele leva ~10 ms so para fechar */
#define PULSO_MAX_MS         1000

/* Segurar reles para o multimetro (T11 a T15). */
#define SEGURAR_PADRAO_S     5
#define SEGURAR_MAX_S        30

/* Depois de cortar o motor, le o potenciometro de novo apos este tempo: o
   quanto a placa andou sozinha (inercia, duvidas.md DV-17). */
#define ESPERA_INERCIA_MS    500

#define PERIODO_PULSO_MS     10      /* o mesmo do laco da v1 girando (ADR-07) */
#define PERIODO_VER_MS       250
#define PERIODO_SEGURAR_MS   50

/* Variacao de N, em contagens, acima da qual o pulso "moveu" o eixo. O ruido
   de leitura e de poucas contagens (relatorio_bancada.md, T09). */
#define LIMIAR_MOVEU_N       10

/* Vigia depois de um pulso (T-C3): entre 0,5 s e 1 s depois do corte, a placa
   tem de estar parada. Andar mais que isto e o motor continuando com os reles
   soltos (rele colado, fiacao ou placa caindo): trava. ~1,3 grau. */
#define PULSO_VIGIA_N        20

/* gira a|b <graus> (T18g): leva a placa ate a faixa de +-5 graus do angulo e
   corrige sozinho se o embalo passar (lib/controle/gira.c, testado no T-C2). O alvo vai
   ate +-85: a faixa fica dentro dos +-90 graus pedidos pelo usuario. */
#define GIRA_FAIXA_D10       50
#define GIRA_ALVO_MAX_D10    850
#define GIRA_MAX_MOVIMENTOS  4       /* o primeiro e ate 3 correcoes */
#define GIRA_PARADO_MS       50      /* leitura com o motor parado, no gira */
#define GIRA_IMPRESSAO_MS    250

/* As protecoes do gira (lib/controle/controle.c). O limiar de partida vira a faixa. */
static const controle_param_t gira_param = {
    .limiar_partida_d10 = GIRA_FAIXA_D10,
    .antecipacao_d10 = 0,
    .sentido_errado_d10 = 30,       /* 3 graus: acima da folga da engrenagem */
    .progresso_min_d10 = 10,        /* 1 grau por janela de 1 s */
    .limite_fisico_d10 = 900,       /* +-90 graus, girando para fora */
    .intervalo_ms = 1000,           /* parado 1 s antes de corrigir */
    .janela_ms = 1000,
    .tempo_max_ms = 20000,          /* por movimento */
    .deriva_max_d10 = 30,           /* vigia com o motor desligado (T-C3) */
    .folga_embalo_d10 = 50,
    .assentar_ms = 1000,
    .estavel_ms = 300,
};

BUILD_ASSERT(PULSO_MIN_MS <= PULSO_PADRAO_MS && PULSO_PADRAO_MS <= PULSO_MAX_MS,
             "PULSO_PADRAO_MS fora da faixa");
BUILD_ASSERT(1 <= SEGURAR_PADRAO_S && SEGURAR_PADRAO_S <= SEGURAR_MAX_S,
             "SEGURAR_PADRAO_S fora da faixa");

/* ========================== SERIAL ==========================
   A leitura da serial (interrupcao, fila de linhas e o sinal de tecla com que
   um Enter durante um pulso corta o motor) esta em lib/terminal/terminal.c, e os
   pedacos da linha, em lib/terminal/texto.c: os dois sao usados tambem pelo modo
   tracker. Vieram daqui sem mudar o comportamento. */

/* ========================== SAIDA ========================== */

static bool segurar_liberado;       /* sem12v digitado desde o reset */
static const tracker_param_t *par_tracker;  /* para o comando 'tracker' */

/* Decimos como "12,3" / "-0,5": o printk desta configuracao nao tem float.
   O mesmo formato de main.c. */
static void imprimir_d10(int32_t d10)
{
    if (d10 < 0) {
        printk("-");
        d10 = -d10;
    }
    printk("%d,%d", d10 / 10, d10 % 10);
}

/* "+32" / "-5" / "+0", sem depender do flag '+' do printk. */
static void imprimir_delta(int32_t d)
{
    printk("%s%d", (d < 0) ? "" : "+", d);
}

/* O mesmo formato do antigo modo calibracao: tools/bancada.py le estas linhas. */
static void imprimir_leitura(const pot_leitura_t *l, int err)
{
    if (err == 0 || err == -ERANGE) {
        printk("angulo = ");
        imprimir_d10(l->d10);
        printk(" | N=%4d ruido %2d", l->n, l->ruido);
        if (err == -ERANGE) {
            printk("  <- colado no trilho: ponta do curso ou fio solto?");
        }
        printk("\n");
    } else {
        printk("Erro de leitura do potenciometro (%d)\n", err);
    }
}

static void imprimir_ajuda(void)
{
    printk("Comandos (digite e aperte Enter; Enter durante um comando solta tudo):\n"
           "  ajuda          esta lista\n"
           "  estado         R1 e uma leitura do potenciometro\n"
           "  ver            N e angulo a cada %d ms, ate um Enter\n"
           "  pulso a [ms]   motor no sentido A (SENTIDO solto), %d a %d ms, padrao %d\n"
           "  pulso b [ms]   motor no sentido B (SENTIDO acionado)\n"
           "  gira a|b <graus>  leva a placa ate +-5 graus do angulo (-85 a +85),\n"
           "                 comecando no sentido dado; corrige sozinho se passar\n"
           "  tracker        sai para o modo tracker: pede a hora e acompanha o sol\n"
           "                 (para voltar ao modo bancada, aperte o reset)\n"
           "  sem12v         libera os comandos de segurar, ate o reset\n"
           "  liga [s]       segura so o R1 (LIGA), 1 a %d s, padrao %d\n"
           "  sentido [s]    segura so R2 e R3 (SENTIDO), com R1 aberto\n"
           "  tudo [s]       segura SENTIDO e R1 (motor no sentido B)\n"
           "!!! Segurar e so para o multimetro, SEM 12 V nos bornes.\n",
           PERIODO_VER_MS, PULSO_MIN_MS, PULSO_MAX_MS, PULSO_PADRAO_MS,
           SEGURAR_MAX_S, SEGURAR_PADRAO_S);
}

/* Desliga os reles e trava aqui ate o reset, repetindo o motivo. O mesmo
   comportamento de falhar() em main.c. A palavra FALHA e o que
   tools/bancada.py procura na serial. */
static FUNC_NORETURN void travar(const char *motivo, int err)
{
    int err_motor = motor_rele_desligar();

    led(LED_VERMELHO);

    while (1) {
        printk("FALHA (bancada): %s (%d). Motor desligado: corrija e aperte reset.\n",
               motivo, err);
        if (err_motor < 0 && err_motor != -ENODEV) {
            printk("  !!! os reles nao responderam (%d): "
                   "CORTE A ALIMENTACAO DO MOTOR\n", err_motor);
        }
        k_msleep(2000);
    }
}

/* ========================== COMANDOS ========================== */

static void mostrar_estado(void)
{
    pot_leitura_t l = {0};
    int err = pot_ler(&l);

    printk("R1 (LIGA): %s | segurar: %s\n",
           motor_rele_ligado() ? "FECHADO" : "aberto",
           segurar_liberado ? "LIBERADO (sem12v)" : "travado (digite sem12v)");
    printk("Potenciometro, calibracao estimada: ");
    imprimir_leitura(&l, err);
}

static void ver(void)
{
    printk("Lendo a cada %d ms. Enter para parar.\n", PERIODO_VER_MS);
    terminal_zerar_tecla();

    while (!terminal_pediu_parada()) {
        pot_leitura_t l = {0};
        int err = pot_ler(&l);

        imprimir_leitura(&l, err);
        k_msleep(PERIODO_VER_MS);
    }
    printk("Parou de ler.\n");
}

/* Motor ligado no sentido s por ms milissegundos, ou menos se algo cortar.
   Depois imprime N antes, no corte e ESPERA_INERCIA_MS depois. */
static void pulso(motor_sentido_t s, int32_t ms)
{
    const char nome = (s == MOTOR_SENTIDO_B) ? 'B' : 'A';
    pot_leitura_t antes = {0};
    int err = pot_ler(&antes);

    /* Sem leitura confiavel nao parte: a mesma regra da v1. */
    if (err != 0) {
        printk("Pulso recusado: leitura do potenciometro invalida (%d). "
               "Use 'ver' e confira o fio do cursor.\n", err);
        return;
    }

    printk("Pulso %c de %d ms (Enter corta antes)...\n", nome, ms);
    terminal_zerar_tecla();
    led(LED_AZUL);

    /* Bloqueia ate ~320 ms: espera o motor parar e o SENTIDO assentar. O
       motor so parte no fim, quando R1 fecha. */
    err = motor_rele_ligar(s);
    if (err < 0) {
        travar("nao consegui ligar o motor", err);
    }

    const int64_t t_fechou = k_uptime_get();
    const char *motivo = "tempo";
    pot_leitura_t l = {0};
    int64_t passou;

    while ((passou = k_uptime_get() - t_fechou) < ms) {
        if (terminal_pediu_parada()) {
            motivo = "Enter";
            break;
        }
        err = pot_ler(&l);
        if (err == -ERANGE) {
            motivo = "potenciometro colado no trilho";
            break;
        }
        if (err < 0) {
            motivo = "erro de leitura do potenciometro";
            break;
        }
        k_msleep((int32_t)MIN((int64_t)PERIODO_PULSO_MS, ms - passou));
    }

    /* R1 abre no comeco de motor_rele_desligar(): o tempo conta ate aqui. */
    const int64_t t_abriu = k_uptime_get();

    err = motor_rele_desligar();
    if (err < 0) {
        travar("nao consegui desligar o motor", err);
    }
    led(LED_AMARELO);

    pot_leitura_t corte = {0};
    pot_leitura_t depois = {0};
    int err_corte = pot_ler(&corte);

    k_msleep(ESPERA_INERCIA_MS);
    int err_depois = pot_ler(&depois);

    printk("Pulso %c: R1 fechado por %d ms (parou por: %s)\n",
           nome, (int)(t_abriu - t_fechou), motivo);

    printk("  N antes %d", antes.n);
    if (err_corte == 0 || err_corte == -ERANGE) {
        printk(" | no corte %d (", corte.n);
        imprimir_delta(corte.n - antes.n);
        printk(")");
    } else {
        printk(" | no corte: erro de leitura (%d)", err_corte);
    }
    if (err_depois == 0 || err_depois == -ERANGE) {
        printk(" | %d ms depois %d (", ESPERA_INERCIA_MS, depois.n);
        imprimir_delta(depois.n - corte.n);
        printk(" sozinho)");
    } else {
        printk(" | depois: erro de leitura (%d)", err_depois);
    }
    printk("\n");

    if (err_depois == 0) {
        int32_t d = depois.n - antes.n;

        if (d > LIMIAR_MOVEU_N) {
            printk("  -> com o sentido %c, N SOBE\n", nome);
        } else if (d < -LIMIAR_MOVEU_N) {
            printk("  -> com o sentido %c, N DESCE\n", nome);
        } else {
            printk("  -> N nao mudou: motor desacoplado, ou nao girou\n");
        }

        /* Vigia (T-C3): 1 s depois do corte a placa tem de estar parada. O
           firmware nao consegue parar um rele colado: trava e manda tirar o
           fusivel. */
        pot_leitura_t vigia = {0};

        k_msleep(ESPERA_INERCIA_MS);
        if (pot_ler(&vigia) == 0) {
            const int32_t anda = vigia.n - depois.n;

            if (anda > PULSO_VIGIA_N || anda < -PULSO_VIGIA_N) {
                printk("  !!! N andou %d contagens entre 0,5 s e 1 s depois do corte\n",
                       anda);
                travar("a placa continua girando com os reles soltos (rele colado, "
                       "fiacao ou placa caindo?) - TIRE O FUSIVEL", 0);
            }
        }
    }
}

typedef enum {
    SEGURA_LIGA,        /* so R1                      */
    SEGURA_SENTIDO,     /* so R2 e R3, com R1 aberto  */
    SEGURA_TUDO,        /* SENTIDO e depois R1        */
} segura_t;

/* Segura os reles por s segundos, para o multimetro. So com sem12v. */
static void segurar(segura_t qual, int32_t s)
{
    static const char *const nomes[] = {
        [SEGURA_LIGA]    = "so o R1 (LIGA)",
        [SEGURA_SENTIDO] = "so R2 e R3 (SENTIDO)",
        [SEGURA_TUDO]    = "SENTIDO e R1",
    };

    if (!segurar_liberado) {
        printk("Recusado: segurar e so para o multimetro, SEM 12 V nos bornes.\n"
               "Se nao ha 12 V nos bornes, digite sem12v e repita.\n");
        return;
    }

    printk("Segurando %s por %d s (Enter solta antes)...\n", nomes[qual], s);
    terminal_zerar_tecla();
    led(LED_AZUL);

    int err;

    switch (qual) {
    case SEGURA_LIGA:
        err = motor_rele_ligar(MOTOR_SENTIDO_A);
        break;
    case SEGURA_SENTIDO:
        err = motor_rele_so_sentido(MOTOR_SENTIDO_B);
        break;
    default:
        err = motor_rele_ligar(MOTOR_SENTIDO_B);
        break;
    }
    if (err < 0) {
        travar("os reles nao acionaram", err);
    }

    const int64_t t0 = k_uptime_get();
    const char *motivo = "tempo";

    while ((k_uptime_get() - t0) < (int64_t)s * 1000) {
        if (terminal_pediu_parada()) {
            motivo = "Enter";
            break;
        }
        k_msleep(PERIODO_SEGURAR_MS);
    }

    err = motor_rele_desligar();
    if (err < 0) {
        travar("nao consegui soltar os reles", err);
    }
    led(LED_AMARELO);
    printk("Soltou tudo depois de %d ms (parou por: %s).\n",
           (int)(k_uptime_get() - t0), motivo);
}

static motor_sentido_t oposto(motor_sentido_t s)
{
    return (s == MOTOR_SENTIDO_A) ? MOTOR_SENTIDO_B : MOTOR_SENTIDO_A;
}

static char letra(motor_sentido_t s)
{
    return (s == MOTOR_SENTIDO_B) ? 'B' : 'A';
}

/* Leva a placa ate a faixa de +-GIRA_FAIXA_D10 do alvo. O primeiro movimento
   sai no sentido s; as correcoes, no sentido que leva ao alvo. A decisao e de
   lib/controle/gira.c; aqui so a leitura, os reles e a serial. */
static void gira(motor_sentido_t s, int32_t alvo)
{
    pot_leitura_t l = {0};
    int err = pot_ler(&l);

    if (err != 0) {
        printk("Gira recusado: leitura do potenciometro invalida (%d). "
               "Use 'ver' e confira o fio do cursor.\n", err);
        return;
    }

    /* O sentido digitado e o do primeiro movimento: com o alvo acima, ele e o
       sentido que AUMENTA o angulo; abaixo, o que diminui. Se estiver errado,
       a protecao de sentido corta em ~3 graus. */
    const motor_sentido_t aumenta = (alvo > l.d10) ? s : oposto(s);
    gira_t g;

    gira_iniciar(&g, &gira_param, alvo, GIRA_FAIXA_D10, GIRA_MAX_MOVIMENTOS, k_uptime_get());

    printk("Gira de ");
    imprimir_d10(l.d10);
    printk(" para a faixa de ");
    imprimir_d10(alvo - GIRA_FAIXA_D10);
    printk(" a ");
    imprimir_d10(alvo + GIRA_FAIXA_D10);
    printk(" graus, comecando no sentido %c (Enter corta)...\n", letra(s));
    terminal_zerar_tecla();

    const int64_t t0 = k_uptime_get();
    int64_t t_impressao = 0;
    int64_t t_ligou = t0;
    int32_t angulo_ligou = l.d10;
    const char *fim = "?";
    bool dentro = false;
    bool sentido_errado = false;

    while (1) {
        if (terminal_pediu_parada()) {
            fim = "Enter";
            break;
        }
        err = pot_ler(&l);
        if (err == -ERANGE) {
            fim = "potenciometro colado no trilho";
            break;
        }
        if (err < 0) {
            fim = "erro de leitura do potenciometro";
            break;
        }

        const int64_t agora = k_uptime_get();
        const gira_acao_t a = gira_decidir(&g, agora, l.d10);

        if (a == GIRA_LIGAR) {
            const motor_sentido_t m = (g.c.dir > 0) ? aumenta : oposto(aumenta);

            printk("  movimento %d: sentido %c, de ", g.movimentos + 1, letra(m));
            imprimir_d10(l.d10);
            if (g.p.antecipacao_d10 > 0) {
                printk(" (para ");
                imprimir_d10(g.p.antecipacao_d10);
                printk(" grau antes, pelo embalo)");
            }
            printk("\n");
            led(LED_AZUL);
            err = motor_rele_ligar(m);
            if (err < 0) {
                travar("nao consegui ligar o motor", err);
            }
            t_ligou = k_uptime_get();
            angulo_ligou = l.d10;
            gira_ligou(&g, t_ligou, l.d10);
        } else if (a == GIRA_DESLIGAR || a == GIRA_FALHA) {
            /* Desliga antes de tudo, tambem numa falha com o motor ja parado. */
            const bool estava_girando = g.c.movendo;

            err = motor_rele_desligar();
            if (err < 0) {
                travar("nao consegui desligar o motor", err);
            }
            led(LED_AMARELO);

            const int64_t t_corte = k_uptime_get();

            if (a == GIRA_FALHA && strstr(g.c.motivo, "DESLIGADO") != NULL) {
                /* A placa anda com o motor desligado (T-C3). O firmware nao
                   consegue parar isso: trava, vermelho, mensagem repetida. */
                printk("  !!! angulo agora: ");
                imprimir_d10(l.d10);
                printk("\n");
                travar(g.c.motivo, 0);
            }
            if (estava_girando) {
                const int32_t ms = (int32_t)(t_corte - t_ligou);
                const int32_t andou = l.d10 - angulo_ligou;

                printk("  parou em ");
                imprimir_d10(l.d10);
                printk(" depois de %d ms (andou ", ms);
                imprimir_d10(andou);
                if (ms > 0) {
                    printk(" grau, ");
                    imprimir_d10((andou * 1000) / ms);
                    printk(" grau/s");
                }
                printk(")\n");
            }
            if (a == GIRA_FALHA) {
                fim = g.c.motivo;
                sentido_errado = (strstr(g.c.motivo, "SENTIDO ERRADO") != NULL);
                break;
            }
            gira_parou(&g, t_corte, l.d10);
        } else if (a == GIRA_EMBALO) {
            printk("  embalo: ");
            imprimir_d10(g.ultimo_embalo);
            printk(" grau em %d ms; agora em ", GIRA_ESPERA_EMBALO_MS);
            imprimir_d10(l.d10);
            printk("\n");
        } else if (a == GIRA_DENTRO) {
            dentro = true;
            fim = "dentro da faixa";
            break;
        } else if (a == GIRA_DESISTIU) {
            fim = "o embalo passa da faixa a cada correcao";
            break;
        }

        if (g.c.movendo && (agora - t_impressao) >= GIRA_IMPRESSAO_MS) {
            printk("    +%d ms: ", (int)(agora - t0));
            imprimir_leitura(&l, 0);
            t_impressao = agora;
        }
        /* Leitura rapida girando e enquanto a placa assenta (vigia, T-C3). */
        k_msleep((g.c.movendo || !controle_firme(&g.c)) ? PERIODO_PULSO_MS : GIRA_PARADO_MS);
    }

    /* Saiu girando (Enter, leitura): desliga antes de qualquer outra coisa. */
    if (motor_rele_ligado()) {
        err = motor_rele_desligar();
        if (err < 0) {
            travar("nao consegui desligar o motor", err);
        }
        led(LED_AMARELO);
    }

    k_msleep(ESPERA_INERCIA_MS);
    err = pot_ler(&l);
    printk("Gira: %s. Angulo final ", dentro ? "DENTRO da faixa" : "FORA da faixa");
    if (err == 0 || err == -ERANGE) {
        imprimir_d10(l.d10);
        printk(" (N=%d)", l.n);
    } else {
        printk("? (erro de leitura %d)", err);
    }
    printk(", alvo ");
    imprimir_d10(alvo);
    printk(", %d movimento(s). Parou por: %s\n", g.movimentos, fim);
    if (sentido_errado) {
        printk("  -> o sentido %c AFASTA a placa deste alvo: use o outro.\n", letra(s));
    }
}

/* ========================== INTERPRETADOR ========================== */

static void executar(char *linha)
{
    texto_minusculas(linha);
    texto_aparar_fim(linha);

    char *cmd = texto_pular_espacos(linha);
    char *arg = texto_separar(cmd);
    int32_t v;

    printk("> %s%s%s\n", cmd, (*arg != '\0') ? " " : "", arg);

    if (strcmp(cmd, "ajuda") == 0 || strcmp(cmd, "?") == 0) {
        imprimir_ajuda();

    } else if (strcmp(cmd, "estado") == 0) {
        mostrar_estado();

    } else if (strcmp(cmd, "ver") == 0) {
        ver();

    } else if (strcmp(cmd, "sem12v") == 0) {
        segurar_liberado = true;
        printk("Segurar LIBERADO ate o reset. So vale SEM 12 V nos bornes:\n"
               "com 12 V, 'liga %d' gira o motor %d s sem protecao nenhuma.\n",
               SEGURAR_MAX_S, SEGURAR_MAX_S);

    } else if (strcmp(cmd, "liga") == 0 || strcmp(cmd, "sentido") == 0
               || strcmp(cmd, "tudo") == 0) {
        segura_t qual = (strcmp(cmd, "liga") == 0)    ? SEGURA_LIGA
                      : (strcmp(cmd, "sentido") == 0) ? SEGURA_SENTIDO
                                                      : SEGURA_TUDO;

        if (!texto_ler_numero(arg, SEGURAR_PADRAO_S, &v) || v < 1 || v > SEGURAR_MAX_S) {
            printk("Tempo invalido: use de 1 a %d s.\n", SEGURAR_MAX_S);
            return;
        }
        segurar(qual, v);

    } else if (strcmp(cmd, "pulso") == 0) {
        char *num = texto_separar(arg);
        motor_sentido_t s;

        if (strcmp(arg, "a") == 0) {
            s = MOTOR_SENTIDO_A;
        } else if (strcmp(arg, "b") == 0) {
            s = MOTOR_SENTIDO_B;
        } else {
            printk("Use: pulso a [ms] ou pulso b [ms].\n");
            return;
        }
        if (!texto_ler_numero(num, PULSO_PADRAO_MS, &v) || v < PULSO_MIN_MS
            || v > PULSO_MAX_MS) {
            printk("Duracao invalida: use de %d a %d ms.\n", PULSO_MIN_MS,
                   PULSO_MAX_MS);
            return;
        }
        pulso(s, v);

    } else if (strcmp(cmd, "gira") == 0) {
        char *num = texto_separar(arg);
        motor_sentido_t s;

        if (strcmp(arg, "a") == 0) {
            s = MOTOR_SENTIDO_A;
        } else if (strcmp(arg, "b") == 0) {
            s = MOTOR_SENTIDO_B;
        } else {
            printk("Use: gira a <graus> ou gira b <graus>.\n");
            return;
        }
        if (!texto_ler_inteiro(num, &v) || (v * 10) > GIRA_ALVO_MAX_D10
            || (v * 10) < -GIRA_ALVO_MAX_D10) {
            printk("Angulo invalido: use de -%d a +%d graus.\n", GIRA_ALVO_MAX_D10 / 10,
                   GIRA_ALVO_MAX_D10 / 10);
            return;
        }
        gira(s, v * 10);

    } else if (strcmp(cmd, "tracker") == 0) {
        /* Mao unica: modo_tracker nao retorna, e o reset volta ao modo
           bancada. Ir e voltar varias vezes empilharia os dois lacos na pilha,
           que nesta placa (sem MPU) estoura em silencio. */
        printk("Saindo do modo bancada para o modo tracker. Para voltar, aperte o "
               "reset.\n");
        if (motor_rele_desligar() < 0) {
            travar("nao consegui soltar os reles antes do modo tracker", -EIO);
        }
        terminal_descartar();      /* nada digitado antes vira resposta da hora */
        modo_tracker(par_tracker);

    } else {
        printk("Comando desconhecido: '%s'. Digite ajuda.\n", cmd);
    }
}

/* ========================== ENTRADA ========================== */

FUNC_NORETURN void modo_bancada(const tracker_param_t *tracker)
{
    par_tracker = tracker;
    led(LED_AMARELO);

    int err = terminal_iniciar();

    if (err == -ENODEV) {
        travar("a serial nao esta pronta", err);
    }
    if (err < 0) {
        /* -ENOTSUP: falta CONFIG_UART_INTERRUPT_DRIVEN=y no prj.conf. */
        travar("a serial nao aceitou a interrupcao de recepcao", err);
    }

    printk("\nMODO BANCADA (MODO_BANCADA = 1 em main.c): o motor so liga por comando.\n"
           "Angulo (main.c): zero na horizontal, escala de ~270 graus, + = OESTE.\n"
           "No gira: o sentido B vira para o oeste e o A para o leste.\n");
    imprimir_ajuda();

    char linha[TERMINAL_TAM_LINHA];

    while (1) {
        printk("pronto\n");
        (void)terminal_ler_linha(linha, K_FOREVER);
        executar(linha);

        /* Descarta o que foi digitado DURANTE o comando: um "pulso" digitado
           com o motor girando nao pode rodar sozinho logo depois. */
        terminal_descartar();
    }
}
