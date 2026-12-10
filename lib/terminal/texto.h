/* TEXTO - pedacos da linha digitada na serial (modos bancada e tracker).

   C puro, sem Zephyr: testado no PC (tests/host). As funcoes que recebem
   'char *' mexem na propria linha. */

#ifndef TEXTO_H
#define TEXTO_H

#include <stdbool.h>
#include <stdint.h>

void texto_minusculas(char *s);
char *texto_pular_espacos(char *s);
void texto_aparar_fim(char *s);

/* Termina a primeira palavra de s e devolve o comeco da proxima ("" se nao
   houver). */
char *texto_separar(char *s);

/* Inteiro decimal sem sinal, de 1 a 6 digitos. Texto vazio da o padrao.
   false se houver algo alem de digitos. */
bool texto_ler_numero(const char *s, int32_t padrao, int32_t *out);

/* Inteiro com sinal opcional (+ ou -) e de 1 a 6 digitos. Vazio e erro. */
bool texto_ler_inteiro(const char *s, int32_t *out);

/* "hh:mm", com 1 ou 2 digitos em cada parte, hora de 0 a 23 e minuto de 0
   a 59. */
bool texto_ler_hora_minuto(const char *s, int32_t *hora, int32_t *minuto);

#endif /* TEXTO_H */
