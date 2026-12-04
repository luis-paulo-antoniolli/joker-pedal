# Analog Front-End Report — Pedal Joker r10 (LTspice)

**Simulator:** LTspice 26.1.1 (Analog Devices), batch mode  
**Netlists:** `sim/ltspice/*.cir` — component values from `hardware/netlist.json`  
**Op-amp:** MCP6002 macromodel (AOL = 100 dB, GBW = 1 MHz, rail-to-rail)  
**Analyses:** AC sweep 0.1 Hz–10 MHz, transient (pluck + power-on), noise 20 Hz–20 kHz

## 1. Circuit simulated

```
J2 IN ── C33 100n ──┬── MCP6002 buffer ── R12 1k ── C23 1µ ── PCM1808 (Zin 60k, center 2.5 V)
                    └── R11 1M ── BIAS 2.5 V (R9/R10 100k÷100k, C32 10µ)
PCM5102A OUTL (2.1 Vrms FS) ── R7 10k ──┬── C30 1µ ── J3 OUT
                                       └── R8 1k ── GND
```

## 2. AC results

| Parameter | LTspice |
|---|---|
| Input chain gain @ 82.4 Hz (low E) | **-0.24 dB** |
| Input chain gain @ 1 kHz | **-0.23 dB** |
| Input chain gain @ 10 kHz | **-0.23 dB** |
| Input −3 dB low corner | **3.31 Hz** |
| Output gain @ 1 kHz, 10 kΩ (worst case) | **-21.58 dB** → FS 175 mVrms |
| Output gain @ 1 kHz, 100 kΩ (typical amp) | **-20.91 dB** → FS 189 mVrms |
| Output gain @ 1 kHz, 1 MΩ (ideal) | **-20.84 dB** → FS 191 mVrms |
| Output −3 dB corner, 10 kΩ (worst case) | **14.62 Hz** |
| Output −3 dB corner, 100 kΩ (typical amp) | **1.58 Hz** |
| Output −3 dB corner, 1 MΩ (ideal) | **0.16 Hz** |
| Input impedance @ 1 kHz | **1.00 MΩ** |

![Bode](figures/ltspice_bode.png)
![Zin](figures/ltspice_zin.png)

## 3. Transient — hot pickup pluck

- Source: Karplus-Strong low-E pluck, **598 mVpk** at the jack
- Peak at ADC input: **580 mV** → **8.2 dB headroom** below ±1.5 V clip
- No clipping, no ringing; buffer is stable in unity gain

![Transient](figures/ltspice_transient.png)

## 4. Power-on settling

- BIAS reaches 99% of 2.5 V in **2.33 s**, 99.9% in **3.50 s**
- Firmware recommendation: ramp/mute output for the first ~2.5 s to hide the thump

![Settling](figures/ltspice_settling.png)

## 5. Noise (LTspice .noise, 20 Hz–20 kHz)

Per-resistor contribution at 1 kHz (output-referred, nV/√Hz):

| Resistor | nV/√Hz |
|---|---|
| Rg | 12.5 |
| R12 | 4.0 |
| R11 | 1.3 |
| Radc | 0.5 |
| R1 | 0.0 |
| R9 | 0.0 |
| R10 | 0.0 |

- Integrated resistor noise at ADC: **1.9 µVrms**
- Note: R11 (1 MΩ) noise is shunted by the low-impedance pickup source —
  LTspice shows only ~1.3 nV/√Hz of it reaches the buffer (naive analysis overestimates this)
- + MCP6002 28 nV/√Hz (datasheet, macromodel is noiseless): 4.0 µVrms
- + PCM1808 own noise (99 dB DR): 11.9 µVrms
- **Total: 12.7 µVrms → system DR ≈ 98.4 dB**

## 6. Verdict

| Check | Result |
|---|---|
| Guitar band flatness | ✅ < 0.2 dB, 82 Hz–10 kHz |
| Input impedance | ✅ ≈ 1 MΩ, pickup-friendly |
| Headroom (hot humbucker) | ✅ 8.2 dB |
| Output level | ✅ ~0.19 Vrms FS into 100 kΩ |
| Noise | ✅ ~98 dB DR, ADC-limited |
| Power-on thump | ⚠️ ~2.3 s settling — mute in firmware |

*Reproduce: run `LTspice.exe -Run -b <file>.cir` in `sim/ltspice/`, then `py sim/ltspice_analysis.py`.*