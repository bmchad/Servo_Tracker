#ifndef PWM_H
#define PWM_H

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>

/* Inicializa o dispositivo PWM para o servo motor SG90 */
int servo_init(void);

/* 
 * Define o ângulo do servo (0 a 180 graus)
 */
void servo_angulo(int n);

/* 
 * Gira no sentido horário (para servos de rotação contínua).
 * n: velocidade de 0 a 100%
 */
//void horario(int n);

/* 
 * Gira no sentido anti-horário (para servos de rotação contínua).
 * n: velocidade de 0 a 100%
 */
//void antihorario(int n);

#endif /* PWM_H */
