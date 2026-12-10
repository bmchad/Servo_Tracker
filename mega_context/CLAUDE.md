# mega_context: o tracker solar real

Esta pasta é a **fonte da verdade do projeto real**: placa solar de 60 W, motor de vidro elétrico de
12 V, redução por corrente de 20:1, um eixo só (inclinação).

## Hierarquia: `context/` e `mega_context/`

O repositório passou por duas fases, e cada uma tem a sua pasta de documentação.

| Pasta | Fase | Situação |
|---|---|---|
| `context/` | **protótipo**: FRDM-KL25Z, 2 servos MG90S de rotação contínua, 4 LDRs | ⛔ **encerrado em 2026-11-19.** Só histórico |
| `mega_context/` | **projeto real** | ⭐ **em andamento.** Vale sobre qualquer outra coisa |

- **O repositório agora é dedicado ao tracker real.** O protótipo cumpriu sua função.
- `context/` serve só como referência histórica: lições, armadilhas, o que já se tentou. **Nada de lá
  vale para o projeto real sem ser revalidado**: microcontrolador, ADC, alimentação, constantes,
  decisões e bugs são do protótipo. Se `context/` e `mega_context/` divergirem, vale `mega_context/`.
  O [context/CLAUDE.md](../context/CLAUDE.md) repete este aviso para quem abre um arquivo de lá.
- **Fato novo do projeto real vai para `mega_context/`, nunca para `context/`**, que não é mais
  atualizado.
- **O código também mudou de dono:** `src/` (o aplicativo: modos bancada e tracker, main.md seções 12 e
  13) e as bibliotecas `lib/motor_rele`, `lib/potenciometro`, `lib/pisca_led`, `lib/angulo_solar`,
  `lib/controle`, `lib/relogio` e `lib/terminal` são do projeto real. As outras pastas de `lib/` são
  legado do protótipo e não entram no build, porque o `CMakeLists.txt` lista as bibliotecas uma a uma
  (duvidas.md, DV-21).

## Como ler esta pasta

| Arquivo | O que é | Quando ler |
|---|---|---|
| [info.md](info.md) | as peças do projeto, em poucas linhas | **sempre primeiro**: é a especificação de onde tudo parte |
| [prompt.md](prompt.md) | o pedido original da área de elétrica/eletrônica | para entender por que [angulo.md](angulo.md) existe |
| [circuito.md](circuito.md) | o circuito de potência: controladora, bateria, três relés | antes de mexer em fiação ou nos relés |
| [rele.md](rele.md) | como o relé SRD-05VDC-SL-C funciona e como descobrir a ligação dos relés na protoboard | quem nunca mexeu com relé, antes de ler ou mudar a fiação |
| [angulo.md](angulo.md) | como medir o ângulo: potenciômetro e acelerômetro | antes de mexer no sensor ou na calibração |
| [main.md](main.md) | a **lógica** do firmware v1 e o roteiro para colocá-lo para rodar | antes de mexer no código |
| [main_adr.md](main_adr.md) | as **decisões** do firmware (ADR-NN), com o motivo e o custo de cada uma | antes de desfazer algo que parece estranho no código |
| [duvidas.md](duvidas.md) | **todas** as dúvidas em aberto (DV-NN), cada uma com o seu contexto | para saber o que falta e o que trava o quê |
| [relatorio_bancada.md](relatorio_bancada.md) | os **testes de bancada**: critério, resultado e evidência ([evidencias/](evidencias/)) | antes de mexer na bancada: o que já foi provado e qual é o próximo teste |

**Ordem para quem chega agora:** info.md → circuito.md → main.md → main_adr.md → duvidas.md.
[angulo.md](angulo.md) é longo e técnico: leia a seção que o assunto pedir.

## Convenções

- **Ângulos em décimos de grau** (`d10`), sempre inteiros: 450 = 45,0°. O Cortex-M0+ da KL25Z não tem
  FPU, e o `printk` desta configuração não imprime float.
- **Marcadores:** ⭐ importante · ⚠️ cuidado · ⛔ proibido ou perigoso · ✅ resolvido.
- **Fato × suposição.** Valor não medido aparece como "a medir" ou "chute", nunca como fato. Os números
  do firmware dizem de onde vieram (main.md §9).
- **Dúvidas são copiadas, não movidas** (decisão do usuário, 2026-11-19). Cada dúvida continua no
  documento de origem e tem uma cópia com contexto em [duvidas.md](duvidas.md). **Ao resolver uma,
  atualize os dois lugares.** Os números DV-NN e ADR-NN não mudam: outros arquivos citam por eles.
- ⭐ **Desenvolvimento guiado por testes** (pedido do usuário, 2026-12-07; vai para o relatório final):
  - cada teste tem ID e critério escritos **antes** de rodar;
  - o resultado medido vai para [relatorio_bancada.md](relatorio_bancada.md) e para o **README**, na
    seção "Desenvolvimento guiado por testes", uma subseção por etapa;
  - toda evidência é um **`.txt`** em [evidencias/](evidencias/)`<data>/`;
  - teste que não rodou fica pendente, nunca aprovado.
- **Onde cada coisa mora:** fato de circuito → [circuito.md](circuito.md); fato de medição →
  [angulo.md](angulo.md); decisão de código → [main_adr.md](main_adr.md); lógica do código →
  [main.md](main.md); resultado de teste de bancada → [relatorio_bancada.md](relatorio_bancada.md).

## Escopo atual (2026-11-19)

Planejado: a medição do ângulo, o circuito do motor e o **firmware v1** (controle até um alvo fixo).

**Não** planejado até ser pedido: mecânica, orientação da estrutura no chão, carga e descarga da
bateria (a controladora é caixa-preta) e o alvo solar da v2 (DV-22).

## Armadilhas do ambiente

Valem para compilar e gravar o firmware. Desde 2026-12-07 o build é com **west** (Zephyr 4.5). As
armadilhas do PlatformIO (`.pio/`, `mcuxpresso_tools.py`, `zephyr_link_fix.py`) saíram junto com ele e
ficaram no histórico do git.

- **A aplicação mora fora do workspace do west.** Sem `ZEPHYR_BASE` apontando para o `zephyr/` do
  workspace, o `west` responde `unknown command "build"`.
- ⛔ **Com o Smart App Control do Windows ligado, o `west.exe` do venv do MCUXpresso é bloqueado.** Rode
  `python -m west ...` com o Python desse venv.
- **`west flash` grava pelo LinkServer**, o runner padrão da `frdm_kl25z`, e ele precisa estar no
  `PATH`.
- **Overlay (`boards/frdm_kl25z.overlay`):** editar e rodar `west build` já regenera o devicetree. Só
  um overlay **novo** precisa de build limpo (`west build -p`).
- **O MCUXpresso e o `west` compilam na mesma `build/`.** O preset `build` do MCUXpresso usa o Zephyr
  SDK, e o `west` usa a toolchain configurada no workspace. Ao trocar de um para o outro, prefira um
  build limpo (`west build -p`).
- **Recibo de gravação:** troque `COR_DESTA_GRAVACAO` em `lib/pisca_led/pisca_led.h` a cada gravação.
  Se a placa não mostrar a cor nova no boot, o upload não chegou.
- **Serial a 115200.** O número da porta COM muda com a máquina e a entrada USB. As portas Bluetooth do
  Windows travam ao abrir. Só um programa por vez abre a porta: feche o monitor de um projeto antes de
  abrir o do outro.
- **`mcux_include.json` tem caminhos desta máquina** (Zephyr, venv e Zephyr SDK) e fica fora do git
  (DV-20).
- **`src/.git`:** a cópia antiga do repositório tem um repositório aninhado em `src/` (DV-23). Um clone
  novo não traz essa pasta.
