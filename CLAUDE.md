# Tracker solar

Desde 2026-11-19 este repositório é **dedicado ao tracker solar real**. O protótipo (servos e LDRs)
cumpriu sua função e ficou como histórico. Desde 2026-12-07 o firmware compila com **west**
(Zephyr 4.5), e não mais com PlatformIO.

⭐ **Leia primeiro [mega_context/CLAUDE.md](mega_context/CLAUDE.md).** Ele explica a hierarquia entre
`context/` e `mega_context/`, como ler a documentação, as convenções e as armadilhas do ambiente.

O mínimo, caso você não abra:

- `mega_context/` é a **fonte da verdade** do projeto real. Fato novo vai para lá.
- `context/` é o **protótipo encerrado**: só histórico, não é mais atualizado, e nada de lá vale sem
  revalidar.
- O código do projeto real é `src/` (o aplicativo) e sete bibliotecas em `lib/`. Em `src/`, o `main.c`
  faz o boot e escolhe o modo: o bancada (`bancada.c`, ADR-17) ou o tracker (`tracker.c`; main.md seção
  13); o `falha.c` é a falha do aplicativo. As bibliotecas: `lib/motor_rele`, `lib/potenciometro`,
  `lib/pisca_led`, `lib/angulo_solar`, `lib/controle` (o laço fechado, a vigia e o `gira`),
  `lib/relogio` e `lib/terminal` (a serial e o `texto`). O resto de `lib/` é legado do protótipo e fica
  fora do build. O C puro (`controle`, `gira`, `relogio` e `texto`) tem testes no PC:
  `bash tests/host/rodar.sh`.
- ⭐ **Todo teste de bancada** tem critério antes e evidência depois. A evidência é um `.txt` em
  `mega_context/evidencias/`, e o resultado vai para o relatório e para a seção "Desenvolvimento guiado
  por testes" do README.

## Build

Aplicação Zephyr fora do workspace do west, para a placa `frdm_kl25z`.

| Arquivo | Papel |
|---|---|
| `CMakeLists.txt` | o que compila. O west **só compila o que está listado ali**: biblioteca nova entra nele |
| `prj.conf` | as opções do Zephyr (Kconfig) |
| `boards/frdm_kl25z.overlay` | os pinos e a polaridade dos relés (`zephyr,user`) |
| `CMakePresets.json`, `.vscode/` | o projeto no MCUXpresso for VS Code |
| `tools/bancada.py` | testes de bancada pelo depurador e pela serial: rode depois de gravar ([mega_context/relatorio_bancada.md](mega_context/relatorio_bancada.md)) |

```
west build -b frdm_kl25z    # compila em build/
west flash                  # grava a placa
```

⛔ **Só grave a placa quando o usuário pedir:** o firmware comanda o motor pelos relés.

As armadilhas (`ZEPHYR_BASE`, Smart App Control, LinkServer, serial) estão em
[mega_context/CLAUDE.md](mega_context/CLAUDE.md#armadilhas-do-ambiente).
