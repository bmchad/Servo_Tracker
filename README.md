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

**Modo bancada** (`MODO_BANCADA = 1` em `src/main.c`, o que está gravado agora): o firmware não roda o
controle. Ele obedece a comandos digitados na serial, para os testes das etapas 1 e 2 abaixo: segurar
relés para o multímetro e dar pulsos curtos no motor, sempre com tempo máximo. Comandos e proteções em
[mega_context/main.md](mega_context/main.md), seção 12.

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
| `src/bancada.c` | o modo bancada: relés e pulsos no motor por comando na serial |
| `lib/motor_rele/` | a ordem segura de ligar, inverter e desligar o motor pelos relés |
| `lib/potenciometro/` | a leitura do ângulo |
| `lib/pisca_led/` | o LED RGB como indicador de estado |
| `boards/frdm_kl25z.overlay` | os pinos e a polaridade dos relés |
| `tools/bancada.py` | os testes automáticos de bancada: lê os pinos pelo depurador e a serial ao mesmo tempo |
| `mega_context/relatorio_bancada.md` | cada teste em detalhe: montagem, critério, números e evidência |
| `mega_context/evidencias/` | as evidências dos testes, em `.txt`, uma pasta por dia |
| `mega_context/` | a documentação do projeto real, que é a fonte da verdade |
| `context/` | o protótipo encerrado, só histórico |

As outras pastas de `lib/` são código do protótipo e ficam fora do build.

## Desenvolvimento guiado por testes

Cada passo da bancada é um **teste**: antes de rodar, ele ganha um ID (T01, T02…), o que prova e o
**critério de aprovação**. Depois, o resultado medido vai para um **`.txt`** em
[mega_context/evidencias/](mega_context/evidencias/). Teste que não rodou fica **pendente**, nunca
aprovado, e cada um diz o que não consegue ver. Esta seção resume cada etapa; o detalhe está em
[mega_context/relatorio_bancada.md](mega_context/relatorio_bancada.md).

**O plano, em etapas:**
1. **Motor e relés.** Cada relé obedece ao seu pino; a fiação de potência não tem curto; o motor gira nos
   dois sentidos, desacoplado, em pulsos curtos.
2. **Potenciômetro com o motor.** Para que lado o ângulo anda em cada sentido, a velocidade e a inércia;
   depois, o laço fechado da v1.
3. **Ângulo solar a partir do horário.** Depende de decisões em aberto: orientação do eixo, local e fonte
   de hora (DV-22).

⛔ **Regra que vale em todas:** relé só aciona com 12 V nos bornes depois que o multímetro provar que
nenhuma combinação dá curto (T14).

### Preparação: firmware v1 e revisão das conexões (2026-12-07)

| ID | O que prova | Resultado | Evidência |
|---|---|---|---|
| T01–T04 | placa, linha de base, build e gravação da v1 | ✅ | [T02](mega_context/evidencias/2026-12-07/T02_linha_de_base.txt), [T03](mega_context/evidencias/2026-12-07/T03_build.txt), [T04](mega_context/evidencias/2026-12-07/T04_flash.txt) |
| T05–T08 | flash = binário; boot; relés soltos o tempo todo; LED | ✅ | [resumo](mega_context/evidencias/2026-12-07/boot/resumo_boot.txt) |
| T09 | potenciômetro estável | ❌ entrada solta: ainda não estava ligado | [serial](mega_context/evidencias/2026-12-07/boot/serial_boot.txt) |
| T02b | a placa no USB é a da v1 | ❌ era outra placa; a v1 tinha ido para uma placa que não é a do tracker | [T02b](mega_context/evidencias/2026-12-07/T02b_placa_no_usb.txt) |

A revisão das conexões achou o módulo A no **PTD3**, pino do código antigo que a v1 não usa. Correção
(feita pelo usuário): módulo A, IN1 e IN2 no **PTD2**; módulo B, IN1 no **PTD4** (conector J1).

### Etapa 1: motor e relés (em andamento)

Na placa do tracker (COM12), com o firmware no modo bancada.

| ID | O que prova | Resultado | Evidência |
|---|---|---|---|
| T01b–T04c | qual placa; linha de base; build e gravação do modo bancada | ✅ | [T01b a T09c](mega_context/evidencias/2026-12-07/T01b_a_T09c_tracker.txt) |
| T05–T08 | flash = binário; boot no modo bancada; relés soltos o tempo todo; LED | ✅ | [resumo](mega_context/evidencias/2026-12-07/tracker_boot/resumo_boot.txt) |
| T09c | potenciômetro estável; a serial recebe comando | ✅ ruído de 3 contagens | [T01b a T09c](mega_context/evidencias/2026-12-07/T01b_a_T09c_tracker.txt) |
| T09d | varredura de ponta a ponta | ✅ N de 1 a 4093 (1ª tentativa ❌: não girou na janela) | [tentativa 1](mega_context/evidencias/2026-12-07/T09d_varredura_tentativa1.txt), [tentativa 2](mega_context/evidencias/2026-12-07/T09d_varredura_tentativa2.txt) |
| T10 | com os módulos ligados, nenhum relé aciona sozinho | ✅ nenhum LED de relé (relato do usuário) | relatório §3 |
| T10b | 12 V fora dos bornes | ⚠️ não medido: fios soltos na controladora | relatório §3 |
| T11a | cada comando aciona o pino certo, pelo tempo certo, na ordem segura | ✅ inclusive a trava `sem12v` e o Enter | [resumo](mega_context/evidencias/2026-12-07/T11a_reles/resumo_reles.txt), [serial](mega_context/evidencias/2026-12-07/T11a_reles/serial_reles.txt) |
| T11 | cada relé obedece ao seu pino (o que se vê e ouve) | ⏸️ pendente | — |
| T12–T15 | multímetro: NC/COM/NO, R1 no NO, nenhum curto, o inversor inverte | ⏸️ pendente | — |
| T16–T17 | primeira energização; o motor gira nos dois sentidos, desacoplado | ⏸️ pendente | — |

### Etapa 2: potenciômetro com o motor (pendente)

T18 (pulsos com o potenciômetro acoplado: sentido, velocidade e inércia) e T19+ (o laço fechado da v1).

### Etapa 3: ângulo solar (não iniciada)

Depende da DV-22.
