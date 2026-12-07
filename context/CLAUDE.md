# ⛔ context/ é o PROTÓTIPO encerrado

Esta pasta documenta o **protótipo** do tracker: FRDM-KL25Z, dois servos MG90S de rotação contínua e
quatro LDRs. Ele foi **encerrado em 2026-11-19**, e esta pasta é **só histórico**: não é mais
atualizada.

- **A fonte da verdade do projeto real é [../mega_context/](../mega_context/CLAUDE.md).** Se as duas
  pastas divergirem, vale `mega_context/`.
- **Nada daqui vale para o projeto real sem ser revalidado:** microcontrolador, ADC, alimentação,
  constantes, decisões (DEC-NN), bugs (D-NN) e pendências (P-NN) são do protótipo.
- ⛔ **Os avisos de "comece por aqui" não valem mais.** O "CHEGANDO AGORA?" de `00-LEIA-PRIMEIRO.md` e
  o "próximo passo" de `CONTINUAR-AQUI.md` falam da investigação do protótipo, que acabou.
- **Fato novo nunca entra aqui.**
- **Os caminhos citados aqui são da época do PlatformIO.** `zephyr/frdm_kl25z.overlay`,
  `platformio.ini` e `.pio/` não existem mais: desde 2026-12-07 o build é com west. O código do
  protótipo continua no repositório: [main.c](main.c) era o `main` dele, e as bibliotecas estão em
  `../lib/`, fora do build (DV-21 em `mega_context/duvidas.md`).
