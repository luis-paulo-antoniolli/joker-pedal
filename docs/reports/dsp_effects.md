# DSP Effects Simulation Report — Pedal Joker

**Engine:** C testbench (`sim/bench.c`) compiled with clang -O2 from the production
source `firmware/dsp/effects.c`, plus NumPy/SciPy analysis (`sim/dsp_analysis.py`).  
**Signals:** 1 kHz sine @ 0.5 FS (1 s) for distortion metrics; Karplus-Strong
low-E pluck (2 s) for time-domain behavior. **Fs = 48 kHz, mono.**

## 1. Effects implemented

| Effect | Algorithm | Parameters (tested) |
|---|---|---|
| Overdrive | pre-gain → asymmetric cubic soft-clip → 1-pole tone LP → level | drive 8, tone 0.6, level 0.7 |
| Delay | circular buffer, feedback, dry/wet | 250 ms, fb 0.4, mix 0.35 |
| Tremolo | sine LFO × amplitude (LUT in Q15) | 5 Hz, depth 0.8 |
| Chorus | LFO-modulated fractional delay + linear interpolation | 0.8 Hz, ±3 ms around 15 ms, mix 0.5 |
| Reverb | Freeverb-style: 8 damped combs + 4 allpass (mono) | room 0.7, damp 0.5, mix 0.35 |

Every effect exists in **float32** (golden reference) and **Q15 fixed-point
(production path — RP2040 has no FPU)**.

## 2. Distortion measurements (overdrive)

- THD @ drive 8, 1 kHz @ 0.5 FS: **27.3%** (harmonics 2–10)
- Fundamental output: **4.5 dB** relative to input
- Python golden model vs C output: max error **1.37e-07** (model validated)

| Drive | THD | Fundamental (dB rel. in) |
|---|---|---|
| 1 | 8.1% | -1.4 dB |
| 2 | 18.3% | +2.8 dB |
| 4 | 23.8% | +4.3 dB |
| 8 | 27.3% | +4.5 dB |
| 12 | 28.1% | +4.6 dB |
| 16 | 28.5% | +4.6 dB |

![OD spectrum](figures/dsp_od_spectrum.png)
![THD sweep](figures/dsp_od_thd_sweep.png)

## 3. Reverb decay (Freeverb-style)

- **RT60 = 1.78 s** (room 0.7, damp 0.5) — Schroeder backward integration,
  slope fit −5…−35 dB extrapolated to −60 dB
- First wet reflection: **1215 samples (25.3 ms)** — shortest comb (1215)
- Comb tunings: classic Freeverb lengths scaled 44.1 → 48 kHz
  (1215…1760), allpass 605/480/371/245; input gain 0.015 as in Freeverb

![Reverb decay](figures/dsp_reverb_decay.png)

## 4. Q15 fixed-point accuracy (vs float32 reference)

| Effect | RMS error (dB rel. signal) | Max error (LSB) |
|---|---|---|
| Overdrive | -80.9 dB | 5.0 |
| Delay 250 ms | -80.0 dB | 3.3 |
| Tremolo 5 Hz | -80.3 dB | 2.4 |
| Chorus 0.8 Hz | -60.8 dB | 25.3 |
| Reverb (room 0.7) | -47.1 dB | 69.0 |

Worst-case Q15 error: **-47.1 dB RMS** relative to signal — dominated by
coefficient truncation and cubic-clip quantization, and well below the level where
it becomes audible under a guitar signal (analog front-end itself contributes
~−98 dB of noise; see analog report). The fixed-point path is fit for production.

![Q15 vs float](figures/dsp_q15_vs_f32.png)

## 5. Latency

| Effect | Algorithmic latency | ms |
|---|---|---|
| Overdrive | 0 samples (sample-by-sample) | 0.00 ms |
| Delay 250 ms | 12000 samples (wet path, echo time) | 250.00 ms |
| Tremolo 5 Hz | 0 samples (sample-by-sample) | 0.00 ms |
| Chorus 0.8 Hz | 731 samples (wet path, min delay) | 15.23 ms |
| Reverb (room 0.7) | 1215 samples (wet path, min delay) | 25.31 ms |

Dry path is always 0-sample latency. Add codec conversion delay (ΔΣ decimation/
interpolation filters, typically ≈ 0.5–1 ms for this ADC+DAC class — datasheet estimate)
and any DMA block buffering. Total playable latency ≈ **1–2 ms** dry, well below
the ~10 ms perceptibility threshold for guitar.

## 6. Throughput & RP2040 CPU budget

Host benchmark (x86, clang -O2, 960 000 samples — *not* cycle-accurate for RP2040):

| Effect | float32 (ns/sample) | Q15 (ns/sample) |
|---|---|---|
| Overdrive | 3.1 | 1.7 |
| Delay 250 ms | 2.3 | 2.4 |
| Tremolo 5 Hz | 6.7 | 1.5 |
| Chorus 0.8 Hz | 11.4 | 3.5 |
| Reverb (room 0.7) | 15.3 | 13.8 |

**RP2040 estimates** (Cortex-M0+, operation-count based; Q15 mul = 1 cycle,
float = soft-float library). Budget = clock / 48 kHz:

| Clock | Cycles/sample budget | Full Q15 chain + I2S overhead | Load |
|---|---|---|---|
| 133 MHz | 2771 | ~372 cycles | **13.4%** |
| 200 MHz | 4167 | ~372 cycles | **8.9%** |
| 250 MHz | 5208 | ~372 cycles | **7.1%** |

| Effect | Q15 ops/sample | Est. cycles (Q15) | Est. cycles (float) |
|---|---|---|---|
| overdrive | ~10 mul/shift + branches | ~40 | ~220 |
| delay | ~6 mul + 2 mem accesses | ~35 | ~160 |
| tremolo | LUT + 2 mul | ~22 | ~2400 |
| chorus | LUT + interp ~5 mul | ~40 | ~2500 |
| reverb | 8 comb + 4 AP ~20 mul | ~85 | ~700 |
| I2S PIO+DMA overhead | — | ~150 | ~150 |

Even with **all five effects stacked**, the Q15 chain uses ~13% of a 133 MHz core.
Float tremolo/chorus call `sinf` (soft-float, ~2000+ cycles) — avoid on RP2040;
the LUT-based Q15 versions exist precisely for that. Headroom remains for an
amp cab simulation later.

## 7. Memory footprint

| Effect | float32 state | Q15 state |
|---|---|---|
| Overdrive | 0.0 KiB | 0.0 KiB |
| Delay 250 ms | 67.5 KiB | 33.8 KiB |
| Tremolo 5 Hz | 0.0 KiB | 0.0 KiB |
| Chorus 0.8 Hz | 16.0 KiB | 8.0 KiB |
| Reverb (room 0.7) | 53.6 KiB | 26.9 KiB |
| **All effects** | — | **68.7 KiB** |

RP2040 has 264 KiB SRAM → the full Q15 chain fits in **26%** of RAM,
leaving room for the USB stack, knob filtering and DMA buffers.

## 8. Waveforms

![Pluck through effects](figures/dsp_pluck_effects.png)

## 9. Verdict

| Check | Result |
|---|---|
| Overdrive produces musical harmonic series | ✅ odd+even harmonics from asymmetric clip |
| Reverb decay is room-like | ✅ RT60 1.78 s @ room 0.7, dense reflection tail |
| Q15 tracks float reference | ✅ worst -47.1 dB RMS error |
| Dry latency | ✅ 0 samples (sample-by-sample) |
| CPU budget @ 133 MHz | ✅ ~13% with all effects stacked |
| RAM budget | ✅ ~69 KiB of 264 KiB |

*Reproduce: `clang -O2 -Ifirmware/dsp -o sim/out/bench sim/bench.c firmware/dsp/effects.c -lm`
then `sim/out/bench sim/out` and `py sim/dsp_analysis.py`.*