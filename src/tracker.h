/* MODO TRACKER - o firmware acompanha o sol sozinho. Ver src/tracker.c. */

#ifndef TRACKER_H
#define TRACKER_H

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/toolchain.h>
#include <motor_rele.h>
#include <controle.h>

/* Os parametros da montagem, preenchidos em main.c. Angulos em decimos de
   grau de R: o giro da placa a partir da horizontal, + = face para o oeste. */
typedef struct {
    bool calibrado;                     /* false: motor travado, o modo so mostra */
    int32_t limite_alvo_d10;            /* o alvo do sol fica em +-isto */
    int32_t estacionar_d10;             /* onde a placa fica com o sol abaixo do horizonte */
    motor_sentido_t sentido_aumenta;    /* o sentido do motor que AUMENTA R */
    controle_param_t controle;
} tracker_param_t;

/* Nao retorna. Chame com os reles soltos e o potenciometro iniciado. */
FUNC_NORETURN void modo_tracker(const tracker_param_t *p);

#endif /* TRACKER_H */
