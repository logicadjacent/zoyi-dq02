# Keys, screens and readings

![The main screen](img/screens/r_47k.png)

The main screen, from the top:
- the status bar;
- the **primary value** (big digits);
- the **secondary value** (X/D/Q chooses it);
- a dim **history graph** behind them;
- a small table of every other value;
- the two rows of settings: FREQ, LEVEL, SPEED / RANGE, BIAS, EQ (the model).

A value in grey is not current (see [When a reading counts](#when-a-reading-counts)). A manual
range or bias is shown in orange.

## Keys

Every key does something on a short press and something else when held for 1 s.

| Key | Short | Hold 1 s |
|---|---|---|
| FUNC | next main mode (AUTO … BATT, the ones shown) | the mode list: main modes, then the extras |
| X/D/Q | secondary value, remembered per mode until power-off; ham radio: next decoder | list |
| FREQ, LEVEL | next value (also in the tools) | list |
| SPEED | QUICK ⇄ SLOW (from FAST/MED: QUICK) | speed list |
| SETUP | model: AUTO / SER / PAR; thermistor: next sensor type; tools: back to the meter | settings (from a tool too; leaving them returns to it) |
| REL | relative on/off | Relative, Tolerance, Timer, Help (tools: Timer, Help) |
| HOLD | freeze the reading | QR code, Record, Continuity, Colour codes, Battery ESR; logic analyzer: Hold, Probe 1, Probe 2 |
| arrows | stock layout: LEFT/RIGHT choose a cell, UP/DOWN change it (Settings > Arrow keys swaps this) | |
| POWER | off (saves the settings) | |

In lists, UP/DOWN move and FUNC (or RIGHT) selects. LEFT or SETUP cancels. In the number editor,
LEFT/RIGHT choose a digit and UP/DOWN change it. Settings > FUNC / SETUP swaps the two keys.

| | |
|---|---|
| ![FREQ, held: the frequency list](img/screens/pop_freq.png) | ![FUNC, held: the mode list](img/screens/pop_mode.png) |
| ![HOLD, held](img/screens/pop_hold.png) | ![REL, held](img/screens/pop_rel.png) |

### Changing a setting with the arrows

The two bottom rows are cells. The selected cell is lit: the arrows move to another cell and change
its value. FREQ, LEVEL and SPEED jump straight to their own cells.

![The arrow keys](img/usage/arrows.png)

### Freezing and comparing

- **HOLD** freezes the reading. HOLD again releases it.
- **REL** takes the current reading as the reference and shows the difference. Use it to zero the
  leads by hand, or to compare two parts.
- REL and HOLD are dropped when the frequency, level, range, bias or model changes.

![Measuring a difference](img/usage/rel.png)

### Help for every mode

Hold REL > **Help**. The pages show how to wire the clips, sockets or battery plug, the useful
combinations, and the limits and side effects. LEFT/RIGHT (or UP/DOWN) turn the pages, and any other
key goes back. The mode keeps running underneath.

![Getting help](img/usage/help.png)

## When a reading counts

The engine produces a **block** about every 100 ms. Each block is a whole number of signal periods,
captured without gaps.
- The graph and the continuity beep use every block.
- The readout averages a **window** of blocks, set by SPEED:
  - QUICK: one block.
  - FAST/MED/SLOW at 1 kHz: 240/480/1000 ms.
  - FAST/MED/SLOW at 100/120 Hz: 450/900/1900 ms.
  - FAST/MED/SLOW above 1 kHz: 330/660/1000 ms.

A reading is **valid** only if all of these hold:
- the blocks in the window agree (spread below 5 %, or 10 mΩ);
- it is not negative;
- no amplifier saturated;
- it is inside the limits (Settings > Limits).

Otherwise the last good value turns grey, or the screen shows OL (Settings > Invalid reading). No
graph point is added then.

![A reading outside the limits](img/screens/stale.png)

- **AUTO** has to see the same part type win three blocks in a row before it switches. Shorted
  clips are always R.
- **RANGE HIGH** (RANGE cell) is for very high impedances. It uses the 100 kΩ resistor with all
  gains, ignores the limits, loosens the stability check to 40 %, and uses a window of at least
  0.5 s. Above 20 kΩ the normal guard also loosens, from 5 % to 20 % at 1 MΩ.
- **The graph** scales to the median-filtered history and moves smoothly. It never zooms in further
  than a share of the mean: Settings > Graph min. span, 20 % by default, rounded to 1-2-5.

## Other screens

- **Crash screen:** if a fault happens, or code is stuck for a second, the screen shows the kind of
  fault, the registers and the call chain. POWER switches off. `DIAG?` over USB reports it after the
  next start. Please report it with a photo.
- **About** (Settings > About): the version and date, the authors, and a QR code of this
  repository.

![About](img/screens/about.png)
