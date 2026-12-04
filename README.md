# Pedal Joker

![Pedal Joker — PCB render](image.png)

![MCU](https://img.shields.io/badge/MCU-RP2040%20%C2%B7%20dual%20Cortex--M0%2B%20%40%20133%20MHz-C8102E)
![Audio](https://img.shields.io/badge/%C3%A1udio-24%20bit%20%C2%B7%2048%20kHz-1E90FF)
![Sim](https://img.shields.io/badge/simulado-LTspice%2026.1%20%2B%20testbench%20C-2EA44F)
![License](https://img.shields.io/badge/licen%C3%A7a-MIT-yellow)

**Um pedal de guitarra digital, aberto e reprogramável.** O hardware é fixo e barato;
o efeito é software. Grave o firmware pelo USB-C e transforme o pedal em overdrive,
delay, chorus, tremolo, reverb — ou em qualquer coisa que você conseguir escrever em C.

---

## O que é

O Pedal Joker é um pedal DSP baseado no **RP2040** (o chip do Raspberry Pi Pico) com um
caminho de áudio de alta qualidade: ADC **PCM1808** (24 bit, 99 dB) na entrada e DAC
**PCM5102A** (32 bit, 112 dB) na saída. O sinal da guitarra entra, é convertido para
digital, processado amostra a amostra pelos dois núcleos do RP2040 e volta para o
amplificador — com latência seca de **0 amostras**.

Este repositório contém o **hardware completo** (netlist + Gerbers prontos para JLCPCB),
o **núcleo DSP em C** (float32 + Q15 ponto-fixo) e os **relatórios de simulação** com
números medidos no LTspice e em testbench compilado.

## Hardware

| Parâmetro | Valor |
|---|---|
| MCU | RP2040 — dual Cortex-M0+ @ 133 MHz, 264 KiB SRAM |
| Flash | W25Q16JV 2 MiB (QSPI) |
| ADC | TI PCM1808 — 24 bit / 96 kHz, 99 dB DR, entrada 3 Vp-p |
| DAC | TI PCM5102A — 32 bit / 384 kHz, 112 dB DR, saída 2,1 Vrms |
| Front-end | MCP6002 rail-to-rail, buffer de entrada unity-gain |
| Interface | 3 knobs (ADC0–2), BOOTSEL + RESET, SWD, USB-C |
| PCB | 80 × 60 mm, 2 camadas, 59 componentes (23 únicos) |
| Alimentação | USB-C 5 V → AP2112K-3.3 (LDO) |

### Caminho de sinal

```
Guitarra ── J2 ── C33 100n ──┬── MCP6002 (buffer) ── R12 1k ── C23 1µ ── PCM1808 ── I2S ── RP2040
                           └── R11 1M ── BIAS 2,5 V                                            │
                                                                                        [ DSP Q15 ]
Amplificador ── J3 ── C30 1µ ──┬── R7 10k ── PCM5102A OUTL ── I2S ──────────────────────────────┘
                             └── R8 1k ── GND
```

### Pinout do RP2040

| GPIO | Função | | GPIO | Função |
|---|---|---|---|---|
| 8 | MCLK (PIO) | | 26 | Knob 1 (ADC0) |
| 9 | ADC_DOUT (I2S RX) | | 27 | Knob 2 (ADC1) |
| 10 | BCK (I2S clock) | | 28 | Knob 3 (ADC2) |
| 11 | LRCK (I2S frame) | | 24/25 | SWD |
| 12 | DAC_DIN (I2S TX) | | 46/47 | USB |

## Simulações e medições

O circuito analógico foi simulado no **LTspice 26.1.1** (AC, transiente e ruído) e o DSP
em um **testbench C compilado** a partir do código de produção. Resultados completos:

- 📄 [Relatório do front-end analógico (LTspice)](docs/reports/analog_frontend.md)
- 📄 [Relatório dos efeitos DSP (THD, latência, CPU, Q15)](docs/reports/dsp_effects.md)

### Resumo — analógico (LTspice)

| Métrica | Medido |
|---|---|
| Impedância de entrada @ 1 kHz | **1,00 MΩ** (amigável a captadores passivos) |
| Ganho na banda de guitarra (82 Hz – 10 kHz) | **−0,24 dB … −0,23 dB** (praticamente plano) |
| Corte inferior (−3 dB) | **3,3 Hz** |
| Saída FS (carga 100 kΩ) | **189 mVrms** (−20,9 dB), corte em 1,6 Hz |
| Headroom (palhetada de 600 mVpk) | **8,2 dB** sem clipar |
| Ruído total / faixa dinâmica | **12,7 µVrms / 98,4 dB** (limitado pelo ADC) |
| Estabilização do BIAS (99%) | **2,33 s** → firmware deve silenciar a saída no boot |

![LTspice AC](docs/reports/figures/ltspice_bode.png)

### Resumo — DSP (testbench C, 48 kHz)

| Efeito | THD / comportamento | Latência (seca) | Erro Q15 vs float |
|---|---|---|---|
| Overdrive | 27,3% THD @ drive 8 (série harmônica musical) | 0 amostras | −80,9 dB |
| Delay 250 ms | eco com feedback 0,4 | 0 amostras | −80,0 dB |
| Tremolo 5 Hz | LFO senoidal, depth 0,8 | 0 amostras | −80,3 dB |
| Chorus 0,8 Hz | delay fracionário ±3 ms | 0 amostras | −60,8 dB |
| Reverb (room 0,7) | Freeverb: 8 combs + 4 allpass, RT60 1,78 s | 0 amostras | −47,1 dB |

| Recurso no RP2040 | Estimativa |
|---|---|
| CPU com os 5 efeitos empilhados (Q15 + I2S) | **~13% de um núcleo @ 133 MHz** |
| RAM dos 5 efeitos (Q15) | **~69 KiB de 264 KiB** |
| Throughput no host (Q15) | 1,5 – 13,8 ns/amostra |

![DSP waveforms](docs/reports/figures/dsp_pluck_effects.png)

> O caminho Q15 (ponto-fixo) existe porque o RP2040 **não tem FPU** — as versões float
> usam `sinf` por software e custam ~2000+ ciclos. O Q15 usa multiplicação de 1 ciclo
> e LUT de seno interpolada.

## Estrutura do repositório

```
├── image.png                  # render da placa
├── hardware/
│   ├── netlist.json           # netlist completa (componentes + nets)
│   └── r10/                   # Gerbers, BOM, PickAndPlace, drills (JLCPCB-ready)
├── firmware/
│   ├── dsp/effects.h / .c     # núcleo DSP: float32 + Q15, sem malloc, portável
│   ├── src/                   # firmware RP2040: I2S PIO+DMA, knobs, UI, main
│   └── CMakeLists.txt         # build pico-sdk → joker_pedal.uf2
├── sim/
│   ├── ltspice/*.cir          # netlists SPICE do front-end (valores do netlist.json)
│   ├── bench.c                # testbench host: sinais de teste, THD, latência, benchmark
│   ├── ltspice_analysis.py    # lê os .raw do LTspice → figuras + relatório
│   └── dsp_analysis.py        # lê os dumps do bench → figuras + relatório
└── docs/reports/              # relatórios gerados + figuras
```

## Como reproduzir

Pré-requisitos: [LTspice](https://www.analog.com/ltspice), clang/gcc, Python 3.12+
(`pip install numpy scipy matplotlib spicelib`).

```powershell
# 1. Testbench DSP: compila o código de produção, mede e gera o estímulo pluck.pwl
clang -O2 -Ifirmware/dsp -o sim/out/bench sim/bench.c firmware/dsp/effects.c -lm
sim/out/bench sim/out

# 2. Simulação do circuito no LTspice (batch)
cd sim/ltspice
LTspice.exe -Run -b input_chain.cir      # AC da entrada
LTspice.exe -Run -b output_100k.cir      # AC da saída (10k / 100k / 1Meg)
LTspice.exe -Run -b transient.cir        # palhetada (usa ../out/pluck.pwl)
LTspice.exe -Run -b settling.cir         # estabilização do BIAS
LTspice.exe -Run -b input_noise.cir      # análise de ruído 20 Hz–20 kHz
cd ../..

# 3. Gera figuras e relatórios
py sim/ltspice_analysis.py
py sim/dsp_analysis.py
```

## Firmware

Firmware completo para o RP2040 em `firmware/`, construído com o **pico-sdk 2.1.1**
(testado com ARM GCC 12.2 + CMake 3.31 + Ninja):

- **I2S full-duplex via PIO + DMA** — o PIO0 gera MCLK (12,2888 MHz), BCK
  (3,0722 MHz) e LRCK (48,003 kHz) com razão MCLK/BCK **exatamente 4:1**
  (exigência do PCM1808 em modo slave; erro de fs vs 48 kHz: +64 ppm).
  4 canais DMA em ping-pong entregam blocos de 64 frames (1,33 ms);
  a CPU processa um bloco enquanto o DMA transmite o outro.
- **Caminho Q15** — overdrive, delay, tremolo, chorus e reverb Freeverb
  (o RP2040 não tem FPU); ~13% de CPU @ 125 MHz, sobra para USB/UI.
- **Knobs** (GPIO26–28) — ADC 12 bits com suavização EMA e histerese;
  parâmetros atualizados **sem zerar os buffers** (sem cliques ao girar).
- **Troca de efeito com crossfade de 10 ms** — dois bancos de estado A/B.
- **Proteção de boot** — mute de 2,5 s + ramp de ~230 ms (o BIAS leva 2,33 s
  para estabilizar, medido no LTspice) e DC blocker na entrada.
- **Preset na flash** — efeito favorito salvo no último setor da W25Q16.

### Controles

A placa r10 não tem botão nem LED, então:

- **Botão opcional** GPIO15 → GND (pull-up interno): toque = próximo efeito,
  segurar 1 s = salvar preset de boot.
- **USB CDC serial** (qualquer terminal): `help`, `fx <0-4|overdrive|delay|tremolo|chorus|reverb>`,
  `next`, `save`, `status`.

### Mapa dos knobs

| Efeito      | Knob 1            | Knob 2               | Knob 3 |
|-------------|-------------------|----------------------|--------|
| overdrive   | drive 1–20        | tone 800 Hz–8 kHz    | level  |
| delay       | tempo 50–350 ms   | feedback 0–0,85      | mix    |
| tremolo     | rate 0,5–12 Hz    | depth                | level  |
| chorus      | rate 0,3–3 Hz     | depth 2–12 ms        | mix    |
| reverb      | room (fb 0,70–0,98) | damp 0–0,4         | mix    |

### Compilar e gravar

Pré-requisitos: [pico-sdk 2.1.1](https://github.com/raspberrypi/pico-sdk)
(com o submódulo `lib/tinyusb`), ARM GCC `arm-none-eabi`, CMake 3.13–3.31, Ninja.

```powershell
$env:PICO_SDK_PATH = "$env:USERPROFILE\pico-sdk"
cmake -S firmware -B firmware/build -G Ninja -DPICO_BOARD=pico -DCMAKE_BUILD_TYPE=Release
cmake --build firmware/build
```

Gravação **sem programador externo**: segure BOOTSEL ao conectar o USB-C →
a placa monta como `RPI-RP2` → arraste o UF2 pré-compilado **`firmware/joker_pedal.uf2`**
(ou `firmware/build/joker_pedal.uf2` se você compilou).

## Roadmap

- [x] Núcleo DSP Q15 validado (overdrive, delay, tremolo, chorus, reverb)
- [x] Driver I2S via PIO + DMA (GPIO 8–12, MCLK/BCK/LRCK gerados pelo PIO)
- [x] Leitura dos knobs com filtro (ADC0–2) e atualização sem cliques
- [x] Mute/ramp de saída nos primeiros ~2,5 s (thump do BIAS)
- [x] Bootloader USB (arrastar `.uf2`) + seleção de efeito (botão GPIO15 / USB) + preset na flash
- [x] Reverb Freeverb (RT60 1,78 s @ room 0,7, medido por integração de Schroeder)
- [ ] Simulação de gabinete / IR loader (há ~85% de CPU e ~110 KiB de RAM sobrando)

## Fabricação

Os arquivos de `hardware/r10/` estão prontos para a **JLCPCB** (ou similar):
Gerbers 2 camadas, máscara verde, serigrafia branca, 80 × 60 mm, 1,6 mm.
Para montagem SMT, envie `BOM.csv` + `PickAndPlace.csv` (todos os componentes têm
código LCSC). Instruções detalhadas em `hardware/r10/README.txt`.

## Licença

[MIT](LICENSE) — use, modifique, fabrique e venda à vontade.