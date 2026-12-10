/*
 * angulo_incidencia_solar.c - ver o .h para o que a biblioteca faz.
 *
 * Formulas do sol:
 *   - declinacao e equacao do tempo pelas series de Spencer (1971), na forma
 *     usada pela NOAA (ano fracionario de 365 ou 366 dias);
 *   - hora solar = hora legal + (4(L0 - L) + E)/60, longitudes oeste positivas.
 * Erro medido contra o algoritmo da NOAA, com o sol a mais de 5 graus (teste
 * T-L2.3 de 2026-12-08, 2810 instantes de 1970 a 2106):
 *   - declinacao ate 0,64 grau de 2026 a 2045 (0,81 ate 2106), pior perto dos
 *     equinocios: as series supoem o calendario de um ano fixo, e o equinocio
 *     real anda com os bissextos e ao longo do seculo;
 *   - angulo horario ate 0,27 grau (1,1 min);
 *   - alvo R ate 0,42 grau de 2026 a 2045 no eixo horizontal (0,51 ate 2106) e
 *     0,27 grau no polar.
 * Um erro de 0,5 grau no alvo custa 0,004 % de energia (1 - cos).
 *
 * O alvo de um eixo e o sol projetado no plano em que a placa gira. Com o eixo
 * norte-sul inclinado t graus (ponta sul mais alta) e phi a latitude:
 *   R = atan2(cos(d) sen(w), sen(d) sen(phi+t) + cos(d) cos(w) cos(phi+t))
 *   d = declinacao, w = angulo horario. No eixo polar (phi + t = 0), R = w.
 *   A parte do sol ao longo do eixo nao tem correcao e vira a incidencia
 *   minima: asen(|sen(d) cos(phi+t) - cos(d) cos(w) sen(phi+t)|).
 *
 * Mudancas em relacao ao prototipo (2026-12-08):
 *   - declinacao e equacao do tempo de Spencer no lugar das do material da
 *     disciplina (Cooper e B com 364): o T-L2.3 mediu ate 1,3 grau de erro na
 *     declinacao de Cooper, e o usuario escolheu trocar;
 *   - a data vem do RTC, com ano bissexto, e nao de variaveis fixas;
 *   - sairam os literais com zero na frente (08 e 09 nem compilavam);
 *   - saiu calcular_theta(): devolvia a incidencia numa placa fixa a 30 graus,
 *     um custo e nao um alvo (D-11);
 *   - nenhum NaN chega aos decimos de grau (D-04).
 */

#include "angulo_incidencia_solar.h"

#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(CONFIG_SOC_MKL25Z4)
#include <zephyr/kernel.h> /* k_busy_wait() */
#include <soc.h>           /* registradores SIM, PORTC e RTC (MKL25Z4.h) */
#endif

#define AS_PI                    3.14159265358979323846
#define AS_SEG_POR_DIA           86400
#define AS_SEG_POR_HORA          3600
#define AS_UNIX_MAX              4294967295LL /* TSR de 32 bits: ate 2106-02-07 */
#define AS_ELEVACAO_NASCER_GRAUS (-0.833)     /* nascer/por padrao: refracao + raio do sol */
#define AS_ANO_MIN_ACERTO        2026
#define AS_ANO_MAX_ACERTO        2105

/* ---- Utilitarios ---- */

static double as_rad(double graus)
{
    return graus * (AS_PI / 180.0);
}

static double as_graus(double rad)
{
    return rad * (180.0 / AS_PI);
}

/* D-04: asin e acos fora de [-1, +1] devolvem NaN, e uma soma de produtos de
   senos passa de 1 por erro de arredondamento. Satura antes. */
static double as_saturar(double x)
{
    if (x > 1.0) {
        return 1.0;
    }
    if (x < -1.0) {
        return -1.0;
    }
    return x;
}

/* Graus (valor finito e pequeno) -> decimos de grau, ARREDONDANDO: converter
   double em int trunca, e truncar puxa tudo na direcao do zero. */
static int32_t as_d10(double graus)
{
    const double x = graus * 10.0;

    return (int32_t)((x >= 0.0) ? (x + 0.5) : (x - 0.5));
}

/* Divisao arredondando para baixo (a divisao do C trunca na direcao do zero). */
static int64_t as_div_piso(int64_t a, int64_t b)
{
    int64_t q = a / b;

    if ((a % b != 0) && ((a < 0) != (b < 0))) {
        q--;
    }
    return q;
}

/* ---- Datas: calendario gregoriano, algoritmos de Howard Hinnant ---- */

static bool as_bissexto(int ano)
{
    return ((ano % 4 == 0) && (ano % 100 != 0)) || (ano % 400 == 0);
}

static int as_dias_no_mes(int ano, int mes)
{
    static const uint8_t dias[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if ((mes == 2) && as_bissexto(ano)) {
        return 29;
    }
    return dias[mes - 1];
}

/* Dias desde 1970-01-01 (negativo antes disso). */
static int64_t as_dias_desde_1970(int ano, int mes, int dia)
{
    const int64_t a = (int64_t)ano - ((mes <= 2) ? 1 : 0);
    const int64_t era = ((a >= 0) ? a : (a - 399)) / 400;
    const int64_t ano_da_era = a - era * 400;                       /* 0..399 */
    const int64_t m = (mes > 2) ? (mes - 3) : (mes + 9);            /* marco = 0 */
    const int64_t dia_do_ano = (153 * m + 2) / 5 + dia - 1;         /* 0..365 */
    const int64_t dia_da_era = ano_da_era * 365 + ano_da_era / 4
                             - ano_da_era / 100 + dia_do_ano;       /* 0..146096 */

    return era * 146097 + dia_da_era - 719468;
}

/* O inverso de as_dias_desde_1970(). */
static void as_data_de_dias(int64_t dias, int *ano, int *mes, int *dia)
{
    const int64_t z = dias + 719468;
    const int64_t era = ((z >= 0) ? z : (z - 146096)) / 146097;
    const int64_t dia_da_era = z - era * 146097;                    /* 0..146096 */
    const int64_t ano_da_era = (dia_da_era - dia_da_era / 1460 + dia_da_era / 36524
                                - dia_da_era / 146096) / 365;       /* 0..399 */
    const int64_t dia_do_ano = dia_da_era - (365 * ano_da_era + ano_da_era / 4
                                             - ano_da_era / 100);   /* 0..365 */
    const int64_t m = (5 * dia_do_ano + 2) / 153;                   /* marco = 0 */
    const int64_t d = dia_do_ano - (153 * m + 2) / 5 + 1;           /* 1..31 */
    const int64_t mes_civil = (m < 10) ? (m + 3) : (m - 9);         /* 1..12 */

    *ano = (int)(ano_da_era + era * 400 + ((mes_civil <= 2) ? 1 : 0));
    *mes = (int)mes_civil;
    *dia = (int)d;
}

/* Horario de Brasilia -> segundos Unix UTC, validando a data. */
static int as_unix_de_legal(int ano, int mes, int dia, int hora, int minuto,
                            int segundo, int64_t *unix_utc)
{
    if ((ano < AS_ANO_MIN_ACERTO) || (ano > AS_ANO_MAX_ACERTO) || (mes < 1) || (mes > 12)) {
        return -EINVAL;
    }
    if ((dia < 1) || (dia > as_dias_no_mes(ano, mes))) {
        return -EINVAL;
    }
    if ((hora < 0) || (hora > 23) || (minuto < 0) || (minuto > 59) ||
        (segundo < 0) || (segundo > 59)) {
        return -EINVAL;
    }

    *unix_utc = as_dias_desde_1970(ano, mes, dia) * AS_SEG_POR_DIA
              + (int64_t)hora * AS_SEG_POR_HORA + (int64_t)minuto * 60 + segundo
              - (int64_t)ANGULO_SOLAR_FUSO_HORAS * AS_SEG_POR_HORA;
    return 0;
}

/* ---- O calculo, em double ---- */

struct as_sol {
    double alvo;           /* R ideal, sem corte */
    double elevacao;
    double incidencia_min;
    double declinacao;
    double angulo_horario;
    int dia_do_ano;
};

/* Separada da funcao publica para o teste no PC variar a inclinacao do eixo
   num binario so. inclinacao_eixo em graus, ponta sul mais alta. */
static int as_calcular(int64_t unix_utc, double inclinacao_eixo, struct as_sol *r)
{
    if ((unix_utc < 0) || (unix_utc > AS_UNIX_MAX)) {
        return -ERANGE;
    }

    /* 1. Data e hora de Brasilia, e o dia do ano (1 de janeiro = 1). */
    const int64_t t_legal = unix_utc + (int64_t)ANGULO_SOLAR_FUSO_HORAS * AS_SEG_POR_HORA;
    const int64_t dias = as_div_piso(t_legal, AS_SEG_POR_DIA);
    const int64_t seg_do_dia = t_legal - dias * AS_SEG_POR_DIA;
    int ano;
    int mes;
    int dia;

    as_data_de_dias(dias, &ano, &mes, &dia);

    const int n = (int)(dias - as_dias_desde_1970(ano, 1, 1)) + 1;
    const double hora_legal = (double)seg_do_dia / AS_SEG_POR_HORA;

    /* 2. Ano fracionario g (radianos), e dele a declinacao (graus) e a equacao
       do tempo (min): series de Spencer (1971), na forma usada pela NOAA. */
    const int dias_no_ano = as_bissexto(ano) ? 366 : 365;
    const double g = (2.0 * AS_PI / dias_no_ano) * ((n - 1) + (hora_legal - 12.0) / 24.0);
    const double delta = as_graus(0.006918 - 0.399912 * cos(g) + 0.070257 * sin(g)
                                  - 0.006758 * cos(2.0 * g) + 0.000907 * sin(2.0 * g)
                                  - 0.002697 * cos(3.0 * g) + 0.00148 * sin(3.0 * g));
    const double eq_tempo = 229.18 * (0.000075 + 0.001868 * cos(g) - 0.032077 * sin(g)
                                      - 0.014615 * cos(2.0 * g) - 0.040849 * sin(2.0 * g));

    /* 3. Hora solar (h). */
    const double hora_solar = hora_legal
        + (4.0 * (ANGULO_SOLAR_MERIDIANO_LEGAL_GRAUS - ANGULO_SOLAR_LONGITUDE_OESTE_GRAUS)
           + eq_tempo) / 60.0;

    /* 4. Angulo horario em graus, levado para -180..180 (perto da meia-noite
       a hora solar sai de 0..24). */
    double omega = (hora_solar - 12.0) * 15.0;

    if (omega >= 180.0) {
        omega -= 360.0;
    } else if (omega < -180.0) {
        omega += 360.0;
    }

    /* 5. Vetor do sol: s_cima e s_eixo sao as componentes vertical e ao longo
       do eixo; o alvo projeta o sol no plano de giro. */
    const double sd = sin(as_rad(delta));
    const double cd = cos(as_rad(delta));
    const double sw = sin(as_rad(omega));
    const double cw = cos(as_rad(omega));
    const double phi = as_rad(ANGULO_SOLAR_LATITUDE_GRAUS);
    const double pt = phi + as_rad(inclinacao_eixo);
    const double spt = sin(pt);
    const double cpt = cos(pt);
    const double s_cima = sd * sin(phi) + cd * cos(phi) * cw;
    const double s_eixo = sd * cpt - cd * cw * spt;

    r->alvo = as_graus(atan2(cd * sw, sd * spt + cd * cw * cpt));
    r->elevacao = as_graus(asin(as_saturar(s_cima)));
    r->incidencia_min = as_graus(asin(fabs(as_saturar(s_eixo))));
    r->declinacao = delta;
    r->angulo_horario = omega;
    r->dia_do_ano = n;

    if (!isfinite(r->alvo) || !isfinite(r->elevacao) || !isfinite(r->incidencia_min) ||
        !isfinite(r->declinacao) || !isfinite(r->angulo_horario)) {
        return -EDOM;
    }
    return 0;
}

/* ---- Interface ---- */

static void as_zerar(struct angulo_solar *s)
{
    const struct angulo_solar zero = {0};

    *s = zero;
}

int angulo_solar_calcular(int64_t unix_utc, struct angulo_solar *saida)
{
    struct as_sol r;
    int err;

    if (saida == NULL) {
        return -EINVAL;
    }

    err = as_calcular(unix_utc, ANGULO_SOLAR_INCLINACAO_EIXO_GRAUS, &r);
    if (err != 0) {
        as_zerar(saida);
        return err;
    }

    const double limite = (double)ANGULO_SOLAR_LIMITE_D10 / 10.0;
    double alvo = r.alvo;
    bool no_limite = false;

    if (alvo > limite) {
        alvo = limite;
        no_limite = true;
    } else if (alvo < -limite) {
        alvo = -limite;
        no_limite = true;
    }

    saida->alvo_d10 = as_d10(alvo);
    saida->alvo_ideal_d10 = as_d10(r.alvo);
    saida->no_limite = no_limite;
    saida->sol_acima_horizonte = (r.elevacao > AS_ELEVACAO_NASCER_GRAUS);
    saida->elevacao_d10 = as_d10(r.elevacao);
    saida->incidencia_min_d10 = as_d10(r.incidencia_min);
    saida->declinacao_d10 = as_d10(r.declinacao);
    saida->angulo_horario_d10 = as_d10(r.angulo_horario);
    saida->dia_do_ano = r.dia_do_ano;
    return 0;
}

int32_t angulo_solar_incidencia_d10(const struct angulo_solar *sol, int32_t medido_d10)
{
    if (sol == NULL) {
        return -1;
    }

    const double erro = as_rad((double)((int64_t)medido_d10 - sol->alvo_ideal_d10) / 10.0);
    const double cos_min = cos(as_rad((double)sol->incidencia_min_d10 / 10.0));
    const double teta = as_graus(acos(as_saturar(cos_min * cos(erro))));

    return isfinite(teta) ? as_d10(teta) : -1;
}

int angulo_solar_agora(struct angulo_solar *saida)
{
    int64_t agora = 0;
    int err;

    if (saida == NULL) {
        return -EINVAL;
    }

    err = angulo_solar_rtc_ler(&agora);
    if (err != 0) {
        as_zerar(saida);
        return err;
    }
    return angulo_solar_calcular(agora, saida);
}

/* ---- RTC da KL25Z ---- */

#if defined(CONFIG_SOC_MKL25Z4)

#define AS_PTC1                1u
#define AS_OSC32KSEL_RTC_CLKIN 2u      /* SIM_SOPT1[OSC32KSEL] = 10: pino RTC_CLKIN */
#define AS_JANELA_CLOCK_US     250u
#define AS_TICKS_MIN           4u      /* 32,768 kHz em 250 us: ~8 ticks; LPO de 1 kHz: <= 1 */
#define AS_TPR_MASCARA         0xFFFFu

static bool as_rtc_configurado;

static void as_rtc_configurar(void)
{
    if (as_rtc_configurado) {
        return;
    }

    /* Clock dos perifericos. Sem o do RTC, acessar qualquer registrador dele
       da hard fault. */
    SIM->SCGC6 |= SIM_SCGC6_RTC_MASK;
    SIM->SCGC5 |= SIM_SCGC5_PORTC_MASK;

    /* PTC1 (A5 no conector) na funcao ALT1, que inclui a entrada RTC_CLKIN. */
    PORTC->PCR[AS_PTC1] = (PORTC->PCR[AS_PTC1] & ~PORT_PCR_MUX_MASK) | PORT_PCR_MUX(1);

    /* ERCLK32K (os 32 kHz do RTC) passa a vir do pino RTC_CLKIN. A placa
       (frdm_kl25z.dts, er32k-select) escolhe o LPO de 1 kHz, impreciso: com
       ele o TSR contaria um "segundo" a cada ~33 s. Hoje nada mais no firmware
       usa ERCLK32K (UART0, ADC e GPIO usam outros clocks). */
    SIM->SOPT1 = (SIM->SOPT1 & ~SIM_SOPT1_OSC32KSEL_MASK)
               | SIM_SOPT1_OSC32KSEL(AS_OSC32KSEL_RTC_CLKIN);

    /* Liga o oscilador de 32 kHz do RTC, como fazem o driver da NXP
       (RTC_SetClockSource) e o mbed na KL25Z. */
    if ((RTC->CR & RTC_CR_OSCE_MASK) == 0u) {
        RTC->CR |= RTC_CR_OSCE_MASK;
        k_busy_wait(1000);
    }

    as_rtc_configurado = true;
}

/* O TPR (prescaler) conta o clock de 32 kHz. Se ele nao andar numa janela de
   250 us, o clock nao chega ao PTC1: USB do lado SDA desligado, R24 fora da
   placa ou firmware de interface que nao gera o clock. So vale com o contador
   ligado (TCE = 1 e TIF = 0). */
static bool as_rtc_clock_presente(void)
{
    const uint32_t antes = RTC->TPR & AS_TPR_MASCARA;

    k_busy_wait(AS_JANELA_CLOCK_US);

    const uint32_t depois = RTC->TPR & AS_TPR_MASCARA;

    return ((depois - antes) & AS_TPR_MASCARA) >= AS_TICKS_MIN;
}

/* Hora minima aceita: 2026-01-01 00:00 UTC. Antes disso o relogio nunca foi
   acertado de verdade. */
static int64_t as_unix_minimo(void)
{
    return as_dias_desde_1970(AS_ANO_MIN_ACERTO, 1, 1) * AS_SEG_POR_DIA;
}

int angulo_solar_rtc_iniciar(void)
{
    as_rtc_configurar();

    /* TIF: o RTC ficou sem energia e a hora e invalida. TOF: o TSR estourou.
       Nos dois casos o contador fica parado ate alguem escrever o TSR. */
    if ((RTC->SR & (RTC_SR_TIF_MASK | RTC_SR_TOF_MASK)) != 0u) {
        return -EAGAIN;
    }
    if ((RTC->SR & RTC_SR_TCE_MASK) == 0u) {
        RTC->SR |= RTC_SR_TCE_MASK;
    }
    return as_rtc_clock_presente() ? 0 : -ENODEV;
}

int angulo_solar_rtc_acertar(int ano, int mes, int dia, int hora, int minuto, int segundo)
{
    int64_t unix_utc;
    const int err = as_unix_de_legal(ano, mes, dia, hora, minuto, segundo, &unix_utc);

    if (err != 0) {
        return err;
    }

    as_rtc_configurar();

    /* TSR e TPR so aceitam escrita com o contador parado (TCE = 0).
       Escrever o TSR limpa TIF e TOF. */
    RTC->SR &= ~RTC_SR_TCE_MASK;
    RTC->TPR = 0u;
    RTC->TSR = (uint32_t)unix_utc;
    RTC->SR |= RTC_SR_TCE_MASK;

    return as_rtc_clock_presente() ? 0 : -ENODEV;
}

int angulo_solar_rtc_ler(int64_t *unix_utc)
{
    if (unix_utc == NULL) {
        return -EINVAL;
    }

    as_rtc_configurar();

    const uint32_t sr = RTC->SR;

    if (((sr & (RTC_SR_TIF_MASK | RTC_SR_TOF_MASK)) != 0u) || ((sr & RTC_SR_TCE_MASK) == 0u)) {
        return -EAGAIN;
    }
    if (!as_rtc_clock_presente()) {
        return -ENODEV;
    }

    /* Le duas vezes: uma leitura pode pegar o TSR no instante do incremento. */
    uint32_t tsr = RTC->TSR;

    if (RTC->TSR != tsr) {
        tsr = RTC->TSR;
    }
    if ((int64_t)tsr < as_unix_minimo()) {
        return -ERANGE;
    }

    *unix_utc = (int64_t)tsr;
    return 0;
}

bool angulo_solar_rtc_valido(void)
{
    int64_t agora;

    return angulo_solar_rtc_ler(&agora) == 0;
}

#else /* fora da KL25Z: o teste no PC usa so a parte de calculo */

int angulo_solar_rtc_iniciar(void)
{
    return -ENOTSUP;
}

int angulo_solar_rtc_acertar(int ano, int mes, int dia, int hora, int minuto, int segundo)
{
    int64_t unix_utc;
    const int err = as_unix_de_legal(ano, mes, dia, hora, minuto, segundo, &unix_utc);

    return (err != 0) ? err : -ENOTSUP;
}

int angulo_solar_rtc_ler(int64_t *unix_utc)
{
    return (unix_utc == NULL) ? -EINVAL : -ENOTSUP;
}

bool angulo_solar_rtc_valido(void)
{
    return false;
}

#endif /* CONFIG_SOC_MKL25Z4 */
