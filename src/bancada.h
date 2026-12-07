#ifndef BANCADA_H
#define BANCADA_H

#include <zephyr/toolchain.h>

/* Modo bancada (src/bancada.c): o firmware so obedece comandos da serial -
   segurar reles para o multimetro e dar pulsos curtos no motor.
   Chame depois de motor_rele_inicializar() e de pot_inicializar(). Nao
   retorna: sai so pelo reset. */
FUNC_NORETURN void modo_bancada(void);

#endif /* BANCADA_H */
