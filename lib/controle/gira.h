/* GIRA - a decisao do comando 'gira' do modo bancada: levar a placa ate a
   faixa de +-faixa graus do alvo e corrigir sozinho se o embalo passar dela.

   Usa o laco de lib/controle/controle.c, com as mesmas protecoes, e acrescenta:
     - o limiar de partida e a propria faixa: dentro dela, nao se move;
     - 500 ms depois de cada parada, mede o embalo. O movimento seguinte para
       antes, por esse embalo (no maximo faixa - 1 grau, para nunca desligar
       logo depois de ligar);
     - no maximo max_movimentos movimentos: o primeiro e as correcoes.

   C puro, sem Zephyr: testado no PC (tests/host, T-C2). Quem chama le o
   potenciometro e liga e desliga o motor. dir = +1 aumenta o angulo. */

#ifndef GIRA_H
#define GIRA_H

#include <stdbool.h>
#include <stdint.h>
#include "controle.h"

#define GIRA_ESPERA_EMBALO_MS   500

typedef enum {
    GIRA_NADA,          /* continue lendo */
    GIRA_LIGAR,         /* ligue no sentido g->c.dir e chame gira_ligou() */
    GIRA_DESLIGAR,      /* desligue e chame gira_parou() */
    GIRA_EMBALO,        /* o embalo do ultimo movimento esta em g->ultimo_embalo */
    GIRA_DENTRO,        /* parado e dentro da faixa: fim */
    GIRA_DESISTIU,      /* fora da faixa depois de max_movimentos: fim */
    GIRA_FALHA,         /* uma protecao disparou: desligue; g->c.motivo diz qual */
} gira_acao_t;

typedef struct {
    controle_t c;
    controle_param_t p;     /* copia: a antecipacao muda com o embalo medido */
    int32_t alvo;
    int32_t faixa;
    int max_movimentos;
    int movimentos;
    bool medindo_embalo;
    int64_t t_corte;
    int32_t angulo_corte;
    int32_t dir_corte;
    int32_t ultimo_embalo;  /* d10, no sentido do movimento: > 0 = continuou */
} gira_t;

/* base: as protecoes. O limiar de partida vira 'faixa' e a antecipacao, 0. */
void gira_iniciar(gira_t *g, const controle_param_t *base, int32_t alvo_d10,
                  int32_t faixa_d10, int max_movimentos, int64_t agora_ms);

gira_acao_t gira_decidir(gira_t *g, int64_t agora_ms, int32_t angulo_d10);

/* O motor ligou (passe o agora DEPOIS de motor_rele_ligar; o angulo de antes). */
void gira_ligou(gira_t *g, int64_t agora_ms, int32_t angulo_d10);

/* O motor desligou; angulo_d10 e a leitura no corte. */
void gira_parou(gira_t *g, int64_t agora_ms, int32_t angulo_d10);

#endif /* GIRA_H */
