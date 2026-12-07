# Changelog

## v1.3.0

**Signal input, checked against a PicoScope**
- The volt readings of the signal tools were half the real value on the Kelvin input: the input
  amplifier's gain is 1, not 2. KELVIN now reads within 1–2 %, BATTERY within 0.5 %.
- The tools' second input is **BATTERY** (×35, about ±47 mV). The ×385 input is gone.
- The Kelvin input is shown the right way up; it is linear to about ±0.35 V.

**Oscilloscope and spectrum**
- Scope readouts are averaged over 0.5 s and stay in fixed columns.
- Settings > **Scope min. scale** (default 100 mV/div), **Spectrum min. top** (default −10 dBV)
  and **Spectrum bottom** (default −80 dBV) keep noise alone from filling the screen. DTMF and the
  ham modes follow the same scale.
- Spectrum: a manual scale (SCALE MIN MAX) and a **waterfall** of the last 8 s, also in the PC
  window.
- **SETUP long** opens the settings from every tool, and leaving them returns to the tool.

**Logic analyzer**
- UART at 115200 from a 3.3 V USB-serial adapter decodes cleanly: typing, pastes and bursts.
  - The decoder measures the edge skew of an overdriven input and samples in the middle of the bit.
  - A line at rest keeps its thresholds, so typing with pauses no longer turns noise into text.
  - The keys typed before the automatic baud rate is found are decoded afterwards.
- **Logic probe:** HOLD long > Probe 1 / Probe 2. A short high beep when the line goes to 1, a
  low one when it goes to 0, a steady middle tone while it keeps changing.
- HOLD stops the capture and the decoding. CR, LF and CR+LF each end a line. Starts at 500 kS/s
  with a 1 s span. A lighter interrupt handles dense text at 1 MS/s.

**Decoders**
- DTMF: a long tone no longer repeats its digit. The bars are in dBV with an automatic scale.
- RTTY: POL NORM means mark is the higher tone, as fldigi sends in USB. REV is the LSB convention.
- Ham: the automatic tone no longer jumps between PSK sidebands. The gain rises more slowly.

**Other**
- Settings record version 8: your settings are kept, the new entries start at their defaults.
- `TOOL:INP 0|1`, `LOGIC:SET PROBE`, `@W` (the waterfall) over USB.

**Tried on the meter in this release:**
- the scope's volts on both inputs, against a PicoScope;
- the thermistor with a PT100 sensor and a generic 50k NTC;
- DTMF, and the ham radio modes from a PC's line output (fldigi, QSSTV);
- the logic analyzer's UART with a USB-serial adapter.

**Still checked only against synthesized signals:** I2C, SPI, 1-Wire and CAN on the logic
analyzer; serial on real Windows.

## v1.2.0

The first public release.

**Measuring**
- AUTO, R, C, L, Z, ECAP and BATT, as on stock, with a different engine:
  - gap-free 100 ms blocks that cancel 50/60 Hz hum;
  - auto-ranging that judges the test signal over a whole mains period;
  - a model of the analog front end (amplifier bandwidth per gain, channel delay, feedback
    capacitance) that removes its phase errors;
  - complex short/open/load calibration per frequency and level;
  - a battery zero for each amplifier state.
- **Guard:** a reading counts only if its blocks agree, it is not negative or saturated, and it is
  inside the limits. Otherwise the last good value is shown in grey, or OL.
- **RANGE HIGH** for very high impedances. A history graph sits behind the reading.
- **Thermistor:** NTC 10k (B3950/B3435/B3380), 5k, 1k, 50k, 100k, PT100/PT1000 and
  KTY81-110/-210, with up to three calibration points.

**Keys and screens**
- **REL long press:** Relative, Tolerance, Timer and Help. Help covers every mode: wiring
  pictures, combinations, limits and side effects.
- **HOLD long press:** QR code of the reading, Record, Continuity, Colour codes and Battery ESR.
- **Settings:**
  - arrow-key and FUNC/SETUP styles;
  - mode visibility (Extras, and each mode on its own);
  - screen and sound;
  - measuring defaults and the history graph;
  - limits and calibration, each on its own page;
  - a help box for every entry.
- **About:** version and date, the authors, and a QR code of this repository. LEVEL there starts a
  small game.
- **Crash screen** instead of a silent power-off. `DIAG?` reports the last reset.

**Extras** (in the mode list; Settings > Modes)
- Generator, oscilloscope, logic analyzer (UART, I2C, SPI, 1-Wire, CAN, timing), spectrum, sweep
  with a cursor, and latency (also through the speaker).
- DTMF, IR remote (last valid command, history on HOLD), and ham radio (CW, RTTY, PSK31/63,
  APRS, Hell, SSTV). Ham radio is hidden by default.
- Timer and stopwatch: up to 6 stages, runs in the background.

**USB**
- SCPI-style commands, compatible with stock's own, plus many more. See [docs/scpi.md](docs/scpi.md).
- A remote screen protocol that sends drawing calls, not pixels.
- `zoyi-dq02-gui` and `zoyi-dq02-cli` (daemon, HTTP API, MCP, MQTT/Home Assistant) for Linux and
  Windows; Python and C SDKs.

**Seen working on the meter:**
- the LCR, ECAP and battery modes;
- the screens and settings;
- thermistor readings;
- the logic analyzer;
- the IR remote decoder;
- the help pages and the timer.

**Checked only against synthesized signals:**
- the other logic analyzer decoders, including CAN;
- DTMF and the ham radio modes;
- serial on real Windows.
