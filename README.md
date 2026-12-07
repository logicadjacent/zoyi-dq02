<p align="center"><img src="docs/img/banner.png" alt="Zoyi ZT-DQ02 open firmware: 18 modes" width="100%"></p>

# Zoyi ZT-DQ02 open firmware

A from-scratch firmware for the **ZOYI ZT-DQ02** handheld LCR meter. It does everything the stock
firmware does, measures more steadily, and adds a signal generator, an oscilloscope, a logic
analyzer, decoders and more. It installs through the meter's own USB-Boot, and you can go back to
stock the same way.

**[Install it →](INSTALL.md)** · **[Deep dive →](docs/README.md)** · **[Changelog](CHANGELOG.md)** · **[Releases](https://github.com/logicadjacent/zoyi-dq02/releases)**

## Modes

The main modes are on the FUNC key. Hold FUNC for the full list, which includes the extras.
Settings > Modes hides any of them.

### Measuring

| | Mode | |
|---|---|---|
| <img src="docs/img/icons/auto.png" width="40"> | **AUTO** | Finds out whether the part is a resistor, a capacitor or a coil and picks the range by itself. Shorted clips are always R. |
| <img src="docs/img/icons/r.png" width="40"> | **R** | Resistance from 10 mΩ to MΩ, with a series or parallel model and a second value of your choice (θ, D, Q, ESR, X, Z). |
| <img src="docs/img/icons/c.png" width="40"> | **C** | Capacitance, from pF on the sockets to large µF on the Kelvin clips, with D, ESR or Q beside it. |
| <img src="docs/img/icons/l.png" width="40"> | **L** | Inductance with Q and resistance. The test level is adjustable, so you can see a core start to saturate. |
| <img src="docs/img/icons/z.png" width="40"> | **Z** | Impedance and phase angle without a model, for speakers, transformers, filters and anything else that isn't a plain R, C or L. |
| <img src="docs/img/icons/ecap.png" width="40"> | **ECAP** | Electrolytic capacitors: capacitance and ESR with a 0.5 V DC bias, so the capacitor sees the right polarity. |
| <img src="docs/img/icons/batt.png" width="40"> | **BATT** | Battery voltage (up to 100 V DC) and internal resistance at 1 kHz, measured together through the round plug. |
| <img src="docs/img/icons/therm.png" width="40"> | **Thermistor** | Temperature from an NTC, PT100/PT1000 or KTY sensor on the clips. Up to three calibration points make it exact. |

### Signal tools

| | Mode | |
|---|---|---|
| <img src="docs/img/icons/gen.png" width="40"> | **Generator** | Sine, square, triangle, saw or noise from 10 Hz to 100 kHz, 1 mV to 0.6 V, with adjustable duty. |
| <img src="docs/img/icons/scope.png" width="40"> | **Oscilloscope** | Up to 640 kS/s, 50 µs to 50 ms/div, with automatic gain, a trigger and single shot. Shows Vpp, Vrms and frequency, with the generator on the same screen. Volts checked against a PicoScope. |
| <img src="docs/img/icons/logic.png" width="40"> | **Logic analyzer** | Two channels at up to 1.7 MS/s, decoding UART (auto baud), I2C, SPI, 1-Wire and CAN, plus a timing view and a beeping logic probe. A TEST output checks the wiring. |
| <img src="docs/img/icons/fft.png" width="40"> | **Spectrum** | 2048-point FFT with a span from 1 to 400 kHz, the peak, THD and SINAD, and a waterfall of the last 8 seconds. |
| <img src="docs/img/icons/sweep.png" width="40"> | **Sweep** | Frequency response of a filter or amplifier with a stepped sine, a 0 dB reference and a cursor. |
| <img src="docs/img/icons/lat.png" width="40"> | **Latency** | The delay through a device (21–341 ms) from a correlated pseudo-random sequence. It can also play the sequence on the speaker, to include the acoustic path. |

### Decoders and more

| | Mode | |
|---|---|---|
| <img src="docs/img/icons/dtmf.png" width="40"> | **DTMF** | Phone keypad tones: the 8 tones as bars, the digit now and the digits so far. |
| <img src="docs/img/icons/ir.png" width="40"> | **IR remote** | NEC, Samsung, Sony, JVC, Kaseikyo, RC5 and RC6 from a receiver module or a bare photodiode. Shows the last command and a history. |
| <img src="docs/img/icons/ham.png" width="40"> | **Ham radio** | CW, RTTY, PSK31/63, APRS, Feld Hell and SSTV pictures from a receiver's audio. Hidden until you switch it on. |
| <img src="docs/img/icons/timer.png" width="40"> | **Timer** | Up to 6 stages, run once or on repeat, or a stopwatch. It keeps running in the background, with a badge in every mode's top bar. |

### On every mode

- **REL, long press:** Relative (zero or compare), Tolerance (PASS/FAIL against a nominal value),
  Timer and **Help**. Help shows wiring pictures, the right combinations, limits and side effects
  for the mode you're in.
- **HOLD, long press:** a **QR code** of the reading for your phone, **Record** (to the PC),
  a **continuity** beeper, **resistor colour codes** and a **battery ESR** table.
- **Settings:** the arrow-key and FUNC/SETUP styles, which modes to show, screen and sound,
  measuring defaults, limits, and short/open/load and battery calibration.
- **Steady readings:** gap-free 100 ms blocks that cancel mains hum, a guard that greys out
  unstable values, a history graph behind the digits, and a model of the analog front end that
  removes its phase errors.
- **A crash screen** instead of a silent power-off. `DIAG?` over USB reports what happened.

## On the PC

- **zoyi-dq02-gui** mirrors the meter's screen in a window, with every key clickable, and has a
  record window. It runs on Linux and Windows. See [remote/README.md](remote/README.md).
- **zoyi-dq02-cli** gives readings, settings, keys, screenshots and decoder text from the command
  line. It also has a daemon with an HTTP API, an **MCP server** for language models and an
  **MQTT bridge with Home Assistant discovery**.
- **SDKs** for [Python](sdk/python/README.md) and [C](sdk/c/README.md). Every serial command is in
  [docs/scpi.md](docs/scpi.md).

## Status

v1.3.0 runs on the meter every day. Tried on real hardware:
- the LCR, ECAP and battery modes
- the screens and settings
- the thermistor, with a PT100 sensor and a generic 50k NTC
- the oscilloscope's volts on both inputs, against a PicoScope
- the logic analyzer, including UART from a USB-serial adapter at 115200
- the IR remote and DTMF decoders
- the ham radio modes, from a PC's line output (fldigi, QSSTV)
- the help pages and the timer

Checked only against synthesized signals (host tests and a simulator):
- I2C, SPI, 1-Wire and CAN on the logic analyzer
- serial on real Windows

Known limits:
- **100 kHz:** the phase depends on the level by up to about 1°. Not usable above about 100 kΩ.
- **USB connected:** high-impedance readings get noisy, and are wrong at 100 kHz. Unplug the
  cable for those.
- **Absolute accuracy** rests on the meter's factory calibration tables. No precision reference has
  been used.
- **Signal tools:** the Kelvin input is linear to about ±0.35 V; bring logic levels down with a
  divider. Keep the inputs below ±1 V; the damage limit is unknown.

## Safety

- Install only through USB-Boot (hold X/D/Q, then press POWER). **Never unlock the MCU over SWD.**
  Unlocking mass-erases the chip, including the bootloader and the factory calibration.
- The firmware writes flash only at 0x080FD000–0x080FEFFF (its own settings and calibration). It
  never writes the bootloader, the option bytes or the stock calibration page.
- The LCR terminals must never see a voltage: discharge capacitors first.

## Building

GitHub Actions builds the firmware, the PC programs (Linux and Windows) and the Python package on
every push, and attaches them to a release for every `v*` tag. To build locally, see
[docs/building.md](docs/building.md).

## License

[GPL-3.0](LICENSE), with an additional permission (GPLv3 section 7) to link the firmware with
Artery's AT32F403A/407 firmware library, whose own licence is not GPL-compatible. The permission and
the third-party parts (the Artery library, two fonts, the QR procedure, the Go modules) are listed in
[NOTICE](NOTICE).

ZOYI and ZT-DQ02 are names of their owner. This project is not affiliated with them.
