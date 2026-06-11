#include "pwm.h"
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(pwm_servo, LOG_LEVEL_INF);

/* Pega o nó de PWM configurado no Device Tree (alias: pwm-servo) */
static const struct device *pwm_dev = DEVICE_DT_GET(DT_ALIAS(pwm_servo));

/* O canal 3 do TPM0 corresponde ao pino PTD3 no FRDM-KL25Z */
#define SERVO_PWM_CHANNEL 3 

/* Período do PWM de 20ms (50Hz) para servos padrão */
#define SERVO_PERIOD_USEC 20000

/* Largura de pulso para ponto neutro (0 graus, parado na horizontal) */
#define NEUTRAL_PULSE_USEC 1000

/* Largura de pulso para o final do curso (180 graus) */
#define MAX_PULSE_USEC 2000

int servo_init(void) {
    if (!device_is_ready(pwm_dev)) {
        LOG_ERR("Erro: Dispositivo PWM %s nao esta pronto", pwm_dev->name);
        return -ENODEV;
    }
    LOG_INF("Dispositivo PWM %s pronto. Inicializando servo no ponto neutro.", pwm_dev->name);
    
    /* Inicia no neutro (1500us) */
    return pwm_set_usec(pwm_dev, SERVO_PWM_CHANNEL, SERVO_PERIOD_USEC, NEUTRAL_PULSE_USEC, 0);
}

void servo_angulo(int n) {
    // Limita o ângulo entre 0 e 180 graus
    if (n < 0) n = 0;
    if (n > 180) n = 180;
    
    // Calcula o pulso equivalente ao ângulo (regra de três simples)
    uint32_t pulse_usec = NEUTRAL_PULSE_USEC + ((MAX_PULSE_USEC - NEUTRAL_PULSE_USEC) * n) / 180;
    
    pwm_set_usec(pwm_dev, SERVO_PWM_CHANNEL, SERVO_PERIOD_USEC, pulse_usec, 0);
    LOG_INF("Servo no ângulo %d graus (Pulso: %dus)", n, pulse_usec);
}

