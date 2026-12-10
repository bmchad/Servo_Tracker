/* RELOGIO - data e hora do tracker, contadas por software.

   O tracker nao tem relogio com bateria: a hora e digitada na serial e, dali
   em diante, contada pelo uptime do Zephyr (cristal de 8 MHz da FRDM-KL25Z,
   erro de poucos segundos por dia). Reset ou falta de energia perdem a hora:
   o modo tracker para e pede de novo. O RTC da KL25Z (lib/angulo_solar,
   teste T-L3) e um modulo com bateria (DS3231, duvidas.md DV-22) ficam para
   depois. A lib/init_hora do prototipo fazia a mesma conta, sem a data.

   C puro, sem Zephyr: o "agora" vem de quem chama, em ms. Por isso os testes
   rodam no PC (tests/host). */

#ifndef RELOGIO_H
#define RELOGIO_H

#include <stdbool.h>
#include <stdint.h>

/* A faixa da lib/angulo_solar. */
#define RELOGIO_ANO_MIN     2026
#define RELOGIO_ANO_MAX     2105

struct relogio_data {
    int ano;
    int mes;        /* 1 a 12 */
    int dia;        /* 1 a 31 */
    int hora;       /* 0 a 23 */
    int minuto;     /* 0 a 59 */
    int segundo;    /* 0 a 59 */
};

/* true se a data existe (com os bissextos), o ano esta na faixa acima e a
   hora vai de 00:00:00 a 23:59:59. */
bool relogio_data_valida(const struct relogio_data *d);

/* Segundos desde 1970-01-01 00:00:00 no MESMO fuso da data: nao converte
   fuso. So para datas validas. */
int64_t relogio_para_unix(const struct relogio_data *d);

/* O inverso, para t >= 0. */
void relogio_de_unix(int64_t t, struct relogio_data *d);

/* Um relogio: no instante base_ms (uptime, em ms) ele marcava 'base'
   segundos. O fator acelera o tempo: 1 = tempo real; 60 = cada minuto real
   vale uma hora (o dia simulado). */
struct relogio {
    bool acertado;
    int64_t base;
    int64_t base_ms;
    int32_t fator;
};

/* Acerta o relogio: agora_ms passa a valer t. Fator menor que 1 vira 1. */
void relogio_acertar(struct relogio *r, int64_t t, int64_t agora_ms, int32_t fator);

/* Segundos no instante agora_ms. So tem sentido com r->acertado. Um agora_ms
   anterior ao acerto vale o proprio acerto. */
int64_t relogio_ler(const struct relogio *r, int64_t agora_ms);

#endif /* RELOGIO_H */
