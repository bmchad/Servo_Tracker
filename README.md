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

### Etapa 1: motor e relés (✅ concluída em 2026-12-07)

**Resumo:**
- A placa comanda cada relé pelo seu pino, pelo tempo certo e na ordem segura.
- A fiação de potência estava perigosa, porque o motor girava com a placa desligada. Ela foi corrigida e
  provada segura com o multímetro e com 12 V.
- O motor gira nos dois sentidos em pulsos curtos, e o Enter corta o pulso.

**Pendências sem bloqueio:**
- a corrente de cada entrada IN (T11b, DV-02);
- o valor exato do VCC dos módulos (~6 V);
- a corrente do motor (DV-03).

Na placa do tracker (COM12), com o firmware no modo bancada.

| ID | O que prova | Resultado | Evidência |
|---|---|---|---|
| T01b–T04c | qual placa; linha de base; build e gravação do modo bancada | ✅ | [T01b a T09c](mega_context/evidencias/2026-12-07/T01b_a_T09c_tracker.txt) |
| T05–T08 | flash = binário; boot no modo bancada; relés soltos o tempo todo; LED | ✅ | [resumo](mega_context/evidencias/2026-12-07/tracker_boot/resumo_boot.txt) |
| T09c | potenciômetro estável; a serial recebe comando | ✅ ruído de 3 contagens | [T01b a T09c](mega_context/evidencias/2026-12-07/T01b_a_T09c_tracker.txt) |
| T09d | varredura de ponta a ponta | ✅ N de 1 a 4093 (1ª tentativa ❌: não girou na janela) | [tentativa 1](mega_context/evidencias/2026-12-07/T09d_varredura_tentativa1.txt), [tentativa 2](mega_context/evidencias/2026-12-07/T09d_varredura_tentativa2.txt) |
| T10 | com os módulos ligados, nenhum relé aciona sozinho | ✅ nenhum LED de relé (relato do usuário) | relatório §3 |
| T10b | 12 V fora dos bornes | ✅ 0 V medido nos bornes, com a bateria ligada (os fios da saída da controladora estão soltos) | [T10b](mega_context/evidencias/2026-12-07/T10b_tensao_nos_bornes.txt) |
| T11a | cada comando aciona o pino certo, pelo tempo certo, na ordem segura | ✅ inclusive a trava `sem12v` e o Enter | [resumo](mega_context/evidencias/2026-12-07/T11a_reles/resumo_reles.txt), [serial](mega_context/evidencias/2026-12-07/T11a_reles/serial_reles.txt) |
| T11 | cada relé obedece ao seu pino (o que se vê e ouve) | ✅ os relés clicam; o T12 confirmou qual relé em qual comando | relato do usuário, [T12](mega_context/evidencias/2026-12-07/T12_mapeamento_reles.txt) |
| T12 | mapear NC/COM/NO de cada relé e para onde vai cada fio | ✅ mapeado. ⛔ **Fiação perigosa:** o +12 V está no NC do relé LIGA, então com a placa desligada ou ociosa o motor gira. 12 V continua bloqueado | [T12](mega_context/evidencias/2026-12-07/T12_mapeamento_reles.txt) |
| T12b | o NO do relé da direita do módulo A vai para qual fio do motor | ✅ fio diferente do NC (0,5 MΩ com o motor desconectado). O 0,2 Ω de antes passava pelo motor; o curto direto não existe. ⚠️ A emenda do GND deu de 1 a 4 Ω (deveria dar ~0,2): repetir | [T12b](mega_context/evidencias/2026-12-07/T12b_borne1_borne3_rele_direita.txt) |
| T12c | o módulo A é um inversor correto; o motor (vidro, 2 fios); a emenda do GND | ✅ como esperado. O único erro está no módulo B: o +12 V no NC | [T12c](mega_context/evidencias/2026-12-07/T12c_confirmacao_modulo_A.txt) |
| — | **correção do módulo B:** o +12 V sai do NC e vai para o NO; o negativo sai do módulo B | ✅ feita pelo usuário | [T13 a T15](mega_context/evidencias/2026-12-07/T13_a_T15_correcao_modulo_B.txt) |
| T13 | o + só chega ao COM do LIGA com o relé acionado | ✅ sem comando: 11 MΩ (aberto); com `liga 30`: fecha | [T13 a T15](mega_context/evidencias/2026-12-07/T13_a_T15_correcao_modulo_B.txt) |
| T14 | ⛔ nenhum estado liga o + no GND | ✅ OL nos quatro estados (sem comando, `liga`, `sentido`, `tudo`) | [T13 a T15](mega_context/evidencias/2026-12-07/T13_a_T15_correcao_modulo_B.txt) |
| T15 | o inversor inverte | ✅ medido com tensão no T16: a polaridade no motor inverte entre `liga` e `tudo` | [T13 a T16](mega_context/evidencias/2026-12-07/T13_a_T15_correcao_modulo_B.txt) |
| T16 | primeira energização com fusível, sem o motor | ✅ 12,5 V chegam; relé solto = 0 V no motor; `liga` +12 V e `tudo` −12 V | [T13 a T16](mega_context/evidencias/2026-12-07/T13_a_T15_correcao_modulo_B.txt) |
| T10c | com a placa desligada, os relés ficam soltos (os módulos seguem alimentados) | ✅ nenhum LED de relé acendeu | [T10c e T09f](mega_context/evidencias/2026-12-07/T10c_T09f_placa_desligada_e_potenciometro.txt) |
| T09f | o potenciômetro, religado, lê longe das pontas | ✅ N = 1151, ruído de 2,5. A leitura presa em 4095 era ligação | [T10c e T09f](mega_context/evidencias/2026-12-07/T10c_T09f_placa_desligada_e_potenciometro.txt) |
| T17 (3ª tentativa) | a placa comanda os pulsos certos, e o motor gira nos dois sentidos | ✅ **placa:** 5 pulsos com os tempos certos medidos no pino (0,19 s, 0,19 s, 0,49 s, 0,49 s), SENTIDO na ordem segura, o pulso de 1 s cortado pelo Enter em 577 ms. Repetido com os mesmos números. ✅ **A olho:** gira nos dois sentidos; o A é horário; o fusível ficou inteiro | [resumo](mega_context/evidencias/2026-12-07/T17_pulsos/resumo_pulsos.txt), [serial](mega_context/evidencias/2026-12-07/T17_pulsos/serial_pulsos.txt), [repetição](mega_context/evidencias/2026-12-07/T17_pulsos_repeticao/resumo_pulsos.txt) |
| T17 (1ª e 2ª) | — | 1ª tentativa: os pulsos foram **recusados**, porque o potenciômetro estava colado no trilho (N = 4095). A proteção "sem leitura confiável, o motor não parte" funcionou. Repetir com o potenciômetro no meio | [tentativa 1](mega_context/evidencias/2026-12-07/T17_tentativa1_recusados/serial_pulsos.txt) |

### Etapa 2: potenciômetro com o motor (em andamento)

Com a placa solar no eixo e o potenciômetro preso direto a ele. O usuário pede para manter ±90° a partir
da horizontal. Ferramenta: `tools/bancada.py t18`. Ela manda um pulso por vez, confere pelo número de
série do USB que a porta é a placa do tracker e recusa o pulso com o N a menos de 400 contagens de uma
ponta.

| ID | O que prova | Resultado | Evidência |
|---|---|---|---|
| T18 (1ª tentativa) | pulsos com a placa acoplada: sentido, velocidade e embalo | ⏸️ sem resultado. A peça impressa que liga o motor à placa **quebrou**, e a placa girou solta como um pêndulo (~85°). ✅ De quebra, o potenciômetro leu esse giro com ruído de 1 a 13 contagens por leitura: o mau contato está descartado | [T18](mega_context/evidencias/2026-12-08/T18_placa_acoplada.txt) |
| T11c | os relés obedecem depois que o circuito foi para a caixa | ✅ depois de corrigir o mau contato do cabo USB que alimenta os módulos (relato do usuário) | [T18](mega_context/evidencias/2026-12-08/T18_placa_acoplada.txt) |
| T17b | o motor gira depois da caixa | ⏸️ o GND da controladora estava solto. Foi corrigido, mas o motor ainda não foi testado de novo | [T18](mega_context/evidencias/2026-12-08/T18_placa_acoplada.txt) |

**Lição:** a mudança para a caixa soltou três conexões de uma vez: o cabo USB dos módulos, a peça do eixo e
o GND da controladora. As três davam o mesmo sintoma, "o motor não gira", e só o teste por partes (relés,
depois potência, depois mecânica) separou uma da outra.

Próximo: T17b de novo, a peça nova, depois o T18 e o T19+ (o laço fechado).

### Etapa 3: ângulo solar (em andamento: só a conta)

A `lib/angulo_incidência_solar` foi reescrita em 2026-12-08 por outra sessão. Ainda não foi integrada ao
firmware: fica fora do build.

| ID | O que prova | Resultado | Evidência |
|---|---|---|---|
| T-L1 | a lib compila com as flags do Zephyr e `-Wextra -Werror` | ✅ segundo a outra sessão; reproduzido na T-L2i | [T-L2i](mega_context/evidencias/2026-12-08/TL2i_verificacao_independente_solar.txt) |
| T-L2 | 11 testes contra uma referência da NOAA | ✅ segundo a outra sessão. ⚠️ A evidência ficou fora do repositório | — |
| T-L2i | verificação independente: fórmula do alvo, sinal, erro contra a NOAA, bordas da API e build para a placa | ✅ fórmula certa (0,005° contra busca numérica); erro do alvo até 0,49°, desprezível em energia. ⚠️ As margens de erro do comentário são um pouco otimistas | [T-L2i](mega_context/evidencias/2026-12-08/TL2i_verificacao_independente_solar.txt) |
| T-L3 | o RTC na placa: o clock de 32 kHz vem do chip de programação (OpenSDA) pelo PTC1 | ⏸️ pendente | — |

Ainda depende da DV-22: a fonte de hora em campo (o RTC da placa não tem bateria), o local e a montagem
do eixo.
