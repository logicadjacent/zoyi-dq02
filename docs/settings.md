# Settings

Hold **SETUP** to open the settings. UP/DOWN move, LEFT/RIGHT change a value, and FUNC runs an
action or opens a page. SETUP goes back. A box under the list explains the selected entry. Long
texts scroll slowly.

![Opening the settings](img/settings/open.png)

The settings are saved when you leave the menu and when you switch off with POWER.

| Entry | What it does |
|---|---|
| Startup mode | The mode at power-on: the one used last (Remember), or a fixed one. |
| Arrow keys | How the arrows work on the rows of settings at the bottom of the screens. **Stock** (default): LEFT/RIGHT choose a cell, UP/DOWN change it. **Swapped**: UP/DOWN choose, LEFT/RIGHT change. Lists always scroll with UP/DOWN. |
| FUNC / SETUP | **Stock** (default): FUNC selects or starts, SETUP cancels and goes back. **Swapped**: SETUP selects, FUNC goes back. Used in menus, popups, editors and the tools. Long presses keep their meaning. |
| Modes | A page: which modes the mode list (long FUNC) and FUNC offer. **Extras** turns the thermistor, the signal tools and the decoders on or off at once. Each mode can also be hidden on its own. At least one main mode stays. Ham radio is hidden by default. |
| Brightness | Backlight, 10 to 100 %. |
| Auto power-off | Switches off after this long without a key press or a connected part. Never while a tool, a calibration or the timer runs. Short beeps warn 10 s before. |
| Key beep | A click on every key press. |
| Volume | Loudness of the beeper: keys, continuity and the tolerance check. |
| Continuity below | The continuity beep (long HOLD) sounds below this resistance, in R, Z and AUTO. |
| Startup speed | Speed at power-on. QUICK shows every 100 ms block. FAST, MED and SLOW average longer, for steadier digits. |
| History graph | The dim graph of recent readings behind the value, with the lowest and highest value it shows. |
| Graph min. span | The graph never zooms in further than this fraction of the value, so noise does not look like a trend. |
| Scope min. scale | The oscilloscope's automatic scale never zooms in further than this, so noise alone does not fill the screen. 1 to 100 mV/div or the noise floor; default 100 mV/div. |
| Spectrum min. top | The spectrum's automatic top of scale (also DTMF and the ham modes) never goes below this level, so noise alone is not blown up. −70 to −10 dBV or the noise floor; default −10 dBV. |
| Spectrum bottom | The bottom of the spectrum's automatic scale: what lies below it (the input's own noise, about −70 dBV) is not shown. −120 to −60 dBV, or "120 dB" (always 120 dB below the top); default −80 dBV. |
| Invalid reading | What an unstable or out-of-limits reading shows: the last good value in grey, OL, or everything as measured. |
| Limits | A page: the smallest and largest value each quantity may show. Outside them a reading counts as invalid. |
| Calibration | A page: corrections on/off, short, open and load calibration, the battery input's calibration, and erasing it all. See [calibration.md](calibration.md). |
| Restore defaults | Every setting back to its default. The calibration is kept. Press twice. |
| About | Version, date, authors and the project's home page. |

| | |
|---|---|
| ![The settings list](img/screens/menu1.png) | ![Settings > Modes](img/screens/menu_modes.png) |

## How the keys work

If you're used to the meter's stock firmware, the defaults behave the same. If you prefer the other
layout, change it here.

![Arrow keys and FUNC / SETUP](img/settings/keys.png)

## Hiding modes

FUNC and the mode list skip hidden modes. The extras appear only in the mode list (long FUNC), not
on the FUNC key.

![Hiding modes you never use](img/settings/modes.png)

## Limits

| Entry | Meaning |
|---|---|
| R min / R max | Outside them a resistance counts as invalid. Range HIGH ignores them. |
| C min / C max | Below C min the clips are taken as open. |
| L min / L max | Below L min the clips are taken as shorted. |
| Z min / Z max | Limits for the impedance in Z mode. |
| Battery V min / max | Below V min, open battery probes are not shown as a reading. |
| Battery R min / max | Above R max, the battery probes are taken as open. |

![Doubtful readings](img/settings/doubtful.png)

## Calibration

| Entry | What it does |
|---|---|
| Corrections | **On**: the factory tables, the hardware model and your own short/open/load data. **Off**: raw values (RAW in the status bar). |
| Cal: short | Clips shorted together: measures all 5 frequencies at all 3 levels and stores the residue. FUNC starts. |
| Cal: open | Clips open, apart from each other: stores the stray admittance at every frequency and level. FUNC starts. |
| Cal: load | Optional. LEFT/RIGHT choose the reference value, then FUNC asks for its exact value and measures it. |
| Cal: batt. short | Battery probes shorted, force to sense: the zero of the internal resistance, in every amplifier state. |
| Cal: batt. V ref | A known voltage on the battery probes, in both polarities: corrects the voltmeter's gain. |
| Cal: batt. R ref | A known resistance on the battery probes: corrects the resistance gain. |
| Cal: erase all | Removes your calibration. The factory tables stay. Press twice. |

![Calibrating your clips](img/settings/calibrate.png)

Do the short and open calibration with the same clips or test pins you measure with. The [LCR section](measuring.md#zeroing-your-clips) shows it step by step.
