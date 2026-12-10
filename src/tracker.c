/* MODO TRACKER - o firmware acompanha o sol sozinho. Entra no boot com
   MODO_BANCADA = 0 em main.c, ou pelo comando 'tracker' do modo bancada (o
   reset volta ao modo bancada).

   No boot pede a data e a hora de Brasilia pela serial (dia, mes, ano, hora,
   minuto e segundo, um por vez) e, dali em diante, conta o tempo sozinho
   (lib/relogio/relogio.c). A cada segundo calcula onde o sol esta (lib/angulo_solar)
   e leva a placa ate o angulo-alvo pelo laco fechado da v1 (lib/controle/controle.c):
   motor por reles, angulo pelo potenciometro. Com o sol abaixo do horizonte,
   a placa estaciona.

   Sem calibracao medida (CALIBRACAO_MEDIDA = 0 em main.c) o motor fica
   TRAVADO: o modo so mostra a hora, o alvo do sol e o potenciometro. E o
   jeito seguro de testar a hora e a conta na placa antes do T18.

   Como usar: monitor serial a 115200; cada comando seguido de Enter.
   ⭐ Qualquer tecla com o motor girando desliga o motor e PAUSA o tracker.

   COMANDOS
     ajuda             a lista de comandos
     estado            data, hora, sol, alvo e placa agora
     auto              acompanha o sol na hora real (sai da pausa e do dia simulado)
     para              desliga o motor e pausa: a placa fica onde esta
     vai <graus>       leva a placa a um angulo fixo (teste T19). Ex.: vai -30
     simula hh:mm [x]  dia simulado: comeca hoje as hh:mm e corre x vezes mais
                       rapido (padrao 60: cada minuto real vale uma hora)
     hora              acerta a data e a hora de novo

   ANGULO: R, o giro da placa a partir da horizontal; + = face para o OESTE.

   SEM BATERIA NO RELOGIO: reset ou falta de energia apagam a hora. O tracker
   volta pedindo a hora, com o motor parado.

   LED: amarelo = esperando a hora, motor travado ou pausa; verde = parado,
   acompanhando; azul = motor girando; vermelho = falha (so o reset sai). */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <angulo_incidencia_solar.h>
#include <motor_rele.h>
#include <pisca_led.h>
#include <potenciometro.h>
#include <controle.h>
#include "falha.h"
#include <relogio.h>
#include <terminal.h>
#include <texto.h>
#include "tracker.h"

/* ========================== PARAMETROS ========================== */

/* Leitura rapida com o motor girando, devagar parado (os mesmos da v1). */
#define PERIODO_MOVENDO_MS      10
#define PERIODO_PARADO_MS       250

/* A linha de estado: a cada 250 ms girando, a cada 5 s parado. */
#define IMPRESSAO_MOVENDO_MS    250
#define IMPRESSAO_PARADO_MS     5000

#define FATOR_SIMULACAO_PADRAO  60      /* 1 min real = 1 h */
#define FATOR_SIMULACAO_MAX     1440    /* 1 min real = 1 dia */

/* Brasilia = UTC - 3 h, o mesmo fuso da lib/angulo_solar. */
#define SEGUNDOS_FUSO           ((int64_t)ANGULO_SOLAR_FUSO_HORAS * 3600)

/* ========================== ESTADO ========================== */

typedef enum {
    MODO_AUTO,      /* acompanha o sol */
    MODO_MANUAL,    /* vai a um angulo fixo (vai <graus>) */
    MODO_PAUSA,     /* motor desligado, a placa fica onde esta */
} modo_t;

static const tracker_param_t *par;
static struct relogio real;         /* a hora digitada, guardada em UTC */
static struct relogio sim;          /* o dia simulado */
static bool simulando;
static modo_t modo;
static int32_t alvo_manual;
static controle_t ctl;
static struct angulo_solar sol;
static int64_t t_sol = -1;          /* o instante (UTC) da ultima conta do sol */
static pot_leitura_t ultima;        /* a ultima leitura, para o comando estado */
static int err_ultima;

/* ========================== SAIDA ========================== */

/* Decimos com sinal: "+12,3", "-0,5", "0,0". O printk daqui nao tem float. */
static void imprimir_d10(int32_t d10)
{
    if (d10 < 0) {
        printk("-");
        d10 = -d10;
    } else if (d10 > 0) {
        printk("+");
    }
    printk("%d,%d", d10 / 10, d10 % 10);
}

static void data_local(int64_t utc, struct relogio_data *d)
{
    relogio_de_unix(utc + SEGUNDOS_FUSO, d);
}

static void imprimir_data_hora(const struct relogio_data *d)
{
    printk("%02d/%02d/%04d %02d:%02d:%02d", d->dia, d->mes, d->ano, d->hora,
           d->minuto, d->segundo);
}

static void acender(led_cor_t cor)
{
    static bool aceso;
    static led_cor_t atual;

    if (!aceso || cor != atual) {
        led(cor);
        atual = cor;
        aceso = true;
    }
}

static bool noite(void)
{
    return !sol.sol_acima_horizonte;
}

static int32_t alvo_atual(void)
{
    if (modo == MODO_MANUAL) {
        return alvo_manual;
    }
    if (noite()) {
        return par->estacionar_d10;
    }
    return CLAMP(sol.alvo_ideal_d10, -par->limite_alvo_d10, par->limite_alvo_d10);
}

static const char *nome_do_modo(void)
{
    if (!par->calibrado) {
        return "TRAVADO (sem calibracao)";
    }
    if (modo == MODO_PAUSA) {
        return "PAUSA";
    }
    if (modo == MODO_MANUAL) {
        return ctl.movendo ? "MANUAL girando" : "MANUAL parado";
    }
    if (ctl.movendo) {
        return "AUTO girando";
    }
    return noite() ? "AUTO noite, estacionado" : "AUTO parado";
}

/* "17:50:12 | sol +64,3 elev +24,9 | alvo +64,3 | placa +63,1 N=2043 | AUTO parado" */
static void imprimir_linha(const pot_leitura_t *l, int err_pot)
{
    struct relogio_data d;

    data_local(t_sol, &d);
    printk("%s%02d:%02d:%02d | sol ", simulando ? "SIM " : "", d.hora, d.minuto,
           d.segundo);
    if (noite()) {
        printk("abaixo do horizonte");
    } else {
        imprimir_d10(sol.alvo_ideal_d10);
        printk(" elev ");
        imprimir_d10(sol.elevacao_d10);
    }
    printk(" | alvo ");
    imprimir_d10(alvo_atual());
    printk(" | placa ");
    if (err_pot == 0 || err_pot == -ERANGE) {
        imprimir_d10(l->d10);
        printk(" N=%d%s", l->n, (err_pot == -ERANGE) ? " NO TRILHO" : "");
    } else {
        printk("erro de leitura (%d)", err_pot);
    }
    printk(" | %s\n", nome_do_modo());
}

static void imprimir_ajuda(void)
{
    printk("Comandos (digite e aperte Enter; qualquer tecla com o motor girando PAUSA):\n"
           "  ajuda             esta lista\n"
           "  estado            data, hora, sol, alvo e placa\n"
           "  auto              acompanha o sol na hora real\n"
           "  para              desliga o motor e pausa\n"
           "  vai <graus>       leva a placa a um angulo fixo, de -%d a +%d (+ = oeste)\n"
           "  simula hh:mm [x]  dia simulado: hoje a partir de hh:mm, x vezes mais rapido"
           " (padrao %d)\n"
           "  hora              acerta a data e a hora de novo\n",
           par->limite_alvo_d10 / 10, par->limite_alvo_d10 / 10, FATOR_SIMULACAO_PADRAO);
}

static void mostrar_estado(void)
{
    struct relogio_data d;

    data_local(t_sol, &d);
    printk("Data e hora: ");
    imprimir_data_hora(&d);
    if (simulando) {
        printk(" (DIA SIMULADO, %dx)\n", (int)sim.fator);
    } else {
        printk(" (Brasilia)\n");
    }
    printk("Sol: elevacao ");
    imprimir_d10(sol.elevacao_d10);
    printk(" graus, alvo ideal ");
    imprimir_d10(sol.alvo_ideal_d10);
    printk(" graus (o alvo vai ate +-");
    imprimir_d10(par->limite_alvo_d10);
    printk(")\n");
    imprimir_linha(&ultima, err_ultima);
}

/* ========================== HORA ========================== */

/* Le uma linha e mostra o que chegou (o monitor serial nao ecoa). */
static char *ler_resposta(char *linha, int64_t *t_ms)
{
    (void)terminal_ler_linha(linha, K_FOREVER);
    if (t_ms != NULL) {
        *t_ms = k_uptime_get();
    }
    texto_aparar_fim(linha);

    char *s = texto_pular_espacos(linha);

    printk("%s\n", s);
    return s;
}

static int perguntar(const char *campo, int min, int max, int64_t *t_ms)
{
    char linha[TERMINAL_TAM_LINHA];

    while (1) {
        printk("%s (%d a %d): ", campo, min, max);

        const char *s = ler_resposta(linha, t_ms);
        int32_t v;

        if (*s != '\0' && texto_ler_numero(s, 0, &v) && v >= min && v <= max) {
            return (int)v;
        }
        printk("  valor invalido: digite um numero de %d a %d\n", min, max);
    }
}

/* Pede a data e a hora de Brasilia. O relogio parte quando o SEGUNDO chega:
   o tempo da confirmacao nao atrasa a hora. */
static void acertar_hora(void)
{
    char linha[TERMINAL_TAM_LINHA];

    acender(LED_AMARELO);
    while (1) {
        struct relogio_data d;
        int64_t t_ms = 0;

        printk("\nAcerte a data e a hora de BRASILIA (UTC-3), um campo por vez:\n");
        d.dia = perguntar("Dia", 1, 31, NULL);
        d.mes = perguntar("Mes", 1, 12, NULL);
        d.ano = perguntar("Ano", RELOGIO_ANO_MIN, RELOGIO_ANO_MAX, NULL);
        d.hora = perguntar("Hora", 0, 23, NULL);
        d.minuto = perguntar("Minuto", 0, 59, NULL);
        d.segundo = perguntar("Segundo", 0, 59, &t_ms);

        if (!relogio_data_valida(&d)) {
            printk("Data invalida: %02d/%02d/%04d nao existe. Comece de novo.\n",
                   d.dia, d.mes, d.ano);
            continue;
        }

        printk("Confirma ");
        imprimir_data_hora(&d);
        printk(" (Brasilia)? (s/n): ");

        char *s = ler_resposta(linha, NULL);

        texto_minusculas(s);
        if (strcmp(s, "s") == 0 || strcmp(s, "sim") == 0) {
            relogio_acertar(&real, relogio_para_unix(&d) - SEGUNDOS_FUSO, t_ms, 1);
            simulando = false;
            t_sol = -1;
            printk("Hora acertada. Reset ou falta de energia apagam a hora: o tracker\n"
                   "volta pedindo a hora, com o motor parado.\n\n");
            return;
        }
        printk("Nao confirmado. Comece de novo.\n");
    }
}

/* ========================== SOL E MOTOR ========================== */

/* Refaz a conta do sol quando o segundo muda: sem FPU, a conta em double
   custa alguns ms e nao precisa rodar a cada 10 ms. */
static void atualizar_sol(int64_t agora_ms)
{
    const int64_t t = simulando ? relogio_ler(&sim, agora_ms) : relogio_ler(&real, agora_ms);

    if (t == t_sol) {
        return;
    }

    const int err = angulo_solar_calcular(t, &sol);

    if (err < 0) {
        falhar("a conta do sol recusou a hora (fora de 2026 a 2105?)", err);
    }
    t_sol = t;
}

/* Traduz a direcao de R (+1 aumenta, -1 diminui) para o sentido do motor. E o
   unico lugar que conhece sentido_aumenta. */
static motor_sentido_t sentido_para(int32_t dir)
{
    if (dir > 0) {
        return par->sentido_aumenta;
    }
    return (par->sentido_aumenta == MOTOR_SENTIDO_A) ? MOTOR_SENTIDO_B : MOTOR_SENTIDO_A;
}

static void ligar_motor(int32_t angulo_d10)
{
    /* Espera o fim da linha do ultimo comando e zera o sinal de tecla: senao
       o Enter que pediu o movimento o cortaria. */
    terminal_zerar_tecla();

    const int err = motor_rele_ligar(sentido_para(ctl.dir));

    if (err < 0) {
        falhar("nao consegui ligar o motor", err);
    }
    /* ligar() bloqueia ~320 ms: as janelas das protecoes contam daqui. */
    controle_ligou(&ctl, k_uptime_get(), angulo_d10);
    printk(">>> motor ligado para %s o angulo\n", (ctl.dir > 0) ? "AUMENTAR" : "DIMINUIR");
}

static void desligar_motor(const char *porque)
{
    const int err = motor_rele_desligar();

    if (err < 0) {
        falhar("nao consegui desligar o motor", err);
    }
    controle_parou(&ctl, k_uptime_get());
    printk(">>> motor desligado: %s\n", porque);
}

static void pausar(const char *porque)
{
    if (ctl.movendo) {
        desligar_motor(porque);
    }
    modo = MODO_PAUSA;
    printk("PAUSA (%s): a placa fica onde esta. Digite auto para voltar ao sol.\n", porque);
}

/* ========================== COMANDOS ========================== */

static void cmd_vai(const char *arg)
{
    int32_t graus;

    if (!texto_ler_inteiro(arg, &graus) || (graus * 10) > par->limite_alvo_d10
        || (graus * 10) < -par->limite_alvo_d10) {
        printk("Use: vai <graus>, de -%d a +%d (+ = oeste).\n",
               par->limite_alvo_d10 / 10, par->limite_alvo_d10 / 10);
        return;
    }
    alvo_manual = graus * 10;
    modo = MODO_MANUAL;
    printk("MANUAL: alvo ");
    imprimir_d10(alvo_manual);
    printk(" graus. Digite auto para voltar ao sol.%s\n",
           par->calibrado ? "" : " (Motor travado: so o alvo muda.)");
}

static void cmd_simula(char *arg)
{
    char *x = texto_separar(arg);
    int32_t h;
    int32_t m;
    int32_t fator;

    if (!texto_ler_hora_minuto(arg, &h, &m)
        || !texto_ler_numero(x, FATOR_SIMULACAO_PADRAO, &fator)
        || fator < 1 || fator > FATOR_SIMULACAO_MAX) {
        printk("Use: simula hh:mm [x], com x de 1 a %d (padrao %d).\n",
               FATOR_SIMULACAO_MAX, FATOR_SIMULACAO_PADRAO);
        return;
    }

    const int64_t agora_ms = k_uptime_get();
    struct relogio_data d;

    /* Hoje (pela hora real), as hh:mm:00. */
    data_local(relogio_ler(&real, agora_ms), &d);
    d.hora = (int)h;
    d.minuto = (int)m;
    d.segundo = 0;
    relogio_acertar(&sim, relogio_para_unix(&d) - SEGUNDOS_FUSO, agora_ms, fator);
    simulando = true;
    t_sol = -1;
    modo = MODO_AUTO;
    printk("DIA SIMULADO: hoje a partir das %02d:%02d, %dx mais rapido. Digite auto "
           "para voltar a hora real.\n", (int)h, (int)m, (int)fator);
}

static void executar(char *linha)
{
    texto_minusculas(linha);
    texto_aparar_fim(linha);

    char *cmd = texto_pular_espacos(linha);
    char *arg = texto_separar(cmd);

    printk("> %s%s%s\n", cmd, (*arg != '\0') ? " " : "", arg);

    if (strcmp(cmd, "ajuda") == 0 || strcmp(cmd, "?") == 0) {
        imprimir_ajuda();
    } else if (strcmp(cmd, "estado") == 0) {
        mostrar_estado();
    } else if (strcmp(cmd, "auto") == 0) {
        simulando = false;
        t_sol = -1;
        modo = MODO_AUTO;
        printk("AUTO: acompanha o sol na hora real.\n");
    } else if (strcmp(cmd, "para") == 0) {
        pausar("comando para");
    } else if (strcmp(cmd, "vai") == 0) {
        cmd_vai(arg);
    } else if (strcmp(cmd, "simula") == 0) {
        cmd_simula(arg);
    } else if (strcmp(cmd, "hora") == 0) {
        if (ctl.movendo) {
            desligar_motor("acertando a hora");
        }
        acertar_hora();
        modo = MODO_AUTO;
        printk("AUTO: acompanha o sol na hora real.\n");
    } else {
        printk("Comando desconhecido: '%s'. Digite ajuda.\n", cmd);
    }
}

/* ========================== ENTRADA ========================== */

static led_cor_t cor_do_estado(void)
{
    if (!par->calibrado || modo == MODO_PAUSA) {
        return LED_AMARELO;
    }
    return ctl.movendo ? LED_AZUL : LED_VERDE;
}

FUNC_NORETURN void modo_tracker(const tracker_param_t *p)
{
    par = p;
    acender(LED_AMARELO);

    const int err_terminal = terminal_iniciar();

    if (err_terminal < 0) {
        /* -ENOTSUP: falta CONFIG_UART_INTERRUPT_DRIVEN=y no prj.conf. */
        falhar("a serial nao iniciou", err_terminal);
    }

    printk("\nMODO TRACKER: acompanha o sol sozinho.\n"
           "Eixo horizontal norte-sul; R = giro da placa a partir da horizontal,\n"
           "+ = face para o oeste. Alvo do sol limitado a +-");
    imprimir_d10(p->limite_alvo_d10);
    printk(" graus; a noite a placa vai a ");
    imprimir_d10(p->estacionar_d10);
    printk(" graus; o motor parte com erro acima de ");
    imprimir_d10(p->controle.limiar_partida_d10);
    printk(" graus.\n");
    if (!p->calibrado) {
        printk("!!! MOTOR TRAVADO: a calibracao do potenciometro nao foi medida\n"
               "    (CALIBRACAO_MEDIDA = 0 em main.c). Este modo so mostra a hora,\n"
               "    o alvo do sol e o potenciometro, com o angulo NOMINAL.\n");
    }

    acertar_hora();
    imprimir_ajuda();

    controle_iniciar(&ctl, &p->controle, k_uptime_get());
    modo = MODO_AUTO;

    int64_t t_impressao = -IMPRESSAO_PARADO_MS;     /* imprime ja na primeira volta */

    while (1) {
        char linha[TERMINAL_TAM_LINHA];
        pot_leitura_t l = {0};

        /* Tecla com o motor girando: para ANTES de tratar o comando. */
        if (p->calibrado && ctl.movendo && terminal_pediu_parada()) {
            pausar("tecla com o motor girando");
        }
        if (terminal_ler_linha(linha, K_NO_WAIT)) {
            executar(linha);
        }

        const int err = pot_ler(&l);

        ultima = l;
        err_ultima = err;
        /* Sem leitura confiavel nao ha como saber para onde a placa vai. */
        if (err < 0 && p->calibrado) {
            if (err == -ERANGE) {
                falhar("potenciometro colado no trilho (fio solto ou fora do curso)", err);
            }
            falhar("erro de leitura do potenciometro", err);
        }

        const int64_t agora = k_uptime_get();

        atualizar_sol(agora);

        if (p->calibrado) {
            /* Na PAUSA o alvo e a propria posicao: nada parte, mas a vigia com o
               motor desligado continua (T-C3). */
            const int32_t alvo = (modo == MODO_PAUSA) ? l.d10 : alvo_atual();
            const controle_acao_t acao = controle_decidir(&ctl, &p->controle, agora,
                                                          l.d10, alvo);

            if (acao == CONTROLE_LIGAR && modo != MODO_PAUSA) {
                ligar_motor(l.d10);
            } else if (acao == CONTROLE_DESLIGAR) {
                desligar_motor("chegou ao alvo");
            } else if (acao == CONTROLE_FALHA) {
                falhar(ctl.motivo, 0);
            }
        }

        if ((agora - t_impressao) >= (ctl.movendo ? IMPRESSAO_MOVENDO_MS : IMPRESSAO_PARADO_MS)) {
            imprimir_linha(&l, err);
            t_impressao = agora;
        }
        acender(cor_do_estado());
        /* Leitura rapida girando e enquanto a placa assenta (vigia, T-C3). */
        k_msleep((ctl.movendo || !controle_firme(&ctl)) ? PERIODO_MOVENDO_MS
                                                         : PERIODO_PARADO_MS);
    }
}
