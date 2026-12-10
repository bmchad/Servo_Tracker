/* CONTROLE - ver controle.h. As decisoes e a ordem dos testes sao as do laco
   da v1 (main.c ate 2026-12-08), mais o limite fisico de giro e a vigia com o
   motor desligado (T-C3, 2026-12-10). */

#include "controle.h"

#include <stddef.h>

void controle_iniciar(controle_t *c, const controle_param_t *p, int64_t agora_ms)
{
    c->movendo = false;
    c->dir = 0;
    c->t_inicio = agora_ms;
    c->t_janela = agora_ms;
    /* Como se o ultimo movimento tivesse acabado ha 'intervalo': no boot a
       placa pode mover de imediato. */
    c->t_fim = agora_ms - p->intervalo_ms;
    c->angulo_inicio = 0;
    c->angulo_janela = 0;
    c->vigia = VIGIA_INICIO;
    c->t_ref = agora_ms;
    c->ref = 0;
    c->motivo = NULL;
}

bool controle_firme(const controle_t *c)
{
    return !c->movendo && (c->vigia == VIGIA_FIRME);
}

/* A vigia com o motor desligado (controle.h). NADA enquanto a placa assenta
   ou e conferida; FALHA se ela anda sozinha; senao segue para a partida. */
static controle_acao_t vigiar(controle_t *c, const controle_param_t *p,
                              int64_t agora_ms, int32_t angulo_d10)
{
    if (c->vigia == VIGIA_INICIO) {
        c->ref = angulo_d10;
        c->t_ref = agora_ms;
        c->vigia = VIGIA_FIRME;
        return CONTROLE_NADA;
    }
    if (c->vigia == VIGIA_EMBALO) {
        const int32_t lim = p->limite_fisico_d10 + p->folga_embalo_d10;

        if (angulo_d10 > lim || angulo_d10 < -lim) {
            c->motivo = "a placa passou do limite de giro com o motor DESLIGADO "
                        "(rele colado, fiacao ou placa caindo?) - TIRE O FUSIVEL";
            return CONTROLE_FALHA;
        }
        if ((agora_ms - c->t_fim) < p->assentar_ms) {
            return CONTROLE_NADA;
        }
        c->ref = angulo_d10;
        c->t_ref = agora_ms;
        c->vigia = VIGIA_CONFERINDO;
        return CONTROLE_NADA;
    }

    const int32_t deriva = angulo_d10 - c->ref;

    if (deriva > p->deriva_max_d10 || deriva < -p->deriva_max_d10) {
        c->motivo = "a placa se moveu com o motor DESLIGADO "
                    "(rele colado, fiacao ou placa caindo?) - TIRE O FUSIVEL";
        return CONTROLE_FALHA;
    }
    if (c->vigia == VIGIA_CONFERINDO) {
        if ((agora_ms - c->t_ref) < p->estavel_ms) {
            return CONTROLE_NADA;
        }
        c->vigia = VIGIA_FIRME;
    }
    return CONTROLE_NADA;
}

controle_acao_t controle_decidir(controle_t *c, const controle_param_t *p,
                                 int64_t agora_ms, int32_t angulo_d10,
                                 int32_t alvo_d10)
{
    if (!c->movendo) {
        if (vigiar(c, p, agora_ms, angulo_d10) == CONTROLE_FALHA) {
            return CONTROLE_FALHA;
        }
        if (c->vigia != VIGIA_FIRME) {
            return CONTROLE_NADA;           /* assentando ou conferindo: nada parte */
        }

        const int32_t erro = alvo_d10 - angulo_d10;
        const bool longe = (erro > p->limiar_partida_d10)
                        || (erro < -p->limiar_partida_d10);
        const bool assentou = (agora_ms - c->t_fim) >= p->intervalo_ms;

        if (longe && assentou) {
            c->dir = (erro > 0) ? 1 : -1;
            return CONTROLE_LIGAR;
        }
        return CONTROLE_NADA;
    }

    const int32_t falta = (alvo_d10 - angulo_d10) * c->dir;          /* > 0: nao chegou */
    const int32_t andou = (angulo_d10 - c->angulo_inicio) * c->dir;  /* < 0: ao contrario */

    /* Chegou, ou o alvo mudou de lado: desliga. Nunca inverte direto; o
       outro sentido so parte depois da espera, ja parado. */
    if (falta <= p->antecipacao_d10) {
        return CONTROLE_DESLIGAR;
    }
    if ((angulo_d10 * c->dir) > p->limite_fisico_d10) {
        c->motivo = "a placa passou do limite de giro, indo para fora";
        return CONTROLE_FALHA;
    }
    if (andou < -p->sentido_errado_d10) {
        c->motivo = "SENTIDO ERRADO - o angulo andou ao contrario do pedido. "
                    "Troque SENTIDO_AUMENTA em main.c";
        return CONTROLE_FALHA;
    }
    if ((agora_ms - c->t_inicio) > p->tempo_max_ms) {
        c->motivo = "motor ligado por mais que o tempo maximo de um movimento";
        return CONTROLE_FALHA;
    }
    if ((agora_ms - c->t_janela) >= p->janela_ms) {
        if (((angulo_d10 - c->angulo_janela) * c->dir) < p->progresso_min_d10) {
            c->motivo = "motor ligado sem mover a placa - travado, peca do eixo "
                        "quebrada ou potenciometro patinando?";
            return CONTROLE_FALHA;
        }
        c->angulo_janela = angulo_d10;
        c->t_janela = agora_ms;
    }
    return CONTROLE_NADA;
}

void controle_ligou(controle_t *c, int64_t agora_ms, int32_t angulo_d10)
{
    c->movendo = true;
    c->t_inicio = agora_ms;
    c->t_janela = agora_ms;
    c->angulo_inicio = angulo_d10;
    c->angulo_janela = angulo_d10;
}

void controle_parou(controle_t *c, int64_t agora_ms)
{
    c->movendo = false;
    c->t_fim = agora_ms;
    c->vigia = VIGIA_EMBALO;    /* a vigia espera a placa assentar de novo */
}
