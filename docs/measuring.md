# Measuring parts

**Before you start:** the LCR terminals must never see a voltage. Discharge capacitors first, and
don't measure in a live circuit. Parts on a board read together with whatever is in parallel with
them.

## Wiring

**Kelvin clips (4-wire):**
- Red clip = Hcur + Hpot. Black clip = Lpot + Lcur.
- Each jaw drives and senses, so clip them onto the two leads, close to the body.
- Best for low values (under 10 Ω) and for accuracy, because the lead resistance drops out.

![Kelvin clips](img/measuring/kelvin.png)

**Gold pads and sockets:**
- Push a leaded part onto the pads, or use leads straight into H and L.
- The lead and contact resistance adds tens of mΩ, which is fine above about 10 Ω. GND stays free.

![The gold pads](img/measuring/pads.png)

## AUTO, R, C, L and Z

**AUTO** finds out whether the part is R, C or L and picks the range. For a fixed type, or a
secondary value of your choice, use R, C, L or Z.

![Reading the screen](img/measuring/screen.png)

| Mode | Tips |
|---|---|
| **R** | Under 10 Ω: Kelvin clips and a short calibration. Very high values (MΩ): sockets, 100 Hz or 1 kHz, and keep your fingers off (they are a few MΩ and pick up mains). |
| **C** | Small C (pF–nF): sockets, 10–100 kHz, open calibration, parallel model. Large C (µF and up): Kelvin clips, 100 Hz–1 kHz, series model. Electrolytics: use ECAP. |
| **L** | Small L (µH): Kelvin clips, 100 kHz, short calibration, series model. Large L (mH–H): 100 Hz–1 kHz. Cores saturate, so the reading can depend on LEVEL. |
| **Z** | \|Z\| and the phase angle without a model: speakers, transformers, filters, anything that is not a plain R, C or L. |

The settings on the screen:
- **FREQ:** 100 Hz, 120 Hz, 1 kHz, 10 kHz or 100 kHz.
- **LEVEL:** 0.6, 0.3 or 0.1 V.
- **SPEED:** QUICK, FAST, MED or SLOW.
- **RANGE:** AUTO, a fixed resistor (100 Ω–100 kΩ), or HIGH.
- **BIAS:** 0 or 0.5 V DC.
- **EQ:** AUTO, series or parallel model. AUTO uses parallel above 10 kΩ.
- **X/D/Q:** chooses the secondary value: θ, D, Q, ESR, X, R or Z.

## Zeroing your clips

Settings > Calibration > **Cal: short** with the clips shorted together, then **Cal: open** with them
apart. Each measures all 5 frequencies at all 3 levels and is stored, so you do it once for a set of
clips. REL zeroes a single reading by hand.

![Zeroing your clips](img/measuring/zero.png)

## Tolerance: sorting parts

Hold REL > **Tolerance**. Set the nominal value and the tolerance. The screen then shows PASS or FAIL
for every part, with a beep.

![Sorting parts](img/measuring/tolerance.png)

## The HOLD tools

Hold HOLD for:
- **QR code:** the primary reading with its unit (`4.7007 kΩ`, `25.31 °C`) as a QR code, so a phone
  camera can copy it. UTF-8 is announced, so Ω and µ arrive intact.
- **Record:** sends the reading to the PC (`RECORD,n,ms,…`). The PC window opens its record window
  by itself.
- **Continuity:** beeps below a set resistance (Settings > Continuity below, 10 Ω by default).
- **Colour codes:** the resistor colour-band table, for 4 and 5 bands.
- **Battery ESR:** a table of healthy internal resistances for common battery types and supercapacitors.

| | |
|---|---|
| ![Readings on your phone](img/measuring/qr.png) | ![A continuity beeper](img/measuring/continuity.png) |

![Resistor colour codes](img/measuring/colours.png)

## ECAP: electrolytic capacitors

- Red clip on the + lead, black on −.
- The meter adds a 0.5 V DC bias, so the capacitor sees the right polarity. The level is then
  limited to 0.3 V.
- Discharge it first: a charged capacitor can damage the inputs.

![Wiring an electrolytic](img/measuring/ecap-wiring.png)

The screen shows capacitance and ESR:
- at 100/120 Hz, as on the datasheet;
- at 100 kHz, for switching supplies.

A high ESR, or a capacitance well below its rating, means the capacitor has dried out.

![Good or worn out?](img/measuring/ecap-worn.png)

## BATT: batteries

- The battery cable goes into the round plug on top. Red clip on +, black on −.
- The meter measures the voltage and the internal resistance (at 1 kHz AC) together.
- Up to 100 V DC. Never AC: no mains, no transformers.
- Clip onto the terminals themselves, not onto screws or wires, or their resistance adds. The LCR
  clips are not used.

| | |
|---|---|
| ![Wiring a battery](img/measuring/batt-wiring.png) | ![The battery screen](img/measuring/batt-screen.png) |

The amplifier state is chosen automatically. Each state has its own zero (Cal: batt. short).

## Thermistor

- The sensor goes where a resistor would: Kelvin clips or the sockets. Either way round is fine.
- The TYPE cell (or SETUP) chooses the sensor:
  - NTC 10k B3950/B3435/B3380, 5k, 1k, 50k, 100k B3950, 100k B4267;
  - PT100 and PT1000 (IEC 60751);
  - KTY81-110 and KTY81-210.
- **CAL**, up: "the sensor is at T now". It adds a calibration point. One point scales the
  resistance; two or three bend the curve through them. Down clears the points. They belong to the
  sensor type they were taken with and are saved.
- Use 100 Hz or 1 kHz: higher frequencies read the leads' capacitance too. Your fingers warm the
  sensor, so let it settle.
- Tried on the meter with a PT100 sensor and a generic 50k NTC.

| | |
|---|---|
| ![Wiring a thermistor](img/measuring/therm-wiring.png) | ![In hot coffee](img/measuring/therm-coffee.png) |
