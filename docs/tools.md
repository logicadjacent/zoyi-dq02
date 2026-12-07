# Signal tools and decoders

| Tool | What it does |
|---|---|
| Generator | sine, square, triangle, saw, noise; duty 5–95 % (square, triangle); 10 Hz – 100 kHz; 1 mV – 0.6 V; DAC1 through the LCR drive path to **Hcur** |
| Oscilloscope | up to 640 kS/s, 50 µs – 50 ms/div, auto gain (never below Settings > Scope min. scale: 1–100 mV/div, default 100 mV/div), Vpp / Vrms / frequency averaged over 0.5 s; trigger rise/fall/free, AUTO or SINGLE; the generator on rows 2 and 3 |
| Logic analyzer | two channels, 50 kS/s – 1.7 MS/s (500 kS/s and a 1 s span at the start), automatic thresholds; UART (auto baud, 7/8 bits, parity, 1/2 stop, one or both lines, break), I2C, SPI (clock + one data line), 1-Wire, CAN (to 500 kbit/s, CRC checked), timing (frequency, duty, high time); a logic probe that beeps |
| Spectrum | 2048-point FFT, 1 – 400 kHz span (ADC up to 1.02 MS/s), peak, THD (harmonics 2–6), SINAD; automatic (never below Settings > Spectrum min. top) or manual dBV scale; a waterfall of the last 8 s |
| Sweep | stepped sine, 3/6/12 points per octave, 0 dB reference (REL); HOLD: a cursor on the curve |
| Latency | 1023-chip pseudo-random sequence, circular correlation; 21 – 341 ms range; OUT: also on the speaker |
| DTMF decoder | the 8 tones as bars (dBV, automatic scale as the spectrum), the overall level, the digit now and the digits so far |
| IR remote | NEC (and extended, repeat), Samsung, Sony 12/15/20, JVC, Kaseikyo/Panasonic, RC5, RC6 mode 0; raw photodiode (38 kHz carrier) or receiver module output |
| Timer | up to 6 stages of their own length, once or repeating, 3 beeps at the end of a stage (3 long ones at the end of the cycle); or a stopwatch. Keeps running in every other mode, shown in their top bar |
| Ham radio | CW (auto tone and speed), RTTY (45.45/50/75/100 Bd, 170/200/425/850 Hz shift), PSK31/63 (AFC), APRS (AFSK 1200, AX.25), Feld Hell, SSTV (Martin 1/2, Scottie 1/2, Robot 36, VIS or manual start). Hidden by default: Settings > Modes |

| | | |
|---|---|---|
| ![Generator](img/screens/gen.png) | ![Oscilloscope](img/screens/scope.png) | ![Logic analyzer](img/screens/logic.png) |
| ![Spectrum](img/screens/fft.png) | ![Sweep](img/screens/sweep.png) | ![Latency](img/screens/lat.png) |
| ![DTMF](img/screens/dtmf.png) | ![IR remote](img/screens/ir.png) | ![Ham radio: CW](img/screens/ham_cw.png) |
| ![SSTV](img/screens/ham_sstv.png) | ![Timer](img/screens/timer_run.png) | ![Thermistor](img/screens/therm.png) |

**Inputs:** KELVIN = Hpot–Lpot (PGA ×1…×100), linear to about ±0.35 V. BATTERY = the AC-coupled battery input at ×35, for ripple and audio: full scale about ±47 mV (≈ 33 mV rms). The small generator levels (1 – 50 mV) are for loops into these inputs.

**Keys:** the arrows follow Settings > Arrow keys (stock: LEFT/RIGHT choose a cell, UP/DOWN change it). FREQ and LEVEL step the generator cells, SPEED steps T/DIV (scope) or AVG (spectrum) and selects that cell (long press: list), FUNC start/stop (OK with Settings > FUNC / SETUP swapped), X/D/Q exact frequency, HOLD freeze, REL reference/zero/clear, long REL: Timer (jump to it) and Help (wiring and limits of the tool), SETUP back to the meter, long SETUP the settings (leaving them starts the tool again; the generator is off then), long FUNC mode list.
- **Scope:** three rows of settings (IN T/DIV TRIG, GEN FREQ LEVEL, WAVE DUTY RUN), two shown; the second and third rows move up when the selection reaches them. RUN SINGLE stops at the first triggered capture; HOLD re-arms. The readouts (Vpp, Vrms, frequency) are means over 0.5 s of captures (rms as power; a SINGLE capture shows its own), in fixed columns with four digits; the trace stays live. The Kelvin input is shown the right way up (the front end inverts it), so RISE triggers on a rising edge; the battery input is not inverted.
- **Spectrum:** three rows of settings (IN SPAN AVG, AXIS GEN FREQ, SCALE MIN MAX). SCALE AUTO: the top follows the peak in steps of 10 dB, never below Settings > Spectrum min. top (default −10 dBV; the choices go from −70 to −10 dBV); the bottom is 120 dB below the top, but not below Settings > Spectrum bottom (default −80 dBV, choices −120 to −60 dBV or "120 dB"), so the input's own noise (about −70 dBV) stays near the bottom; at least 20 dB are shown. MAN: from MIN to MAX in steps of 10 dB; changing MIN or MAX switches to MAN, starting from the automatic values. Below the spectrum, a waterfall: 160 × 16 cells, a row every 0.5 s (8 s), coloured by the scale of the moment (black, grey, blue, violet, pink, red, orange, yellow, white). The PC window draws it too.
- **Sweep:** with HOLD on, LEFT/RIGHT move the cursor one point, UP/DOWN six points; the line below the graph shows its frequency and level.
- **Ham radio:** X/D/Q next mode (long: list); FUNC automatic tone on/off; REL clears the text. SSTV fills the whole screen (picture lines 0–255 on screen lines 16–239): FREQ or the arrows choose a mode for a manual start, FUNC starts it at the next sync pulse, REL clears the picture.

## Timer
- Last entry of the mode list (UP from the top of the list wraps to it), and in every REL long-press list (above Help). Fields: MODE (TIMER / WATCH), STAGES (1–6), REPEAT / STAGE (which one TIME changes), TIME (steps of 1 s, 5 s, 15 s, 1 min, 5 min as the time grows; X/D/Q types it in seconds), RUN.
- FUNC (OK) or HOLD start, pause and continue; REL resets. The stages, their times, REPEAT and MODE are saved (settings version 5).
- In other modes the top bar shows a badge (green running, orange paused; `S2 0:45` = stage 2, 45 s left) and a message comes up when a stage ends. The beeps sound even with the key beep muted. Auto power-off waits while the timer runs or is paused.

## Logic analyzer

![Wiring the logic analyzer](img/tools/logic-wiring.png)

- **CH1** is the Kelvin pair: Hpot (+) to the signal, Lpot (−) to the signal's ground. DC coupled; linear to about ±0.35 V, more only clips, which a logic threshold does not mind. How much the input survives is not known: bring 3.3 V or 5 V logic down with a divider (e.g. 10 kΩ over 2.2 kΩ: 3.3 V → 0.6 V, 5 V → 0.9 V).
- **Polarity:** both channels come out of the front end inverted; the firmware turns them over, so INV "none" (the default) is normal logic. INV is for a line whose own logic is inverted (e.g. RS-232 levels).
- **CH2** is the current input: Lcur is held at the ground of the measurement (a virtual ground, the same potential as Lpot in normal use). Feed the signal through a resistor of 10 kΩ or more into Lcur; the current is what is seen. Connect Lpot to the signal's ground as for CH1.
- **Hcur** is the generator output; leave it open, except for TEST: it then sends "Hello 123" as UART at the chosen baud (9600 on AUTO). With any part clipped normally (four clips), both channels see it, which is a quick check of the wiring and the settings.
- Thresholds: the middle between the lowest and highest level of every 100 ms, ±1/6 of the swing as hysteresis; a quiet line keeps the last thresholds, and so does a line at rest whose noise spikes stay under half of the last signal's swing without crossing them (typing at a terminal, with pauses between the keys). The gains go down on clipping and up while a swing stays small. A channel shows a number in grey until it has seen a signal.
- Capture and decoding run in the DMA interrupt, so the screen speed does not lose data; the picture shows the last SPAN from the edge history (2048 edges), with the decoded bytes above the lines.
- **Fields:** PROTO RATE SPAN / protocol settings (UART: BAUD FMT LINE; I2C and SPI: PINS, SPI: EDGE; CAN: BITS) / INV CH2 TEST. CH2 is off until switched on (I2C, SPI and a UART LINE with CH2 switch it on): the current input can put a DC offset on what it is connected to. X/D/Q next protocol, REL clears. HOLD stops the capture and the decoding (the picture and the text stay); released, both start over with an empty edge history.
- **Logic probe:** HOLD long opens Hold / Probe 1 / Probe 2. A probed channel sounds like an old pen probe, looked at every 50 ms: when it changed, a short high beep (3.2 kHz) if its first change went to 1, a low one (1.1 kHz) if it went to 0; while it keeps changing (4 edges or more in 50 ms, 40 Hz and up), a steady middle tone (2.16 kHz, the key beep's). With both channels probed and both busy, they take turns. The channel's number is lit while its probe is on; Probe 2 switches CH2 on. The beeps follow the key beep volume, and stay quietly audible when it is 0. HOLD silences them. Off again when the tool is left.
- **UART text:** CR, LF, CR+LF and LF+CR each start one new line (a terminal that sends CR alone on Enter breaks lines too); other control characters show as `<0D>`-style hex.
- **SPAN:** when the edge history (2048 edges) does not reach back over the whole span, the part before its oldest edge is left blank instead of drawn as a flat line.
- **Automatic baud:** slow or asymmetric edges make high pulses longer and low pulses shorter by the same amount, so the estimate uses only measures that cancel it: (shortest high + shortest low) / 2 and half the shortest interval between edges of the same direction, then the mean over all intervals of 2–6 bits. The first estimate comes after 16 edges, about three typed characters; those are then decoded again from the edge history, so typing at a terminal loses only the very first key (the one the thresholds are learned from).
- **3.3 V logic straight into Hpot** (no divider) drives the front end into saturation; coming out of it the falling edges are about 4 µs late, half a bit at 115200 Bd. The UART decoder measures that skew (half the difference of the shortest high and low pulse) and moves its sample points to the middle of the bit. Use the divider anyway: the input's damage limit is unknown.
- **Limits:** clean UART decodes from about 4 samples per bit (115200 at 500 kS/s, the default; 1 MS/s slows the PC programs down); I2C 100 kHz needs 1 MS/s; 400 kHz I2C is marginal at 1.7 MS/s; CAN to 500 kbit/s at 1.7 MS/s). SPI with one data line and no chip select: transfers are split at pauses of the clock. UART with automatic baud needs some traffic first, and a stream without any pause can stay misaligned after a framing error until the line rests for a character time.
![Reading a serial port](img/tools/logic-uart.png)

- Seen working on the meter with a signal from a generator on CH1, and UART from a USB-serial adapter at 115200 Bd (TX straight into Hpot): typing, pastes and bursts at 500 kS/s and 1 MS/s. The other protocol decoders are checked against synthesized signals in the host tests.

## How the decoders work
All decoders read the input continuously (an ADC ring in DMA loop mode): 9.6 kS/s for DTMF and the ham modes, 50 kS/s for IR. Each of them was checked against synthesized signals with noise, including SSTV with a sender clock 0.1–0.2 % off and a VIS code that does not start on the analysis grid.
- **DTMF:** Goertzel on 256-sample blocks (27 ms); a digit needs two blocks in a row, a twist within 8 dB and the other tones 6 dB down. It ends after two blocks in a row without it (the standard pause is 40 ms or more), so one bad block in a long tone (a gain step, a burst of noise) does not repeat the digit. The bars and the level are in dBV, 60 dB deep, the top at the loudest tone but not below Settings > Spectrum min. top.
- **IR:** activity = distance from the idle level above 30 % of the recent peak; gaps shorter than 150 µs are a carrier (bridged, and reported as "carrier"); a frame ends after 25 ms of quiet. Timings within 30 % (+120 µs). The screen shows the last valid command; it turns grey when a repeat or an unknown frame came after it. The bar below is the last frame of any kind. HOLD shows the history: commands with their repeats counted ("+9 rep"; the same command again within 300 ms counts as a repeat, as remotes that resend whole frames do), repeats with no command before them, and the age of each; unknown frames are left out. `DEC:TEXT?` still lists every frame.
- **Automatic tone (ham):** from the spectrum every 250 ms; a move needs two estimates in a row that agree, so one odd spectrum does not retune. PSK does not retune while the decoder is locked (its AFC follows), and takes the centre of the energy around the peak, since PSK's spectrum peaks on its sidebands. RTTY searches the mark/space pair with the exact shift.
- **Gain (audio decoders):** down at once on clipping, up only after about 3 s of small levels in a row.
- **Ham spectrum:** on an absolute dBV scale, 60 dB deep; the top follows the peak but stays at or above Settings > Spectrum min. top.
- **CW:** I/Q at the tone, 60 Hz bandwidth, envelope with signal and noise trackers; the dot length adapts (dot or dash/3).
- **RTTY:** mark is the higher tone with POL NORM (as fldigi sends in USB), REV for the LSB convention (2125/2295 Hz). Mark/space filters at the shift, start bit, 5 data bits sampled at their middle, stop bit; LTRS/FIGS, unshift on space. Automatic centre: the pair of peaks one shift apart.
- **PSK:** 16 points per symbol, the point with the highest average amplitude decides; phase reversal = 0; varicode; AFC from the phase drift.
- **APRS:** 1200/2200 Hz correlation over one bit, clock from the transitions, NRZI, HDLC flags and bit stuffing, CRC-16 (X.25); `CALL>DEST,PATH:info`.
- **Hell:** envelope at the tone, 245 pixels/s, 14 per column, 4 grey levels, two copies.
- **SSTV:** I/Q at 1900 Hz, 4-pole low-pass, instantaneous frequency; VIS from 10 ms averages; each line re-locks on its sync pulse (phase and slant).

## Limits
- **Voltage scale:** checked against a PicoScope on the same node (1 kHz sine, its spectrum's fundamental as the reference). KELVIN: within 1–2 % from 100 to 300 mV peak, PGA ×2 to ×100; the PGA steps agree within 0.4 %; flat within 1.5 % from 200 Hz to 20 kHz. BATTERY: within 0.5 % from 10 to 40 mV peak and 50 Hz to 5 kHz, 1.3 % low at 10 kHz. The ADC reference is taken as exactly 3.3 V. The scope's rms is taken over the screen window: pick a T/DIV that shows several periods.
- **Input range (KELVIN):** linear to about ±0.35 V around the signal's mean. Below about −0.35 V the front end (not the ADC) clips: the trace flattens at the bottom but CLIP does not show, and Vpp/Vrms read low (0.4 V peak about 5 % low). Line level needs a divider, e.g. 10:1. How much the input survives is unknown: stay below ±1 V.
- **Output:** level uses the LCR scaling (about 0.6 V at most, 100 Ω). Levels below about 20 mV are a few DAC counts: the table is written with error feedback, so the steps land at high frequencies, where the output filter takes most of them out; expect some noise and distortion at 1–5 mV. The drive path has band filters with their own roll-off; use a direct connection as sweep reference.
- **Speaker (latency):** the buzzer pin follows the sequence through DMA from a timer with the DAC's period, started in the same instant; the measured delay then includes the buzzer and the air path. Key beeps are silent meanwhile.
- **Ground:** no DC connection was found between the USB shell and either probe set. That does not rule out a capacitive or high-impedance link, and the GND terminal was not checked. With USB connected, treat the PC's ground as the meter's ground.
- **Frequency limits:** the sequence/sweep upper end is set by the 100 kHz filter band; the sweep and scope alias above half their sample rate (no separate anti-alias filter).
- **Decoders on the meter:** the IR decoder, DTMF and the ham modes have been tried on the meter; DTMF and the ham modes with a PC's line output on the input (fldigi for the digital modes, QSSTV for SSTV). Not yet with a real radio.
- The output is always off when a tool opens and stops when it is left.
