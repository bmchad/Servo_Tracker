/* FALHA - ver falha.h. Veio de main.c sem mudar o comportamento. */

#include "falha.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <motor_rele.h>
#include <pisca_led.h>

FUNC_NORETURN void falhar(const char *motivo, int err)
{
    int err_motor = motor_rele_desligar();

    led(LED_VERMELHO);

    while (1) {
        printk("FALHA: %s", motivo);
        if (err != 0) {
            printk(" (%d)", err);
        }
        printk(". Motor desligado: corrija e aperte reset.\n");

        /* -ENODEV aqui so quer dizer que os reles nem chegaram a ser
           configurados: o pino esta em alta impedancia e o rele, solto. */
        if (err_motor < 0 && err_motor != -ENODEV) {
            printk("  !!! os reles nao responderam (%d): "
                   "CORTE A ALIMENTACAO DO MOTOR\n", err_motor);
        }
        k_msleep(2000);
    }
}
