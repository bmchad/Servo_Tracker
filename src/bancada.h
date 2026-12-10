#ifndef BANCADA_H
#define BANCADA_H

#include <zephyr/toolchain.h>
#include "tracker.h"

/* Modo bancada (src/bancada.c): o firmware so obedece comandos da serial -
   segurar reles para o multimetro, dar pulsos curtos no motor e girar a placa
   ate um angulo. Chame depois de motor_rele_inicializar() e de
   pot_inicializar(). Nao retorna. O comando 'tracker' passa para o modo
   tracker com os parametros de 'tracker' (mao unica: o reset volta ao modo
   bancada). */
FUNC_NORETURN void modo_bancada(const tracker_param_t *tracker);

#endif /* BANCADA_H */
