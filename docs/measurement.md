# How a reading is made

This page describes the LCR engine (`fw/src/analog.c`, `meas.c`, `range.c`, `hwmodel.c`,
`calib.c`). The pins and the parts are in [hardware.md](hardware.md).

![How a reading is made](img/hardware/reading.png)

## Stimulus

DAC1 plays a sine table in a loop by DMA. A timer paces it at f × N.

| f | points per period N | band filter (PB1, PB2) | amplitude factor |
|---|---|---|---|
| < 110 Hz | 960 | 0, 0 | 4.61 |
| < 130 Hz | 960 | 0, 0 | 5.33 |
| < 1100 Hz | 960 | 0, 1 | 4.58 |
| < 11 kHz | 480 | 1, 0 | 4.16 |
| ≥ 11 kHz | 48 | 1, 1 | 4.22 |

- The table is `code[i] = 2047.5 × (1 + A·sin(2πi/N)/3.3) + offset/1.65 × 2047.5`, where A is the
  level times the band's factor. The factor makes up for the analog filter's loss.
- The levels are 0.6, 0.3 and 0.1 V.
- **ECAP** adds a 0.5 V DC bias and limits the level to 0.3 V.
- The DAC that is not playing sits at mid-scale.
- **Battery mode** plays 1 kHz on DAC2 at 0.1, 0.3, 0.7 or 1.4 V, without the band factor.

## Sampling

- A second timer triggers ADC1 (voltage) and ADC3 (current) together. Two DMA channels fill
  128-sample frames:

  | f | sample rate | one frame covers |
  |---|---|---|
  | < 10 kHz | 128 × f | 1 period |
  | 10 kHz to < 100 kHz | 32 × f | 4 periods |
  | 100 kHz | 8 × f | 16 periods |

- Sampling is **coherent**: every frame holds a whole number of periods. A single-bin DFT at the
  test frequency then gives the fundamental of each channel exactly, with no window.
- The ADCs run continuously into a ring of 32 frame buffers, synchronised to the DAC's period, so
  no frame is lost between blocks.
- **Blocks:** about 100 ms of frames, captured without gaps, are summed as complex values. A whole
  block spans whole periods of 50 Hz and 60 Hz, so mains hum picked up by a high-impedance part
  cancels in the sum.

## Impedance

For each block:
- Z = (V ÷ I) × R_range × (current gain ÷ voltage gain), as complex values.
- R_range is 100 Ω, 1 kΩ, 10 kΩ or 100 kΩ.
- The gains are the PGA113 steps: ×1, 2, 5, 10, 20, 50, 100 or 200.

The derived values follow from Z and the frequency:
- Rs, Xs, Cs and Ls (series), and Rp, Xp, Cp and Lp (parallel);
- θ, D = 1/Q, and ESR.

The AUTO model uses parallel from 10 kΩ up.

## Ranging

The range ladder has 14 steps. Each is a range resistor and a current gain:

| Step | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| resistor | 100 | 100 | 100 | 1k | 1k | 1k | 10k | 10k | 10k | 100k | 100k | 100k | 100k | 100k |
| current gain index | 0 | 1 | 2 | 0 | 1 | 2 | 0 | 1 | 2 | 0 | 1 | 2 | 3 | 4 |

- **Voltage chain:** the gain goes up while the signal is below 1400 counts peak to peak, and down
  near the rails. At 100 kHz the gain can go up to ×50 (×100 otherwise).
- **Current chain:** the step goes up below 1100 counts and down above 2900. AUTO stops at step 12.
- **What the firmware adds to that scheme:**
  - **The rails are judged over a whole mains period**, not one 1 ms frame. A high-impedance part
    picks up 50/60 Hz, which moves single frames by hundreds of counts.
  - **A failed raise is remembered** for 3–24 s, or until the signal changes by 30–40 %, so the
    range doesn't oscillate.
  - **The current amplifier is kept in its linear range.** It is a transimpedance amplifier: linear
    to about 1760 counts at gain ×1, 15 % off at 2800, limiting near 3900. A step is refused if the
    current divided by its gain would exceed about 1850 counts. A raise must be predicted to stay
    below 1700, and a reading above 2000 is refused as saturated.
- **RANGE HIGH** uses the 100 kΩ resistor with every gain and no limits, for very high impedances.

## The hardware model

Some errors follow the hardware state (gain, range resistor, frequency), not the part. The firmware
divides them out of every block before anything else (`hwmodel.c`).

| Effect | Value |
|---|---|
| PGA113 bandwidth, voltage chain, gain 2/5/10/20/50/100 | 33.7 / 4.90 / 2.97 / 1.06 / 0.66 / 0.303 MHz, single pole |
| the same, current chain | ×2 28.6 MHz, ×5 5.6 MHz; higher gains as the voltage chain |
| delay between the channels | 120.5 ns (−0.43° at 10 kHz, −4.3° at 100 kHz) |
| feedback capacitance of the current amplifier | 2.3 pF on the 10 kΩ range, 6.8 pF on the 100 kΩ range, plus a higher-order term for the 100 kΩ range |

With the model applied:
- a film capacitor reads −89.96° at 1 kHz, and −90.01 to −89.99° at 10 kHz, at all three levels;
- a 93 µH coil keeps its phase within 0.1° between levels at 10 kHz;
- the same part on the 10 kΩ and the 100 kΩ range agrees within 0.06° (10 kHz) and 0.3°
  (100 kHz).

The constants were fitted on one meter, so they show consistency. The absolute phase still rests on
a capacitor being nearly ideal.

## Corrections and the readout

After the model:
1. The factory calibration table at 1 kHz gives the magnitude.
2. Your short, open and load calibration is applied, as complex values per frequency and level.

See [calibration.md](calibration.md). Then the readout window and the guard decide what is shown
([usage.md](usage.md#when-a-reading-counts)).

## Battery mode

- The AC current flows through the force pair. The sense pair goes through ×35 or ×385 and a sense
  divider (20, 200 or 2000) to ADC1. The current goes to ADC3.
- R = Re(V · conj I) / |I|² × sense ÷ gain. Above 200 Ω the probes count as open.
- **Ranging:**
  - a small signal raises the amplitude (0.1 → 1.4 V), then the sense divider, then the gain;
  - an overload goes back the other way.
- Each amplifier state has its own zero and gain. The zero comes from your **Cal: batt. short**.
  The gains come from the factory points 0.1 Ω, 1 Ω and 10 Ω.
- The CS1237 measures the DC voltage, corrected by the factory voltage table.

## Known limits

- **100 kHz:** the phase depends on the level by up to about 1°. The model does not cover this
  amplitude-dependent lag. Not usable above about 100 kΩ: stray capacitance dominates.
- **USB connected:** high impedances get noisy, and are wrong at 100 kHz (a false parallel
  conductance through the PC's ground). Unplug the cable for those.
- **Small signals:** the ADC path loses about 2 counts peak to peak around mid-scale, so low-ohm
  parts at 0.1 V read a little off.
- **Absolute accuracy** rests on the factory tables. No precision reference has been used.
- **Battery, about 1–5 Ω:** where two amplifier states meet, their gains differ by about 1.7 %.
  Which state the factory used for each point is inferred.
