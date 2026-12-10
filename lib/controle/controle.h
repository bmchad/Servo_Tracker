/* CONTROLE - as decisoes do laco fechado do eixo da placa.

   E a logica da v1 (antes no laco de main.c, main.md secoes 4 e 5), separada
   para ser testada no PC (tests/host): C puro, sem Zephyr. Quem chama le o
   potenciometro, liga e desliga o motor e passa o tempo em ms.

   O ciclo: controle_decidir() a cada leitura.
     CONTROLE_LIGAR     ligue o motor no sentido c->dir e chame controle_ligou()
     CONTROLE_DESLIGAR  desligue o motor e chame controle_parou()
     CONTROLE_FALHA     desligue o motor e trave; c->motivo diz por que
   Parar por fora (pausa, tecla) tambem e controle_parou().

   Angulos em decimos de grau. dir = +1 aumenta o angulo, -1 diminui. */

#ifndef CONTROLE_H
#define CONTROLE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    /* Liga so com |erro| acima disto. Com a parada NO alvo, e a histerese: tem
       de ser maior que o embalo, senao a placa oscila em volta do alvo. */
    int32_t limiar_partida_d10;
    /* Desliga quando faltar isto ou menos para o alvo (0 = ao chegar). */
    int32_t antecipacao_d10;
    /* Andou isto AO CONTRARIO do pedido desde a partida: falha. */
    int32_t sentido_errado_d10;
    /* A cada janela, o angulo tem de avancar isto no sentido pedido. */
    int32_t progresso_min_d10;
    /* Girando PARA FORA com |angulo| acima disto: falha. */
    int32_t limite_fisico_d10;
    /* Espera minima entre o fim de um movimento e o proximo. */
    int64_t intervalo_ms;
    int64_t janela_ms;
    /* Tempo maximo de um movimento. */
    int64_t tempo_max_ms;
    /* VIGIA COM O MOTOR DESLIGADO (T-C3, depois do incidente de 2026-12-09).
       Depois de cada parada, tres fases:
         EMBALO      por 'assentar_ms': a placa ainda anda, e normal; mas
                     passar de limite_fisico + folga_embalo e falha;
         CONFERINDO  por 'estavel_ms': a posicao do fim do embalo vira a
                     referencia, e a placa tem de ficar nela;
         FIRME       so agora algo pode partir.
       Em CONFERINDO e FIRME, andar mais que 'deriva_max' da referencia com o
       motor desligado e falha (rele colado, fiacao ou placa caindo). */
    int32_t deriva_max_d10;
    int32_t folga_embalo_d10;
    int64_t assentar_ms;
    int64_t estavel_ms;
} controle_param_t;

typedef enum {
    CONTROLE_NADA,
    CONTROLE_LIGAR,
    CONTROLE_DESLIGAR,
    CONTROLE_FALHA,
} controle_acao_t;

typedef struct {
    bool movendo;
    int32_t dir;
    int64_t t_inicio;
    int64_t t_janela;
    int64_t t_fim;
    int32_t angulo_inicio;
    int32_t angulo_janela;
    int vigia;              /* VIGIA_INICIO, _EMBALO, _CONFERINDO ou _FIRME */
    int64_t t_ref;
    int32_t ref;            /* a posicao da placa parada */
    const char *motivo;     /* da ultima CONTROLE_FALHA */
} controle_t;

#define VIGIA_INICIO        0   /* boot: a primeira leitura vira a referencia */
#define VIGIA_EMBALO        1
#define VIGIA_CONFERINDO    2
#define VIGIA_FIRME         3

/* Parado, e sem espera: pode mover ja na primeira decisao. A referencia da
   vigia e a primeira leitura, sem a checagem de limite: uma placa ligada fora
   de +-limite pode ser trazida de volta. */
void controle_iniciar(controle_t *c, const controle_param_t *p, int64_t agora_ms);

/* A placa esta parada e conferida (VIGIA_FIRME): pode terminar ou partir. */
bool controle_firme(const controle_t *c);

controle_acao_t controle_decidir(controle_t *c, const controle_param_t *p,
                                 int64_t agora_ms, int32_t angulo_d10,
                                 int32_t alvo_d10);

/* O motor ligou (motor_rele_ligar pode bloquear: passe o agora DEPOIS dele).
   angulo_d10 e a leitura de antes de ligar. */
void controle_ligou(controle_t *c, int64_t agora_ms, int32_t angulo_d10);

/* O motor desligou, por decisao ou por fora. */
void controle_parou(controle_t *c, int64_t agora_ms);

#endif /* CONTROLE_H */
