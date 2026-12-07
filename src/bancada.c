/* MODO BANCADA - testes por comando na serial (MODO_BANCADA = 1 em main.c).

   Para que serve: as etapas 1 e 2 do plano de testes
   (mega_context/relatorio_bancada.md). A v1 normal nao aciona um rele de
   proposito nem da um pulso curto no motor: em modo calibracao o motor nunca
   liga, e em controle ele so anda guiado pelo potenciometro calibrado. Aqui
   cada acionamento e um COMANDO digitado, sempre com tempo maximo.

   Como usar: monitor serial a 115200, digite o comando e aperte Enter.
   ⭐ Um Enter DURANTE um comando solta todos os reles na hora.

   COMANDOS
     ajuda            a lista de comandos
     estado           R1 e uma leitura do potenciometro
     ver              N e o angulo a cada 250 ms, ate um Enter (T09)
     pulso a [ms]     motor no sentido A (SENTIDO solto), padrao 200 ms
     pulso b [ms]     motor no sentido B (SENTIDO acionado)
     sem12v           libera os tres comandos abaixo, ate o reset
     liga [s]         segura so o R1 (LIGA), com SENTIDO solto; padrao 5 s
     sentido [s]      segura so R2 e R3 (SENTIDO), com R1 aberto
     tudo [s]         segura SENTIDO e R1: o motor no sentido B

   ⛔ OS TRES COMANDOS DE SEGURAR SAO PARA O MULTIMETRO (T11 a T15), SEM 12 V
   NOS BORNES. Com 12 V, "liga 30" e o motor girando 30 s sem protecao
   nenhuma. Por isso ficam travados ate o comando sem12v, que precisa ser
   digitado de novo a cada reset.

   O QUE PROTEGE UM PULSO
     - o tempo maximo, PULSO_MAX_MS, contado aqui no firmware;
     - o Enter, que corta em ate PERIODO_PULSO_MS;
     - a leitura do potenciometro: tem de ser valida para partir, e e repetida
       a cada PERIODO_PULSO_MS; colado no trilho ou erro de leitura corta. Com
       o potenciometro acoplado (etapa 2), o trilho e a ponta do curso dele;
     - a sequencia segura de lib/motor_rele (so R1 abre ou fecha com corrente).
   O que NAO protege: sentido errado e falta de movimento. Essas protecoes
   dependem da calibracao (main.c). Na etapa 1 o motor gira DESACOPLADO, e o
   potenciometro nem se mexe.

   LED: amarelo = esperando comando, nenhum rele acionado (o mesmo do modo
   calibracao, para o T08 de tools/bancada.py continuar valendo); azul = algum
   rele acionado; vermelho = falha, so o reset sai. */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <pisca_led.h>
#include <potenciometro.h>
#include <motor_rele.h>
#include "bancada.h"

/* ========================== PARAMETROS ========================== */

/* Pulsos no motor (etapas 1 e 2). O teto de 1 s, no eixo da placa a ~24
   graus/s (angulo.md 3.5), da ~24 graus. Comece pelo padrao. */
#define PULSO_PADRAO_MS      200
#define PULSO_MIN_MS         50      /* o rele leva ~10 ms so para fechar */
#define PULSO_MAX_MS         1000

/* Segurar reles para o multimetro (T11 a T15). */
#define SEGURAR_PADRAO_S     5
#define SEGURAR_MAX_S        30

/* Depois de cortar o motor, le o potenciometro de novo apos este tempo: o
   quanto a placa andou sozinha (inercia, duvidas.md DV-17). */
#define ESPERA_INERCIA_MS    500

#define PERIODO_PULSO_MS     10      /* o mesmo do laco da v1 girando (ADR-07) */
#define PERIODO_VER_MS       250
#define PERIODO_SEGURAR_MS   50

/* Variacao de N, em contagens, acima da qual o pulso "moveu" o eixo. O ruido
   de leitura e de poucas contagens (relatorio_bancada.md, T09). */
#define LIMIAR_MOVEU_N       10

#define TAM_LINHA            32      /* o maior comando cabe com folga */

BUILD_ASSERT(PULSO_MIN_MS <= PULSO_PADRAO_MS && PULSO_PADRAO_MS <= PULSO_MAX_MS,
             "PULSO_PADRAO_MS fora da faixa");
BUILD_ASSERT(1 <= SEGURAR_PADRAO_S && SEGURAR_PADRAO_S <= SEGURAR_MAX_S,
             "SEGURAR_PADRAO_S fora da faixa");

/* ========================== SERIAL ==========================
   Leitura por interrupcao, no padrao do sample echo_bot do Zephyr. A
   interrupcao junta os caracteres numa linha e, no Enter, poe a linha na fila.
   Ela tambem liga 'tecla' a cada caractere: e assim que um Enter durante um
   pulso corta o motor. O printk continua saindo pela mesma UART, por polling. */

static const struct device *const uart = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

K_MSGQ_DEFINE(fila_linhas, TAM_LINHA, 4, 4);

static char linha_rx[TAM_LINHA];    /* so a interrupcao mexe nestes dois */
static int pos_rx;
static atomic_t tecla;              /* 1: chegou caractere desde zerar_tecla() */

static void ao_receber(const struct device *dev, void *user_data)
{
    uint8_t c;

    ARG_UNUSED(user_data);

    uart_irq_update(dev);
    if (uart_irq_rx_ready(dev) <= 0) {
        return;
    }

    while (uart_fifo_read(dev, &c, 1) == 1) {
        atomic_set(&tecla, 1);

        if (c == '\r' || c == '\n') {
            if (pos_rx > 0) {
                linha_rx[pos_rx] = '\0';
                /* Fila cheia: a linha e descartada. */
                (void)k_msgq_put(&fila_linhas, linha_rx, K_NO_WAIT);
                pos_rx = 0;
            }
        } else if (pos_rx < (TAM_LINHA - 1)) {
            linha_rx[pos_rx++] = (char)c;
        }
        /* Caracteres alem de TAM_LINHA - 1 sao descartados. */
    }

    /* Limpa os flags de erro (overrun, quadro, paridade). Na UART0 da KL25Z,
       o overrun ligado impede a recepcao de guardar bytes novos. */
    (void)uart_err_check(dev);
}

/* O terminal manda CR e LF juntos no fim do comando. Espera o resto da linha
   chegar e so entao zera 'tecla': senao o LF do proprio comando cortaria o
   pulso que ele acabou de pedir. */
static void zerar_tecla(void)
{
    k_msleep(20);
    atomic_clear(&tecla);
}

static bool pediu_parada(void)
{
    return atomic_get(&tecla) != 0;
}

/* ========================== SAIDA ========================== */

static bool segurar_liberado;       /* sem12v digitado desde o reset */

/* Decimos como "12,3" / "-0,5": o printk desta configuracao nao tem float.
   O mesmo formato de main.c. */
static void imprimir_d10(int32_t d10)
{
    if (d10 < 0) {
        printk("-");
        d10 = -d10;
    }
    printk("%d,%d", d10 / 10, d10 % 10);
}

/* "+32" / "-5" / "+0", sem depender do flag '+' do printk. */
static void imprimir_delta(int32_t d)
{
    printk("%s%d", (d < 0) ? "" : "+", d);
}

/* O mesmo formato do modo calibracao: tools/bancada.py le estas linhas. */
static void imprimir_leitura(const pot_leitura_t *l, int err)
{
    if (err == 0 || err == -ERANGE) {
        printk("angulo = ");
        imprimir_d10(l->d10);
        printk(" | N=%4d ruido %2d", l->n, l->ruido);
        if (err == -ERANGE) {
            printk("  <- colado no trilho: ponta do curso ou fio solto?");
        }
        printk("\n");
    } else {
        printk("Erro de leitura do potenciometro (%d)\n", err);
    }
}

static void imprimir_ajuda(void)
{
    printk("Comandos (digite e aperte Enter; Enter durante um comando solta tudo):\n"
           "  ajuda          esta lista\n"
           "  estado         R1 e uma leitura do potenciometro\n"
           "  ver            N e angulo a cada %d ms, ate um Enter\n"
           "  pulso a [ms]   motor no sentido A (SENTIDO solto), %d a %d ms, padrao %d\n"
           "  pulso b [ms]   motor no sentido B (SENTIDO acionado)\n"
           "  sem12v         libera os comandos de segurar, ate o reset\n"
           "  liga [s]       segura so o R1 (LIGA), 1 a %d s, padrao %d\n"
           "  sentido [s]    segura so R2 e R3 (SENTIDO), com R1 aberto\n"
           "  tudo [s]       segura SENTIDO e R1 (motor no sentido B)\n"
           "!!! Segurar e so para o multimetro, SEM 12 V nos bornes.\n",
           PERIODO_VER_MS, PULSO_MIN_MS, PULSO_MAX_MS, PULSO_PADRAO_MS,
           SEGURAR_MAX_S, SEGURAR_PADRAO_S);
}

/* Desliga os reles e trava aqui ate o reset, repetindo o motivo. O mesmo
   comportamento de falhar() em main.c. A palavra FALHA e o que
   tools/bancada.py procura na serial. */
static FUNC_NORETURN void travar(const char *motivo, int err)
{
    int err_motor = motor_rele_desligar();

    led(LED_VERMELHO);

    while (1) {
        printk("FALHA (bancada): %s (%d). Motor desligado: corrija e aperte reset.\n",
               motivo, err);
        if (err_motor < 0 && err_motor != -ENODEV) {
            printk("  !!! os reles nao responderam (%d): "
                   "CORTE A ALIMENTACAO DO MOTOR\n", err_motor);
        }
        k_msleep(2000);
    }
}

/* ========================== COMANDOS ========================== */

static void mostrar_estado(void)
{
    pot_leitura_t l = {0};
    int err = pot_ler(&l);

    printk("R1 (LIGA): %s | segurar: %s\n",
           motor_rele_ligado() ? "FECHADO" : "aberto",
           segurar_liberado ? "LIBERADO (sem12v)" : "travado (digite sem12v)");
    printk("Potenciometro, calibracao nominal: ");
    imprimir_leitura(&l, err);
}

static void ver(void)
{
    printk("Lendo a cada %d ms. Enter para parar.\n", PERIODO_VER_MS);
    zerar_tecla();

    while (!pediu_parada()) {
        pot_leitura_t l = {0};
        int err = pot_ler(&l);

        imprimir_leitura(&l, err);
        k_msleep(PERIODO_VER_MS);
    }
    printk("Parou de ler.\n");
}

/* Motor ligado no sentido s por ms milissegundos, ou menos se algo cortar.
   Depois imprime N antes, no corte e ESPERA_INERCIA_MS depois. */
static void pulso(motor_sentido_t s, int32_t ms)
{
    const char nome = (s == MOTOR_SENTIDO_B) ? 'B' : 'A';
    pot_leitura_t antes = {0};
    int err = pot_ler(&antes);

    /* Sem leitura confiavel nao parte: a mesma regra da v1. */
    if (err != 0) {
        printk("Pulso recusado: leitura do potenciometro invalida (%d). "
               "Use 'ver' e confira o fio do cursor.\n", err);
        return;
    }

    printk("Pulso %c de %d ms (Enter corta antes)...\n", nome, ms);
    zerar_tecla();
    led(LED_AZUL);

    /* Bloqueia ate ~320 ms: espera o motor parar e o SENTIDO assentar. O
       motor so parte no fim, quando R1 fecha. */
    err = motor_rele_ligar(s);
    if (err < 0) {
        travar("nao consegui ligar o motor", err);
    }

    const int64_t t_fechou = k_uptime_get();
    const char *motivo = "tempo";
    pot_leitura_t l = {0};
    int64_t passou;

    while ((passou = k_uptime_get() - t_fechou) < ms) {
        if (pediu_parada()) {
            motivo = "Enter";
            break;
        }
        err = pot_ler(&l);
        if (err == -ERANGE) {
            motivo = "potenciometro colado no trilho";
            break;
        }
        if (err < 0) {
            motivo = "erro de leitura do potenciometro";
            break;
        }
        k_msleep((int32_t)MIN((int64_t)PERIODO_PULSO_MS, ms - passou));
    }

    /* R1 abre no comeco de motor_rele_desligar(): o tempo conta ate aqui. */
    const int64_t t_abriu = k_uptime_get();

    err = motor_rele_desligar();
    if (err < 0) {
        travar("nao consegui desligar o motor", err);
    }
    led(LED_AMARELO);

    pot_leitura_t corte = {0};
    pot_leitura_t depois = {0};
    int err_corte = pot_ler(&corte);

    k_msleep(ESPERA_INERCIA_MS);
    int err_depois = pot_ler(&depois);

    printk("Pulso %c: R1 fechado por %d ms (parou por: %s)\n",
           nome, (int)(t_abriu - t_fechou), motivo);

    printk("  N antes %d", antes.n);
    if (err_corte == 0 || err_corte == -ERANGE) {
        printk(" | no corte %d (", corte.n);
        imprimir_delta(corte.n - antes.n);
        printk(")");
    } else {
        printk(" | no corte: erro de leitura (%d)", err_corte);
    }
    if (err_depois == 0 || err_depois == -ERANGE) {
        printk(" | %d ms depois %d (", ESPERA_INERCIA_MS, depois.n);
        imprimir_delta(depois.n - corte.n);
        printk(" sozinho)");
    } else {
        printk(" | depois: erro de leitura (%d)", err_depois);
    }
    printk("\n");

    if (err_depois == 0) {
        int32_t d = depois.n - antes.n;

        if (d > LIMIAR_MOVEU_N) {
            printk("  -> com o sentido %c, N SOBE\n", nome);
        } else if (d < -LIMIAR_MOVEU_N) {
            printk("  -> com o sentido %c, N DESCE\n", nome);
        } else {
            printk("  -> N nao mudou: motor desacoplado, ou nao girou\n");
        }
    }
}

typedef enum {
    SEGURA_LIGA,        /* so R1                      */
    SEGURA_SENTIDO,     /* so R2 e R3, com R1 aberto  */
    SEGURA_TUDO,        /* SENTIDO e depois R1        */
} segura_t;

/* Segura os reles por s segundos, para o multimetro. So com sem12v. */
static void segurar(segura_t qual, int32_t s)
{
    static const char *const nomes[] = {
        [SEGURA_LIGA]    = "so o R1 (LIGA)",
        [SEGURA_SENTIDO] = "so R2 e R3 (SENTIDO)",
        [SEGURA_TUDO]    = "SENTIDO e R1",
    };

    if (!segurar_liberado) {
        printk("Recusado: segurar e so para o multimetro, SEM 12 V nos bornes.\n"
               "Se nao ha 12 V nos bornes, digite sem12v e repita.\n");
        return;
    }

    printk("Segurando %s por %d s (Enter solta antes)...\n", nomes[qual], s);
    zerar_tecla();
    led(LED_AZUL);

    int err;

    switch (qual) {
    case SEGURA_LIGA:
        err = motor_rele_ligar(MOTOR_SENTIDO_A);
        break;
    case SEGURA_SENTIDO:
        err = motor_rele_so_sentido(MOTOR_SENTIDO_B);
        break;
    default:
        err = motor_rele_ligar(MOTOR_SENTIDO_B);
        break;
    }
    if (err < 0) {
        travar("os reles nao acionaram", err);
    }

    const int64_t t0 = k_uptime_get();
    const char *motivo = "tempo";

    while ((k_uptime_get() - t0) < (int64_t)s * 1000) {
        if (pediu_parada()) {
            motivo = "Enter";
            break;
        }
        k_msleep(PERIODO_SEGURAR_MS);
    }

    err = motor_rele_desligar();
    if (err < 0) {
        travar("nao consegui soltar os reles", err);
    }
    led(LED_AMARELO);
    printk("Soltou tudo depois de %d ms (parou por: %s).\n",
           (int)(k_uptime_get() - t0), motivo);
}

/* ========================== INTERPRETADOR ========================== */

static void minusculas(char *s)
{
    for (; *s != '\0'; s++) {
        if (*s >= 'A' && *s <= 'Z') {
            *s = (char)(*s - 'A' + 'a');
        }
    }
}

static char *pular_espacos(char *s)
{
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    return s;
}

static void aparar_fim(char *s)
{
    size_t n = strlen(s);

    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

/* Termina a primeira palavra de s e devolve o comeco da proxima ("" se nao
   houver). */
static char *separar(char *s)
{
    while (*s != '\0' && *s != ' ' && *s != '\t') {
        s++;
    }
    if (*s != '\0') {
        *s++ = '\0';
    }
    return pular_espacos(s);
}

/* Inteiro decimal sem sinal. Texto vazio da o padrao. false se houver algo
   alem de digitos, ou mais de 6 digitos. */
static bool ler_numero(const char *s, int32_t padrao, int32_t *out)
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

static void executar(char *linha)
{
    minusculas(linha);
    aparar_fim(linha);

    char *cmd = pular_espacos(linha);
    char *arg = separar(cmd);
    int32_t v;

    printk("> %s%s%s\n", cmd, (*arg != '\0') ? " " : "", arg);

    if (strcmp(cmd, "ajuda") == 0 || strcmp(cmd, "?") == 0) {
        imprimir_ajuda();

    } else if (strcmp(cmd, "estado") == 0) {
        mostrar_estado();

    } else if (strcmp(cmd, "ver") == 0) {
        ver();

    } else if (strcmp(cmd, "sem12v") == 0) {
        segurar_liberado = true;
        printk("Segurar LIBERADO ate o reset. So vale SEM 12 V nos bornes:\n"
               "com 12 V, 'liga %d' gira o motor %d s sem protecao nenhuma.\n",
               SEGURAR_MAX_S, SEGURAR_MAX_S);

    } else if (strcmp(cmd, "liga") == 0 || strcmp(cmd, "sentido") == 0
               || strcmp(cmd, "tudo") == 0) {
        segura_t qual = (strcmp(cmd, "liga") == 0)    ? SEGURA_LIGA
                      : (strcmp(cmd, "sentido") == 0) ? SEGURA_SENTIDO
                                                      : SEGURA_TUDO;

        if (!ler_numero(arg, SEGURAR_PADRAO_S, &v) || v < 1 || v > SEGURAR_MAX_S) {
            printk("Tempo invalido: use de 1 a %d s.\n", SEGURAR_MAX_S);
            return;
        }
        segurar(qual, v);

    } else if (strcmp(cmd, "pulso") == 0) {
        char *num = separar(arg);
        motor_sentido_t s;

        if (strcmp(arg, "a") == 0) {
            s = MOTOR_SENTIDO_A;
        } else if (strcmp(arg, "b") == 0) {
            s = MOTOR_SENTIDO_B;
        } else {
            printk("Use: pulso a [ms] ou pulso b [ms].\n");
            return;
        }
        if (!ler_numero(num, PULSO_PADRAO_MS, &v) || v < PULSO_MIN_MS
            || v > PULSO_MAX_MS) {
            printk("Duracao invalida: use de %d a %d ms.\n", PULSO_MIN_MS,
                   PULSO_MAX_MS);
            return;
        }
        pulso(s, v);

    } else {
        printk("Comando desconhecido: '%s'. Digite ajuda.\n", cmd);
    }
}

/* ========================== ENTRADA ========================== */

FUNC_NORETURN void modo_bancada(void)
{
    led(LED_AMARELO);

    if (!device_is_ready(uart)) {
        travar("a serial nao esta pronta", -ENODEV);
    }

    int err = uart_irq_callback_user_data_set(uart, ao_receber, NULL);

    if (err < 0) {
        /* -ENOTSUP: falta CONFIG_UART_INTERRUPT_DRIVEN=y no prj.conf. */
        travar("a serial nao aceitou a interrupcao de recepcao", err);
    }
    uart_irq_rx_enable(uart);

    printk("\nMODO BANCADA (MODO_BANCADA = 1 em main.c): o motor so liga por comando.\n"
           "O angulo usa a calibracao NOMINAL: confie em N, nao no angulo.\n");
    imprimir_ajuda();

    char linha[TAM_LINHA];

    while (1) {
        printk("pronto\n");
        (void)k_msgq_get(&fila_linhas, linha, K_FOREVER);
        executar(linha);

        /* Descarta o que foi digitado DURANTE o comando: um "pulso" digitado
           com o motor girando nao pode rodar sozinho logo depois. */
        k_msgq_purge(&fila_linhas);
    }
}
