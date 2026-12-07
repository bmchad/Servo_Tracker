EVIDÊNCIAS: 
https://drive.google.com/file/d/1Eu0Jbbld2EuSbPxGxIpqz8YSCFXWB1Ga/view?usp=drive_link

# Tracker Solar

Firmware que inclina uma placa solar de 60 W na direção do sol. Um motor de vidro elétrico de 12 V move
o eixo por uma corrente com redução de 20:1, e um potenciômetro no eixo mede o ângulo. O firmware roda
em Zephyr numa FRDM-KL25Z.

⚠️ Este é o **projeto real**. O protótipo que veio antes (dois servos MG90S e quatro LDRs) está
encerrado e documentado em [context/](context/), só como histórico.

## O hardware

- **Placa solar** monocristalina ZTROON ZTP-060MI: 60 W, 715 × 445 × 25 mm.
- **Motor** de vidro elétrico Mabuchi de 12 V, ligado ao eixo por corrente, com redução de 20:1.
- **Um eixo só**, o de inclinação. O projeto real não tem movimento horizontal.
- **Três relés** comandam o motor: R1 liga e desliga, e R2 e R3 invertem o sentido.
- **Potenciômetro** no eixo, lido pelo ADC0 no pino A4 (PTC2).
- **FRDM-KL25Z** (Cortex-M0+, 48 MHz) com **Zephyr 4.5**. Se ela fica como placa definitiva ainda está
  em aberto (DV-08 em [mega_context/duvidas.md](mega_context/duvidas.md)).

O circuito, os pinos e o porquê de cada escolha estão em [mega_context/](mega_context/).

## O que o firmware v1 faz

Leva a placa até um **ângulo alvo fixo** e para. Se a placa estiver a mais de 1° do alvo, o firmware
liga o motor no sentido certo, lê o ângulo a cada 10 ms e desliga o motor quando ela chega. Sentido
errado, motor ligado sem mover a placa ou tempo demais ligado desligam o motor e travam o firmware até
o reset. Seguir o sol de verdade fica para a v2.

O LED da placa mostra o estado: verde parado, azul girando, vermelho em falha e amarelo no modo
calibração. A serial, a 115200, imprime o ângulo, o alvo e o estado.

## Compilar e gravar

É uma aplicação Zephyr fora do workspace do west, com `ZEPHYR_BASE` apontando para o `zephyr/` do
workspace:

```
west build -b frdm_kl25z
west flash
```

Também abre no MCUXpresso for VS Code (`CMakePresets.json` e `.vscode/`). ⛔ Antes de ligar o motor,
siga o roteiro de [mega_context/main.md](mega_context/main.md), seção 10.

## Onde está cada coisa

| Caminho | O que é |
|---|---|
| `src/main.c` | o controle: parâmetros da montagem, máquina de estados, proteções |
| `lib/motor_rele/` | a ordem segura de ligar, inverter e desligar o motor pelos relés |
| `lib/potenciometro/` | a leitura do ângulo |
| `lib/pisca_led/` | o LED RGB como indicador de estado |
| `boards/frdm_kl25z.overlay` | os pinos e a polaridade dos relés |
| `mega_context/` | a documentação do projeto real, que é a fonte da verdade |
| `context/` | o protótipo encerrado, só histórico |

As outras pastas de `lib/` são código do protótipo e ficam fora do build.
