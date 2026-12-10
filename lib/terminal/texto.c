/* TEXTO - ver texto.h. As cinco primeiras funcoes vieram de src/bancada.c
   sem mudar o comportamento (o modo bancada foi testado com elas: T11a, T17). */

#include "texto.h"

#include <stddef.h>
#include <string.h>

void texto_minusculas(char *s)
{
    for (; *s != '\0'; s++) {
        if (*s >= 'A' && *s <= 'Z') {
            *s = (char)(*s - 'A' + 'a');
        }
    }
}

char *texto_pular_espacos(char *s)
{
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    return s;
}

void texto_aparar_fim(char *s)
{
    size_t n = strlen(s);

    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

char *texto_separar(char *s)
{
    while (*s != '\0' && *s != ' ' && *s != '\t') {
        s++;
    }
    if (*s != '\0') {
        *s++ = '\0';
    }
    return texto_pular_espacos(s);
}

bool texto_ler_numero(const char *s, int32_t padrao, int32_t *out)
{
    int32_t v = 0;
    int digitos = 0;

    if (*s == '\0') {
        *out = padrao;
        return true;
    }
    for (; *s != '\0'; s++) {
        if (*s < '0' || *s > '9' || ++digitos > 6) {
            return false;
        }
        v = (v * 10) + (*s - '0');
    }
    *out = v;
    return true;
}

bool texto_ler_inteiro(const char *s, int32_t *out)
{
    int32_t sinal = 1;
    int32_t v;

    if (*s == '+' || *s == '-') {
        sinal = (*s == '-') ? -1 : 1;
        s++;
    }
    if (*s == '\0' || !texto_ler_numero(s, 0, &v)) {
        return false;
    }
    *out = sinal * v;
    return true;
}

/* 1 a max_digitos digitos a partir de *p; avanca *p. */
static bool ler_digitos(const char **p, int max_digitos, int32_t *out)
{
    int32_t v = 0;
    int n = 0;

    while (**p >= '0' && **p <= '9') {
        if (++n > max_digitos) {
            return false;
        }
        v = (v * 10) + (**p - '0');
        (*p)++;
    }
    if (n == 0) {
        return false;
    }
    *out = v;
    return true;
}

bool texto_ler_hora_minuto(const char *s, int32_t *hora, int32_t *minuto)
{
    int32_t h;
    int32_t m;

    if (!ler_digitos(&s, 2, &h) || *s != ':') {
        return false;
    }
    s++;
    if (!ler_digitos(&s, 2, &m) || *s != '\0') {
        return false;
    }
    if (h > 23 || m > 59) {
        return false;
    }
    *hora = h;
    *minuto = m;
    return true;
}
