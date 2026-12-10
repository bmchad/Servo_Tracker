# SPDX-License-Identifier: Apache-2.0
#
# Tracker solar - firmware v1 do projeto real (mega_context/).
# Aplicação Zephyr fora do workspace do west, para a FRDM-KL25Z:
#   west build -b frdm_kl25z
# No MCUXpresso for VS Code, é a configuração de build "build" (CMakePresets.json).

cmake_minimum_required(VERSION 3.28.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(tracker_solar)

# O west só compila o que estiver listado aqui: diferente do PlatformIO, ele
# não pega a pasta lib/ sozinho. Biblioteca nova entra nas DUAS listas: o .c
# em target_sources e a pasta em target_include_directories.
#
# Só entram as sete bibliotecas do projeto real. As outras pastas de lib/ são
# legado do protótipo e ficam fora de propósito (mega_context/duvidas.md,
# DV-21): a lib/ldr, por exemplo, nem compila com o overlay atual.
#
# lib/controle (controle e gira), lib/relogio e lib/terminal/texto.c são C puro: os testes
# no PC (tests/host/rodar.sh) compilam os mesmos arquivos.
target_sources(app PRIVATE
    src/main.c
    src/bancada.c
    src/tracker.c
    lib/controle/controle.c
    lib/controle/gira.c
    lib/relogio/relogio.c
    lib/terminal/texto.c
    lib/terminal/terminal.c
    src/falha.c
    lib/motor_rele/motor_rele.c
    lib/potenciometro/potenciometro.c
    lib/pisca_led/pisca_led.c
    lib/angulo_solar/angulo_incidencia_solar.c
)

target_include_directories(app PRIVATE
    lib/motor_rele
    lib/potenciometro
    lib/pisca_led
    lib/angulo_solar
    lib/controle
    lib/relogio
    lib/terminal
)
