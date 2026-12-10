#!/usr/bin/env bash
# Testes no PC dos modulos em C puro do firmware (T-H1, T-C1, T-C2 e T-C3):
# lib/relogio, lib/terminal/texto.c e lib/controle (controle e gira). Sem a placa.
#
# Uso (no WSL ou em qualquer Linux com gcc e python3):
#   bash tests/host/rodar.sh
# Do Windows, pelo Git Bash:
#   MSYS_NO_PATHCONV=1 wsl.exe -d Ubuntu-24.04 -- bash /mnt/c/<...>/tests/host/rodar.sh
set -euo pipefail

AQUI="$(cd "$(dirname "$0")" && pwd)"
RAIZ="$(cd "$AQUI/../.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
FLAGS="-std=c11 -O2 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wdouble-promotion -Wfloat-equal -Werror"

echo "gcc:    $(gcc --version | head -1)"
echo "python: $(python3 --version)"
echo "flags:  $FLAGS"
# shellcheck disable=SC2086
gcc $FLAGS -I"$RAIZ/lib/controle" -I"$RAIZ/lib/relogio" -I"$RAIZ/lib/terminal" -o "$TMP/teste_host" "$AQUI/teste_host.c" \
    "$RAIZ/lib/relogio/relogio.c" "$RAIZ/lib/terminal/texto.c" "$RAIZ/lib/controle/controle.c" "$RAIZ/lib/controle/gira.c"
echo "build:  ok, nenhum aviso (-Werror)"

falhou=0
echo
echo "=== T-H1 (1 a 3): relogio contra o datetime do Python"
python3 "$AQUI/ref_relogio.py" "$TMP/teste_host" || falhou=1
echo
echo "=== T-H1 (4): relogio ao longo do tempo"
"$TMP/teste_host" relogio_tempo || falhou=1
echo
echo "=== T-H1 (5): leitura de numeros e de comandos"
"$TMP/teste_host" texto || falhou=1
echo
echo "=== T-C1: decisoes do laco fechado"
"$TMP/teste_host" controle || falhou=1
echo
echo "=== T-C2: o comando gira (faixa de +-5 e correcao)"
"$TMP/teste_host" gira || falhou=1
echo
echo "=== T-C3: vigia da placa com o motor desligado"
"$TMP/teste_host" vigia || falhou=1
echo
if [ "$falhou" -eq 0 ]; then
    echo "RESULTADO: TODOS PASSARAM"
else
    echo "RESULTADO: HOUVE FALHA"
fi
exit "$falhou"
