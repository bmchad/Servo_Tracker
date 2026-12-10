/* RELOGIO - ver relogio.h. O calendario e o gregoriano proleptico, em
   aritmetica inteira (algoritmo de dias de H. Hinnant, "chrono-Compatible
   Low-Level Date Algorithms"). */

#include "relogio.h"

#include <stddef.h>

static bool bissexto(int a)
{
    return (((a % 4) == 0) && ((a % 100) != 0)) || ((a % 400) == 0);
}

static int dias_no_mes(int a, int m)
{
    static const int8_t dias[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    return ((m == 2) && bissexto(a)) ? 29 : dias[m - 1];
}

bool relogio_data_valida(const struct relogio_data *d)
{
    return (d != NULL)
        && (d->ano >= RELOGIO_ANO_MIN) && (d->ano <= RELOGIO_ANO_MAX)
        && (d->mes >= 1) && (d->mes <= 12)
        && (d->dia >= 1) && (d->dia <= dias_no_mes(d->ano, d->mes))
        && (d->hora >= 0) && (d->hora <= 23)
        && (d->minuto >= 0) && (d->minuto <= 59)
        && (d->segundo >= 0) && (d->segundo <= 59);
}

/* Dias desde 1970-01-01. O ano comeca em marco, para o 29/02 cair no fim. */
static int64_t dias_de_civil(int64_t a, int m, int d)
{
    a -= (m <= 2) ? 1 : 0;

    const int64_t era = ((a >= 0) ? a : (a - 399)) / 400;
    const int64_t ade = a - (era * 400);                                /* 0 a 399 */
    const int64_t mp = (m > 2) ? (m - 3) : (m + 9);                     /* marco = 0 */
    const int64_t dda = (((153 * mp) + 2) / 5) + d - 1;                 /* 0 a 365 */
    const int64_t dde = (ade * 365) + (ade / 4) - (ade / 100) + dda;    /* 0 a 146096 */

    return (era * 146097) + dde - 719468;
}

int64_t relogio_para_unix(const struct relogio_data *d)
{
    return (dias_de_civil(d->ano, d->mes, d->dia) * 86400)
         + ((int64_t)d->hora * 3600) + ((int64_t)d->minuto * 60) + d->segundo;
}

void relogio_de_unix(int64_t t, struct relogio_data *d)
{
    const int64_t z = (t / 86400) + 719468;
    const int64_t s = t % 86400;
    const int64_t era = ((z >= 0) ? z : (z - 146096)) / 146097;
    const int64_t dde = z - (era * 146097);                             /* 0 a 146096 */
    const int64_t ade = (dde - (dde / 1460) + (dde / 36524) - (dde / 146096)) / 365;
    const int64_t dda = dde - ((365 * ade) + (ade / 4) - (ade / 100));  /* 0 a 365 */
    const int64_t mp = ((5 * dda) + 2) / 153;                           /* 0 a 11 */
    const int64_t mes = (mp < 10) ? (mp + 3) : (mp - 9);

    d->ano = (int)(ade + (era * 400) + ((mes <= 2) ? 1 : 0));
    d->mes = (int)mes;
    d->dia = (int)(dda - (((153 * mp) + 2) / 5) + 1);
    d->hora = (int)(s / 3600);
    d->minuto = (int)((s / 60) % 60);
    d->segundo = (int)(s % 60);
}

void relogio_acertar(struct relogio *r, int64_t t, int64_t agora_ms, int32_t fator)
{
    r->acertado = true;
    r->base = t;
    r->base_ms = agora_ms;
    r->fator = (fator < 1) ? 1 : fator;
}

int64_t relogio_ler(const struct relogio *r, int64_t agora_ms)
{
    int64_t dt_ms = agora_ms - r->base_ms;

    if (dt_ms < 0) {
        dt_ms = 0;
    }
    return r->base + ((dt_ms * r->fator) / 1000);
}
