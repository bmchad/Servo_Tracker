/* FALHA - desliga o motor e trava o firmware ate o reset, repetindo o motivo
   na serial a cada 2 s, com o LED vermelho. Usada pelo boot (main.c) e pelo
   modo tracker (src/tracker.c). A palavra FALHA e o que tools/bancada.py
   procura na serial. O modo bancada tem a sua propria, travar(). */

#ifndef FALHA_H
#define FALHA_H

#include <zephyr/toolchain.h>

/* err = 0 quando a falha e de uma protecao, e nao de uma funcao. */
FUNC_NORETURN void falhar(const char *motivo, int err);

#endif /* FALHA_H */
