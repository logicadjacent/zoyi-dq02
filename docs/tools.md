# Signal tools and decoders

| Tool | What it does |
|---|---|
| Generator | sine, square, triangle, saw, noise; duty 5–95 % (square, triangle); 10 Hz – 100 kHz; 1 mV – 0.6 V; DAC1 through the LCR drive path to **Hcur** |
| Oscilloscope | up to 640 kS/s, 50 µs – 50 ms/div, auto gain, Vpp / Vrms / frequency; trigger rise/fall/free, AUTO or SINGLE; the generator on rows 2 and 3 |
| Logic analyzer | two channels, 50 kS/s – 1.7 MS/s, automatic thresholds; UART (auto baud, 7/8 bits, parity, 1/2 stop, one or both lines, break), I2C, SPI (clock + one data line), 1-Wire, CAN (to 500 kbit/s, CRC checked), timing (frequency, duty, high time) |
| Spectrum | 2048-point FFT, 1 – 400 kHz span (ADC up to 1.02 MS/s), peak, THD (harmonics 2–6), SINAD |
| Sweep | stepped sine, 3/6/12 points per octave, 0 dB reference (REL); HOLD: a cursor on the curve |
| Latency | 1023-chip pseudo-random sequence, circular correlation; 21 – 341 ms range; OUT: also on the speaker |
| DTMF decoder | the 8 tones as bars, the overall level, the digit now and the digits so far |
| IR remote | NEC (and extended, repeat), Samsung, Sony 12/15/20, JVC, Kaseikyo/Panasonic, RC5, RC6 mode 0; raw photodiode (38 kHz carrier) or receiver module output |
| Timer | up to 6 stages of their own length, once or repeating, 3 beeps at the end of a stage (3 long ones at the end of the cycle); or a stopwatch. Keeps running in every other mode, shown in their top bar |
| Ham radio | CW (auto tone and speed), RTTY (45.45/50/75/100 Bd, 170/200/425/850 Hz shift), PSK31/63 (AFC), APRS (AFSK 1200, AX.25), Feld Hell, SSTV (Martin 1/2, Scottie 1/2, Robot 36, VIS or manual start). Hidden by default: Settings > Modes |

| | | |
|---|---|---|
| ![Generator](img/screens/gen.png) | ![Oscilloscope](img/screens/scope.png) | ![Logic analyzer](img/screens/logic.png) |
| ![Spectrum](img/screens/fft.png) | ![Sweep](img/screens/sweep.png) | ![Latency](img/screens/lat.png) |
| ![DTMF](img/screens/dtmf.png) | ![IR remote](img/screens/ir.png) | ![Ham radio: CW](img/screens/ham_cw.png) |
| ![SSTV](img/screens/ham_sstv.png) | ![Timer](img/screens/timer_run.png) | ![Thermistor](img/screens/therm.png) |

**Inputs:** KELVIN = Hpot–Lpot (PGA ×1…×100). BATx35 / BATx385 = AC-coupled battery input, for ripple and audio: full scale about ±47 mV / ±4.3 mV (≈ 33 mV / 3 mV rms). The small generator levels (1 – 50 mV) are for loops into these inputs.

**Keys:** the arrows follow Settings > Arrow keys (stock: LEFT/RIGHT choose a cell, UP/DOWN change it). FREQ and LEVEL step the generator cells, SPEED steps T/DIV (scope) or AVG (spectrum) and selects that cell (long press: list), FUNC start/stop (OK with Settings > FUNC / SETUP swapped), X/D/Q exact frequency, HOLD freeze, REL reference/zero/clear, long REL: Timer (jump to it) and Help (wiring and limits of the tool), SETUP back to the meter, long FUNC mode list.
- **Scope:** three rows of settings (IN T/DIV TRIG, GEN FREQ LEVEL, WAVE DUTY RUN), two shown; the second and third rows move up when the selection reaches them. RUN SINGLE stops at the first triggered capture; HOLD re-arms.
- **Sweep:** with HOLD on, LEFT/RIGHT move the cursor one point, UP/DOWN six points; the line below the graph shows its frequency and level.
- **Ham radio:** X/D/Q next mode (long: list); FUNC automatic tone on/off; REL clears the text. SSTV fills the whole screen (picture lines 0–255 on screen lines 16–239): FREQ or the arrows choose a mode for a manual start, FUNC starts it at the next sync pulse, REL clears the picture.

## Timer
- Last entry of the mode list (UP from the top of the list wraps to it), and in every REL long-press list (above Help). Fields: MODE (TIMER / WATCH), STAGES (1–6), REPEAT / STAGE (which one TIME changes), TIME (steps of 1 s, 5 s, 15 s, 1 min, 5 min as the time grows; X/D/Q types it in seconds), RUN.
- FUNC (OK) or HOLD start, pause and continue; REL resets. The stages, their times, REPEAT and MODE are saved (settings version 5).
- In other modes the top bar shows a badge (green running, orange paused; `S2 0:45` = stage 2, 45 s left) and a message comes up when a stage ends. The beeps sound even with the key beep muted. Auto power-off waits while the timer runs or is paused.

## Logic analyzer

![Wiring the logic analyzer](img/tools/logic-wiring.png)

- **CH1** is the Kelvin pair: Hpot (+) to the signal, Lpot (−) to the signal's ground. DC coupled; about 1.6 V peak to peak at the lowest gain, more only clips, which a logic threshold does not mind. How much the input survives is not known: bring 3.3 V or 5 V logic down with a divider (e.g. 10 kΩ over 2.2 kΩ: 3.3 V → 0.6 V, 5 V → 0.9 V).
- **CH2** is the current input: Lcur is held at the ground of the measurement (a virtual ground, the same potential as Lpot in normal use). Feed the signal through a resistor of 10 kΩ or more into Lcur; the current is what is seen. Connect Lpot to the signal's ground as for CH1.
- **Hcur** is the generator output; leave it open, except for TEST: it then sends "Hello 123" as UART at the chosen baud (9600 on AUTO). With any part clipped normally (four clips), both channels see it, which is a quick check of the wiring and the settings.
- Thresholds: the middle between the lowest and highest level of every 100 ms, ±1/6 of the swing as hysteresis; a quiet line keeps the last thresholds. The gains go down on clipping and up while a swing stays small. A channel shows a number in grey until it has seen a signal.
- Capture and decoding run in the DMA interrupt, so the screen speed does not lose data; the picture shows the last SPAN from the edge history (2048 edges), with the decoded bytes above the lines.
- **Fields:** PROTO RATE SPAN / protocol settings (UART: BAUD FMT LINE; I2C and SPI: PINS, SPI: EDGE; CAN: BITS) / INV CH2 TEST. CH2 is off until switched on (I2C, SPI and a UART LINE with CH2 switch it on): the current input can put a DC offset on what it is connected to. X/D/Q next protocol, REL clears, HOLD freezes the picture (decoding goes on).
- **Limits:** the sample rate needs about 8 samples per bit (UART 115200 at 1 MS/s, I2C 100 kHz at 1 MS/s; 400 kHz I2C is marginal at 1.7 MS/s; CAN to 500 kbit/s at 1.7 MS/s). SPI with one data line and no chip select: transfers are split at pauses of the clock. UART with automatic baud needs some traffic first, and a stream without any pause can stay misaligned after a framing error until the line rests for a character time.
![Reading a serial port](img/tools/logic-uart.png)

- Seen working on the meter with a signal from a generator on CH1. The protocol decoders are checked against synthesized signals in the host tests.

## How the decoders work
All decoders read the input continuously (an ADC ring in DMA loop mode): 9.6 kS/s for DTMF and the ham modes, 50 kS/s for IR. Each of them was checked against synthesized signals with noise, including SSTV with a sender clock 0.1–0.2 % off and a VIS code that does not start on the analysis grid.
- **DTMF:** Goertzel on 256-sample blocks (27 ms); a digit needs two blocks in a row, a twist within 8 dB and the other tones 6 dB down.
- **IR:** activity = distance from the idle level above 30 % of the recent peak; gaps shorter than 150 µs are a carrier (bridged, and reported as "carrier"); a frame ends after 25 ms of quiet. Timings within 30 % (+120 µs). The screen shows the last valid command; it turns grey when a repeat or an unknown frame came after it. The bar below is the last frame of any kind. HOLD shows the history: commands with their repeats counted ("+9 rep"; the same command again within 300 ms counts as a repeat, as remotes that resend whole frames do), repeats with no command before them, and the age of each; unknown frames are left out. `DEC:TEXT?` still lists every frame.
- **CW:** I/Q at the tone, 60 Hz bandwidth, envelope with signal and noise trackers; the dot length adapts (dot or dash/3).
- **RTTY:** mark/space filters at the shift, start bit, 5 data bits sampled at their middle, stop bit; LTRS/FIGS, unshift on space. Automatic centre: the pair of peaks one shift apart.
- **PSK:** 16 points per symbol, the point with the highest average amplitude decides; phase reversal = 0; varicode; AFC from the phase drift.
- **APRS:** 1200/2200 Hz correlation over one bit, clock from the transitions, NRZI, HDLC flags and bit stuffing, CRC-16 (X.25); `CALL>DEST,PATH:info`.
- **Hell:** envelope at the tone, 245 pixels/s, 14 per column, 4 grey levels, two copies.
- **SSTV:** I/Q at 1900 Hz, 4-pole low-pass, instantaneous frequency; VIS from 10 ms averages; each line re-locks on its sync pulse (phase and slant).

## Limits
- **Voltage scale:** the INA826 gain is assumed to be 2 (inferred from saturation levels). Absolute volts may be off by 10 % or more until checked against a known source. Ratios, frequency, THD and sweeps with a reference do not depend on it.
- **Input range:** about 1.6 Vpp at ×1. Line level (up to 5.6 Vpp) needs a divider, e.g. 10:1. How much the input survives is unknown: stay below ±1 V.
- **Output:** level uses the LCR scaling (about 0.6 V at most, 100 Ω). Levels below about 20 mV are a few DAC counts: the table is written with error feedback, so the steps land at high frequencies, where the output filter takes most of them out; expect some noise and distortion at 1–5 mV. The drive path has band filters with their own roll-off; use a direct connection as sweep reference.
- **Speaker (latency):** the buzzer pin follows the sequence through DMA from a timer with the DAC's period, started in the same instant; the measured delay then includes the buzzer and the air path. Key beeps are silent meanwhile.
- **Ground:** no DC connection was found between the USB shell and either probe set. That does not rule out a capacitive or high-impedance link, and the GND terminal was not checked. With USB connected, treat the PC's ground as the meter's ground.
- **Frequency limits:** the sequence/sweep upper end is set by the 100 kHz filter band; the sweep and scope alias above half their sample rate (no separate anti-alias filter).
- **Decoders on the meter:** the IR decoder has been seen working on the meter; DTMF and the ham modes are tested with synthesized signals only, not with real radios yet.
- The output is always off when a tool opens and stops when it is left.
