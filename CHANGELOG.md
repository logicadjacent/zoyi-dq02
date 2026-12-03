# Changelog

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
