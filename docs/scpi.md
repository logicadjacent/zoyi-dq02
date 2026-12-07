# Serial commands

USB CDC virtual COM port (2E3C:5740), any baud rate, lines end with CR or LF, `;` separates commands. Headers accept the short (capital letters) or long form.

## Commands shared with the stock firmware
The stock firmware's command names, so existing scripts keep working. Each setter takes an argument; without one it steps to the next value, as stock does. Every query answers.

| Command | Argument (optional) |
|---|---|
| `*IDN?` `*RST` `*CLS` `*OPC` `*OPC?` `*TST?` `*WAI` `*ESE` `*ESR?` `*SRE` `*STB?` | status registers are not implemented and read 0 |
| `SYSTem:ERRor?` `:COUNt?` `:CLEAR`, `SYSTem:VERSion?` | |
| `FETCh?` | `primary,secondary,function,main,sub,eq set,eq used,speed,range,freq,level mV,bias mV,tol on,tol param,nominal,tol %,pass` |
| `FREQuency` / `?` | 100, 120, 1000, 10000, 100000 |
| `VOLTage` / `?` | 0.6, 0.3, 0.1 |
| `BIAS:VOLTage` / `?` | 0, 0.5 |
| `APERture` / `?` | QUICK, FAST, MED, SLOW |
| `FUNCtion:IMPedance:MAIN` / `?` | AUTO, R, C, L, Z, ECAP, BATT |
| `FUNCtion:IMPedance:SUB` / `?` | TH, D, Q, ESR, X, R, Z |
| `FUNCtion:IMPedance:Model` / `?` | AUTO, SER, PAR |
| `FUNCtion:IMPedance:RANGe` / `?` | AUTO, 100, 1000, 10000, 100000, `STEP 0..13` |
| `COMParator` / `?`, `:NOMinal`, `:RANGe` (or `:ERRor`), `:RESult?` | ON/OFF, value, percent |

Not implemented: the `STATus:*` tree. `FETCh?` uses plain exponent numbers for both values; overload is `9.9E37`.

## Firmware commands
| Command | Action |
|---|---|
| `MEAS?`, `STREAM ON\|OFF` | raw diagnostic CSV (Z is corrected unless `CAL OFF`) |
| `AVG n` | readout window in ms, 0 = speed setting |
| `HOLD ON\|OFF` | freeze |
| `SCREEN?` | screenshot (`zoyi-dq02-cli screenshot` saves it as PNG) |
| `KEY name [SHORT\|LONG]` | press a key: FUNC HOLD REL FREQ LEVEL SPEED XDQ LEFT RIGHT SETUP UP DOWN POWER |
| `CAL ON\|OFF` | corrections on/off (not saved until the settings are) |
| `CAL:STATE?` | progress of a running calibration |
| `CAL:OWN?`, `CAL:TABLES?`, `CAL:DUMP?` | your own calibration record, the factory tables, the raw factory page |
| `CAL:EXPORT?`, `CAL:IMPORT BEGIN <version>`, `CAL:IMPORT <hex>`, `CAL:IMPORT COMMIT <crc>` | back up / restore your own calibration record |
| `SYST:BATT?`, `SYST:BEEP`, `DISP:BRIG n` | meter supply, beep, backlight |
| `RECORD` | same as HOLD > Record: prints `RECORD,n,ms,<FETCh? line>` (also sent unasked when chosen on the meter) |
| `DIAG?`, `PEEK addr` | engine state and frame rate; read one 32-bit word |
| `TOOL GEN\|SCOPE\|FFT\|SWEEP\|LAT\|DTMF\|IR\|HAM\|LOGIC\|OFF`, `TOOL:STAT?`, `TOOL:INP 0\|1` (Kelvin, battery) | signal tools |
| `GEN hz [volt]`, `GEN OFF` | generator (inside a tool); answers the real frequency; volt 0.001 – 0.6 |
| `MODE?`, `MODE name` | any entry of the mode list: AUTO R C L Z ECAP BATT THERM GEN SCOPE LOGIC FFT SWEEP LAT DTMF IR HAM |
| `LOGIC:STATus?`, `LOGIC:SET what value` | logic analyzer state; set PROTO (UART I2C SPI 1-WIRE CAN TIMING), BAUD (0 = auto), RATE (samples/s), INV (0–3, bit per channel), CAN (bit rate), TEST (UART/OFF), CH2 (ON/OFF; off at the start), PROBE (0–3, bit per channel: the logic probe beeps; `probe` in the status). The decoded text: `DEC:TEXT?` |
| `TIMER?`, `TIMER START\|PAUSE\|RESET`, `TIMER:STAGes 30,60,…` (`?`), `TIMER:REPeat ON\|OFF`, `TIMER:MODE TIMER\|WATCH` | timer (runs in any mode): `TIMER?` = mode, state (IDLE RUN PAUSE DONE), stage (from 1), ms left in the stage (stopwatch: elapsed), cycles done, repeat. Stages: 1–6, 1–35999 s each, kept in the settings |
| `SYNC token` | answers `SYNC token`: put it after a command, and every line before it is that command's reply (the SDKs and the remote programs do this) |
| `DEC:TEXT?`, `DEC:CLEAR`, `DEC:STATus?` | decoded text (newlines as `\n`; no line at all while empty), clear it, decoder state |
| `HAM:MODE CW\|RTTY\|PSK\|APRS\|HELL\|SSTV` / `?`, `HAM:TONE hz\|AUTO` / `?` | ham decoder and its tone |
| `IR?` | last IR frame: `protocol,address hex,command hex,repeat,bits`, or `NONE` |
| `DTMF?` | the digit present now, or `-` |
| `THERM:TYPE n` / `?` | thermistor type 0–11 (Settings has the list; `?` answers `n,name`) |
| `CAP?`, `SWEEP?` | last capture (1024 raw samples), sweep table |

`MEAS?`/`STREAM`: the `invalid` column is (0 ok, 1 measuring, 2 unstable, 3 negative, 4 limits, 5 saturated, 6 no signal).

## Remote screen (`MIRROR ON` / `MIRROR OFF`)
`MIRROR ON` starts it and is also the keep-alive: repeat at least every 5 s. Lines start with `@` and end with LF; other replies can appear between frames. A frame is sent only when it differs from the last one, at most every 70 ms. A host that stops reading ends the mirror.

| Line | Meaning (meter pixels, 320×240; colours are palette indices) |
|---|---|
| `@P c0 c1 ...` | palette, RGB565 hex, once at the start |
| `@B`, `@E` | begin / end of a frame |
| `@C c` | clear |
| `@R x y w h c`, `@F x y w h c` | filled rectangle, 1-pixel frame |
| `@T x y font c text` | text, top left of the cell; font 0 = 8×16, 1 = 12×24, 2 = 16×32, 3 = big digits (52 high); UTF-8 |
| `@I x y icon c` | 28×28 icon, order as in `gen/icons.h` |
| `@L x0 y0 x1 y1 c`, `@D x y r c` | line, disc |
| `@G x0 c thick YY..` | curve: one y per column as two hex digits, FF = gap |
| `@H x0 base c top YY..` | bars from each y down to base |
| `@X x y w h` | clip to the rectangle; `@X 0 0 0 0` = whole screen |
| `@K x y w h s c HEX` | 1-bit picture (QR codes): w×h bits, row-major, MSB first; each set bit an s×s square |
| `@W x y cw ch cols rows RAMP HEX` | cells (the spectrum's waterfall): RAMP is 16 colours as two hex digits each, then one hex digit per cell (an index into RAMP), cols × rows, row-major; each cell a cw×ch rectangle |
| `@M x y id` | built-in colour picture, 56×56 (0 LogicAdjacent, 1 Claude; `remote/internal/assets/img_*.png`) |

The palette line has the fixed colours, including the 48 of the pictures. SSTV pictures are drawn straight into the frame buffer and are not part of the stream: use `SCREEN?` for them.

## Diagnostics

`FUNC:IMP:RANG` also takes `HIGH`.

`GAIN 0..7` / `GAIN AUTO` forces PGA#1 (diagnostics; use with `FUNC:IMP:RANG STEP n`).

`BATT:RAW?` last battery block, valid or not: raw ohm, raw volt, valid flags, state. `BATT:FIX amp(0-3) sense(0-2) gain(35|385)` / `BATT:FIX AUTO` holds one state (battery mode only).
