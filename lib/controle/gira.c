/* GIRA - ver gira.h. */

#include "gira.h"

void gira_iniciar(gira_t *g, const controle_param_t *base, int32_t alvo_d10,
                  int32_t faixa_d10, int max_movimentos, int64_t agora_ms)
{
    g->p = *base;
    g->p.limiar_partida_d10 = faixa_d10;
    g->p.antecipacao_d10 = 0;
    g->alvo = alvo_d10;
    g->faixa = faixa_d10;
    g->max_movimentos = max_movimentos;
    g->movimentos = 0;
    g->medindo_embalo = false;
    g->t_corte = agora_ms;
    g->angulo_corte = 0;
    g->dir_corte = 0;
    g->ultimo_embalo = 0;
    controle_iniciar(&g->c, &g->p, agora_ms);
}

gira_acao_t gira_decidir(gira_t *g, int64_t agora_ms, int32_t angulo_d10)
{
    /* O controle decide SEMPRE, tambem durante o embalo: girando, a parada e
       as protecoes; parado, a vigia com o motor desligado (T-C3) e a partida. */
    const controle_acao_t a = controle_decidir(&g->c, &g->p, agora_ms, angulo_d10, g->alvo);

    if (a == CONTROLE_FALHA) {
        return GIRA_FALHA;
    }
    if (g->c.movendo) {
        return (a == CONTROLE_DESLIGAR) ? GIRA_DESLIGAR : GIRA_NADA;
    }

    /* Parado. 500 ms depois da parada, mede o embalo. */
    if (g->medindo_embalo) {
        if ((agora_ms - g->t_corte) < GIRA_ESPERA_EMBALO_MS) {
            return GIRA_NADA;
        }
        g->medindo_embalo = false;
        g->ultimo_embalo = (angulo_d10 - g->angulo_corte) * g->dir_corte;

        /* O proximo movimento para antes, pelo embalo medido. No maximo 1 grau
           abaixo da faixa: uma correcao so parte com o erro acima da faixa,
           entao ela nunca desliga logo na primeira leitura. */
        int32_t antecipa = (g->ultimo_embalo > 0) ? g->ultimo_embalo : 0;
        const int32_t teto = (g->faixa > 10) ? (g->faixa - 10) : 0;

        if (antecipa > teto) {
            antecipa = teto;
        }
        g->p.antecipacao_d10 = antecipa;
        return GIRA_EMBALO;
    }

    /* So termina ou corrige com a placa assentada: enquanto ela anda, a vigia
       do controle decide (T-C3). */
    if (!controle_firme(&g->c)) {
        return GIRA_NADA;
    }

    const int32_t erro = g->alvo - angulo_d10;

    if (erro <= g->faixa && erro >= -g->faixa) {
        return GIRA_DENTRO;
    }
    if (a == CONTROLE_LIGAR) {
        return (g->movimentos >= g->max_movimentos) ? GIRA_DESISTIU : GIRA_LIGAR;
    }
    return GIRA_NADA;
}

void gira_ligou(gira_t *g, int64_t agora_ms, int32_t angulo_d10)
{
    g->movimentos++;
    controle_ligou(&g->c, agora_ms, angulo_d10);
}

void gira_parou(gira_t *g, int64_t agora_ms, int32_t angulo_d10)
{
    g->dir_corte = g->c.dir;
    controle_parou(&g->c, agora_ms);
    g->medindo_embalo = true;
    g->t_corte = agora_ms;
    g->angulo_corte = angulo_d10;
}
