# Calibration

Every meter leaves the factory with a calibration record. This firmware reads it but never writes
it. On top of it you can add your own calibration: short and open for your clips, an optional load
reference, and the battery input's zero.

## The chain

Each LCR block goes through these steps, as complex values:

1. **Hardware model** (`hwmodel.c`): removes the amplifiers' bandwidth, the channel delay and the
   feedback capacitance (see [measurement.md](measurement.md#the-hardware-model)).
2. **Factory magnitude:** the factory |Z| table at 1 kHz, mapped piecewise-linearly from the
   measured points back to the nominal ones. The other frequency rows of that table mix in gain and
   capacitance effects that the model already handles, so they are not used.
3. **Short:** Z − Zshort, per frequency and level.
4. **Open:** Z = (Zm − Zs) / (1 − (Zm − Zs) · Yopen), which removes the stray admittance.
5. **Load** (optional): one complex factor from a known reference.

Without your own short and open, step 2's map alone is applied.

Settings > Calibration > **Corrections off** shows raw values (RAW in the status bar). So does
`CAL OFF` over USB.

## Your own calibration

![Zeroing your clips](img/measuring/zero.png)

| Step | How | Accepted when |
|---|---|---|
| Short | clips shorted together, FUNC | below 1 Ω, steady within ±10 mΩ |
| Open | clips open and apart, FUNC | above 50 kΩ |
| Load | choose the reference value, enter its exact value, FUNC | within 0.8–1.25 of the entered value |

- Short and open measure all 5 frequencies at all 3 levels. Up to 6
  windows are tried per point before a step fails.
- Do them with the clips or pins you measure with. Do them again when you change clips.
- REL zeroes a single reading by hand, without storing anything.

## The battery input

- **Cal: batt. short** (needs nothing): short the probes, force to sense. It measures the zero in
  each of the four amplifier states (sense 20 or 200, ×35 or ×385), because the zero depends on the
  state: from −0.1 mΩ to +3 mΩ.
- **Cal: batt. V ref:** skip it unless your source is clearly better than 0.2 %, the stock
  specification. A worse reference makes the meter worse, and the firmware accepts anything within
  −20/+25 %.
- **Cal: batt. R ref:** the LCR side can serve as a transfer standard. Measure a 0.1–1 Ω resistor
  there (short and open done, 1 kHz, 0.6 V), then on the battery probes. Calibrate only if they
  clearly differ. It is one factor for all resistances, and a 20–90 mΩ cell may use a different
  state than the resistor.

With the four-state zero, a 10 Ω resistor reads 9.9096 Ω on the battery probes against 9.9143 Ω on
the LCR side (−0.05 %).

## Where it is stored

| Address | Contents |
|---|---|
| 0x080FE000, 0x080FE800 | your calibration: two copies, each with a CRC and a sequence number |
| 0x080FD000, 0x080FD800 | the settings, the same way |
| 0x080FF000 | the factory record, read only |

`CAL:EXPORT?` backs your record up as hex, and `CAL:IMPORT …` restores it ([scpi.md](scpi.md)). A
newer firmware takes over an older record version.

## The factory record

0xCFC bytes at 0x080FF000, with magic 0x12345678 at both ends. `fw/src/calstore.c` reads it. All
values are little-endian floats.

| Offset | Size | Contents |
|---|---|---|
| 0x000 | 4 | magic 0x12345678 |
| 0x004 | 0x2D0 | factory backup of the \|Z\| table (same shape as 0x5A4) |
| 0x2D4 | 0x2D0 | factory backup of the phase table (same shape as 0x874) |
| 0x5A4 | 0x2D0 | **\|Z\| table**: 5 frequencies {100, 120, 1 k, 10 k, 100 k} × 3 levels {0.1, 0.3, 0.6 V} × 12 points; entry at `base + fi*0x90 + li*0x30` |
| 0x874 | 0x2D0 | measured phase (degrees) at each point, same shape; not used |
| 0xB44 | 0x38 | factory backup of the battery calibration |
| 0xB7C | 0x38 | **battery calibration**: 8 resistance points (0, 1 m, 10 m, 100 m, 1, 10, 100 Ω, 1 kΩ), then 6 voltage points (−60, −10, −1, 1, 10, 60 V), as measured raw values |
| 0xBB4 | 0x78 | stock open/short offsets per frequency and level; not used |
| 0xC2C–0xCF7 | | stock user settings; not used |
| 0xCF8 | 4 | magic 0x12345678 |

- **The |Z| table's 12 points** are the raw readings of the calibration standards: 0 Ω, 10 mΩ,
  100 mΩ, 1 Ω, 10 Ω, 100 Ω, 1 kΩ, 10 kΩ, 100 kΩ, 1 MΩ, 10 MΩ and open.
- A reading is mapped piecewise-linearly from these back to the nominal values, extrapolating the
  end segments.
- If the active short point is not below the 10 mΩ point (a stock "zero" done with poor probes),
  the factory backup's short point is used instead.

`CAL:TABLES?` prints the decoded tables. `CAL:DUMP?` prints the raw page.
