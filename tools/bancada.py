#!/usr/bin/env python3
"""Testes de bancada da FRDM-KL25Z pelo depurador (pyocd) e pela serial.

Le os registradores da MCU SEM parar o firmware (pyocd em connect_mode
"attach") e confere, por fora do codigo, o estado eletrico dos pinos dos
reles e dos LEDs. Serve para provar o que o firmware diz que faz.

Subcomandos
  estado   linha de base: amostra os pinos sem resetar. Se algum pino de rele
           estiver em 0 V (rele ACIONADO) ou num estado que o teste nao sabe
           julgar, para e devolve 2: gravar ou resetar soltaria esse rele
           (mega_context/duvidas.md, DV-18).
  boot     reseta a placa e avalia o boot da v1 (relatorio_bancada.md):
           T05 flash = .bin, T06 serial, T07 reles soltos, T08 LED e
           T09 potenciometro. Tem a mesma trava do 'estado': nao reseta com
           rele acionado sem --forcar. O reset para a CPU no vetor de reset
           antes de solta-la, entao a janela do boot tambem e amostrada.
           Aceita os modos do firmware: bancada (MODO_BANCADA = 1,
           src/bancada.c) e tracker (MODO_BANCADA = 0, src/tracker.c), e o
           antigo modo calibracao. Nos dois primeiros o T09 fica para o
           'estado --enviar ver' do modo bancada.

  reles    T11a: manda pela serial o roteiro dos comandos de SEGURAR (liga,
           sentido, tudo, a recusa antes do sem12v e o Enter que solta) e
           amostra os pinos ao mesmo tempo. SO SEM 12 V NOS BORNES: exige
           --sem-12v. Nunca manda 'pulso'.

  pulsos   T17: manda pela serial cinco pulsos no motor (A e B, 200 e 500 ms,
           e um de 1 s cortado por Enter) e amostra os pinos ao mesmo tempo.
           SO com o motor desacoplado da estrutura e alguem olhando: exige
           --motor-desacoplado.

  t18      T18 (etapa 2): UM pulso no motor, ou so a leitura do N, com a placa
           solar acoplada e o potenciometro preso ao eixo dela. So serial.
           Confere pelo numero de serie do USB que a porta e a placa do
           tracker e recusa o pulso com o N perto de um trilho. Pulso exige
           --alguem-olhando (alguem olhando a placa, com a mao no fusivel).
           Anexa a serial e um resumo ao .txt de --saida.

O 'estado --enviar' so manda comandos do modo bancada que NAO acionam rele
(ver, estado, ajuda). Pulso no motor, so pelo roteiro 'pulsos', pelo 't18' ou
digitado por uma pessoa olhando a bancada.

Rode com o Python do venv do MCUXpresso, que ja tem pyocd e pyserial:
  python tools/bancada.py estado
  python tools/bancada.py estado --escutar 10 --enviar ver     (T09, modo bancada)
  python tools/bancada.py boot --bin build/zephyr/zephyr.bin --saida <pasta>
"""
import argparse
import hashlib
import json
import logging
import re
import statistics
import sys
import threading
import time
from pathlib import Path

import serial  # pyserial
from pyocd.core.helpers import ConnectHelper
from serial.tools import list_ports

RAIZ = Path(__file__).resolve().parents[1]

# ---- Registradores da KL25Z (KL25 Sub-Family Reference Manual) ----
SIM_SCGC5 = 0x40048038                          # clock dos PORT: B = bit 10, D = bit 12
SCGC5_BIT = {"B": 10, "D": 12}
PORT_BASE = {"B": 0x4004A000, "D": 0x4004C000}  # PCRn em base + 4*n
GPIO_BASE = {"B": 0x400FF040, "D": 0x400FF0C0}  # PDOR +0x00, PDIR +0x10, PDDR +0x14

# (nome, porta, pino, tipo). Reles e LEDs sao ATIVOS EM NIVEL BAIXO.
PINOS = (
    ("LIGA", "D", 4, "rele"),      # IN do R1, conector D2
    ("SENTIDO", "D", 2, "rele"),   # IN de R2 e R3, conector D11
    ("PTD3", "D", 3, "rele"),      # 'recuar' do codigo validado antigo (DV-18)
    ("LED_R", "B", 18, "led"),
    ("LED_G", "B", 19, "led"),
    ("LED_B", "D", 1, "led"),
)
RELES = tuple(nome for (nome, _, _, tipo) in PINOS if tipo == "rele")

# Comandos do modo bancada que so LEEM: os unicos que esta ferramenta manda.
SO_LEITURA = ("ver", "estado", "ajuda")
CORES = {
    frozenset(): "apagado",
    frozenset({"LED_G"}): "verde",
    frozenset({"LED_B"}): "azul",
    frozenset({"LED_R"}): "vermelho",
    frozenset({"LED_R", "LED_G"}): "amarelo",
}


def ler_registradores(alvo):
    """Uma amostra crua: SCGC5 e, por porta com clock, os PCRs e o GPIO."""
    amostra = {"scgc5": alvo.read32(SIM_SCGC5)}
    for porta in ("B", "D"):
        if not (amostra["scgc5"] >> SCGC5_BIT[porta]) & 1:
            amostra[porta] = None               # PORT sem clock: pinos como no reset
            continue
        pinos = sorted(n for (_, p, n, _) in PINOS if p == porta)
        pcrs = alvo.read_memory_block32(PORT_BASE[porta] + 4 * pinos[0],
                                        pinos[-1] - pinos[0] + 1)
        gpio = alvo.read_memory_block32(GPIO_BASE[porta], 6)
        amostra[porta] = {
            "pcr": {n: pcrs[n - pinos[0]] for n in pinos},
            "pdor": gpio[0], "pdir": gpio[4], "pddr": gpio[5],
        }
    return amostra


def estado_pino(amostra, porta, pino):
    """(classe, descricao) do pino.

    classe: 'ativo'   saida em 0 V: rele ACIONADO / LED aceso
            'inativo' saida em 3,3 V e o pino le 1: rele solto / LED apagado
            'alta_z'  sem driver: rele solto / LED apagado
            'duvida'  estado que este teste nao sabe julgar"""
    r = amostra.get(porta)
    if r is None:
        return "alta_z", "PORT sem clock (estado de reset)"
    pcr = r["pcr"][pino]
    mux = (pcr >> 8) & 0b111
    if mux == 0:
        return "alta_z", "desabilitado (MUX 0, alta impedancia)"
    if mux != 1:
        return "duvida", f"funcao alternativa (MUX {mux})"
    lido = (r["pdir"] >> pino) & 1
    if (r["pddr"] >> pino) & 1:
        saida = (r["pdor"] >> pino) & 1
        if saida and not lido:
            return "duvida", "GPIO saida 1, mas o pino le 0: algo externo puxa para GND"
        if saida:
            return "inativo", "GPIO saida 1 (3,3 V), pino le 1"
        return "ativo", f"GPIO saida 0 (0 V), pino le {lido}"
    pe, ps = (pcr >> 1) & 1, pcr & 1
    if pe and not ps:
        return "duvida", "GPIO entrada com pull-down"
    return "alta_z", "GPIO entrada" + (" com pull-up" if pe else " sem pull")


def cor_led(amostra):
    acesos = frozenset(nome for (nome, p, n, tipo) in PINOS
                       if tipo == "led" and estado_pino(amostra, p, n)[0] == "ativo")
    return CORES.get(acesos, "+".join(sorted(acesos)))


def abrir_sessao(uid):
    sessao = ConnectHelper.session_with_chosen_probe(
        unique_id=uid, blocking=False, return_first=True,
        target_override="kl25z", connect_mode="attach",
        auto_unlock=False, resume_on_disconnect=True)
    if sessao is None:
        sys.exit("Nenhum probe CMSIS-DAP encontrado: a placa esta no USB?")
    return sessao


def amostrar(alvo, segundos, t_ref):
    """Le os registradores o mais rapido que o probe deixa, por `segundos`."""
    amostras, erros = [], 0
    fim = time.perf_counter() + segundos
    while time.perf_counter() < fim:
        t = time.perf_counter()
        try:
            a = ler_registradores(alvo)
        except Exception:            # durante o reset a leitura pode falhar
            erros += 1
            continue
        a["t"] = t - t_ref
        amostras.append(a)
    return amostras, erros


class LeitorSerial:
    """Le a serial numa thread e guarda (instante, linha)."""

    def __init__(self, porta):
        self.ser = serial.Serial(porta, 115200, timeout=0.05)
        self.linhas = []
        self._buf = b""
        self._parar = threading.Event()
        self._th = threading.Thread(target=self._ler, daemon=True)

    def iniciar(self):
        self._th.start()

    def _ler(self):
        while not self._parar.is_set():
            dados = self.ser.read(512)
            if not dados:
                continue
            agora = time.perf_counter()
            self._buf += dados
            while b"\n" in self._buf:
                linha, self._buf = self._buf.split(b"\n", 1)
                self.linhas.append((agora, linha.decode("utf-8", "replace").rstrip("\r")))

    def enviar(self, texto):
        """Manda uma linha ao firmware, como se fosse digitada e com Enter."""
        self.ser.write(texto.encode("ascii") + b"\r\n")
        self.ser.flush()

    def parar(self):
        self._parar.set()
        self._th.join(1)
        self.ser.close()
        if self._buf:
            self.linhas.append((time.perf_counter(), self._buf.decode("utf-8", "replace")))


def cor_do_recibo():
    """Le COR_DESTA_GRAVACAO de lib/pisca_led/pisca_led.h."""
    h = (RAIZ / "lib" / "pisca_led" / "pisca_led.h").read_text(encoding="utf-8")
    m = re.search(r"#define\s+COR_DESTA_GRAVACAO\s+LED_(\w+)", h)
    return m.group(1).lower() if m else None


def avaliar_t09(linhas):
    """T09: o potenciometro esta ligado e estavel?

    Usa as linhas 'angulo = ...' do modo calibracao ou do comando 'ver' do modo
    bancada. ruido = maior - menor de 5 leituras seguidas (potenciometro.c).
    ok = None quando nao ha nenhuma linha de medida: o teste nao rodou."""
    medidas = [s for _, s in linhas if s.startswith("angulo = ")]
    ruidos = [int(m.group(1)) for s in medidas if (m := re.search(r"ruido\s*(-?\d+)", s))]
    ns = [int(m.group(1)) for s in medidas if (m := re.search(r"N=\s*(-?\d+)", s))]
    trilho = sum(1 for s in medidas if "colado no trilho" in s)
    rmed = statistics.median(ruidos) if ruidos else None
    # Varredura: um pico e uma leitura que foge mais de 200 contagens das DUAS
    # vizinhas, no mesmo sentido (cursor falhando). Girar devagar nao gera pico.
    saltos = [abs(b - a) for a, b in zip(ns, ns[1:])]
    picos = sum(1 for a, b, c in zip(ns, ns[1:], ns[2:])
                if abs(b - a) > 200 and abs(b - c) > 200 and (b - a) * (b - c) > 0)
    return {
        "ok": None if rmed is None else (rmed <= 10 and trilho == 0),
        "linhas_de_medida": len(medidas),
        "ruido_mediano": rmed, "ruido_max": max(ruidos) if ruidos else None,
        "N_min": min(ns) if ns else None, "N_max": max(ns) if ns else None,
        "linhas_colado_no_trilho": trilho,
        "maior_salto_N": max(saltos) if saltos else None,
        "picos_isolados": picos,
    }


# --------------------------------------------------------------------- estado
def cmd_estado(args):
    with abrir_sessao(args.uid) as sessao:
        t0 = time.perf_counter()
        amostras, erros = amostrar(sessao.target, args.segundos, t0)
    print(f"{len(amostras)} amostras em {args.segundos:g} s ({erros} leituras com erro)")
    if not amostras:
        print("TRAVA: nenhuma leitura valida dos registradores.")
        return 2

    trava = False
    for (nome, p, n, tipo) in PINOS:
        vistos = {}
        for a in amostras:
            chave = estado_pino(a, p, n)
            vistos[chave] = vistos.get(chave, 0) + 1
        for (classe, desc), qtd in vistos.items():
            print(f"  {nome:8s} PT{p}{n:<2d}  {classe:8s} {desc}  [{qtd} amostras]")
            if tipo == "rele" and classe in ("ativo", "duvida"):
                trava = True
    print("  cor do LED:", ", ".join(sorted({cor_led(a) for a in amostras})))

    # Serie temporal, para testes em que uma pessoa digita comandos durante a
    # amostragem (T11a): mostra QUANDO cada pino foi a 0 V, e o que andou junto.
    if args.saida:
        with open(args.saida, "w", encoding="utf-8") as f:
            f.write("t_s,LIGA_PTD4,SENTIDO_PTD2,PTD3,cor_led\n")
            for a in amostras:
                cl = [estado_pino(a, p, n)[0] for (nome, p, n, tipo) in PINOS if tipo == "rele"]
                f.write(f"{a['t']:.4f},{cl[0]},{cl[1]},{cl[2]},{cor_led(a)}\n")
        print(f"  serie temporal: {args.saida}")
        trechos = []
        for a in amostras:
            chave = tuple(estado_pino(a, p, n)[0] for (nome, p, n, tipo) in PINOS if tipo == "rele")
            if not trechos or trechos[-1][1] != chave:
                trechos.append([a["t"], chave])
        print("  trechos (inicio_s: LIGA, SENTIDO, PTD3):")
        for t, chave in trechos:
            print(f"    {t:7.2f}: {', '.join(chave)}")

    if trava:
        print("TRAVA: um pino de rele esta em 0 V ou num estado que este teste nao julga.\n"
              "Gravar ou resetar agora SOLTARIA esse rele. Confirme que a bateria esta\n"
              "desligada antes (duvidas.md, DV-18).")
        return 2
    print("OK: o firmware atual nao segura nenhum rele acionado.")

    escutar = args.escutar or (10.0 if args.enviar else 0.0)
    if escutar > 0:
        ser = LeitorSerial(args.porta)
        ser.iniciar()
        if args.enviar:
            # Logo depois de a placa ser religada, a ponte USB-serial (DAPLink) pode
            # ainda nao ter aplicado os 115200: os primeiros bytes chegam
            # embaralhados (visto em 2026-12-07: "Comando desconhecido: ''"). Espera,
            # e um Enter sozinho descarta qualquer linha parcial (a placa ignora
            # linha vazia).
            time.sleep(0.5)
            ser.enviar("")
            time.sleep(0.2)
            ser.enviar(args.enviar)
        time.sleep(escutar)
        if args.enviar == "ver":
            ser.enviar("")                # Enter: o 'ver' para de ler
            time.sleep(0.5)
        ser.parar()
        print(f"--- serial {args.porta}, {escutar:g} s, {len(ser.linhas)} linhas:")
        # Com o 'ver', todas as linhas: a varredura se le na sequencia inteira.
        mostrar = ser.linhas if args.enviar == "ver" else ser.linhas[-25:]
        for (_, linha) in mostrar:
            print("  |", linha)
        t09 = avaliar_t09(ser.linhas)
        if t09["ok"] is not None:
            print("T09:", "PASSOU" if t09["ok"] else "FALHOU",
                  json.dumps({k: v for k, v in t09.items() if k != "ok"}, ensure_ascii=False))
    return 0


# ---------------------------------------------------------------------- reles
# T11a: o roteiro dos comandos de SEGURAR do modo bancada, mandado pela serial,
# com os pinos amostrados pelo depurador ao mesmo tempo. SO SEM 12 V NOS
# BORNES: exige --sem-12v. Nunca manda 'pulso'.
ROTEIRO_RELES = (
    # (instante em s, linha mandada, janela avaliada)
    (1.0, "liga 3", "recusa"),       # antes do sem12v: tem de ser RECUSADO
    (3.0, "sem12v", None),
    (4.0, "liga 3", "liga"),
    (9.0, "sentido 3", "sentido"),
    (14.0, "tudo 3", "tudo"),
    (19.5, "liga 10", "enter"),
    (21.5, "", None),                # Enter: tem de soltar o 'liga 10' em ~2 s
)
DURACAO_RELES_S = 25.0


def cmd_reles(args):
    if not args.sem_12v:
        sys.exit("Recusado: este roteiro ACIONA reles. So rode sem 12 V nos bornes, "
                 "e diga isso com --sem-12v.")
    saida = Path(args.saida)
    saida.mkdir(parents=True, exist_ok=True)

    ser = LeitorSerial(args.porta)
    ser.iniciar()
    enviados = []
    with abrir_sessao(args.uid) as sessao:
        alvo = sessao.target
        base, _ = amostrar(alvo, 0.5, time.perf_counter())
        presos = sorted({nome for a in base for (nome, p, n, tipo) in PINOS
                         if tipo == "rele" and estado_pino(a, p, n)[0] in ("ativo", "duvida")})
        if presos:
            print(f"TRAVA: {', '.join(presos)} ja acionado antes do roteiro. Nada foi mandado.")
            ser.parar()
            return 2

        t0 = time.perf_counter()

        def mandar():
            for (t, linha, _) in ROTEIRO_RELES:
                espera = t0 + t - time.perf_counter()
                if espera > 0:
                    time.sleep(espera)
                ser.enviar(linha)
                enviados.append((round(time.perf_counter() - t0, 3), linha or "<Enter>"))

        th = threading.Thread(target=mandar, daemon=True)
        th.start()
        amostras, erros = amostrar(alvo, DURACAO_RELES_S, t0)
        th.join(1)
    time.sleep(0.3)
    ser.parar()
    linhas = [(t - t0, s) for (t, s) in ser.linhas]

    def ativos(t_ini, t_fim, pino):
        ts = [a["t"] for a in amostras
              if t_ini <= a["t"] < t_fim and estado_pino(a, "D", pino)[0] == "ativo"]
        return {"de_s": round(min(ts), 3), "ate_s": round(max(ts), 3),
                "duracao_s": round(max(ts) - min(ts), 3), "amostras": len(ts)} if ts else None

    def dura(j, lo, hi):
        return j is not None and lo <= j["duracao_s"] <= hi

    texto = [s for _, s in linhas]
    res = {"porta": args.porta, "enviados": enviados, "amostras": len(amostras),
           "erros_de_leitura": erros,
           "taxa_hz": round(len(amostras) / DURACAO_RELES_S, 1)}

    j = {"liga": ativos(1.0, 3.0, 4), "sentido": ativos(1.0, 3.0, 2)}
    res["recusa"] = {"ok": j["liga"] is None and j["sentido"] is None
                     and any("Recusado" in s for s in texto), **j}

    j = {"liga": ativos(4.0, 9.0, 4), "sentido": ativos(4.0, 9.0, 2)}
    res["liga"] = {"ok": dura(j["liga"], 2.7, 3.4) and j["sentido"] is None, **j}

    j = {"liga": ativos(9.0, 14.0, 4), "sentido": ativos(9.0, 14.0, 2)}
    res["sentido"] = {"ok": dura(j["sentido"], 2.7, 3.4) and j["liga"] is None, **j}

    j = {"liga": ativos(14.0, 19.5, 4), "sentido": ativos(14.0, 19.5, 2)}
    ordem = (j["liga"] is not None and j["sentido"] is not None
             and j["sentido"]["de_s"] <= j["liga"]["de_s"]      # SENTIDO assenta antes de R1 fechar
             and j["liga"]["ate_s"] <= j["sentido"]["ate_s"])   # R1 abre antes de SENTIDO soltar
    res["tudo"] = {"ok": dura(j["liga"], 2.7, 3.4) and dura(j["sentido"], 2.7, 3.4) and ordem,
                   "ordem_segura": ordem, **j}

    j = {"liga": ativos(19.5, DURACAO_RELES_S, 4), "sentido": ativos(19.5, DURACAO_RELES_S, 2)}
    res["enter"] = {"ok": dura(j["liga"], 1.6, 2.6) and j["sentido"] is None
                    and any("parou por: Enter" in s for s in texto), **j}

    fim = [a for a in amostras if a["t"] >= DURACAO_RELES_S - 1.0]
    duvidas = sum(1 for a in amostras for (nome, p, n, tipo) in PINOS
                  if tipo == "rele" and estado_pino(a, p, n)[0] == "duvida")
    res["geral"] = {
        "ok": (bool(fim) and duvidas == 0
               and all(estado_pino(a, "D", n)[0] == "inativo" for a in fim for n in (2, 4))
               and sum("Soltou tudo" in s for s in texto) == 4
               and not any("FALHA" in s for s in texto)),
        "amostras_em_duvida": duvidas,
        "soltou_tudo": sum("Soltou tudo" in s for s in texto),
        "tudo_solto_no_fim": bool(fim) and all(
            estado_pino(a, "D", n)[0] == "inativo" for a in fim for n in (2, 4)),
        "PTD3_sempre_alta_z": all(estado_pino(a, "D", 3)[0] == "alta_z" for a in amostras),
    }

    with open(saida / "serial_reles.txt", "w", encoding="utf-8") as f:
        for t, s in linhas:
            f.write(f"{t:+9.3f} s | {s}\n")
    with open(saida / "pinos_reles.txt", "w", encoding="utf-8") as f:
        f.write("t_s,LIGA_PTD4,SENTIDO_PTD2,PTD3,cor_led\n")
        for a in amostras:
            cl = [estado_pino(a, p, n)[0] for (nome, p, n, tipo) in PINOS if tipo == "rele"]
            f.write(f"{a['t']:.4f},{cl[0]},{cl[1]},{cl[2]},{cor_led(a)}\n")
    with open(saida / "resumo_reles.txt", "w", encoding="utf-8") as f:
        json.dump(res, f, ensure_ascii=False, indent=2)

    print(f"{len(amostras)} amostras em {DURACAO_RELES_S:g} s ({res['taxa_hz']} Hz), "
          f"{erros} leituras com erro")
    for chave in ("recusa", "liga", "sentido", "tudo", "enter", "geral"):
        print(f"{chave:8s}: {'PASSOU' if res[chave]['ok'] else 'FALHOU'}  "
              + json.dumps({k: v for k, v in res[chave].items() if k != 'ok'},
                           ensure_ascii=False))
    print("--- serial:")
    for t, s in linhas:
        if s.strip() and not s.startswith("  "):
            print(f"  {t:+7.3f} s | {s}")
    return 0 if all(res[c]["ok"] for c in ("recusa", "liga", "sentido", "tudo", "enter", "geral")) else 1


# --------------------------------------------------------------------- pulsos
# T17: pulsos curtos no motor, mandados pela serial, com os pinos amostrados ao
# mesmo tempo. So com o motor DESACOPLADO da estrutura, preso na bancada, e uma
# pessoa olhando: exige --motor-desacoplado. O firmware limita cada pulso a 1 s;
# o mais longo deste roteiro e cortado por Enter em ~0,6 s. Nunca manda os
# comandos de segurar.
ROTEIRO_PULSOS = (
    # (instante em s, linha mandada, janela avaliada, ms pedido)
    (1.0, "pulso a 200", "a200", 200),
    (4.0, "pulso b 200", "b200", 200),
    (7.0, "pulso a 500", "a500", 500),
    (10.5, "pulso b 500", "b500", 500),
    (14.0, "pulso a 1000", "enter", 1000),
    (14.6, "", None, None),            # Enter: tem de cortar o pulso de 1 s
)
DURACAO_PULSOS_S = 18.0


def janela_ativa(amostras, t_ini, t_fim, pino):
    """Primeira e ultima amostra com o pino da porta D em 0 V dentro da janela."""
    ts = [a["t"] for a in amostras
          if t_ini <= a["t"] < t_fim and estado_pino(a, "D", pino)[0] == "ativo"]
    if not ts:
        return None
    return {"de_s": round(min(ts), 3), "ate_s": round(max(ts), 3),
            "duracao_s": round(max(ts) - min(ts), 3), "amostras": len(ts)}


def cmd_pulsos(args):
    if not args.motor_desacoplado:
        sys.exit("Recusado: este roteiro LIGA O MOTOR. So rode com o motor desacoplado da "
                 "estrutura, preso na bancada e alguem olhando, e diga isso com "
                 "--motor-desacoplado.")
    saida = Path(args.saida)
    saida.mkdir(parents=True, exist_ok=True)

    ser = LeitorSerial(args.porta)
    ser.iniciar()
    enviados = []
    with abrir_sessao(args.uid) as sessao:
        alvo = sessao.target
        base, _ = amostrar(alvo, 0.5, time.perf_counter())
        presos = sorted({nome for a in base for (nome, p, n, tipo) in PINOS
                         if tipo == "rele" and estado_pino(a, p, n)[0] in ("ativo", "duvida")})
        if presos:
            print(f"TRAVA: {', '.join(presos)} ja acionado antes do roteiro. Nada foi mandado.")
            ser.parar()
            return 2

        t0 = time.perf_counter()

        def mandar():
            for (t, linha, _, _) in ROTEIRO_PULSOS:
                espera = t0 + t - time.perf_counter()
                if espera > 0:
                    time.sleep(espera)
                ser.enviar(linha)
                enviados.append((round(time.perf_counter() - t0, 3), linha or "<Enter>"))

        th = threading.Thread(target=mandar, daemon=True)
        th.start()
        amostras, erros = amostrar(alvo, DURACAO_PULSOS_S, t0)
        th.join(1)
    time.sleep(0.3)
    ser.parar()
    linhas = [(t - t0, s) for (t, s) in ser.linhas]
    texto = [s for _, s in linhas]

    # O que o firmware diz de cada pulso, na ordem: "Pulso A: R1 fechado por 201 ms (parou por: tempo)"
    relatos = [(m.group(1), int(m.group(2)), m.group(3)) for s in texto
               if (m := re.search(r"Pulso ([AB]): R1 fechado por (\d+) ms \(parou por: ([^)]+)\)", s))]
    movimentos = [s.strip() for s in texto if "->" in s]

    res = {"porta": args.porta, "enviados": enviados, "amostras": len(amostras),
           "erros_de_leitura": erros, "taxa_hz": round(len(amostras) / DURACAO_PULSOS_S, 1),
           "relatos_do_firmware": relatos, "movimento_de_N": movimentos}

    janelas = [(rot, t, ms) for (t, _, rot, ms) in ROTEIRO_PULSOS if rot]
    for i, (rot, t_ini, ms) in enumerate(janelas):
        t_fim = janelas[i + 1][1] if i + 1 < len(janelas) else DURACAO_PULSOS_S
        liga = janela_ativa(amostras, t_ini, t_fim, 4)
        sentido = janela_ativa(amostras, t_ini, t_fim, 2)
        relato = relatos[i] if i < len(relatos) else None
        if rot == "enter":
            ok = (liga is not None and 0.2 <= liga["duracao_s"] <= 0.9 and sentido is None
                  and relato is not None and relato[2] == "Enter")
        else:
            alvo_s = ms / 1000
            dur_ok = liga is not None and alvo_s - 0.03 <= liga["duracao_s"] <= alvo_s + 0.05
            if rot.startswith("a"):
                ok = dur_ok and sentido is None
            else:   # sentido B: SENTIDO assenta antes de R1 fechar e solta depois de R1 abrir
                ok = (dur_ok and sentido is not None
                      and sentido["de_s"] <= liga["de_s"] and liga["ate_s"] <= sentido["ate_s"])
            ok = ok and relato is not None and relato[2] == "tempo" \
                and abs(relato[1] - ms) <= 40
        res[rot] = {"ok": ok, "pedido_ms": ms, "relato_firmware": relato,
                    "liga_PTD4": liga, "sentido_PTD2": sentido}

    fim = [a for a in amostras if a["t"] >= DURACAO_PULSOS_S - 1.0]
    duvidas = sum(1 for a in amostras for (nome, p, n, tipo) in PINOS
                  if tipo == "rele" and estado_pino(a, p, n)[0] == "duvida")
    res["geral"] = {
        "ok": (bool(fim) and duvidas == 0 and len(relatos) == 5
               and all(estado_pino(a, "D", n)[0] == "inativo" for a in fim for n in (2, 4))
               and not any("FALHA" in s or "recusado" in s for s in texto)),
        "pulsos_relatados": len(relatos), "amostras_em_duvida": duvidas,
        "tudo_solto_no_fim": bool(fim) and all(
            estado_pino(a, "D", n)[0] == "inativo" for a in fim for n in (2, 4)),
        "PTD3_sempre_alta_z": all(estado_pino(a, "D", 3)[0] == "alta_z" for a in amostras),
    }

    with open(saida / "serial_pulsos.txt", "w", encoding="utf-8") as f:
        for t, s in linhas:
            f.write(f"{t:+9.3f} s | {s}\n")
    with open(saida / "pinos_pulsos.txt", "w", encoding="utf-8") as f:
        f.write("t_s,LIGA_PTD4,SENTIDO_PTD2,PTD3,cor_led\n")
        for a in amostras:
            cl = [estado_pino(a, p, n)[0] for (nome, p, n, tipo) in PINOS if tipo == "rele"]
            f.write(f"{a['t']:.4f},{cl[0]},{cl[1]},{cl[2]},{cor_led(a)}\n")
    with open(saida / "resumo_pulsos.txt", "w", encoding="utf-8") as f:
        json.dump(res, f, ensure_ascii=False, indent=2)

    chaves = [rot for (rot, _, _) in janelas] + ["geral"]
    print(f"{len(amostras)} amostras em {DURACAO_PULSOS_S:g} s ({res['taxa_hz']} Hz), "
          f"{erros} leituras com erro")
    for chave in chaves:
        print(f"{chave:6s}: {'PASSOU' if res[chave]['ok'] else 'FALHOU'}  "
              + json.dumps({k: v for k, v in res[chave].items() if k != 'ok'},
                           ensure_ascii=False))
    print("--- serial:")
    for t, s in linhas:
        if s.strip() and not s.startswith("  ") or "->" in s or "N antes" in s:
            print(f"  {t:+7.3f} s | {s}")
    return 0 if all(res[c]["ok"] for c in chaves) else 1


# ------------------------------------------------------------------------ t18
# T18 (etapa 2): UM comando por vez, com a placa solar presa ao motor, o
# potenciometro preso ao eixo dela e alguem olhando com a mao no fusivel. So
# serial, sem pyocd: o T17 ja provou os pinos. Antes de cada pulso:
#  - confere pelo numero de serie do USB que a porta e a placa do tracker;
#  - le o N com 'ver' e recusa o pulso com o N perto de um trilho. O firmware
#    so corta a 20 contagens do fim (POT_MARGEM_TRILHO): tarde demais com o
#    potenciometro preso ao eixo, porque o embalo levaria o cursor ao batente.
#    Perto de um trilho so passa o pulso que AFASTA dele, e so depois que o
#    sentido que faz o N subir for conhecido (--sobe, resultado do T18a).
# Cada execucao ANEXA a serial e um resumo ao .txt de --saida.
T18_MS_MAX = 500               # o firmware aceita ate 1000; com a placa presa, menos
T18_MARGEM_PADRAO = 400        # contagens: ~26 graus num potenciometro de 270 graus
T18_LER_S = 1.3                # 'ver' por 1,3 s: ~5 leituras (uma a cada 250 ms)
N_MAX = 4095
RE_RELATO = re.compile(r"Pulso ([AB]): R1 fechado por (\d+) ms \(parou por: ([^)]+)\)")
RE_NS = re.compile(r"N antes (\d+) \| no corte (\d+) \(([+-]\d+)\) \| (\d+) ms depois (\d+) "
                   r"\(([+-]\d+) sozinho\)")


def porta_e_do_uid(porta, uid):
    """(ok, texto): a porta serial e da DAPLink com este unique id?"""
    for p in list_ports.comports():
        if p.device.upper() == porta.upper():
            if p.serial_number == uid:
                return True, f"{porta} = probe {uid}"
            return False, f"{porta} e do probe {p.serial_number}, nao de {uid}"
    return False, f"{porta} nao existe (a placa esta no USB?)"


def esperar(ser, ini, padroes, segundos):
    """Espera uma linha nova (a partir do indice ini) com um dos padroes."""
    fim = time.perf_counter() + segundos
    while time.perf_counter() < fim:
        for (_, s) in ser.linhas[ini:]:
            if any(p in s for p in padroes):
                return s
        time.sleep(0.02)
    return None


def ler_ns(ser, segundos=T18_LER_S):
    """'ver' por alguns segundos e Enter. Devolve (Ns lidos, algum colado no trilho)."""
    ini = len(ser.linhas)
    ser.enviar("ver")
    time.sleep(segundos)
    ser.enviar("")
    # O firmware descarta o que chegar antes de acabar o comando: espera o fim.
    esperar(ser, ini, ("Parou de ler",), 1.5)
    time.sleep(0.15)
    medidas = [s for (_, s) in ser.linhas[ini:] if s.startswith("angulo = ")]
    ns = [int(m.group(1)) for s in medidas if (m := re.search(r"N=\s*(-?\d+)", s))]
    return ns, any("colado no trilho" in s for s in medidas)


def cmd_t18(args):
    pulso = args.acao != "ler"
    if pulso and not args.alguem_olhando:
        sys.exit("Recusado: este comando LIGA O MOTOR com a placa solar presa. So com alguem "
                 "olhando a placa e com a mao no fusivel; diga isso com --alguem-olhando.")
    if not args.uid:
        sys.exit("Recusado: passe --uid com o numero de serie da placa do tracker.")
    porta_ok, porta_txt = porta_e_do_uid(args.porta, args.uid)
    if not porta_ok:
        sys.exit(f"Recusado: {porta_txt}.")
    if pulso and not 50 <= args.ms <= T18_MS_MAX:
        sys.exit(f"Recusado: com a placa presa, use de 50 a {T18_MS_MAX} ms.")

    saida = Path(args.saida)
    saida.parent.mkdir(parents=True, exist_ok=True)
    quando = time.strftime("%Y-%m-%d %H:%M:%S")
    resumo = []
    mandou = terminou = False
    ser = LeitorSerial(args.porta)
    ser.iniciar()
    t0 = time.perf_counter()
    try:
        time.sleep(0.5)
        ser.enviar("")                  # limpa uma linha pela metade no firmware
        time.sleep(0.4)
        ns, trilho = ler_ns(ser)
        if not ns:
            resumo.append("RECUSADO: o 'ver' nao devolveu leitura (firmware no modo bancada?)")
            return 2
        n_antes = int(statistics.median(ns))
        resumo.append(f"N antes: {n_antes} (mediana de {len(ns)} leituras, de {min(ns)} a "
                      f"{max(ns)})" + ("  COLADO NO TRILHO" if trilho else ""))
        if not pulso:
            return 0

        baixo, alto = n_antes < args.margem, n_antes > N_MAX - args.margem
        if baixo or alto:
            afasta = args.sobe is not None and (
                (baixo and args.acao == args.sobe) or (alto and args.acao != args.sobe))
            if not afasta:
                resumo.append(f"RECUSADO: N = {n_antes} esta a menos de {args.margem} contagens "
                              f"de um trilho, e nao se sabe se o pulso {args.acao.upper()} afasta "
                              "dele (--sobe vem do T18a).")
                return 2

        ini = len(ser.linhas)
        ser.enviar(f"pulso {args.acao} {args.ms}")
        mandou = True
        fim = esperar(ser, ini, ("  -> ", "recusado", "FALHA", "invalid"),
                      (320 + args.ms + 500) / 1000 + 3.0)
        terminou = fim is not None
        textos = [s for (_, s) in ser.linhas[ini:]]
        rel = next((m for s in textos if (m := RE_RELATO.search(s))), None)
        nl = next((m for s in textos if (m := RE_NS.search(s))), None)
        if rel is None or nl is None:
            resumo.append("SEM O RELATO COMPLETO DO FIRMWARE: veja a serial")
            return 1
        fechado, d_corte, d_sozinho = int(rel.group(2)), int(nl.group(3)), int(nl.group(6))
        resumo.append(f"pulso {rel.group(1)}: pedido {args.ms} ms, R1 fechado {fechado} ms, "
                      f"parou por: {rel.group(3)}")
        resumo.append(f"N do firmware: antes {nl.group(1)} | no corte {nl.group(2)} "
                      f"({d_corte:+d}) | {nl.group(4)} ms depois {nl.group(5)} "
                      f"({d_sozinho:+d} sozinho)")
        if fechado > 0:
            resumo.append(f"velocidade media com R1 fechado: {1000 * d_corte / fechado:+.0f} "
                          "contagens/s")
        ns2, trilho2 = ler_ns(ser)
        if ns2:
            n_fim = int(statistics.median(ns2))
            resumo.append(f"N assentado: {n_fim} (mediana de {len(ns2)}; {n_fim - n_antes:+d} "
                          "desde o N antes)" + ("  COLADO NO TRILHO" if trilho2 else ""))
        return 0 if rel.group(3) == "tempo" else 1
    finally:
        if mandou and not terminou:
            ser.enviar("")              # Enter: corta o pulso se ainda estiver ligado
            time.sleep(0.3)
        time.sleep(0.2)
        ser.parar()
        with open(saida, "a", encoding="utf-8") as f:
            f.write(f"\n=== {quando} | t18 {args.acao}"
                    + (f" {args.ms} ms" if pulso else "") + f" | {porta_txt}\n")
            if args.nota:
                f.write(f"nota: {args.nota}\n")
            for (t, s) in ser.linhas:
                f.write(f"{t - t0:+8.3f} s | {s}\n")
            for r in resumo:
                f.write(f"RESUMO: {r}\n")
        for r in resumo:
            print(r)


# ----------------------------------------------------------------------- gira
# T18g: o comando 'gira a|b <graus>' do modo bancada (src/bancada.c), com a
# serial registrada. As mesmas travas do t18: numero de serie do USB, N longe
# dos trilhos antes de partir e --alguem-olhando. O firmware decide e protege
# (lib/controle/gira.c); aqui so se manda o comando e se registra a resposta.
GIRA_TIMEOUT_S = 4 * (20.0 + 1.5) + 10.0     # 4 movimentos de ate 20 s, mais as esperas


def cmd_gira(args):
    if not args.alguem_olhando:
        sys.exit("Recusado: o gira LIGA O MOTOR com a placa solar presa. So com alguem "
                 "olhando a placa e com a mao no fusivel; diga isso com --alguem-olhando.")
    if not args.uid:
        sys.exit("Recusado: passe --uid com o numero de serie da placa do tracker.")
    porta_ok, porta_txt = porta_e_do_uid(args.porta, args.uid)
    if not porta_ok:
        sys.exit(f"Recusado: {porta_txt}.")
    if not -85 <= args.graus <= 85:
        sys.exit("Recusado: use de -85 a +85 graus.")

    saida = Path(args.saida)
    saida.parent.mkdir(parents=True, exist_ok=True)
    quando = time.strftime("%Y-%m-%d %H:%M:%S")
    resumo = []
    mandou = terminou = False
    ser = LeitorSerial(args.porta)
    ser.iniciar()
    t0 = time.perf_counter()
    try:
        time.sleep(0.5)
        ser.enviar("")                  # limpa uma linha pela metade no firmware
        time.sleep(0.4)
        ns, _ = ler_ns(ser)
        if not ns:
            resumo.append("RECUSADO: o 'ver' nao devolveu leitura (firmware no modo bancada?)")
            return 2
        n_antes = int(statistics.median(ns))
        resumo.append(f"N antes: {n_antes} (mediana de {len(ns)} leituras)")
        if n_antes < T18_MARGEM_PADRAO or n_antes > N_MAX - T18_MARGEM_PADRAO:
            resumo.append(f"RECUSADO: N = {n_antes} esta a menos de {T18_MARGEM_PADRAO} "
                          "contagens de um trilho.")
            return 2

        ini = len(ser.linhas)
        ser.enviar(f"gira {args.sentido} {args.graus}")
        mandou = True
        fim = esperar(ser, ini, ("Gira: ", "invalido", "Use: gira", "recusado", "FALHA"),
                      GIRA_TIMEOUT_S)
        terminou = fim is not None
        textos = [s for (_, s) in ser.linhas[ini:]]
        resumo += [s.strip() for s in textos
                   if s.startswith("Gira") or "movimento" in s or "parou em" in s
                   or "embalo:" in s or "->" in s]
        if fim is None:
            resumo.append("SEM A LINHA FINAL DO FIRMWARE no tempo: Enter mandado")
            return 1
        return 0 if "DENTRO da faixa" in fim else 1
    finally:
        if mandou and not terminou:
            ser.enviar("")              # Enter: corta o gira se ainda estiver rodando
            time.sleep(0.6)
        time.sleep(0.2)
        ser.parar()
        with open(saida, "a", encoding="utf-8") as f:
            f.write(f"\n=== {quando} | gira {args.sentido} {args.graus} | {porta_txt}\n")
            if args.nota:
                f.write(f"nota: {args.nota}\n")
            for (t, s) in ser.linhas:
                f.write(f"{t - t0:+8.3f} s | {s}\n")
            for r in resumo:
                f.write(f"RESUMO: {r}\n")
        for r in resumo:
            print(r)


# ----------------------------------------------------------------------- boot
def segmentos_de_cor(amostras, minimo_s=0.05):
    """[[cor, t_inicio], ...], sem os transitorios de troca de cor."""
    brutos = []
    for a in amostras:
        c = cor_led(a)
        if not brutos or brutos[-1][0] != c:
            brutos.append([c, a["t"]])
    limpos = []
    for i, (c, t) in enumerate(brutos):
        prox = brutos[i + 1][1] if i + 1 < len(brutos) else None
        if prox is not None and prox - t < minimo_s:
            continue                       # led() troca os 3 pinos um a um
        if limpos and limpos[-1][0] == c:
            continue
        limpos.append([c, t])
    return limpos


def cmd_boot(args):
    saida = Path(args.saida)
    saida.mkdir(parents=True, exist_ok=True)
    recibo = (args.recibo or cor_do_recibo() or "").lower()
    res = {"porta": args.porta, "recibo_esperado": recibo, "segundos": args.segundos}

    ser = LeitorSerial(args.porta)
    ser.iniciar()
    with abrir_sessao(args.uid) as sessao:
        alvo = sessao.target
        res["probe"] = sessao.probe.unique_id

        # Trava: o reset solta qualquer rele que o firmware atual segure (DV-18).
        base, _ = amostrar(alvo, 0.5, time.perf_counter())
        presos = sorted({nome for a in base for (nome, p, n, tipo) in PINOS
                         if tipo == "rele" and estado_pino(a, p, n)[0] in ("ativo", "duvida")})
        if presos and not args.forcar:
            print(f"TRAVA: {', '.join(presos)} em 0 V ou em estado duvidoso, e o reset soltaria "
                  "esse rele.\nConfira que a bateria esta desligada e rode com --forcar "
                  "(duvidas.md, DV-18).")
            ser.parar()
            return 2

        # T05: a flash tem o que foi compilado?
        if args.bin:
            dados = Path(args.bin).read_bytes()
            t = time.perf_counter()
            lido = bytes(alvo.read_memory_block8(0, len(dados)))
            dif = next((i for i in range(len(dados)) if lido[i] != dados[i]), None)
            res["T05"] = {
                "ok": dif is None, "bytes": len(dados),
                "sha256_bin": hashlib.sha256(dados).hexdigest(),
                "sha256_flash": hashlib.sha256(lido).hexdigest(),
                "primeira_diferenca": dif, "leitura_s": round(time.perf_counter() - t, 2),
            }

        # Reset com a CPU parada no vetor de reset: amostra os pinos nesse estado
        # e so entao solta a CPU. t = 0 e o instante em que o firmware parte, e a
        # janela do boot (alta impedancia -> 3,3 V) tambem fica medida.
        alvo.reset_and_halt()
        parado, _ = amostrar(alvo, 0.3, time.perf_counter())
        res["reles_com_cpu_parada_no_reset"] = {
            nome: sorted({estado_pino(a, p, n)[1] for a in parado})
            for (nome, p, n, tipo) in PINOS if tipo == "rele"}
        t_reset = time.perf_counter()
        alvo.resume()
        amostras, erros = amostrar(alvo, args.segundos, t_reset)
    time.sleep(0.5)
    ser.parar()

    linhas = [(t - t_reset, txt) for (t, txt) in ser.linhas]
    pos = [(t, s) for (t, s) in linhas if t >= 0]

    # T06: boot pela serial, no modo tracker, no modo bancada ou no antigo modo calibracao
    banner = next((t for t, s in pos if "=== TRACKER: EIXO VERTICAL" in s), None)
    falhas = [s for t, s in pos if "FALHA" in s or "Erro de leitura" in s]
    bancada = next((t for t, s in pos if "MODO BANCADA" in s), None)
    tracker = next((t for t, s in pos if "MODO TRACKER" in s), None)
    if tracker is not None:
        # Modo tracker (src/tracker.c): cabecalho, aviso do modo e a primeira
        # pergunta da hora. A pergunta nao tem quebra de linha: chega no fim da
        # serial, quando a leitura para.
        pergunta = next((t for t, s in pos if "Dia (1 a 31)" in s), None)
        res["T06"] = {
            "ok": banner is not None and pergunta is not None and not falhas,
            "modo": "tracker", "banner_s": banner, "modo_tracker_s": tracker,
            "pergunta_dia_s": pergunta, "falhas": falhas[:5],
        }
    elif bancada is not None:
        # Modo bancada: cabecalho, aviso do modo e o primeiro "pronto". Nao ha
        # linha periodica: ele so fala quando recebe comando.
        pronto = next((t for t, s in pos if s.strip() == "pronto"), None)
        res["T06"] = {
            "ok": banner is not None and pronto is not None and not falhas,
            "modo": "bancada", "banner_s": banner, "modo_bancada_s": bancada,
            "pronto_s": pronto, "falhas": falhas[:5],
        }
    else:
        calib = next((t for t, s in pos if "MODO CALIBRACAO" in s), None)
        medidas = [(t, s) for t, s in pos if s.startswith("angulo = ")]
        periodos = [b[0] - a[0] for a, b in zip(medidas, medidas[1:])]
        mediana = statistics.median(periodos) if periodos else None
        res["T06"] = {
            "ok": (banner is not None and calib is not None and mediana is not None
                   and 0.20 <= mediana <= 0.35 and not falhas),
            "modo": "calibracao", "banner_s": banner, "modo_calibracao_s": calib,
            "linhas_de_medida": len(medidas),
            "periodo_mediano_s": round(mediana, 3) if mediana else None,
            "falhas": falhas[:5],
        }

    # T09 (bancada, nao firmware): o potenciometro esta ligado e estavel? No
    # modo bancada nao ha linha de medida no boot: fica NAO AVALIADO.
    res["T09"] = avaliar_t09(pos)

    # T07: os reles ficam soltos o tempo todo
    por_pino = {nome: {} for nome in RELES}
    configurado = None
    for a in amostras:
        for (nome, p, n, tipo) in PINOS:
            if tipo == "rele":
                classe = estado_pino(a, p, n)[0]
                por_pino[nome][classe] = por_pino[nome].get(classe, 0) + 1
        if configurado is None and all(estado_pino(a, "D", n)[0] == "inativo" for n in (2, 4)):
            configurado = a["t"]
    depois = [a for a in amostras if configurado is not None and a["t"] >= configurado]
    sairam = sum(1 for a in depois
                 if any(estado_pino(a, "D", n)[0] != "inativo" for n in (2, 4)))
    ruins = sum(c.get("ativo", 0) + c.get("duvida", 0) for c in por_pino.values())
    lacunas = [b["t"] - a["t"] for a, b in zip(amostras, amostras[1:])]
    res["T07"] = {
        "ok": bool(amostras) and ruins == 0 and configurado is not None and sairam == 0,
        "amostras": len(amostras), "erros_de_leitura": erros,
        "taxa_hz": round(len(amostras) / args.segundos, 1),
        "maior_lacuna_ms": round(max(lacunas) * 1000, 1) if lacunas else None,
        "liga_e_sentido_em_3v3_desde_s": round(configurado, 3) if configurado is not None else None,
        "amostras_fora_de_3v3_depois_disso": sairam,
        "estados_por_pino": por_pino,
    }

    # T08: recibo e depois amarelo
    segs = segmentos_de_cor(amostras)
    i = next((k for k, (c, _) in enumerate(segs) if c == recibo), None)
    dur = (segs[i + 1][1] - segs[i][1]) if (i is not None and i + 1 < len(segs)) else None
    res["T08"] = {
        "ok": (i is not None and dur is not None and 1.8 <= dur <= 2.5
               and all(c == "amarelo" for c, _ in segs[i + 1:])),
        "sequencia": [[c, round(t, 3)] for c, t in segs],
        "recibo_s": round(dur, 3) if dur is not None else None,
    }

    # Evidencias
    with open(saida / "serial_boot.txt", "w", encoding="utf-8") as f:
        for t, s in linhas:
            f.write(f"{t:+9.3f} s | {s}\n")
    with open(saida / "pinos_boot.txt", "w", encoding="utf-8") as f:
        f.write("t_s,LIGA_PTD4,SENTIDO_PTD2,PTD3,cor_led\n")
        for a in amostras:
            cl = [estado_pino(a, p, n)[0] for (nome, p, n, tipo) in PINOS if tipo == "rele"]
            f.write(f"{a['t']:.4f},{cl[0]},{cl[1]},{cl[2]},{cor_led(a)}\n")
    with open(saida / "resumo_boot.txt", "w", encoding="utf-8") as f:
        json.dump(res, f, ensure_ascii=False, indent=2)

    print("Reles com a CPU parada no reset:",
          json.dumps(res["reles_com_cpu_parada_no_reset"], ensure_ascii=False))
    for tid in ("T05", "T06", "T07", "T08", "T09"):
        if tid in res:
            nota = "  (bancada: nao conta no codigo de saida)" if tid == "T09" else ""
            ok = res[tid]["ok"]
            veredito = "NAO AVALIADO" if ok is None else ("PASSOU" if ok else "FALHOU")
            print(f"{tid}: {veredito}{nota}  "
                  + json.dumps({k: v for k, v in res[tid].items() if k != 'ok'},
                               ensure_ascii=False))
    print("--- serial depois do reset (primeiras 12 linhas):")
    for t, s in pos[:12]:
        print(f"  {t:+7.3f} s | {s}")
    return 0 if all(res[t]["ok"] for t in ("T05", "T06", "T07", "T08") if t in res) else 1


def main():
    logging.basicConfig(level=logging.WARNING, format="pyocd %(levelname)s: %(message)s")
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--uid", help="unique id do probe (pyocd list); padrao: o primeiro")
    ap.add_argument("--porta", default="COM8", help="porta serial da DAPLink")
    sub = ap.add_subparsers(dest="cmd", required=True)
    e = sub.add_parser("estado", help="linha de base, sem reset")
    e.add_argument("--segundos", type=float, default=3.0)
    e.add_argument("--escutar", type=float, default=0.0,
                   help="se nenhum rele estiver acionado, escuta a serial por N s")
    e.add_argument("--saida", help="grava a serie temporal dos pinos neste CSV (T11a)")
    e.add_argument("--enviar", choices=SO_LEITURA,
                   help="manda este comando do modo bancada antes de escutar "
                        "(so comandos que nao acionam rele; padrao de escuta: 10 s)")
    b = sub.add_parser("boot", help="reseta e avalia o boot da v1")
    b.add_argument("--segundos", type=float, default=20.0)
    b.add_argument("--bin", help="build/zephyr/zephyr.bin, para comparar com a flash")
    b.add_argument("--recibo", help="cor esperada do recibo; padrao: a de pisca_led.h")
    b.add_argument("--saida", required=True, help="pasta das evidencias")
    b.add_argument("--forcar", action="store_true",
                   help="reseta mesmo com rele acionado (so com a bateria desligada)")
    r = sub.add_parser("reles", help="T11a: comandos de segurar pela serial e pinos pelo "
                                     "depurador. SO SEM 12 V nos bornes")
    r.add_argument("--sem-12v", action="store_true",
                   help="declara que NAO ha 12 V nos bornes dos reles (obrigatorio)")
    r.add_argument("--saida", required=True, help="pasta das evidencias")
    m = sub.add_parser("pulsos", help="T17: pulsos curtos no motor pela serial e pinos pelo "
                                      "depurador. SO com o motor desacoplado e alguem olhando")
    m.add_argument("--motor-desacoplado", action="store_true",
                   help="declara que o motor esta solto da estrutura e preso na bancada (obrigatorio)")
    m.add_argument("--saida", required=True, help="pasta das evidencias")
    t = sub.add_parser("t18", help="T18: UM pulso, ou so a leitura do N, com a placa solar "
                                   "acoplada. Anexa a serial a um .txt")
    t.add_argument("acao", choices=("ler", "a", "b"), help="ler o N, ou pulso no sentido A/B")
    t.add_argument("ms", type=int, nargs="?", default=0, help="duracao do pulso")
    t.add_argument("--alguem-olhando", action="store_true",
                   help="declara que alguem olha a placa com a mao no fusivel (obrigatorio "
                        "para pulso)")
    t.add_argument("--saida", required=True, help="arquivo .txt da evidencia (anexa)")
    t.add_argument("--nota", default="", help="texto gravado junto, ex.: o angulo medido")
    t.add_argument("--margem", type=int, default=T18_MARGEM_PADRAO,
                   help="recusa o pulso com o N a menos disto de um trilho")
    t.add_argument("--sobe", choices=("a", "b"),
                   help="o sentido que faz o N subir (resultado do T18a)")
    g = sub.add_parser("gira", help="T18g: manda 'gira a|b <graus>' ao modo bancada e "
                                    "registra a serial num .txt")
    g.add_argument("sentido", choices=("a", "b"), help="sentido do primeiro movimento")
    g.add_argument("graus", type=int, help="angulo-alvo, de -85 a +85 (faixa de +-5)")
    g.add_argument("--alguem-olhando", action="store_true",
                   help="declara que alguem olha a placa com a mao no fusivel (obrigatorio)")
    g.add_argument("--saida", required=True, help="arquivo .txt da evidencia (anexa)")
    g.add_argument("--nota", default="", help="texto gravado junto, ex.: o angulo medido")
    args = ap.parse_args()
    return {"estado": cmd_estado, "boot": cmd_boot, "reles": cmd_reles,
            "pulsos": cmd_pulsos, "t18": cmd_t18, "gira": cmd_gira}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
