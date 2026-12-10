# Lógica do firmware v1: eixo vertical por potenciômetro e relés

Explica **o que o código faz e por que ele funciona assim**. As decisões, com as alternativas
descartadas, estão em [main_adr.md](main_adr.md); o que ainda falta saber, em [duvidas.md](duvidas.md).

⭐ **Em uma frase:** o potenciômetro mede o ângulo da placa; se ele estiver a mais de 1° do alvo, o
firmware liga o motor na direção certa, lê o ângulo a cada 10 ms e desliga o motor quando a placa
chega ao alvo. Qualquer coisa estranha desliga o motor e trava até o reset.

---

## 1. Arquivos

| Arquivo | Papel |
|---|---|
| `src/main.c` | o boot e os **parâmetros da montagem**; escolhe o modo (`MODO_BANCADA`) |
| `src/bancada.c` | o **modo bancada**: relés e pulsos no motor por comando na serial (seção 12) |
| `src/tracker.c` | o **modo tracker**: pede a hora e acompanha o sol sozinho (seção 13) |
| `lib/controle/controle.c` | as decisões do laço fechado, as proteções (seções 4 e 5) e a vigia com o motor desligado (T-C3), em C puro |
| `lib/controle/gira.c` | a decisão do comando `gira` do modo bancada: faixa de ±5° e correção, em C puro |
| `lib/relogio/relogio.c` | data e hora contadas por software, em C puro |
| `lib/terminal/texto.c` + `lib/terminal/terminal.c` | a linha digitada na serial: os pedaços (C puro) e a leitura por interrupção |
| `src/falha.c` | desliga o motor e trava em falha até o reset |
| `lib/angulo_solar/` | o ângulo-alvo do sol para o eixo norte-sul ([angulo.md](angulo.md)) |
| `tests/host/` | os testes no PC dos arquivos em C puro: `bash tests/host/rodar.sh` (WSL) |
| `lib/motor_rele/` | os relés: a **ordem segura** de ligar, inverter e desligar ([circuito.md](circuito.md) 3.1) |
| `lib/potenciometro/` | a leitura: mediana de 5 amostras do ADC, ruído e conversão N → ângulo ([angulo.md](angulo.md) 3) |
| `lib/pisca_led/` | o LED RGB da placa, usado como indicador de estado |
| `boards/frdm_kl25z.overlay` | os **pinos** dos relés e a **polaridade** (ativa em nível baixo) |
| `CMakeLists.txt` + `prj.conf` | build com west: o que compila e as opções do Zephyr (seção 10) |

Entram no build sete bibliotecas: `motor_rele`, `pisca_led`, `potenciometro`, `angulo_solar`,
`controle`, `relogio` e `terminal`. O `CMakeLists.txt` lista as bibliotecas uma a uma, e biblioteca nova
só compila depois de entrar nele. As outras pastas de `lib/` são legado do protótipo (DV-21). A
`lib/angulo_solar` se chamava `lib/angulo_incidência_solar` até 2026-12-08; foi renomeada com o OK do
usuário ao entrar no build. `controle`, `relogio` e `terminal` estavam em `src/` até 2026-12-10, quando
viraram bibliotecas (T-R1): em `src/` ficou só o aplicativo (`main`, `bancada`, `tracker` e `falha`).

---

## 2. Ligações na FRDM-KL25Z

| Sinal | Pino | Conector | Vai para |
|---|---|---|---|
| Cursor do potenciômetro | **PTC2** (ADC0_SE11) | A4 | as pontas do potenciômetro em **3V3** e **GND** |
| **LIGA** | **PTD4** | D2 | entrada IN do relé **R1** |
| **SENTIDO** | **PTD2** | D11 | entradas IN de **R2 e R3** (o mesmo sinal) |
| GND | GND | — | GND do módulo de relés |

⛔ **Nunca 5 V no potenciômetro**: o pino do ADC aguenta no máximo 3,3 V.

O módulo de relés **liga quando a entrada IN recebe GND** ([circuito.md](circuito.md) §4, item 1). Por
isso o overlay declara os dois pinos como `GPIO_ACTIVE_LOW`: o código escreve 1 para "relé ligado" e o
Zephyr põe 0 V no pino. Nenhuma outra parte do código precisa saber da polaridade.

---

## 3. O boot

1. **Relés primeiro.** `motor_rele_inicializar()` configura LIGA e SENTIDO como saídas **desligadas**.
   Antes disso os pinos estão desabilitados (alta impedância), e a entrada do módulo fica sem GND:
   relé solto também. Não existe instante em que o motor liga sozinho.
2. Imprime o cabeçalho na serial (115200 baud).
3. **Recibo de gravação:** acende `COR_DESTA_GRAVACAO` (de `lib/pisca_led/pisca_led.h`) por 2 s. Se a
   cor não mudar depois de gravar, o upload não chegou à placa.
4. Inicializa o potenciômetro com a calibração do `main.c`.
5. **Se `MODO_BANCADA` for 1, entra no modo bancada e nunca sai** (seção 12). O motor só liga por
   comando digitado.
6. **Se `CALIBRACAO_MEDIDA` for 0, entra no modo calibração e nunca sai** (seção 6). O motor não liga.
7. Limita o alvo ao curso permitido (`CLAMP`), imprime curso, alvo e limiar, e entra no laço.

> ⚠️ **Desde 2026-12-08** o boot para no passo 5: com `MODO_BANCADA = 0`, entra no **modo tracker**
> (seção 13). Ele pede a hora e, sem calibração medida, fica com o motor travado no lugar do antigo modo
> calibração. Os passos 6 e 7 são da v1.

Se o passo 1 ou o 4 falhar, o firmware vai direto para **falha** (seção 5).

---

## 4. O laço de controle

> ⭐ **Desde 2026-12-08 (modo tracker, seção 13):** as decisões deste laço estão em `lib/controle/controle.c` (C
> puro, testado no PC no T-C1) e o laço roda em `src/tracker.c`. O alvo vem do sol, o motor parte com
> erro acima de **3,0°** (era 1,0°) e há uma proteção nova: passar de ±90° girando para fora é falha. O
> resto desta seção continua valendo.

Uma única thread, um laço. A cada volta: lê o potenciômetro, decide, imprime a cada 250 ms, dorme.

```
                 erro > 1,0°  E  já passaram 5 s do último movimento
       ┌────────┐ ─────────────────────────────────────────────────► ┌─────────┐
       │ PARADO │                                                    │ MOVENDO │
       │ verde  │ ◄───────────────────────────────────────────────── │  azul   │
       └────────┘          chegou ao alvo (falta ≤ 0)                └─────────┘
            │                                                             │
            │  leitura inválida                    sentido errado,        │
            │                                      sem movimento,         │
            ▼                                      tempo máximo,          ▼
                         ┌───────────────────────  leitura inválida  ─────┘
                         │  FALHA  (vermelho)
                         │  motor desligado, trava até o reset
                         └───────────────────────
```

### 4.1 PARADO: decidir se liga

- `erro = alvo − ângulo`.
- Liga o motor só se **|erro| > `LIMIAR_PARTIDA_D10`** (1,0°) **e** já passaram
  **`INTERVALO_MOVIMENTOS_MS`** (5 s) desde o fim do último movimento.
- A direção sai do sinal do erro: erro positivo → precisa **aumentar** o ângulo (`dir = +1`).
- `sentido_para(dir)` traduz "aumentar/diminuir" para o estado do sinal SENTIDO, usando
  `SENTIDO_AUMENTA`. É o único lugar do código que sabe qual sentido do motor sobe a placa.
- Leitura a cada **250 ms**.

### 4.2 MOVENDO: decidir se desliga

Duas contas, as duas já multiplicadas pela direção para valerem nos dois sentidos:

| Conta | Significa | Positiva quer dizer |
|---|---|---|
| `falta = (alvo − ângulo) × dir` | quanto falta para o alvo | ainda não chegou |
| `andou = (ângulo − ângulo_inicial) × dir` | quanto a placa andou desde que o motor ligou | andou no sentido certo |

- **`falta ≤ ANTECIPACAO_D10` (0)** → desliga: a placa chegou ao alvo ou passou dele. Volta a PARADO.
- Senão, confere as proteções (seção 5).
- Leitura a cada **10 ms**: a 24 °/s (velocidade estimada, [angulo.md](angulo.md) §0) são 0,24° entre
  leituras.

### 4.3 Por que não oscila: a histerese

O motor **para no alvo** mas só **religa a mais de 1° dele**. Depois de parar, a placa ainda anda um
pouco (inércia), e esse resto fica dentro da faixa de 1°: não há motivo para religar. Se a placa
passar do alvo **mais** de 1° depois de cortar, ela religa ao contrário 5 s depois, e pode ficar
indo e voltando a cada 5 s. O remédio é parar antes, aumentando `ANTECIPACAO_D10`, ou alargar
`LIMIAR_PARTIDA_D10` (DV-17).

⚠️ O esboço original tinha uma zona morta de ±1° lida a cada 250 ms. A 24 °/s a placa anda ~6° entre
duas leituras, atravessa a janela de 2° sem ser vista e fica indo e voltando. É o motivo das duas
mudanças acima ([main_adr.md](main_adr.md), ADR-06 e ADR-07).

---

## 5. Proteções

⭐ **Ainda não há fim de curso por hardware** ([circuito.md](circuito.md) §4, item 7). Até haver, estas
proteções são a única coisa entre um defeito e o motor girando até quebrar algo.

| Proteção | Dispara quando | Pega |
|---|---|---|
| **Leitura inválida** | `pot_ler()` devolve erro, ou N colado num trilho (< 20 ou > 4075) | fio solto, cursor aberto, potenciômetro fora do curso |
| **Sentido errado** | `andou < −1,0°`: a placa foi **ao contrário** do pedido | `SENTIDO_AUMENTA` trocado, potenciômetro montado invertido |
| **Sem movimento** | a cada 1 s, a placa avançou menos de **0,5°** | motor travado, batente, corrente solta, potenciômetro patinando |
| **Tempo máximo** | motor ligado por mais de **30 s** num movimento só | qualquer coisa que as outras não pegaram |

Todas fazem a mesma coisa: `falhar()` desliga o motor, acende o **vermelho** e repete o motivo na
serial a cada 2 s, **para sempre**. Só o reset sai daí. O motor parado é o estado seguro: a rosca
sem-fim segura a placa sem energia. Religar sozinho repetiria o mesmo defeito.

Se nem desligar os relés funcionar, a serial avisa: `CORTE A ALIMENTACAO DO MOTOR`.

---

## 6. Modo calibração

> ⚠️ **Saiu do firmware em 2026-12-08.** Com `CALIBRACAO_MEDIDA = 0`, o modo tracker (seção 13) faz o
> papel dele: motor travado, LED amarelo, e uma linha a cada 5 s com a hora, o sol, N e o ângulo
> nominal. Para ler N a cada 250 ms, use o `ver` do modo bancada. A calibração agora é medida no T18c,
> com a placa no eixo e o inclinômetro do celular, em ângulos R (de −90° a +90°). O texto abaixo é da v1.

Com `CALIBRACAO_MEDIDA = 0` (como está no commit), o firmware **nunca liga o motor**. Ele acende o
**amarelo** e imprime a cada 250 ms:

```
angulo = 57,7 | N= 788 ruido  1
```

É o antigo teste de bancada do potenciômetro, agora dentro do firmware de controle. Serve para o
protocolo da [angulo.md](angulo.md) §8: girar o eixo, conferir que N anda sem saltos e anotar N em
dois ângulos conhecidos.

⭐ O motivo: com a calibração **nominal** (N = 0 → 0°, N = 4095 → 300°), "45°" é uma posição qualquer
do eixo. Mover o motor até ela poderia levar a placa ao batente.

---

## 7. Como os relés são acionados (`lib/motor_rele`)

A regra é a da [circuito.md](circuito.md) 3.1: **só R1 abre ou fecha com corrente passando.** R2 e R3
só trocam com R1 aberto, então nunca fazem arco.

**Ligar** (`motor_rele_ligar(sentido)`):

| Passo | O que faz | Espera |
|---|---|---|
| 1 | já está ligado no mesmo sentido? então não faz nada | — |
| 2 | ligado no outro sentido? desliga primeiro (abaixo) | — |
| 3 | espera o motor parar, contando desde a última vez que R1 abriu | até 300 ms |
| 4 | põe SENTIDO no estado pedido (R1 ainda aberto) | 20 ms |
| 5 | fecha R1: o motor parte | — |

**Desligar** (`motor_rele_desligar()`):

| Passo | O que faz | Espera |
|---|---|---|
| 1 | abre R1: o motor perde energia **aqui** | — |
| 2 | espera R1 abrir de fato | 20 ms |
| 3 | solta SENTIDO (sem corrente, não gasta contato) | — |

Soltar SENTIDO ao parar evita deixar as bobinas de R2 e R3 energizadas por horas com o motor parado.
Se abrir R1 falhar, a função **não** mexe em SENTIDO: inverter com o motor talvez energizado é pior do
que parar com o erro.

Os 20 ms vêm da folha de dados de relé comum (fecha em ≤ 10 ms). Os **300 ms de parada são chute**
(o esboço usava 100 ms) e só pesam numa inversão imediata (DV-16).

---

## 8. LED e serial

| LED | Estado |
|---|---|
| cor do recibo, 2 s | boot (troque `COR_DESTA_GRAVACAO` a cada gravação) |
| amarelo | modo tracker: esperando a hora, motor travado (sem calibração) ou pausa. Modo bancada: esperando comando, relés soltos |
| verde | modo tracker: parado, acompanhando o sol |
| azul | motor girando. Modo bancada: algum relé acionado |
| vermelho | falha: motor desligado até o reset |

Serial em **115200 baud**, uma linha a cada 250 ms:

```
angulo = 43,2 | alvo = 45,0 | N=1912 ruido  2 | girando
>>> chegou ao alvo: motor desligado
FALHA: SENTIDO ERRADO - o angulo andou ao contrario do pedido. Troque SENTIDO_AUMENTA em main.c. Motor desligado: corrija e aperte reset.
```

---

## 9. Parâmetros

> ⚠️ **Mudaram em 2026-12-08, com o modo tracker:**
> - os ângulos são R: de −90° a +90°, 0 = horizontal, + = oeste. A calibração nominal é N 0 → −135° e
>   N 4095 → +135°;
> - `ANGULO_MIN/MAX_D10` e `ALVO_D10` deram lugar a `LIMITE_ALVO_D10` (85°), `LIMITE_FISICO_D10` (90°) e
>   `ESTACIONAR_D10` (0°);
> - `LIMIAR_PARTIDA_D10` passou de 10 para 30 (3°), e a pilha do main de 2048 para 3072 B.
>
> A tabela abaixo é da v1; os valores atuais estão no `src/main.c`.

Todos ficam no topo do `src/main.c`, menos os dois tempos dos relés (`lib/motor_rele/motor_rele.c`).

| Parâmetro | Valor | Unidade | Situação |
|---|---|---|---|
| `MODO_BANCADA` | 1 | — | 1 nas etapas 1 e 2 do plano de testes; 0 para o controle (seção 12) |
| `CALIBRACAO_MEDIDA` | 0 | — | vira 1 depois de calibrar |
| `calibracao` | nominal 0 → 0°, 4095 → 300° | — | **a medir** (DV-19) |
| `ANGULO_MIN_D10` / `ANGULO_MAX_D10` | 0 / 900 | décimos de grau | curso de **bancada**; o da estrutura é desconhecido (DV-12) |
| `ALVO_D10` | 450 | décimos de grau | meio do curso de bancada; vira o alvo solar na v2 |
| `SENTIDO_AUMENTA` | `MOTOR_SENTIDO_A` | — | **a descobrir** ligando (DV-09) |
| `LIMIAR_PARTIDA_D10` | 10 | décimos de grau | do esboço (zona morta de 1°) |
| `ANTECIPACAO_D10` | 0 | décimos de grau | ajustar pela inércia medida (DV-17) |
| `INTERVALO_MOVIMENTOS_MS` | 5000 | ms | escolha da v1 |
| `PERIODO_MOVENDO_MS` / `PARADO` | 10 / 250 | ms | [angulo.md](angulo.md) 3.5 |
| `SENTIDO_ERRADO_D10` | 10 | décimos de grau | acima do ruído de ~0,3° |
| `JANELA_PROGRESSO_MS` / `PROGRESSO_MIN_D10` | 1000 / 5 | ms / décimos | depende da velocidade real (DV-11) |
| `TEMPO_MAX_MOVIMENTO_MS` | 30000 | ms | 120° a 24 °/s levam 5 s: sobra folga |
| `RELE_TEMPO_COMUTACAO_MS` | 20 | ms | folha de dados de relé comum, com folga |
| `MOTOR_TEMPO_PARADA_MS` | 300 | ms | **chute** (DV-16) |

---

## 10. Colocando para rodar

Nesta ordem. Cada passo depende do anterior.

1. **Relé desliga com 3,3 V?** Sem o motor: alimente o módulo, ligue a entrada IN no GND (o relé tem de
   clicar) e depois no 3V3 da placa (o relé tem de soltar e o LED do canal apagar de vez). Se não
   soltar, o firmware não consegue parar o motor (DV-01). **Não siga sem isso.**
2. **Gravar e conferir o modo calibração** (desde 2026-12-08: o modo tracker com o motor travado, seção
   13; N a cada 250 ms, só pelo `ver` do modo bancada). Com `CALIBRACAO_MEDIDA = 0`: o LED fica amarelo e a serial
   mostra N. Gire o potenciômetro de ponta a ponta: N tem de andar sem saltos. Com o módulo de relés
   ligado, **nenhum relé pode ligar**: nesse modo os pinos ficam em 3,3 V, e um relé ligado ou um LED de
   canal aceso fraco é a falha da DV-01.
3. **Calibrar.** Leve a placa a dois ângulos medidos (transferidor ou celular), anote N em cada um e
   preencha `calibracao`. Preencha também `ANGULO_MIN_D10`, `ANGULO_MAX_D10` e `ALVO_D10` com o curso
   real. Ponha `CALIBRACAO_MEDIDA = 1`, troque a cor do recibo e grave.
4. **Primeira partida sem o motor.** Com os fios do motor soltos, leve o eixo para longe do alvo. Os
   relés têm de clicar (LIGA e SENTIDO) e, 1 s depois, aparecer `FALHA: motor ligado sem mover a placa`.
   ⭐ Isso é o esperado: prova que a proteção de "sem movimento" funciona. Aperte reset.
5. **Primeira partida com o motor**, com a mão na alimentação do motor. Se aparecer `SENTIDO ERRADO`,
   troque `SENTIDO_AUMENTA` e grave de novo. Se a placa chegar ao alvo e o LED ficar verde, o laço
   está fechado.
6. **Medir a inércia.** Depois de `chegou ao alvo`, veja quanto o ângulo ainda anda. Se passar de 1°,
   aumente `ANTECIPACAO_D10` (DV-17).

Para compilar e gravar: `west build -b frdm_kl25z` e `west flash`, na raiz do repositório. As
armadilhas do ambiente estão em [CLAUDE.md](CLAUDE.md).

---

## 11. O que a v1 não faz

- **Alvo solar.** O alvo é fixo; o cálculo do ângulo do sol fica para a v2 (DV-22).
- **Fim de curso por hardware.** Precisa de chaves no circuito ([circuito.md](circuito.md) §4, item 7).
- **Acelerômetro.** Só o potenciômetro; a comparação dos dois é o experimento da [angulo.md](angulo.md) §8.
- **Medir corrente** do motor ou detectar travamento por corrente.
- **Velocidade variável.** Relé é liga/desliga, sem PWM.
- **Sair sozinho de uma falha.** Só o reset.

---

## 12. Modo bancada (`src/bancada.c`)

Com `MODO_BANCADA = 1`, o firmware **não roda o controle**. Depois do boot, ele espera comandos digitados
no monitor serial (115200 baud, Enter no fim). Serve às etapas 1 e 2 do plano de testes
([relatorio_bancada.md](relatorio_bancada.md)): conferir os relés com o multímetro e dar pulsos curtos no
motor. A decisão está na ADR-17 ([main_adr.md](main_adr.md)).

⚠️ **Testado em parte** (2026-12-07, placa do tracker, [relatorio_bancada.md](relatorio_bancada.md) §3):
compila, grava, faz o boot com os relés soltos, e o `ver` e o Enter funcionam. No pino (T11a), `sem12v`
e a recusa antes dele, `liga`, `sentido`, `tudo` e o Enter soltando um relé segurado funcionam, e a ordem
SENTIDO → R1 → R1 → SENTIDO foi medida com os 20 ms. **Ainda não testados:** `pulso` e `estado`.

| Comando | O que faz | Limite |
|---|---|---|
| `ajuda` | lista os comandos | — |
| `estado` | R1 aberto ou fechado, e uma leitura do potenciômetro | — |
| `ver` | N e ângulo a cada 250 ms, até um Enter (T09) | — |
| `pulso a [ms]` | motor no sentido A (SENTIDO solto) | 50 a 1000 ms, padrão 200 |
| `pulso b [ms]` | motor no sentido B (SENTIDO acionado) | igual |
| `gira a\|b <graus>` | leva a placa até ±5° do ângulo, saindo no sentido dado, e corrige sozinho se o embalo passar (`lib/controle/gira.c`, T18g) | −85 a +85; até 4 movimentos de até 20 s |
| `tracker` | passa para o modo tracker (seção 13); só vai, não volta: o reset retorna ao modo bancada | — |
| `sem12v` | libera os três comandos abaixo, até o reset | — |
| `liga [s]` | segura só o R1 | 1 a 30 s, padrão 5 |
| `sentido [s]` | segura só R2 e R3, com R1 aberto | igual |
| `tudo [s]` | segura SENTIDO e R1: o motor no sentido B | igual |

⭐ **Um Enter durante qualquer comando solta todos os relés:** em até 10 ms num pulso, 50 ms segurando e
250 ms no `ver`. O que for digitado durante um comando é descartado, então um `pulso` digitado com o
motor girando não roda depois.

⛔ **Segurar é para o multímetro, sem 12 V nos bornes.** Com 12 V, `liga 30` é o motor girando 30 s sem
proteção nenhuma. Por isso os três comandos são recusados até alguém digitar `sem12v`, e a liberação
some no reset. `sem12v` é uma **declaração**, não uma medição: o firmware não sabe se há 12 V.

**O que protege um pulso:**
- o teto de tempo, contado no firmware;
- o Enter;
- a leitura do potenciômetro: sem leitura válida o pulso não parte, e uma leitura colada no trilho ou
  com erro durante o pulso corta o motor;
- a sequência segura de `lib/motor_rele` (seção 7).

**O que não protege:** o sentido errado e a falta de movimento (seção 5). Essas proteções dependem da
calibração. Na etapa 1 o motor gira desacoplado, e o potenciômetro nem se mexe.

**O que um pulso imprime** (formato; os números são ilustrativos):

```
Pulso A: R1 fechado por 201 ms (parou por: tempo)
  N antes 1880 | no corte 1912 (+32) | 500 ms depois 1915 (+3 sozinho)
  -> com o sentido A, N SOBE
```

- O sentido que faz N subir é o dado da DV-09. Com a calibração, ele decide `SENTIDO_AUMENTA`.
- N por milissegundo de pulso dá a velocidade (DV-11). O "sozinho" é a inércia (DV-17).
- O tempo é o do **comando** do R1. O relé leva ~10 ms para fechar e ~5 ms para abrir.

**Por dentro:**
- A serial é lida por interrupção, no padrão do sample `echo_bot` do Zephyr
  (`CONFIG_UART_INTERRUPT_DRIVEN`).
- A interrupção junta a linha e marca "chegou tecla", que é o que corta um pulso.
- O `printk` continua saindo pela mesma UART.
- `lib/motor_rele` ganhou `motor_rele_so_sentido()`, que aciona SENTIDO **só com R1 aberto** e recusa
  com `-EBUSY` se o motor estiver ligado.

**Para o modo tracker:** sem regravar, o comando `tracker` (o reset volta ao modo bancada). Para o
tracker já no boot, `MODO_BANCADA = 0` (seção 13), ou, sem editar o `main.c`,
`--cmake-opt=-DEXTRA_CFLAGS=-DMODO_BANCADA=0` no `west build`. Troque a cor do recibo e grave.

---

## 13. Modo tracker (`src/tracker.c`)

Com `MODO_BANCADA = 0`, o firmware **acompanha o sol sozinho**. Pedido do usuário em 2026-12-08: "o
terminal pede digite o dia, o mes, o ano, a hora, o minuto, o segundo, e isso é configurado".

⚠️ **Compilado e testado no PC; ainda não rodou na placa.** O relógio, a leitura de números e as decisões
do laço passaram no T-H1 e no T-C1, e os dois modos compilam sem aviso no T-B1
([evidência](evidencias/2026-12-08/T-H1_T-C1_T-B1_modo_tracker.txt)).

**O boot.** Depois do recibo, a serial pede dia, mês, ano, hora, minuto e segundo **de Brasília**, um por
vez, e uma confirmação (`s`). O relógio parte no instante em que chega o segundo e conta pelo uptime
(`lib/relogio/relogio.c`), como a `lib/init_hora` do protótipo fazia. **Não há bateria:** reset ou falta de energia
apagam a hora, e o tracker volta pedindo, com o motor parado. A fonte de hora em campo continua aberta
(DV-22); o RTC da placa fica para o T-L3.

**O laço.** A cada volta (10 ms girando, 250 ms parado):
1. se chegou tecla com o motor girando, desliga e pausa;
2. trata o comando digitado;
3. lê o potenciômetro;
4. refaz a conta do sol quando o segundo muda (em `double`, por software: a KL25Z não tem FPU);
5. decide com `lib/controle/controle.c` e liga ou desliga o motor;
6. imprime a linha de estado: a cada 250 ms girando, a cada 5 s parado.

**O alvo.** No modo `AUTO`, é o ângulo ideal da `lib/angulo_solar` (eixo horizontal norte-sul), limitado a
±85°; com o sol abaixo do horizonte, a placa vai a `ESTACIONAR_D10` (0°, horizontal). No modo `MANUAL`,
é o ângulo pedido no `vai`. Na `PAUSA`, o motor fica desligado.

| Comando | O que faz |
|---|---|
| `ajuda` | a lista de comandos |
| `estado` | data, hora, elevação do sol, alvo ideal, alvo e placa |
| `auto` | acompanha o sol na hora real; sai da pausa e do dia simulado |
| `para` | desliga o motor e pausa |
| `vai <graus>` | leva a placa a um ângulo fixo, de −85 a +85 (T19) |
| `simula hh:mm [x]` | dia simulado: hoje a partir de hh:mm, x vezes mais rápido (padrão 60: cada minuto vale uma hora) |
| `hora` | acerta a data e a hora de novo |

⭐ **Qualquer tecla com o motor girando desliga o motor e pausa.** A linha de estado:

```
17:50:12 | sol +64,3 elev +24,9 | alvo +64,3 | placa +63,1 N=2043 | AUTO parado
```

**Sem calibração** (`CALIBRACAO_MEDIDA = 0`, como está no commit): o motor fica **travado**, o LED amarelo,
e o modo só mostra a hora, o sol e o potenciômetro, com o ângulo nominal. É o primeiro teste na placa
(T-TR1), e pode ser feito antes do T18.

**O que falta, na placa:** T-TR1; o T18c (calibração); depois T19 (`vai`), T19b (falha provocada: com o
fusível fora, `vai 30` tem de dar falha de progresso em ~1 s), T20 (`simula 06:00 60`) e T21 (tempo
real). O `TEMPO_MAX_MOVIMENTO_MS` (30 s) precisa ser revisto com a velocidade medida no T18b: o maior
movimento é o do nascer do sol (de 0° a −85°).
