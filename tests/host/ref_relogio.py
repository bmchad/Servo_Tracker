#!/usr/bin/env python3
"""T-H1 (criterios 1 a 3): compara lib/relogio/relogio.c com o datetime do Python.

Uso: python3 ref_relogio.py <caminho do teste_host>

Gera as bordas e 2000 datas validas aleatorias (semente fixa) de 2026 a 2105,
e uma lista de datas invalidas. Manda tudo ao 'teste_host relogio' e confere:
  1) a conversao para segundos unix bate com o datetime (diferenca 0 s);
  2) a volta de segundos para data devolve a mesma data;
  3) as invalidas sao recusadas e as validas, aceitas.
Sai com 1 se algo falhar. So biblioteca padrao.
"""
import random
import subprocess
import sys
from datetime import datetime, timezone

BORDAS = [
    (2026, 1, 1, 0, 0, 0), (2105, 12, 31, 23, 59, 59), (2028, 2, 29, 12, 0, 0),
    (2096, 2, 29, 0, 0, 0), (2100, 2, 28, 23, 59, 59), (2100, 3, 1, 0, 0, 0),
    (2026, 12, 8, 17, 50, 0), (2026, 12, 31, 23, 59, 59), (2027, 1, 1, 0, 0, 0),
]
INVALIDAS = [
    (2026, 2, 29, 0, 0, 0), (2100, 2, 29, 0, 0, 0), (2026, 4, 31, 0, 0, 0),
    (2026, 6, 31, 0, 0, 0), (2026, 1, 0, 0, 0, 0), (2026, 1, 32, 0, 0, 0),
    (2026, 0, 1, 0, 0, 0), (2026, 13, 1, 0, 0, 0), (2026, 1, 1, 24, 0, 0),
    (2026, 1, 1, -1, 0, 0), (2026, 1, 1, 0, 60, 0), (2026, 1, 1, 0, 0, 60),
    (2025, 12, 31, 23, 59, 59), (2106, 1, 1, 0, 0, 0),
]
N_ALEATORIAS = 2000


def aleatorias(n):
    rnd = random.Random(20261208)
    casos = []
    while len(casos) < n:
        c = (rnd.randint(2026, 2105), rnd.randint(1, 12), rnd.randint(1, 31),
             rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))
        try:
            datetime(*c)
        except ValueError:
            continue
        casos.append(c)
    return casos


def main():
    validas = BORDAS + aleatorias(N_ALEATORIAS)
    casos = validas + INVALIDAS
    entrada = "".join(" ".join(str(x) for x in c) + "\n" for c in casos)
    saida = subprocess.run([sys.argv[1], "relogio"], input=entrada, text=True,
                           capture_output=True, check=True).stdout.split()
    linhas = [saida[i:i + 8] for i in range(0, len(saida), 8)]
    if len(linhas) != len(casos):
        print(f"FALHOU: {len(casos)} casos mandados, {len(linhas)} respostas")
        return 1

    erros_unix, erros_volta, recusadas_validas, maior_dif = [], [], [], 0
    for c, l in zip(validas, linhas):
        valido, unix, volta = int(l[0]), int(l[1]), tuple(int(x) for x in l[2:])
        if not valido:
            recusadas_validas.append(c)
            continue
        esperado = int(datetime(*c, tzinfo=timezone.utc).timestamp())
        maior_dif = max(maior_dif, abs(unix - esperado))
        if unix != esperado:
            erros_unix.append((c, unix, esperado))
        if volta != c:
            erros_volta.append((c, volta))
    aceitas_invalidas = [c for c, l in zip(INVALIDAS, linhas[len(validas):])
                         if int(l[0]) != 0]

    ok1 = not erros_unix and not recusadas_validas
    ok2 = not erros_volta
    ok3 = not aceitas_invalidas and not recusadas_validas
    print(f"{'ok    ' if ok1 else 'FALHOU'} 1: {len(validas)} datas validas "
          f"({len(BORDAS)} bordas + {N_ALEATORIAS} aleatorias): segundos unix iguais "
          f"ao datetime em {len(validas) - len(erros_unix)}; maior diferenca {maior_dif} s")
    print(f"{'ok    ' if ok2 else 'FALHOU'} 2: ida e volta (data -> unix -> data) igual "
          f"em {len(validas) - len(erros_volta)} de {len(validas)}")
    print(f"{'ok    ' if ok3 else 'FALHOU'} 3: {len(INVALIDAS)} datas invalidas, "
          f"{len(aceitas_invalidas)} aceitas por engano; validas recusadas: "
          f"{len(recusadas_validas)} (inclui 29/02/2028 e 31/12/2105 23:59:59)")
    for e in (erros_unix + erros_volta)[:5]:
        print("   exemplo de erro:", e)
    for c in aceitas_invalidas:
        print("   invalida aceita:", c)
    return 0 if (ok1 and ok2 and ok3) else 1


if __name__ == "__main__":
    sys.exit(main())
