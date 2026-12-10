/* TERMINAL - ver terminal.h. A recepcao veio de src/bancada.c sem mudar o
   comportamento (testada no T11a e no T17). */

#include "terminal.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

static const struct device *const uart = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

K_MSGQ_DEFINE(fila_linhas, TERMINAL_TAM_LINHA, 4, 4);

static char linha_rx[TERMINAL_TAM_LINHA];   /* so a interrupcao mexe nestes dois */
static int pos_rx;
static atomic_t tecla;                      /* 1: chegou caractere desde zerar */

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
        } else if (pos_rx < (TERMINAL_TAM_LINHA - 1)) {
            linha_rx[pos_rx++] = (char)c;
        }
        /* Caracteres alem de TERMINAL_TAM_LINHA - 1 sao descartados. */
    }

    /* Limpa os flags de erro (overrun, quadro, paridade). Na UART0 da KL25Z,
       o overrun ligado impede a recepcao de guardar bytes novos. */
    (void)uart_err_check(dev);
}

int terminal_iniciar(void)
{
    if (!device_is_ready(uart)) {
        return -ENODEV;
    }

    int err = uart_irq_callback_user_data_set(uart, ao_receber, NULL);

    if (err < 0) {
        return err;
    }
    uart_irq_rx_enable(uart);
    return 0;
}

bool terminal_ler_linha(char *linha, k_timeout_t espera)
{
    return k_msgq_get(&fila_linhas, linha, espera) == 0;
}

void terminal_descartar(void)
{
    k_msgq_purge(&fila_linhas);
}

void terminal_zerar_tecla(void)
{
    k_msleep(20);
    atomic_clear(&tecla);
}

bool terminal_pediu_parada(void)
{
    return atomic_get(&tecla) != 0;
}
