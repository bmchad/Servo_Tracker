/* Testes no PC (tests/host/rodar.sh) dos modulos em C puro do firmware:
   lib/relogio/relogio.c e lib/terminal/texto.c (T-H1), lib/controle/controle.c (T-C1) e lib/controle/gira.c
   (T-C2, o comando gira do modo bancada).

   Uso: teste_host relogio        le "ano mes dia hora min seg" por linha e
                                  imprime "valido unix ano mes dia hora min seg"
                                  (a ida e volta); ref_relogio.py confere
        teste_host relogio_tempo  o relogio acertado, ao longo do tempo
        teste_host texto          leitura de numeros e de comandos
        teste_host controle       decisoes do laco e um modelo de placa
        teste_host gira           o comando gira (faixa e correcao) no modelo
   Sai com 1 se algum teste falhar. */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "controle.h"
#include "gira.h"
#include "relogio.h"
#include "texto.h"

static int total;
static int falhas;

__attribute__((format(printf, 2, 3)))
static void checa(bool ok, const char *fmt, ...)
{
    va_list ap;

    total++;
    if (!ok) {
        falhas++;
    }
    printf("%s ", ok ? "ok    " : "FALHOU");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

static int fim(void)
{
    printf("-> %d de %d passaram\n", total - falhas, total);
    return (falhas == 0) ? 0 : 1;
}

/* ============================== relogio ============================== */

static int cmd_relogio(void)
{
    struct relogio_data d;

    while (scanf("%d %d %d %d %d %d", &d.ano, &d.mes, &d.dia, &d.hora,
                 &d.minuto, &d.segundo) == 6) {
        if (relogio_data_valida(&d)) {
            struct relogio_data r;
            const int64_t t = relogio_para_unix(&d);

            relogio_de_unix(t, &r);
            printf("1 %lld %d %d %d %d %d %d\n", (long long)t, r.ano, r.mes, r.dia,
                   r.hora, r.minuto, r.segundo);
        } else {
            printf("0 0 0 0 0 0 0 0\n");
        }
    }
    return 0;
}

static int cmd_relogio_tempo(void)
{
    static const struct {
        int64_t d_ms;
        const char *nome;
    } casos[] = {
        {0, "0"},
        {999, "999 ms"},
        {1000, "1 s"},
        {3600000, "1 h"},
        {30LL * 86400 * 1000, "30 dias"},
    };
    const int64_t t = 1796759100;   /* 2026-12-08 16:45:00 de Brasilia, em UTC */
    const int64_t base_ms = 5000;
    struct relogio r;

    for (int32_t fator = 1; fator <= 60; fator += 59) {
        relogio_acertar(&r, t, base_ms, fator);
        for (size_t i = 0; i < (sizeof(casos) / sizeof(casos[0])); i++) {
            const int64_t esperado = t + ((casos[i].d_ms * fator) / 1000);
            const int64_t lido = relogio_ler(&r, base_ms + casos[i].d_ms);

            checa(lido == esperado, "fator %d, %s depois do acerto: le t%+lld s "
                  "(esperado t%+lld s)", (int)fator, casos[i].nome,
                  (long long)(lido - t), (long long)(esperado - t));
        }
        checa(relogio_ler(&r, base_ms - 1000) == t,
              "fator %d, 1 s ANTES do acerto: le o proprio acerto", (int)fator);
    }
    relogio_acertar(&r, t, base_ms, 0);
    checa(r.acertado && r.fator == 1, "fator 0 vira 1, e o relogio fica acertado");
    return fim();
}

/* =============================== texto =============================== */

static int cmd_texto(void)
{
    int32_t v = 0;
    int32_t h = 0;
    int32_t m = 0;

    /* sem sinal */
    checa(texto_ler_numero("8", -1, &v) && v == 8, "sem sinal: \"8\" -> 8");
    checa(texto_ler_numero("08", -1, &v) && v == 8, "sem sinal: \"08\" -> 8");
    checa(texto_ler_numero("", 200, &v) && v == 200,
          "sem sinal: \"\" -> o padrao (200), como no modo bancada");
    checa(!texto_ler_numero("8a", 0, &v), "sem sinal: \"8a\" recusado");
    checa(!texto_ler_numero("-1", 0, &v), "sem sinal: \"-1\" recusado");
    checa(!texto_ler_numero("1234567", 0, &v), "sem sinal: \"1234567\" recusado (7 digitos)");
    checa(texto_ler_numero("999999", 0, &v) && v == 999999, "sem sinal: \"999999\" -> 999999");

    /* com sinal */
    checa(texto_ler_inteiro("-30", &v) && v == -30, "com sinal: \"-30\" -> -30");
    checa(texto_ler_inteiro("+45", &v) && v == 45, "com sinal: \"+45\" -> 45");
    checa(texto_ler_inteiro("0", &v) && v == 0, "com sinal: \"0\" -> 0");
    checa(!texto_ler_inteiro("", &v), "com sinal: \"\" recusado");
    checa(!texto_ler_inteiro("--3", &v), "com sinal: \"--3\" recusado");
    checa(!texto_ler_inteiro("3-", &v), "com sinal: \"3-\" recusado");
    checa(!texto_ler_inteiro("+", &v), "com sinal: \"+\" recusado");

    /* hh:mm */
    checa(texto_ler_hora_minuto("06:00", &h, &m) && h == 6 && m == 0, "hh:mm: \"06:00\" -> 6 h 0 min");
    checa(texto_ler_hora_minuto("6:05", &h, &m) && h == 6 && m == 5, "hh:mm: \"6:05\" -> 6 h 5 min");
    checa(texto_ler_hora_minuto("23:59", &h, &m) && h == 23 && m == 59, "hh:mm: \"23:59\" -> 23 h 59 min");
    checa(!texto_ler_hora_minuto("24:00", &h, &m), "hh:mm: \"24:00\" recusado");
    checa(!texto_ler_hora_minuto("12:60", &h, &m), "hh:mm: \"12:60\" recusado");
    checa(!texto_ler_hora_minuto("1200", &h, &m), "hh:mm: \"1200\" recusado");
    checa(!texto_ler_hora_minuto(":30", &h, &m), "hh:mm: \":30\" recusado");
    checa(!texto_ler_hora_minuto("12:", &h, &m), "hh:mm: \"12:\" recusado");
    checa(!texto_ler_hora_minuto("123:00", &h, &m), "hh:mm: \"123:00\" recusado");

    /* comandos (as funcoes que vieram de src/bancada.c) */
    char linha[32];

    strcpy(linha, "  Pulso A  200  ");
    texto_minusculas(linha);
    texto_aparar_fim(linha);
    char *cmd = texto_pular_espacos(linha);
    char *arg = texto_separar(cmd);
    char *num = texto_separar(arg);
    checa(strcmp(cmd, "pulso") == 0 && strcmp(arg, "a") == 0 && strcmp(num, "200") == 0,
          "comando \"  Pulso A  200  \" -> \"pulso\" \"a\" \"200\"");
    strcpy(linha, "ver");
    arg = texto_separar(linha);
    checa(strcmp(linha, "ver") == 0 && *arg == '\0', "comando \"ver\" -> \"ver\" e argumento vazio");
    return fim();
}

/* ============================== controle ============================== */

/* Os mesmos valores de main.c. */
static const controle_param_t P = {
    .limiar_partida_d10 = 30,
    .antecipacao_d10 = 0,
    .sentido_errado_d10 = 10,
    .progresso_min_d10 = 5,
    .limite_fisico_d10 = 900,
    .intervalo_ms = 5000,
    .janela_ms = 1000,
    .tempo_max_ms = 30000,
    .deriva_max_d10 = 30,
    .folga_embalo_d10 = 50,
    .assentar_ms = 1000,
    .estavel_ms = 300,
};

/* Modelo de placa, em passos de 1 ms. */
#define ATRASO_PARTIDA_MS   40      /* rele fecha, motor arranca */
#define DURACAO_EMBALO_MS   100     /* o embalo depois de desligar */
#define BLOQUEIO_LIGAR_MS   320     /* motor_rele_ligar bloqueia; R1 fecha no fim */

typedef struct {
    double angulo;      /* d10 */
    double v;           /* d10 por ms com o motor ligado */
    int resposta;       /* +1 normal; -1 motor invertido; 0 travado */
    double embalo;      /* d10 que a placa anda depois de desligar */
    bool ligado;
    bool embalando;
    int dir;
    int64_t t_ligou;
    int64_t t_desligou;
    bool desobedece;    /* rele colado: continua girando depois de desligar */
} placa_t;

static void placa_avancar(placa_t *p, int64_t agora, int64_t dt)
{
    for (int64_t t = agora; t < agora + dt; t++) {
        if (p->ligado && (t - p->t_ligou) >= ATRASO_PARTIDA_MS) {
            p->angulo += p->dir * p->resposta * p->v;
        } else if (!p->ligado && p->embalando) {
            if ((t - p->t_desligou) < DURACAO_EMBALO_MS) {
                p->angulo += p->dir * p->resposta * (p->embalo / DURACAO_EMBALO_MS);
            } else {
                p->embalando = false;
            }
        }
    }
}

static uint32_t semente = 20261208u;

static double ruido(double amp)
{
    semente = (semente * 1103515245u) + 12345u;
    const double u = (double)((semente >> 16) & 0x7FFFu) / 32767.0;    /* 0 a 1 */

    return amp * ((2.0 * u) - 1.0);
}

static int32_t medir(const placa_t *p, double amp)
{
    const double x = p->angulo + ruido(amp);

    return (int32_t)((x >= 0.0) ? (x + 0.5) : (x - 0.5));
}

/* Uma volta do laco, como em src/tracker.c: le, decide, executa e espera 10 ms
   girando ou 250 ms parado. *t_decisao recebe o instante da decisao. */
static controle_acao_t passo(placa_t *pl, controle_t *c, int64_t *agora,
                             int32_t alvo, double amp, int64_t *t_decisao)
{
    const int32_t medido = medir(pl, amp);
    const controle_acao_t a = controle_decidir(c, &P, *agora, medido, alvo);

    if (t_decisao != NULL) {
        *t_decisao = *agora;
    }
    if (a == CONTROLE_LIGAR) {
        placa_avancar(pl, *agora, BLOQUEIO_LIGAR_MS);
        *agora += BLOQUEIO_LIGAR_MS;
        pl->ligado = true;
        pl->embalando = false;
        pl->dir = c->dir;
        pl->t_ligou = *agora;
        controle_ligou(c, *agora, medido);
    } else if (a == CONTROLE_DESLIGAR || a == CONTROLE_FALHA) {
        if (!pl->desobedece) {
            pl->ligado = false;
            pl->embalando = true;
            pl->t_desligou = *agora;
        }
        controle_parou(c, *agora);
        if (a == CONTROLE_FALHA) {
            return a;
        }
    }
    /* Como em src/tracker.c: leitura rapida girando e enquanto a placa assenta. */
    const int64_t dt = (c->movendo || !controle_firme(c)) ? 10 : 250;

    placa_avancar(pl, *agora, dt);
    *agora += dt;
    return a;
}

typedef struct {
    int ligacoes;
    bool falhou;
    const char *motivo;
    int64_t t_falha;
    double angulo_falha;
} resultado_t;

static void rodar(placa_t *pl, controle_t *c, int64_t *agora, int32_t alvo,
                  int64_t duracao_ms, double amp, resultado_t *r)
{
    const int64_t fim_ms = *agora + duracao_ms;

    memset(r, 0, sizeof(*r));
    while (*agora < fim_ms) {
        int64_t t_decisao;
        const controle_acao_t a = passo(pl, c, agora, alvo, amp, &t_decisao);

        if (a == CONTROLE_LIGAR) {
            r->ligacoes++;
        } else if (a == CONTROLE_FALHA) {
            r->falhou = true;
            r->motivo = c->motivo;
            r->t_falha = t_decisao;
            r->angulo_falha = pl->angulo;
            return;
        }
    }
}

static bool contem(const char *s, const char *pedaco)
{
    return (s != NULL) && (strstr(s, pedaco) != NULL);
}

static double absd(double x)
{
    return (x < 0.0) ? -x : x;
}

static int cmd_controle(void)
{
    controle_t c;

    /* 1. partida e histerese */
    controle_iniciar(&c, &P, 0);
    checa(controle_decidir(&c, &P, 0, 0, 30) == CONTROLE_NADA,
          "1: parado, erro de +3,0 graus (o limiar): nao liga");
    checa(controle_decidir(&c, &P, 0, 0, 31) == CONTROLE_LIGAR && c.dir == 1,
          "1: erro de +3,1 graus: liga para AUMENTAR");
    controle_iniciar(&c, &P, 0);
    checa(controle_decidir(&c, &P, 0, 0, -30) == CONTROLE_NADA,
          "1: erro de -3,0 graus: nao liga");
    checa(controle_decidir(&c, &P, 0, 0, -31) == CONTROLE_LIGAR && c.dir == -1,
          "1: erro de -3,1 graus: liga para DIMINUIR");

    /* 2. espera entre movimentos. O laco chama a decisao a cada leitura: a
       vigia (T-C3) assenta e confere a placa dentro da espera. */
    controle_iniciar(&c, &P, 0);
    controle_parou(&c, 1000);
    {
        bool esperou = true;

        for (int64_t t = 1000; t < 6000; t += 100) {
            if (controle_decidir(&c, &P, t, 0, 100) != CONTROLE_NADA) {
                esperou = false;
            }
        }
        checa(esperou && controle_decidir(&c, &P, 1000 + 4999, 0, 100) == CONTROLE_NADA,
              "2: ate 4,999 s depois de parar: ainda espera");
    }
    checa(controle_decidir(&c, &P, 1000 + 5000, 0, 100) == CONTROLE_LIGAR,
          "2: 5,000 s depois de parar: liga");

    /* 3. desliga ao chegar */
    controle_ligou(&c, 7000, 0);
    checa(controle_decidir(&c, &P, 7010, 99, 100) == CONTROLE_NADA,
          "3: girando, falta 0,1 grau: continua");
    checa(controle_decidir(&c, &P, 7020, 100, 100) == CONTROLE_DESLIGAR,
          "3: chegou ao alvo: desliga");

    controle_param_t pa = P;

    pa.antecipacao_d10 = 10;
    controle_iniciar(&c, &pa, 0);
    (void)controle_decidir(&c, &pa, 0, 0, 100);
    controle_ligou(&c, 0, 0);
    checa(controle_decidir(&c, &pa, 10, 89, 100) == CONTROLE_NADA,
          "3: antecipacao de 1 grau, falta 1,1: continua");
    checa(controle_decidir(&c, &pa, 20, 90, 100) == CONTROLE_DESLIGAR,
          "3: antecipacao de 1 grau, falta 1,0: desliga");

    /* 4. modelo de placa: 0 -> +30 -> -30 -> +85 -> 0 */
    {
        static const int32_t alvos[] = {300, -300, 850, 0};
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 1, .embalo = 15.0};
        int64_t agora = 0;

        controle_iniciar(&c, &P, agora);
        for (size_t i = 0; i < (sizeof(alvos) / sizeof(alvos[0])); i++) {
            resultado_t r;

            rodar(&pl, &c, &agora, alvos[i], 20000, 3.0, &r);
            const double erro = absd(pl.angulo - alvos[i]);

            checa(!r.falhou && r.ligacoes == 1 && erro <= 20.0,
                  "4: alvo %+.1f graus: %d movimento(s) em 20 s, parou em %+.1f, "
                  "erro %.1f grau (maximo 2,0)%s", alvos[i] / 10.0, r.ligacoes,
                  pl.angulo / 10.0, erro / 10.0, r.falhou ? " FALHA" : "");
        }
    }

    /* 5. falhas */
    {
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = -1, .embalo = 15.0};
        int64_t agora = 0;
        resultado_t r;

        controle_iniciar(&c, &P, agora);
        rodar(&pl, &c, &agora, 300, 20000, 0.0, &r);
        checa(r.falhou && contem(r.motivo, "SENTIDO ERRADO") && -r.angulo_falha <= 12.0,
              "5: motor invertido: FALHA de sentido depois de andar %.1f grau ao "
              "contrario (maximo 1,2)", -r.angulo_falha / 10.0);
    }
    {
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 0, .embalo = 0.0};
        int64_t agora = 0;
        resultado_t r;

        controle_iniciar(&c, &P, agora);
        rodar(&pl, &c, &agora, 300, 20000, 0.0, &r);
        const int64_t dt = r.t_falha - c.t_inicio;

        checa(r.falhou && contem(r.motivo, "sem mover") && dt >= 1000 && dt <= 1010,
              "5: motor parado: FALHA de progresso %lld ms depois de ligar "
              "(janela de 1000 ms)", (long long)dt);
    }
    {
        placa_t pl = {.angulo = 0.0, .v = 0.007, .resposta = 1, .embalo = 0.0};
        int64_t agora = 0;
        resultado_t r;

        controle_iniciar(&c, &P, agora);
        rodar(&pl, &c, &agora, 850, 60000, 0.0, &r);
        const int64_t dt = r.t_falha - c.t_inicio;

        checa(r.falhou && contem(r.motivo, "tempo maximo") && dt > 30000 && dt <= 30010,
              "5: placa lenta (0,7 grau/s), alvo longe: FALHA de tempo %lld ms depois "
              "de ligar (maximo 30000)", (long long)dt);
    }
    {
        placa_t pl = {.angulo = 880.0, .v = 0.2, .resposta = 1, .embalo = 15.0};
        int64_t agora = 0;
        resultado_t r;

        controle_iniciar(&c, &P, agora);
        rodar(&pl, &c, &agora, 950, 20000, 0.0, &r);
        checa(r.falhou && contem(r.motivo, "limite de giro") && r.angulo_falha > 900.0
              && r.angulo_falha <= 904.0,
              "5: alvo alem do limite, girando para fora: FALHA de limite com a placa "
              "em %+.1f graus", r.angulo_falha / 10.0);
    }
    {
        placa_t pl = {.angulo = 950.0, .v = 0.2, .resposta = 1, .embalo = 15.0};
        int64_t agora = 0;
        resultado_t r;

        controle_iniciar(&c, &P, agora);
        rodar(&pl, &c, &agora, 0, 20000, 0.0, &r);
        checa(!r.falhou && r.ligacoes == 1 && absd(pl.angulo) <= 20.0,
              "5: placa em +95 graus, alvo 0: volta para dentro sem FALHA e para em "
              "%+.1f graus", pl.angulo / 10.0);
    }

    /* 6. o alvo muda de lado com o motor girando */
    {
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 1, .embalo = 15.0};
        int64_t agora = 0;
        int64_t t_decisao = 0;
        controle_acao_t a;

        controle_iniciar(&c, &P, agora);
        a = passo(&pl, &c, &agora, 300, 0.0, NULL);
        checa(a == CONTROLE_LIGAR && c.dir == 1, "6: alvo +30: liga para aumentar");
        while (pl.angulo < 100.0 && a != CONTROLE_FALHA) {
            a = passo(&pl, &c, &agora, 300, 0.0, NULL);
        }
        a = passo(&pl, &c, &agora, -300, 0.0, NULL);
        checa(a == CONTROLE_DESLIGAR,
              "6: alvo vira -30 com a placa em %+.1f girando: a primeira acao e "
              "DESLIGAR", pl.angulo / 10.0);

        const int64_t t_parou = c.t_fim;
        int64_t t_religou = -1;
        int32_t dir_nova = 0;

        while (agora < t_parou + 20000) {
            a = passo(&pl, &c, &agora, -300, 0.0, &t_decisao);
            if (a == CONTROLE_LIGAR) {
                t_religou = t_decisao;
                dir_nova = c.dir;
                break;
            }
        }
        checa(t_religou >= t_parou + 5000 && dir_nova == -1,
              "6: religa para DIMINUIR %lld ms depois de parar (minimo 5000)",
              (long long)(t_religou - t_parou));
    }
    return fim();
}

/* ================================ gira ================================ */

/* Os mesmos valores de src/bancada.c (comando gira). */
static const controle_param_t PG = {
    .limiar_partida_d10 = 50,
    .antecipacao_d10 = 0,
    .sentido_errado_d10 = 30,
    .progresso_min_d10 = 10,
    .limite_fisico_d10 = 900,
    .intervalo_ms = 1000,
    .janela_ms = 1000,
    .tempo_max_ms = 20000,
    .deriva_max_d10 = 30,
    .folga_embalo_d10 = 50,
    .assentar_ms = 1000,
    .estavel_ms = 300,
};
#define GIRA_FAIXA          50
#define GIRA_MAX_MOV        4

typedef struct {
    gira_acao_t fim;
    int movimentos;
    double angulo_final;
    double angulo_falha;
    const char *motivo;
    int64_t t_falha;
    int64_t t_ligou;
} giro_t;

/* O laco do comando gira em src/bancada.c: le, decide, executa e espera 10 ms
   girando ou 50 ms parado. No fim deixa o embalo acabar. */
static void girar(placa_t *pl, int32_t alvo, double amp, giro_t *r)
{
    gira_t g;
    int64_t agora = 0;

    memset(r, 0, sizeof(*r));
    r->fim = GIRA_NADA;
    gira_iniciar(&g, &PG, alvo, GIRA_FAIXA, GIRA_MAX_MOV, agora);
    while (agora < 120000) {
        const int32_t medido = medir(pl, amp);
        const gira_acao_t a = gira_decidir(&g, agora, medido);

        if (a == GIRA_LIGAR) {
            placa_avancar(pl, agora, BLOQUEIO_LIGAR_MS);
            agora += BLOQUEIO_LIGAR_MS;
            pl->ligado = true;
            pl->embalando = false;
            pl->dir = g.c.dir;
            pl->t_ligou = agora;
            gira_ligou(&g, agora, medido);
            r->t_ligou = agora;
        } else if (a == GIRA_DESLIGAR || a == GIRA_FALHA) {
            if (!pl->desobedece) {
                pl->ligado = false;
                pl->embalando = true;
                pl->t_desligou = agora;
            }
            if (a == GIRA_FALHA) {
                r->fim = a;
                r->motivo = g.c.motivo;
                r->t_falha = agora;
                r->angulo_falha = pl->angulo;
                break;
            }
            gira_parou(&g, agora, medido);
        } else if (a == GIRA_DENTRO || a == GIRA_DESISTIU) {
            r->fim = a;
            break;
        }
        const int64_t dt = (g.c.movendo || !controle_firme(&g.c)) ? 10 : 50;

        placa_avancar(pl, agora, dt);
        agora += dt;
    }
    r->movimentos = g.movimentos;
    pl->ligado = false;
    placa_avancar(pl, agora, 1000);
    r->angulo_final = pl->angulo;
}

static const char *nome_fim(gira_acao_t a)
{
    switch (a) {
    case GIRA_DENTRO:
        return "DENTRO";
    case GIRA_DESISTIU:
        return "DESISTIU";
    case GIRA_FALHA:
        return "FALHA";
    default:
        return "sem fim";
    }
}

static int cmd_gira(void)
{
    giro_t r;

    {   /* 1. ja dentro da faixa */
        placa_t pl = {.angulo = 280.0, .v = 0.2, .resposta = 1, .embalo = 15.0};

        girar(&pl, 300, 3.0, &r);
        checa(r.fim == GIRA_DENTRO && r.movimentos == 0 && absd(pl.angulo - 280.0) < 0.5,
              "1: placa em +28,0, alvo +30: %s sem mover (%d movimentos)",
              nome_fim(r.fim), r.movimentos);
    }
    {   /* 2. embalo pequeno, os dois lados */
        static const int32_t alvos[] = {300, -450};

        for (size_t i = 0; i < (sizeof(alvos) / sizeof(alvos[0])); i++) {
            placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 1, .embalo = 15.0};

            girar(&pl, alvos[i], 3.0, &r);
            const double erro = absd(r.angulo_final - alvos[i]);

            checa(r.fim == GIRA_DENTRO && r.movimentos == 1 && erro <= 50.0,
                  "2: embalo 1,5 grau, 0 -> %+.1f: %s com %d movimento(s), parou em "
                  "%+.1f (erro %.1f, faixa 5,0)", alvos[i] / 10.0, nome_fim(r.fim),
                  r.movimentos, r.angulo_final / 10.0, erro / 10.0);
        }
    }
    {   /* 3. embalo de 7 graus: passa da faixa e corrige */
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 1, .embalo = 70.0};

        girar(&pl, 300, 3.0, &r);
        const double erro = absd(r.angulo_final - 300.0);

        checa(r.fim == GIRA_DENTRO && r.movimentos >= 2 && r.movimentos <= 3 && erro <= 50.0,
              "3: embalo 7 graus, 0 -> +30: %s com %d movimentos (corrigiu), parou em "
              "%+.1f (erro %.1f)", nome_fim(r.fim), r.movimentos, r.angulo_final / 10.0,
              erro / 10.0);
    }
    {   /* 4. embalo de 12 graus: maior que a faixa toda */
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 1, .embalo = 120.0};

        girar(&pl, 300, 3.0, &r);
        checa(r.fim == GIRA_DESISTIU && r.movimentos == GIRA_MAX_MOV && !pl.ligado,
              "4: embalo 12 graus: %s depois de %d movimentos, motor desligado, placa em "
              "%+.1f", nome_fim(r.fim), r.movimentos, r.angulo_final / 10.0);
    }
    {   /* 5. sentido errado */
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = -1, .embalo = 15.0};

        girar(&pl, 300, 0.0, &r);
        checa(r.fim == GIRA_FALHA && contem(r.motivo, "SENTIDO ERRADO")
              && -r.angulo_falha <= 32.0,
              "5: sentido errado: %s de sentido depois de %.1f grau ao contrario "
              "(maximo 3,2)", nome_fim(r.fim), -r.angulo_falha / 10.0);
    }
    {   /* 5. motor parado */
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 0, .embalo = 0.0};

        girar(&pl, 300, 0.0, &r);
        const int64_t dt = r.t_falha - r.t_ligou;

        checa(r.fim == GIRA_FALHA && contem(r.motivo, "sem mover") && dt >= 1000 && dt <= 1010,
              "5: motor parado: %s de progresso %lld ms depois de ligar (janela 1000)",
              nome_fim(r.fim), (long long)dt);
    }
    return fim();
}

/* ================================ vigia ================================ */

/* T-C3: a placa com o motor desligado (depois do incidente de 2026-12-09). */
static int cmd_vigia(void)
{
    controle_t c;

    {   /* 1. rele colado: a placa continua a 20 graus/s depois de desligar */
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 1, .embalo = 15.0,
                      .desobedece = true};
        int64_t agora = 0;
        int64_t t_dec = 0;
        int64_t t_parou = -1;
        controle_acao_t a = CONTROLE_NADA;

        controle_iniciar(&c, &P, agora);
        while (agora < 30000) {
            a = passo(&pl, &c, &agora, 300, 0.0, &t_dec);
            if (a == CONTROLE_DESLIGAR) {
                t_parou = t_dec;
            } else if (a == CONTROLE_FALHA) {
                break;
            }
        }
        const int64_t dt = t_dec - t_parou;

        checa(a == CONTROLE_FALHA && contem(c.motivo, "DESLIGADO") && t_parou >= 0
              && dt <= 1200,
              "1: rele colado: FALHA de motor DESLIGADO %lld ms depois da parada "
              "(maximo 1200), placa em %+.1f", (long long)dt, pl.angulo / 10.0);
    }
    {   /* 2. rele colado perto do limite: parada em +85 */
        placa_t pl = {.angulo = 600.0, .v = 0.2, .resposta = 1, .embalo = 15.0,
                      .desobedece = true};
        int64_t agora = 0;
        controle_acao_t a = CONTROLE_NADA;

        controle_iniciar(&c, &P, agora);
        while (agora < 30000 && a != CONTROLE_FALHA) {
            a = passo(&pl, &c, &agora, 850, 0.0, NULL);
        }
        /* A placa anda 0,2 grau entre leituras: o pior caso e exatamente 95,2.
           O modelo soma 0,2 milhares de vezes em double, que nao e exato: a
           comparacao tem folga de 1e-6 (o criterio continua 95,2). */
        checa(a == CONTROLE_FALHA && contem(c.motivo, "limite") && pl.angulo <= 952.0 + 1e-6,
              "2: rele colado parando em +85: FALHA de limite com a placa em %+.3f "
              "(maximo 95,2)", pl.angulo / 10.0);
    }
    {   /* 3. embalo normal e vento de 2 graus com a placa parada: sem alarme */
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 1, .embalo = 15.0};
        int64_t agora = 0;
        bool alarme = false;

        controle_iniciar(&c, &P, agora);
        while (agora < 10000) {
            alarme |= (passo(&pl, &c, &agora, 300, 3.0, NULL) == CONTROLE_FALHA);
        }
        pl.angulo += 20.0;                  /* o vento empurra a placa 2 graus */
        while (agora < 30000) {
            alarme |= (passo(&pl, &c, &agora, 300, 3.0, NULL) == CONTROLE_FALHA);
        }
        checa(!alarme, "3: embalo de 1,5 grau e vento de 2 graus com a placa parada: "
              "nenhum alarme (placa em %+.1f)", pl.angulo / 10.0);
    }
    {   /* 4. gira com rele colado */
        placa_t pl = {.angulo = 0.0, .v = 0.2, .resposta = 1, .embalo = 15.0,
                      .desobedece = true};
        giro_t r;

        girar(&pl, 300, 0.0, &r);
        checa(r.fim == GIRA_FALHA && contem(r.motivo, "DESLIGADO") && r.movimentos == 1,
              "4: gira com rele colado: %s (%s), %d movimento: nao corrigiu",
              nome_fim(r.fim), r.motivo ? "motor DESLIGADO" : "?", r.movimentos);
    }
    return fim();
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "vigia") == 0) {
        return cmd_vigia();
    }
    if (argc == 2 && strcmp(argv[1], "gira") == 0) {
        return cmd_gira();
    }
    if (argc == 2 && strcmp(argv[1], "relogio") == 0) {
        return cmd_relogio();
    }
    if (argc == 2 && strcmp(argv[1], "relogio_tempo") == 0) {
        return cmd_relogio_tempo();
    }
    if (argc == 2 && strcmp(argv[1], "texto") == 0) {
        return cmd_texto();
    }
    if (argc == 2 && strcmp(argv[1], "controle") == 0) {
        return cmd_controle();
    }
    fprintf(stderr, "uso: teste_host relogio|relogio_tempo|texto|controle|gira|vigia\n");
    return 2;
}
