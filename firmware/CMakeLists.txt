# Joker Pedal - RP2040 firmware (pico-sdk 2.x)
#
# Build (PowerShell):
#   $env:PICO_SDK_PATH = "$env:USERPROFILE\pico-sdk"
#   cmake -S firmware -B firmware/build -G Ninja -DPICO_BOARD=pico `
#         -DCMAKE_BUILD_TYPE=Release
#   cmake --build firmware/build
# Output: firmware/build/joker_pedal.uf2  (drag onto RPI-RP2 in BOOTSEL mode)

cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)

project(joker_pedal C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(joker_pedal
    src/main.c
    src/audio.c
    src/knobs.c
    src/fx.c
    src/ui.c
    dsp/effects.c
)

pico_generate_pio_header(joker_pedal ${CMAKE_CURRENT_LIST_DIR}/src/audio.pio)

target_include_directories(joker_pedal PRIVATE src dsp)

target_link_libraries(joker_pedal
    pico_stdlib
    hardware_pio
    hardware_dma
    hardware_adc
    hardware_flash
)

# USB serial for effect commands; UART pins are free on r10 but unused
pico_enable_stdio_usb(joker_pedal 1)
pico_enable_stdio_uart(joker_pedal 0)

pico_add_extra_outputs(joker_pedal)   # .uf2 / .bin / .hex / .dis / .map