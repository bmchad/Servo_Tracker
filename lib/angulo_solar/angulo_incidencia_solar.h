/*
 * angulo_incidencia_solar - angulo-alvo de um tracker solar de UM eixo,
 * calculado a partir da hora do RTC da FRDM-KL25Z.
 *
 * O ANGULO QUE A BIBLIOTECA DEVOLVE
 *   R = rotacao da placa medida a partir da POSICAO DO MEIO-DIA:
 *     R = 0 : placa de frente para o sol do meio-dia, dentro do plano em que
 *             ela gira (no meio-dia solar o alvo e exatamente 0);
 *     R > 0 : placa girada para o OESTE (tarde);
 *     R < 0 : placa girada para o LESTE (manha).
 *   Unidade: decimos de grau, como o resto do firmware (main.c usa *_D10).
 *   O alvo e cortado em +-ANGULO_SOLAR_LIMITE_D10 (padrao: +-90,0 graus).
 *   Qual sentido do motor aumenta R e assunto da calibracao (DV-09, DV-19):
 *   a biblioteca so fala em leste e oeste.
 *   Atencao: o atan2(s_L, s_C) do angulo.md (secao 10) e esta mesma conta com
 *   o sinal trocado (la, + = leste).
 *
 * A MONTAGEM QUE A CONTA SUPOE
 *   O eixo do motor fica na direcao NORTE-SUL verdadeira (nao a da bussola:
 *   em Sao Paulo a agulha aponta 21,9 graus a oeste do norte verdadeiro).
 *   ANGULO_SOLAR_INCLINACAO_EIXO_GRAUS diz quanto a ponta SUL do eixo fica
 *   mais alta que a ponta norte:
 *     0     -> eixo horizontal: na posicao do meio-dia a placa fica deitada;
 *     23.55 -> eixo polar (paralelo ao eixo da Terra): na posicao do meio-dia
 *              a placa fica inclinada 23,55 graus para o norte, e o alvo vira
 *              exatamente o angulo horario (15 graus por hora).
 *   Levantar a ponta NORTE (a receita do hemisferio norte) zera o ganho.
 *
 * O QUE UM EIXO SO NAO CORRIGE
 *   O eixo acompanha o movimento do dia. O desvio norte-sul do sol (a estacao
 *   do ano) sobra como incidencia minima (incidencia_min_d10). Com o eixo
 *   horizontal, em junho o sol do meio-dia fica 47 graus fora da
 *   perpendicular da placa mesmo com R = 0; no eixo polar a sobra e a
 *   declinacao do sol, no maximo 23,4 graus.
 *
 * A HORA (RTC da KL25Z)
 *   - O RTC guarda segundos Unix em UTC (sem horario de verao). O horario de
 *     Brasilia (UTC-3) so entra para acertar o relogio.
 *   - O RTC precisa de um clock de 32,768 kHz no pino PTC1 (RTC_CLKIN, A5 no
 *     conector). Na FRDM-KL25Z esse clock vem do chip OpenSDA, pelo resistor
 *     R24, e so existe com o USB do lado SDA ligado e um firmware de interface
 *     que gere o clock (mbed/DAPLink sim; P&E nao).
 *     angulo_solar_rtc_iniciar() configura o PTC1 e escolhe essa entrada como
 *     fonte de 32 kHz do RTC, no lugar do LPO de 1 kHz que a placa escolhe.
 *   - O RTC nao tem bateria: sem energia, a hora se perde. As funcoes detectam
 *     hora invalida e clock ausente e nunca entregam alvo nesses casos.
 *   - NADA DO RTC FOI TESTADO NA PLACA AINDA (teste T-L3, pendente).
 *
 * USO TIPICO (no main.c, a cada ~30 s)
 *     struct angulo_solar sol;
 *     if (angulo_solar_agora(&sol) == 0 && sol.sol_acima_horizonte) {
 *         mover a placa para sol.alvo_d10, em passos, com antecipacao;
 *     }
 *   A noite, ou sem hora valida, a decisao de onde estacionar e do main.c.
 *
 * Chame tudo de uma thread so. Fora da KL25Z (teste no PC) as funcoes do RTC
 * devolvem -ENOTSUP e o resto funciona igual.
 */

#ifndef ANGULO_INCIDENCIA_SOLAR_H
#define ANGULO_INCIDENCIA_SOLAR_H

#include <stdbool.h>
#include <stdint.h>

/* ---- Local e montagem. Da para trocar com -D na compilacao. ---- */

/* Latitude em graus, sul negativo. Centro de Sao Paulo. */
#ifndef ANGULO_SOLAR_LATITUDE_GRAUS
#define ANGULO_SOLAR_LATITUDE_GRAUS (-23.55)
#endif

/* Longitude em graus, OESTE POSITIVO (a convencao do material: L). */
#ifndef ANGULO_SOLAR_LONGITUDE_OESTE_GRAUS
#define ANGULO_SOLAR_LONGITUDE_OESTE_GRAUS (46.63)
#endif

/* Meridiano do fuso legal em graus, oeste positivo (L0): 45 = UTC-3. */
#ifndef ANGULO_SOLAR_MERIDIANO_LEGAL_GRAUS
#define ANGULO_SOLAR_MERIDIANO_LEGAL_GRAUS (45.0)
#endif

/* Fuso legal em horas. Brasilia = -3, sem horario de verao desde 2019. */
#ifndef ANGULO_SOLAR_FUSO_HORAS
#define ANGULO_SOLAR_FUSO_HORAS (-3)
#endif

/* Inclinacao do eixo norte-sul em graus, ponta SUL mais alta.
   0 = eixo horizontal; 23.55 = eixo polar. */
#ifndef ANGULO_SOLAR_INCLINACAO_EIXO_GRAUS
#define ANGULO_SOLAR_INCLINACAO_EIXO_GRAUS (0.0)
#endif

/* Corte do alvo em decimos de grau, simetrico em torno da posicao do
   meio-dia: 900 = +-90 graus, o giro da placa a partir da posicao reta.
   A analise de 2026-12-07 recomenda +-60 graus no firmware (perde ~0,1 %
   com o clima real) e chaves de fim de curso em +-65 a 70 graus. */
#ifndef ANGULO_SOLAR_LIMITE_D10
#define ANGULO_SOLAR_LIMITE_D10 (900)
#endif

/* Resultado do calculo. Angulos em decimos de grau: printk imprime int, e o
   firmware nao tem suporte a float no printf. */
struct angulo_solar {
    int32_t alvo_d10;           /* alvo R, cortado em +-ANGULO_SOLAR_LIMITE_D10 */
    int32_t alvo_ideal_d10;     /* alvo R sem corte (num eixo inclinado passa de
                                   90 graus perto do nascer e do por do sol) */
    bool no_limite;             /* o alvo ideal passou do limite e alvo_d10
                                   ficou parado no limite */
    bool sol_acima_horizonte;   /* centro do sol acima de -0,833 grau, o nascer e
                                   o por do sol padrao */
    int32_t elevacao_d10;       /* altura do sol, geometrica (sem refracao) */
    int32_t incidencia_min_d10; /* menor incidencia possivel com este eixo; no
                                   eixo polar, o modulo da declinacao */
    int32_t declinacao_d10;     /* declinacao do sol: + = ao norte do equador */
    int32_t angulo_horario_d10; /* omega: 0 no meio-dia solar, + = tarde, de
                                   -1800 a +1800 */
    int dia_do_ano;             /* 1 a 366, na data de Brasilia */
};

/*
 * Calcula o alvo para um instante em segundos Unix UTC.
 * Retorno: 0; -EINVAL se saida == NULL; -ERANGE se o instante estiver fora de
 * 1970-01-01 a 2106-02-07 (o alcance do RTC). Em erro, *saida fica zerada
 * (sol_acima_horizonte = false), entao ninguem move a placa por engano.
 */
int angulo_solar_calcular(int64_t unix_utc, struct angulo_solar *saida);

/*
 * Le o RTC e calcula o alvo para agora.
 * Retorno: 0, ou o erro de angulo_solar_rtc_ler() (com *saida zerada).
 */
int angulo_solar_agora(struct angulo_solar *saida);

/*
 * Diagnostico: incidencia do sol na placa (decimos de grau) quando ela esta em
 * medido_d10, pela lei de um eixo: cos(teta) = cos(teta_min) * cos(R - R_alvo).
 * 0 seria o sol perpendicular a placa. So faz sentido com o sol acima do
 * horizonte. Retorna -1 se sol == NULL.
 */
int32_t angulo_solar_incidencia_d10(const struct angulo_solar *sol, int32_t medido_d10);

/*
 * Prepara o RTC: liga o clock do periferico, configura o PTC1 como RTC_CLKIN e
 * escolhe essa entrada como fonte de 32 kHz. Pode chamar mais de uma vez.
 * Retorno: 0 com hora valida e o clock chegando; -EAGAIN se a hora e invalida
 * (a placa ficou sem energia: acerte com angulo_solar_rtc_acertar()); -ENODEV
 * se o clock de 32 kHz nao chega ao PTC1; -ENOTSUP fora da KL25Z.
 */
int angulo_solar_rtc_iniciar(void);

/*
 * Acerta o RTC com o horario de Brasilia (UTC-3), anos de 2026 a 2105.
 * Retorno: 0; -EINVAL se a data ou a hora forem invalidas (inclusive 29/02 em
 * ano nao bissexto); -ENODEV se a hora foi escrita mas o contador nao anda
 * (sem clock no PTC1); -ENOTSUP fora da KL25Z, depois de validar a data.
 */
int angulo_solar_rtc_acertar(int ano, int mes, int dia, int hora, int minuto, int segundo);

/*
 * Le o RTC em segundos Unix UTC.
 * Retorno: 0; -EINVAL se unix_utc == NULL; -EAGAIN com hora invalida ou
 * contador parado; -ENODEV sem clock no PTC1; -ERANGE se a hora for anterior a
 * 2026 (o relogio nunca foi acertado de verdade); -ENOTSUP fora da KL25Z.
 */
int angulo_solar_rtc_ler(int64_t *unix_utc);

/* true se angulo_solar_rtc_ler() daria certo agora. Leva ~0,25 ms. */
bool angulo_solar_rtc_valido(void);

#endif /* ANGULO_INCIDENCIA_SOLAR_H */
