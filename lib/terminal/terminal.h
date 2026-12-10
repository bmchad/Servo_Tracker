/* TERMINAL - linhas digitadas na serial (UART0, a mesma do printk), lidas
   por interrupcao no padrao do sample echo_bot do Zephyr. Usado pelos modos
   bancada (src/bancada.c) e tracker (src/tracker.c).

   A interrupcao junta os caracteres numa linha e, no Enter, poe a linha na
   fila. Ela tambem liga um sinal a cada caractere recebido: e assim que uma
   tecla durante um movimento corta o motor. O printk continua saindo pela
   mesma UART, por polling. Precisa de CONFIG_UART_INTERRUPT_DRIVEN=y. */

#ifndef TERMINAL_H
#define TERMINAL_H

#include <stdbool.h>
#include <zephyr/kernel.h>

#define TERMINAL_TAM_LINHA  32      /* o maior comando cabe com folga */

/* Liga a recepcao por interrupcao. 0; -ENODEV se a UART nao estiver pronta;
   outro erro se ela recusar a interrupcao (-ENOTSUP: falta
   CONFIG_UART_INTERRUPT_DRIVEN=y). */
int terminal_iniciar(void);

/* Copia a proxima linha (sem o Enter) para 'linha', que tem
   TERMINAL_TAM_LINHA bytes. false se nada chegou no tempo de espera. Linha
   vazia (so Enter) nao entra na fila: so liga o sinal de tecla. */
bool terminal_ler_linha(char *linha, k_timeout_t espera);

/* Descarta as linhas que estao na fila. */
void terminal_descartar(void);

/* O terminal manda CR e LF juntos no fim do comando: espera o resto da linha
   chegar (20 ms) e so entao zera o sinal de tecla. Senao o LF do proprio
   comando cortaria o movimento que ele pediu. */
void terminal_zerar_tecla(void);

/* Chegou algum caractere desde terminal_zerar_tecla()? */
bool terminal_pediu_parada(void);

#endif /* TERMINAL_H */
