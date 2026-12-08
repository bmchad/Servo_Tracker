# Relatório de bancada

Registro dos testes de bancada do projeto real, na ordem em que foram feitos. Cada teste traz o que ele
prova, o critério de aprovação (definido **antes** de rodar), o resultado e a evidência. Teste que não
rodou fica **pendente**, nunca aprovado.

- **Ferramenta:** [tools/bancada.py](../tools/bancada.py). Lê os registradores da MCU pelo depurador
  **sem parar o firmware** e, ao mesmo tempo, a serial. Assim ela vê o pino por fora do código: se o
  firmware disser "relé solto" e o pino estiver em 0 V, o teste pega.
- **Evidências:** [evidencias/](evidencias/), uma pasta por dia.
- **Como repetir:** seção 5.

> **Estado em 2026-12-07 (noite).** A placa do tracker é a de serial `…25354e45004f400e47d6…` (COM12).
> O **modo bancada** foi compilado, gravado nela e verificado (seção 3): T05 a T11a passaram.
>
> **A fiação de potência estava perigosa:** o +12 V estava no NC do relé LIGA (T12, DV-18). Foi
> corrigida e provada segura com o multímetro (T13 e T14) e com 12 V (T15 e T16). O desenho montado está
> no [rele.md](rele.md) §5.1. O bloqueio da bateria da seção 1.5 está cumprido.
>
> **Etapa 1 (motor e relés) concluída com o T17:** o motor gira nos dois sentidos em pulsos curtos
> (o A é horário), com tempos medidos no pino e o corte pelo Enter. **Próximo:** a etapa 2 (T18), com o
> potenciômetro acoplado ao eixo da placa. ⛔ Com o motor e os 12 V ligados, só pulsos; nunca os comandos
> de segurar.
>
> A bateria foi conectada antes do T14, contra o bloqueio. Nenhum comando de relé foi dado enquanto os
> 12 V chegavam aos bornes: os fios da saída da controladora foram soltos antes do T11a.

---

## 1. 2026-12-07: v1 gravada pelo west

### 1.1 Montagem

| Item | Estado |
|---|---|
| Placa | FRDM-KL25Z no USB do computador. Probe DAPLink (CMSIS-DAP) `0200000026284e450028900666a40029cca1000097969900` (a outra FRDM-KL25Z do laboratório começa igual: compare o trecho `…0028…`), drive `DAPLINK`, serial COM8 |
| Firmware | v1 de `src/main.c`, Zephyr 4.5.0, `CALIBRACAO_MEDIDA = 0` (modo calibração), recibo **azul**. Código do commit `7fe4e55`, mais a migração para o west (em stage, sem commit) e a troca da cor do recibo |
| Módulos de relés, bateria e motor | ⚠️ **não informado.** O roteiro pede a placa sozinha no USB nesta etapa. Os resultados abaixo não dependem disso, porque os pinos foram medidos na MCU |
| Potenciômetro | sem nada ligado ao A4 (T09) |

### 1.2 Resultados

| ID | O que prova | Critério | Resultado | Evidência |
|---|---|---|---|---|
| T01 | placa e porta certas | 1 probe; porta serial da DAPLink | ✅ 1 probe CMSIS-DAP, reconhecido como FRDM-KL25Z. COM8 = USB `0D28:0204` (COM4 a COM7 são Bluetooth) | terminal |
| T02 | ⭐ **trava:** gravar não muda o estado de nenhum relé | PTD2, PTD3 e PTD4 sem saída em 0 V com o firmware anterior | ✅ firmware anterior = **blinky**. Os três pinos desabilitados (alta impedância) nas 300 amostras de 3 s | [T02](evidencias/2026-12-07/T02_linha_de_base.txt) |
| T03 | build limpo | código de saída 0; pinos certos no devicetree | ✅ 46 s. FLASH 20 584 B (15,7 %), RAM 4 208 B (25,7 %). Só o aviso RWX do linker. `liga-gpios` = PTD4 e `sentido-gpios` = PTD2, os dois `ACTIVE_LOW` | [T03](evidencias/2026-12-07/T03_build.txt) |
| T04 | gravação | `west flash` com código de saída 0 | ✅ 19 s, pelo LinkServer | [T04](evidencias/2026-12-07/T04_flash.txt) |
| T05 | a flash tem o que foi compilado | flash lida de volta = `zephyr.bin`, byte a byte | ✅ 20 584 bytes iguais. SHA-256 `d2c8cb87…78beeb8b` nos dois | [resumo](evidencias/2026-12-07/boot/resumo_boot.txt) |
| T06 | boot e modo calibração | cabeçalho; `MODO CALIBRACAO`; uma linha a cada ~250 ms; nenhuma `FALHA` | ✅ cabeçalho em 52 ms, modo calibração em 2,05 s. 74 linhas em 18 s, período mediano de 265 ms. Nenhuma falha | [serial](evidencias/2026-12-07/boot/serial_boot.txt) |
| T07 | ⭐ **relés soltos o tempo todo**, boot incluído | LIGA e SENTIDO nunca em 0 V; em 3,3 V depois de configurados | ✅ nenhuma das 1 978 amostras em 0 V. Em 3,3 V desde 16 ms após o boot até o fim (20 s) | [pinos](evidencias/2026-12-07/boot/pinos_boot.txt) |
| T08 | recibo de gravação e LED | cor do recibo por ~2 s, depois amarelo até o fim | ✅ azul por 2,005 s, depois amarelo | [pinos](evidencias/2026-12-07/boot/pinos_boot.txt) |
| T09 | potenciômetro ligado e estável | `ruido` mediano ≤ 10 contagens; nunca colado no trilho | ❌ `ruido` mediano de 326,5 e máximo de 616: **o A4 está flutuando** | [serial](evidencias/2026-12-07/boot/serial_boot.txt) |

### 1.3 Como ler cada resultado

- **T02, por que existe.** Gravar reseta a MCU, e no reset os pinos voltam a alta impedância: todo relé
  solta. Se o firmware anterior segurasse um relé acionado, a gravação mudaria o estado dele sozinha. O
  código validado faz isso com estes módulos ([duvidas.md](duvidas.md), DV-18). Com o blinky, nenhum
  pino de relé estava em uso.
- **T05 é a prova forte da gravação.** Nenhuma mensagem do gravador prova que a placa foi reprogramada
  (`lib/pisca_led/pisca_led.h`). Ler a flash de volta prova, e o recibo azul confirma a olho.
- **T07, como mede.** A ferramenta reseta a placa com a CPU parada, lê os pinos nesse estado e solta a
  CPU (t = 0). Daí em diante lê `SIM_SCGC5`, `PORTD_PCRn` e `GPIOD` (`PDOR`, `PDIR`, `PDDR`) cerca de
  100 vezes por segundo, por 20 s.
  - **Com a CPU parada no reset:** os três pinos em alta impedância.
  - **Em 3,8 e 5,8 ms:** ainda em alta impedância. **De 15,8 ms em diante:** 3,3 V em todas as 1 976
    amostras restantes. O maior intervalo entre amostras foi de 12,7 ms.
  - **Abaixo de ~10 ms a amostragem não enxerga.** Ali a garantia vem do código, conferido no Zephyr
    4.5.0. Em `include/zephyr/drivers/gpio.h`, as linhas 1166 a 1169 transformam `GPIO_OUTPUT_INACTIVE`
    com `GPIO_ACTIVE_LOW` em "nível inicial alto". Em `drivers/gpio/gpio_mcux.c`, as linhas 95 a 100
    escrevem o dado (`PSOR` = 1) **antes** de transformar o pino em saída (`PDDR`). O pino vai de alta
    impedância direto para 3,3 V, sem passar por 0 V.
  - ⚠️ **O teste vê o pino da MCU, não o relé.** Que 3,3 V deixa o relé solto é a DV-01 (✅ testada à
    mão). Com os módulos ligados, isso se confirma no T10.
- **T08.** Uma amostra isolada "apagado" em 2,011 s vem da medição, não do firmware. A ferramenta lê a
  porta B (vermelho e verde) uns 2 ms antes da porta D (azul), e a troca de azul para amarelo caiu entre
  as duas leituras. Trechos de cor com menos de 50 ms são descartados.
- **T09.** O `ruido` é a maior menos a menor de 5 leituras seguidas (`lib/potenciometro`). Com o
  potenciômetro ligado, o esperado são poucas contagens: o ruído de leitura de ~0,3°
  ([angulo.md](angulo.md) 3.6) dá ~4 contagens na calibração nominal. Centenas de contagens, com o
  ângulo pulando de 44° para 90°, é entrada solta captando ruído. Isso bate com a placa sozinha no USB.
  **Repetir com o potenciômetro ligado.**

### 1.4 Fatos novos

- **Abrir a serial da DAPLink não reseta a placa.** O log tem 5 linhas do firmware antes do reset e
  nenhum cabeçalho nesse trecho. Olhar a serial nunca solta um relé.
- **O pyocd lê os registradores com o firmware rodando** (`connect_mode=attach`), a ~100 amostras por
  segundo, sem parar a CPU. Dá para conferir os pinos dos relés a qualquer hora.

### 1.5 Achados fora dos testes

Vêm da análise da foto da bancada (2026-12-07), não de medição.

- ⛔ **A fiação de potência da foto não segue o [rele.md](rele.md) §5.** Falta o R1 no caminho do −, e
  um relé do módulo de baixo (módulo B, seção 2.1) liga os dois fios do motor entre si. Com a bateria, isso vira curto num dos
  estados dos relés. **Bateria só depois do T14.**
- ⚠️ **A bancada tem dois módulos de 2 relés.** [rele.md](rele.md) §4, DV-10 e
  [circuito.md](circuito.md) item 10 falam em "1 módulo de 1 relé + 1 módulo de 2". Corrigir depois do
  mapeamento com o multímetro (T12).

---

## 2. 2026-12-07: revisão das conexões da bancada

Revisão feita com o usuário, por mensagem. A montagem abaixo é a **informada**, não a medida.

### 2.1 Montagem informada

**Nomes adotados** (do usuário, e iguais aos da análise da foto):
- **módulo A:** o módulo de 2 relés ligado ao **motor**. É o de cima na foto, o par R2/R3 do
  [rele.md](rele.md) §5, sinal SENTIDO.
- **módulo B:** o módulo de 2 relés ligado à **controladora**. É o de baixo, onde fica o R1, sinal
  LIGA.

| Item | Ligação informada | Confere com a v1? |
|---|---|---|
| Potenciômetro | cursor (fio azul) no **PTC2**. Ponta direita, olhando de frente (fio bege), no **3V3**. Ponta esquerda (fio marrom) no **GND**. Valor: informado como 5 kΩ ("5 ohms" na primeira mensagem, corrigido pelo usuário). ⚠️ **Corrigido mais tarde: é de 1 kΩ** (seção 3.4) | ✅ pino e alimentação. Valor: 1 kΩ, fora da faixa do [angulo.md](angulo.md) §2.2, mas pelo lado bom do ADC (seção 3.4). PTC2 = A4 = `ADC0_SE11`, o pino que `lib/potenciometro` lê |
| Módulo A, controle | IN1 no **PTD3** (D12). IN2 solto. VCC e GND num rabicho USB com fusível, ligado à controladora. **O GND do rabicho está ligado ao GND da placa** | ⛔ **não.** A v1 espera IN1 **e** IN2 no **PTD2** (D11). ✅ Com o GND comum, o IN consegue acionar o relé |
| Módulo B | ainda não informado | — |
| Placas | na revisão, a `…0005…` (COM9) estava no USB, sem a v1 (T02b). Depois, o usuário informou que as placas da **COM8** e da **COM10** não são do tracker e não devem ser mexidas. A COM8 é a `…0028…` (T01), onde a v1 foi gravada | ⛔ a placa do tracker ainda não foi identificada, e a v1 verificada não está nela |

### 2.2 Resultados

| ID | O que prova | Critério | Resultado | Evidência |
|---|---|---|---|---|
| T02b | a placa no USB é a da v1 | serial do probe com `…0028900666a40029cca1…` | ❌ é a outra placa: `…0005900666a4001ccca1…`, COM9. Nenhuma linha na serial em 8 s. Todos os pinos de relé e de LED desabilitados (MUX 0), então não é a v1. Nenhum relé acionado | [T02b](evidencias/2026-12-07/T02b_placa_no_usb.txt) |
| T09 (2ª vez) | potenciômetro ligado e estável | `ruido` mediano ≤ 10 | ⏸️ **não rodou**: o firmware desta placa não lê o potenciômetro | — |

### 2.3 O que a revisão levantou

Análise, não medição. Cada item diz o que o resolve.

- ⛔ **Placa.** T03 a T08 valem só para a placa `…0028…`, que segundo o usuário não é a do tracker. A
  placa do tracker precisa passar por estes passos **antes do T10**:
  - ser identificada pelo serial;
  - T02, para saber o que está gravado nela. Se for o código validado, ele aciona todos os relés no boot
    (DV-18);
  - a gravação da v1, a pedido do usuário;
  - T05 a T08.
- ✅ **Valor do potenciômetro:** 5 kΩ, segundo o usuário. ⚠️ Corrigido depois para **1 kΩ** (seção 3.4).
- ⚠️ **Filtro do cursor** ([angulo.md](angulo.md) §2.3): 1 kΩ em série, 100 nF e 1 MΩ para o GND. Não
  faz falta no T09. Faz falta antes de o motor girar perto do cabo.
- ⛔ **PTD3 é o "recuar" do código validado** (DV-18: avançar no PTD2, recuar no PTD3, habilitar no
  PTD4).
  - A v1 não usa o PTD3: ele fica em alta impedância para sempre (T07, 1 978 de 1 978 amostras), e o
    relé ligado nele nunca aciona.
  - No conector, o D12 (PTD3) fica ao lado do D11 (PTD2).
  - Resolve: passar o fio para o **PTD2** (D11).
- ⛔ **IN2 do módulo A solto.** R2 e R3 recebem o mesmo sinal (DV-02). No desenho do [rele.md](rele.md)
  §5, com só o IN1, "SENTIDO acionado" põe o "GND do R1" nos dois fios do motor: o motor freia em vez
  de inverter. Resolve: IN1 e IN2 juntos no **PTD2** (D11).
- ⚠️ **Módulo A alimentado pela controladora, com o GND comum à placa** (informado depois da revisão).
  - ✅ Com o GND comum, o IN consegue acionar o relé.
  - O GND comum liga a placa, e através dela o computador, ao GND da controladora. Isso não causa
    problema enquanto os 12 V ficam fora dos bornes, que é a regra até o T14.
  - ⛔ Nunca ligue o 5 V do rabicho ao 5V da placa: seriam duas fontes brigando.
  - A DV-01 mostrou o relé solto com 3,3 V no IN. Com o VCC vindo da controladora, isso tem de ser
    confirmado no T10.
  - Alimentar a placa e os módulos pela controladora em campo continua em aberto
    ([circuito.md](circuito.md), itens 5 e 8).
- ⛔ **12 V.** O rabicho USB ligado mostra que a controladora está energizada. Se a saída dela chega
  aos bornes do módulo B, a bateria já está num circuito de potência que não passou no T14 (seção
  1.5). Resolve: tirar o fio da saída da controladora antes de qualquer teste de relé.

### 2.4 Etapas propostas pelo usuário (em discussão)

1. Motor e relés.
2. Potenciômetro com o motor.
3. Ângulo solar a partir do horário.

Observações levadas ao usuário:
- **O T09 vem antes da etapa 1.** O potenciômetro sozinho não depende do motor. Sem ele, o motor gira
  às cegas: não há fim de curso (DV-07), e não dá para saber para que lado a placa foi (DV-09).
- **Na etapa 1, o motor gira desacoplado da corrente, em pulsos curtos.** A v1 não sabe pulsar o motor:
  em modo calibração ele nunca liga, e em controle só anda guiado pelo potenciômetro. É preciso um
  comando de teste (código novo e uma gravação) ou o depurador.
- **A etapa 3 depende de decisões em aberto** (DV-22):
  - a orientação do eixo no chão;
  - a latitude e a longitude do local;
  - a fonte de hora depois de uma falta de energia, porque a FRDM-KL25Z não tem relógio com bateria.

  A conta em si dá para testar no computador desde já, contra valores de referência.

---

## 3. 2026-12-07 (noite): modo bancada na placa do tracker

### 3.1 Montagem

| Item | Estado |
|---|---|
| Placa | FRDM-KL25Z, probe `0200000025354e45004f400e47d600212611000097969900`, **COM12**. Era a única DAPLink no USB |
| Firmware | modo bancada (`MODO_BANCADA = 1`, [main.md](main.md) §12), recibo **verde**. `zephyr.bin` com SHA-256 `9dd078d3…1a00c0dc` |
| Fios de controle | informados pelo usuário, não conferidos: módulo A, IN1 e IN2 no PTD2; módulo B, IN1 no PTD4; potenciômetro no PTC2, 3V3 e GND (1 kΩ; antes informado como 5 kΩ); módulos no rabicho USB da controladora, com GND comum à placa |
| ⛔ Bateria de 12 V | **conectada** pelo usuário logo antes da gravação ("acabei de conectar a bateria"). Não se sabe se os 12 V chegam aos bornes do módulo B |

### 3.2 Resultados

| ID | O que prova | Critério | Resultado | Evidência |
|---|---|---|---|---|
| T01b | qual placa é | uma DAPLink fora da COM8 e da COM10 | ✅ só a da COM12 no USB | [T01b a T09c](evidencias/2026-12-07/T01b_a_T09c_tracker.txt) |
| T02c | ⭐ gravar não muda o estado dos relés | nenhum pino de relé em 0 V | ✅ firmware anterior desconhecido, mudo na serial, todos os pinos desabilitados | idem |
| T03c | o modo bancada compila | saída 0; nenhum aviso além do RWX | ✅ 81 s. FLASH 26 084 B (19,9 %), RAM 5 448 B (33,3 %). Pinos e Kconfig conferidos no build | idem |
| T04c | gravação, com OK do usuário para esta placa | saída 0; o probe certo | ✅ 9 s, LinkServer, probe `…47d6…` | idem |
| T05 | a flash tem o que foi compilado | flash = `zephyr.bin`, byte a byte | ✅ 26 084 bytes iguais | [resumo](evidencias/2026-12-07/tracker_boot/resumo_boot.txt) |
| T06 | boot no modo bancada | cabeçalho, `MODO BANCADA` e `pronto`; nenhuma `FALHA` | ✅ 0,05 s, 2,05 s e 2,11 s. Nenhuma falha | [serial](evidencias/2026-12-07/tracker_boot/serial_boot.txt) |
| T07 | ⭐ relés soltos o tempo todo, boot incluído | LIGA e SENTIDO nunca em 0 V | ✅ nenhuma das 1 974 amostras em 0 V. 3,3 V desde 16 ms | [pinos](evidencias/2026-12-07/tracker_boot/pinos_boot.txt) |
| T08 | recibo e LED | verde ~2 s, depois amarelo | ✅ verde por 1,995 s, depois amarelo | idem |
| T09c | potenciômetro estável, e a serial recebe comando | `ver` responde; `ruido` mediano ≤ 10; nenhum trilho; Enter interrompe | ✅ 32 linhas, `ruido` mediano 3 (máx. 13), N de 1909 a 1913. "Parou de ler." e "pronto" depois do Enter | [T01b a T09c](evidencias/2026-12-07/T01b_a_T09c_tracker.txt) |
| T09d | N anda sem saltos de ponta a ponta | N chega perto de 0 e de 4095; nenhum pico isolado > 200 contagens | ❌ **1ª tentativa reprovada:** N ficou entre 1910 e 1912 nos 30 s. O giro provavelmente caiu fora da janela de leitura, porque a instrução de quando girar saiu confusa. Repetir com o giro **antes** e **durante** toda a leitura. **2ª tentativa:** ✅ amplitude, com N de 1 a 4093. ✅ Detecção de trilho: 66 leituras marcadas, todas com N ≤ 7 ou ≥ 4090. ⚠️ "Sem saltos" inconclusivo pelo método: a 4 leituras/s com giro à mão, os saltos de até 1031 contagens são movimento. O único "pico" é uma ida e volta de duas leituras, e nenhuma leitura tem o ruído de cursor solto (máx. 38). Fica para o T18, a cada 10 ms | [tentativa 1](evidencias/2026-12-07/T09d_varredura_tentativa1.txt), [tentativa 2](evidencias/2026-12-07/T09d_varredura_tentativa2.txt) |
| T10 | com os módulos ligados, nenhum relé aciona | nenhum LED de canal aceso; nenhum clique no reset | ✅ em parte: o usuário viu "nenhum led de rele acendeu", com os pinos em 3,3 V (T07). O clique no reset não foi informado. A controladora mede 12,5 V | relato do usuário |
| T10b | 12 V fora dos bornes antes de acionar relés | 0 V entre o vermelho e o preto, no módulo B | ✅ **medido depois do T12**, com a bateria ligada na controladora: 0 V entre os bornes 1 e 3 do módulo B, e 0 V entre o borne 1 do módulo B e o borne 2 do relé da direita do módulo A. Até essa medição (T11a e T12), a garantia era só a desconexão física dos fios na controladora. Medição lateral: o VCC dos módulos, que vem do rabicho USB, deu **"em torno de 6 V"**, alto para um USB de 5 V; valor exato pendente | [T10b](evidencias/2026-12-07/T10b_tensao_nos_bornes.txt) |
| T11a | ⭐ cada comando aciona o pino certo, pelo tempo certo, na ordem segura | `liga`: só PTD4 ~3 s. `sentido`: só PTD2 ~3 s. `tudo`: os dois, com SENTIDO antes de R1 e R1 soltando antes de SENTIDO. Recusa antes do `sem12v`. Enter solta. Tudo solto no fim | ✅ `bancada.py reles`: 2 499 amostras a 100 Hz, nenhuma em dúvida. Recusa: nenhum pino mexeu. `liga`: PTD4 3,000 s. `sentido`: PTD2 3,042 s. `tudo`: SENTIDO em 14,027 s e R1 em 14,047 s; R1 solta em 17,037 s e SENTIDO em 17,057 s, os 20 ms de `RELE_TEMPO_COMUTACAO_MS`. `liga 10` cortado pelo Enter em 1,99 s. PTD3 sempre em alta impedância | [T11a](evidencias/2026-12-07/T11a_reles/resumo_reles.txt), [serial](evidencias/2026-12-07/T11a_reles/serial_reles.txt), [pinos](evidencias/2026-12-07/T11a_reles/pinos_reles.txt) |
| T11 | cada relé obedece ao seu pino | `liga`: só o relé do IN1 do módulo B. `sentido`: os dois do módulo A. `tudo`: os três. Recusa: nenhum clique | ✅ o usuário confirmou que "os relés clicaram, de fato". No T12, o COM–NO do módulo B fechou com `liga`, e os do módulo A com `sentido` | relato do usuário; [T12](evidencias/2026-12-07/T12_mapeamento_reles.txt) |
| T12 | NC, COM e NO de cada relé, e para onde vai cada fio | em cada relé, um par apita solto e outro acionado, com um borne em comum | ✅ **mapeado:** NC = 1, COM = 2, NO = 3 nos três relés. ⛔ **Veredito de segurança: perigoso.** O +12 V está no **NC** do relé do módulo B (LIGA), e o GND no NO. Com a placa desligada, em reset ou ociosa (tudo solto), o motor recebe 12 V e **gira**. Com `sentido` sozinho, ele gira ao contrário, ou dá **curto direto**, se o borne 3 do relé da direita do módulo A for mesmo para o fio azul do motor (a tabela diz azul; as cores sugerem vermelho). É o caso da DV-18 | [T12](evidencias/2026-12-07/T12_mapeamento_reles.txt) |
| T12b | o borne 3 (NO) do relé da direita do módulo A vai para qual fio do motor | em Ω, com o motor ligado: borne 1 × borne 3 ≈ as pontas = mesmo fio; maior (bobina) = fios diferentes | ✅ **Fios diferentes.** Com o motor desconectado, borne 1 × borne 3 deu **0,5 MΩ** (aberto). O 0,2 Ω com o motor ligado passava pela bobina dele, então a conclusão "mesmo fio" da 2ª tentativa estava errada, e o curto direto da leitura 1 não existe. A 1ª tentativa, por continuidade, foi inválida (o controle não apitou). ⚠️ Fica estranho: o motor somou ~0 Ω (esperado de 0,5 a 2 Ω), então falta medir o motor sozinho. ⚠️ **GND:** o borne 2 do relé da direita (módulo A) × o preto do módulo B deu **de 1 a 4 Ω, oscilando**. Estão ligados, mas com contato ruim, ou a ponta estava mal encostada; repetir. Essa emenda está no caminho da corrente do motor | [T12b](evidencias/2026-12-07/T12b_borne1_borne3_rele_direita.txt) |
| T12c | o módulo A é um inversor correto; o motor; a emenda do GND | (a) NO da direita × NC da esquerda ~0,2 Ω; (b) NC da direita × NO da esquerda ~0,2 Ω; (c) motor de 0,5 a 2 Ω; (d) GND ~0,2 Ω | ✅ as quatro como esperado, segundo o relato. O usuário não informou os números. O motor é **de vidro, com 2 fios** ("para-brisa" foi engano de escrita). **O único erro está no módulo B:** o +12 V no NC. Correção: o +12 V vai para o NO (borne 3), e o NC (borne 1) fica vazio. ⚠️ Fica uma inconsistência: com o motor ligado, o T12b deu 0,2 Ω, quando o esperado era de 0,7 a 2,2 Ω. Os T14 e T15 medem isso direto | [T12c](evidencias/2026-12-07/T12c_confirmacao_modulo_A.txt) |
| — | correção do módulo B | o +12 V no NO (borne 3); o NC vazio; o negativo fora do módulo B, isolado | ✅ feita pelo usuário: "coloquei o positivo da bateria no nf do relé do módulo 2, e deixei o negativo fora e encapado". O "nf" foi só o nome: a posição foi conferida no T13 | [T13 a T15](evidencias/2026-12-07/T13_a_T15_correcao_modulo_B.txt) |
| T13 | o + só chega ao COM do LIGA com o relé acionado | sem comando: P+ × COM do B = OL; com `liga 30`: ~0,2 Ω | ✅ sem comando: **11 MΩ** (aberto), então o + está no NO. ✅ Com `liga 30`: passou, segundo o relato ("todos os testes deram certo", sem os números) | idem |
| T14 | ⛔ nenhum estado liga o + no GND | P+ × P− em OL sem comando, com `liga 30`, `sentido 30` e `tudo 30` | ✅ **OL nos quatro estados**, segundo o relato, sem os números. Antes: 0 V entre P+ e P−. O GND do módulo A ficou intacto (~0,2 Ω). **A fiação pode receber os 12 V, ainda sem o motor (T16)** | [T13 a T15](evidencias/2026-12-07/T13_a_T15_correcao_modulo_B.txt) |
| T15 | o inversor inverte | `liga 30`: P+ × V e P− × Z ~0,2 Ω; `tudo 30`: P+ × Z e P− × V ~0,2 Ω | ✅ **resolvido com tensão no T16:** o sinal de V × Z inverte entre `liga` e `tudo`. Em Ω, não foi confirmado | [T13 a T16](evidencias/2026-12-07/T13_a_T15_correcao_modulo_B.txt) |
| T16 | primeira energização, sem o motor | fusível de até 10 A no +; os fios na saída de carga da controladora. Em V⎓: P+ × P− ~12,5 V; V × Z = 0 V sem comando e com `sentido 5`, ~+12 V com `liga 5`, ~−12 V com `tudo 5`; nada esquenta | ✅ os cinco passos, segundo o relato ("todos os testes bem sucedidos"), sem os números. **A regra "relé solto = motor sem energia" vale com 12 V de verdade.** O bloqueio da seção 1.5 está cumprido | idem |
| T17 | **etapa 1:** o motor gira nos dois sentidos, desacoplado | `pulso a/b` de 200, 500 e 1000 ms, mais um corte por Enter. ⛔ Com o motor e 12 V, nunca segurar. Roteiro: `bancada.py pulsos --motor-desacoplado` | ⏸️ **1ª tentativa: os cinco pulsos foram recusados**, com "leitura do potenciômetro inválida (−34)": N = 4095, colado no trilho. Nenhum relé acionou nas 1 799 amostras. **Isso prova uma proteção:** sem leitura confiável, o motor não parte. Repetir com o potenciômetro no meio do curso. **2ª tentativa: os pulsos não foram mandados.** Com o eixo no meio, segundo o usuário, N ficou em **4095** nas 8 leituras. O cursor está em 3,3 V em qualquer posição: o GND do potenciômetro soltou, ou o cursor encostou no 3V3. Provavelmente aconteceu ao mexer nos fios do motor | [tentativa 1](evidencias/2026-12-07/T17_tentativa1_recusados/serial_pulsos.txt), [tentativa 2](evidencias/2026-12-07/T17_tentativa2_potenciometro.txt) |
| T17 (3ª tentativa) | a placa comanda os pulsos certos, e o motor gira nos dois sentidos | por pulso: o relato do firmware ≈ o pedido; LIGA (PTD4) fechado pelo tempo pedido; no B, SENTIDO antes de LIGA e depois dele; o pulso de 1 s cortado pelo Enter; tudo solto no fim. A olho: gira e inverte, nada esquenta, o fusível inteiro | ✅ **placa:** 1 797 amostras a 100 Hz. A200: 200 ms (pino 0,19 s). B200: 200 ms (0,19 s), SENTIDO de 4,021 a 4,251 s e LIGA de 4,041 a 4,231 s. A500: 500 ms (0,49 s). B500: 501 ms (0,49 s), na ordem segura. A1000: **577 ms, parou por Enter** (0,56 s). N de 1150 a 1152, parado: o motor está desacoplado, e o motor girando não derrubou a leitura do potenciômetro. ✅ **A olho** (relato do usuário: "girou nos dois sentidos, a gira horário, fusível ok"): o motor gira nos dois sentidos. **O sentido A é horário**, sem a vista informada (presumivelmente olhando o eixo de frente). O fusível ficou inteiro. Não foram relatados a diferença entre 200 e 500 ms nem o corte do pulso de 1 s; o corte está provado no pino. **A etapa 1 está concluída.** **Repetição, a pedido do usuário ("faz denovo"):** os mesmos números (0,19, 0,191, 0,49 e 0,49 s; Enter em 577 ms; 1 800 amostras, nenhuma em dúvida), então a placa é reproduzível | [resumo](evidencias/2026-12-07/T17_pulsos/resumo_pulsos.txt), [serial](evidencias/2026-12-07/T17_pulsos/serial_pulsos.txt), [pinos](evidencias/2026-12-07/T17_pulsos/pinos_pulsos.txt), [repetição](evidencias/2026-12-07/T17_pulsos_repeticao/resumo_pulsos.txt) |
| T10c | com a placa desligada, os relés ficam soltos, mesmo com os módulos alimentados pela controladora | nenhum LED de relé aceso, nem fraco | ✅ "nenhum relé acendeu", com a Freedom desplugada. A hipótese de vazamento pela entrada IN não se confirmou com estes módulos. Observado a olho, não medido em corrente | [T10c e T09f](evidencias/2026-12-07/T10c_T09f_placa_desligada_e_potenciometro.txt) |
| T09f | o potenciômetro, religado, lê longe das pontas | N entre 200 e 3900; `ruido` mediano ≤ 10 | ✅ **N = 1151**, `ruido` mediano de 2,5. O usuário recolocou os três fios (azul no PTC2, marrom no GND, bege no 3V3). A leitura presa em 4095 era ligação. A 1ª leitura chegou embaralhada logo depois de a placa ser religada; a ferramenta agora espera 0,5 s e manda um Enter de limpeza | idem |

### 3.3 Como ler

- **A leitura de comandos por interrupção funcionou de primeira.** O `ver` chegou, e o Enter o interrompeu
  em menos de 250 ms. É a mesma via que corta um pulso. **O corte de um pulso não foi testado:** nenhum
  comando que aciona relé foi dado.
- **O "angulo = 140,0" não significa nada:** é a calibração nominal. Só N vale: 1911 ± 2.
- **Nenhum teste viu os relés,** só os pinos. Com a bateria ligada e a fiação de potência sem conferir,
  não dei nenhum comando de relé.

### 3.4 O potenciômetro é de 1 kΩ (descoberto no T17)

O usuário descobriu que o potenciômetro montado é de **1 kΩ**, e não de 5 kΩ. Tem um de 20 kΩ, mas a troca é
difícil. **Decisão recomendada: manter o de 1 kΩ.**
- **Consumo:** 3,3 V / 1 kΩ = 3,3 mA e 11 mW. A placa fornece fácil, e o potenciômetro não esquenta.
- **ADC:** a impedância no pior ponto (cursor no meio) é R/4 = **250 Ω**, melhor que os 1,25 kΩ de um de
  5 kΩ. O de 20 kΩ daria 5 kΩ, acima do que o [angulo.md](angulo.md) §2.2 recomenda.
- **Já testado com ele:** T09c, com `ruido` de 3 contagens, e T09d, com a varredura de 1 a 4093.
- Fica fora da faixa "boa" do angulo.md (5 a 10 kΩ), mas pelo lado bom: a preocupação lá era resistência
  alta demais.
- ⚠️ **O valor não explica a leitura travada em 4095 do T17:** um potenciômetro de 1 kΩ também vai de 0 a
  3,3 V. A ligação está sendo investigada com o multímetro.

---

## 4. Próximos testes (pendentes)

Nesta ordem: cada um depende do anterior. **Do T09 ao T15, nada de 12 V.**

O firmware dos testes T09 a T18 é o modo bancada ([main.md](main.md) §12). ✅ Ele já está gravado e
verificado na placa do tracker (seção 3): T03c, T02c, T04c e T05 a T08. Placa: `--uid
0200000025354e45004f400e47d600212611000097969900 --porta COM12`.

| ID | O que prova | Montagem e quem faz | Critério |
|---|---|---|---|
| T09 (varredura) | potenciômetro ligado e estável. ✅ Estabilidade passou no T09c (seção 3); falta a varredura | **na placa do tracker, com o firmware verificado nela** (seção 2.3). Pontas em **3V3** e GND, cursor no A4 = PTC2 (⛔ nunca 5 V). Você liga e gira; `bancada.py estado --enviar ver` manda o comando `ver` e lê a serial, sem reset | `ruido` mediano ≤ 10. De ponta a ponta, N anda sem saltos ([main.md](main.md) §10, passo 2) |
| T10 | com os módulos ligados, nenhum relé aciona | na placa do tracker, com a v1 verificada. VCC e GND dos dois módulos no 5V e GND da placa, **ou** no rabicho da controladora com o GND dele ligado ao da placa. Nunca os dois 5 V juntos (seção 2.3). Módulo A: IN1 **e** IN2 no **PTD2** (SENTIDO). Módulo B: IN1 no **PTD4** (LIGA), IN2 solto. ⚠️ O PTD4 é o D2, no conector **J1**. Ele não fica no J2, onde estão os outros PTD (PTD0, PTD1, PTD2, PTD3, PTD5). Não confundir com o PTD0, que a v1 não usa | nenhum LED de canal aceso, nem fraco. Nenhum clique ao apertar reset. `bancada.py boot` passa |
| T11a | cada comando põe o pino certo em 0 V | ✅ **feito** (seção 3). Sem 12 V: `bancada.py reles --sem-12v` manda o roteiro pela serial e amostra os pinos ao mesmo tempo | `liga`: só o PTD4 em 0 V. `sentido`: só o PTD2. `tudo`: os dois. Depois do tempo ou do Enter, os dois em 3,3 V |
| T11 | cada relé aciona pelo seu pino | sem bateria. Pelo modo bancada: `sem12v`, `liga 1` e `sentido 1`, com você olhando | LIGA: só o relé do IN1 do módulo B clica. SENTIDO: os dois do módulo A clicam juntos. Ao fim, todos soltam |
| T11b | o pino aguenta as duas entradas do SENTIDO (DV-02) | multímetro em mA entre um IN e o GND | ≤ 2,5 mA por entrada (as duas ≤ 5 mA). Acima disso, transistor no SENTIDO |
| T12 | NC, COM e NO de cada relé | tudo fora do 12 V, multímetro em continuidade ([rele.md](rele.md) §6). Acionado: `liga 30` ou `sentido 30` | tabela preenchida: COM–NC apita solto e COM–NO apita acionado |
| T13 | ⛔ R1 no NO (DV-18) | entre o fio que vai ao − da bateria (COM do R1) e a emenda verde. Acionado: `liga 30` | **não** apita com o R1 solto; apita com ele acionado |
| T14 | ⛔ nenhum curto em nenhum estado | emenda vermelha (+12 V) × fio do −, nas 4 combinações: nenhum comando, `liga 30`, `sentido 30` e `tudo 30` | nunca apita |
| T15 | o inversor inverte | sem o motor. Acionado: `sentido 30` | SENTIDO solto: a vermelha apita com M1 e a verde com M2. Acionado: os pares trocam. Vermelha × verde: nunca |
| T16 | primeira energização, sem o motor | fonte com limite de corrente, ou bateria com fusível perto dela (≤ 10 A, DV-03). Modo bancada, sem nenhum comando | nada acontece: nenhum relé, nenhum aquecimento |
| T17 | **etapa 1:** o motor gira nos dois sentidos | motor **desacoplado** da corrente; 12 V como no T16. `pulso a 200` e `pulso b 200`, depois até 1000. ⛔ Com 12 V, nunca os comandos de segurar | gira nos dois sentidos; para no fim do tempo e com o Enter; "R1 fechado por" perto do pedido; nenhum relé fica preso |
| T18 | **etapa 2:** potenciômetro e motor juntos | potenciômetro acoplado ao eixo e placa longe das pontas do curso. `pulso a 100` e `pulso b 100`, aumentando aos poucos | N anda num sentido com A e no outro com B. Anotar o sentido que faz N subir (DV-09), as contagens por ms (DV-11) e o "sozinho" (DV-17) |
| T19+ | o laço fechado | `MODO_BANCADA = 0`, depois [main.md](main.md) §10, passos 3 a 6 | calibração (DV-19); partida sem o motor dá `FALHA: motor ligado sem mover a placa`; partida com o motor (DV-09); inércia (DV-17) |

---

## 5. Como repetir os testes automáticos

Na raiz do repositório, com o Python do venv do MCUXpresso (ele já tem pyocd e pyserial):

```powershell
$py = "$env:USERPROFILE\.mcuxpressotools\.mcux-venv-3.12\Scripts\python.exe"
& $py tools\bancada.py --porta COMx estado                   # T02: linha de base, sem reset
& $py tools\bancada.py --porta COMx estado --enviar ver      # T09 no modo bancada
& $py tools\bancada.py --porta COMx reles --sem-12v --saida mega_context\evidencias\AAAA-MM-DD\T11a_reles   # T11a, SO sem 12 V
& $py tools\bancada.py --porta COMx boot --bin build\zephyr\zephyr.bin --saida mega_context\evidencias\AAAA-MM-DD\boot
```

- ⚠️ **Confira antes qual placa é** (T02b): `python -m pyocd list` mostra o serial do probe. Passe
  `--uid <serial>` e a `--porta` da placa do tracker. Sem `--uid`, a ferramenta pega o primeiro probe.
- O `--enviar` só aceita `ver`, `estado` e `ajuda`, comandos que não acionam relé.

- O `boot` reseta a placa, mas antes passa pela mesma trava do T02. Se houver relé acionado, ele para e
  pede `--forcar`, que só se usa com a bateria desligada.
- Código de saída 0 = T05 a T08 aprovados. O T09 depende da bancada e não entra no código de saída.
- Feche o monitor serial antes de rodar o `boot` ou o `--enviar`: só um programa por vez abre a porta.
  O `estado` sem `--escutar` usa só o depurador e convive com o monitor aberto.
