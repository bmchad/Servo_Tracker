/* 
 * Teste do Servo Motor SG90 (Rotação Contínua) utilizando a biblioteca pwm.c
 * Conexão do Sinal (PWM) -> PTD3
 */

#include <zephyr/kernel.h>             
#include "pwm.h"

int main(void)
{
    /* Inicializa o PWM do servo */
    if (servo_init() != 0) {
        return -1;
    }

    while (1) {
        int n = 0;
        
        // Gira de 0 a 180 graus
        while (n <= 180) {
            servo_angulo(n);
            n++;
            k_msleep(20);
        }
        
        // Gira de volta de 180 a 0 graus
        while (n > 180 && n <= 360) {
            servo_angulo(360 - n);
            n++;
            k_msleep(20);
        }
    }
    
    return 0;
}
