# Hardware

What is inside the ZT-DQ02, and how the firmware drives it.

![The main board](img/hardware/board.png)

## The board

- **MCU:** Artery **AT32F403A** (Cortex-M4F, 1 MB flash, 224 KB SRAM), at 192 MHz from an 8 MHz
  crystal. The marking is ground off.
- **Analog front end:**
  - two INA826 instrumentation amplifiers;
  - two PGA113 programmable-gain amplifiers (×1 to ×200);
  - two CH444G analog switches for the range resistors;
  - a switched band filter on the drive.
- **Battery input:** a CS1237 24-bit ADC for the voltage. The internal resistance goes through the
  same AC chain as the LCR side.
- **Display:** 2.8" 320×240, ST7789V controller, 16-bit parallel bus.
- **Other:** a buzzer, USB-C (CDC serial, VID:PID 2E3C:5740), an 18650 cell with its charger, and a
  power latch.
- **J4:** a 5-pin header with PA9 (USART1 TX, 115200 debug output), SWCLK, GND, SWDIO and 3V3.

![The measuring section](img/hardware/front-end.png)

## How a reading is made

![How a reading is made](img/hardware/reading.png)

1. The DAC plays a sine. It goes through the band filter and a range resistor (100 Ω, 1 kΩ, 10 kΩ or
   100 kΩ) into the part, through Hcur.
2. One amplifier chain measures the voltage across the part (Hpot–Lpot). The other measures the
   current coming back on Lcur.
3. Two ADCs sample both chains at the same instant, locked to the sine.
4. The firmware works out Z = V ÷ I. The phase between them gives R, C or L.

The details are in [measurement.md](measurement.md).

```
DAC1 (PA4) -> band filter (PB1/PB2) -> range resistor (CH444G, PC9/PC8) -> part
voltage:  INA826 -> PGA113 #1 (CS PE6) -> ADC1 ch2 (PA2)
current:  INA826 -> PGA113 #2 (CS PE3) -> ADC3 ch1 (PA1)
PGA113 SPI (bit-banged): SCLK PE5, DIO PE4
PC2/PC3: LCR or battery path, and the battery sense range
battery:  ADC1 ch11 (PC1, x385) / ch10 (x35) for the voltage, ADC3 ch0 (PA0) for the current; CS1237 on PE0/PE1
```

## Firmware structure

![One main loop](img/hardware/main-loop.png)

- **One main loop, no RTOS.** Each step is short: keys, the measurement engine, the screen, USB,
  and the settings.
- **Sampling runs on its own.** Timers trigger the DAC and the ADCs, and DMA moves the samples. The
  CPU only collects finished frames. The signal tools and decoders process their data in the DMA
  interrupt, so a slow screen never loses samples.
- A watchdog of about 2 s guards the loop. A fault, or a stall of more than a second, shows the
  crash screen.

![Sampling runs on its own](img/hardware/sampling.png)

## Pins

| Function | Pins |
|---|---|
| Power latch | PD11, high keeps the meter on |
| LCD data D0–D15 | PD14, PD15, PD0, PD1, PE7–PE15, PD8–PD10 |
| LCD control | WR PD5, RD PD4, CS PD7, RS PD13, RESET PB10 |
| Backlight | PD12, TMR4 CH1 PWM |
| Buzzer | PB3, TMR2 CH2 PWM (also DMA-driven for the latency tool) |
| Band filter | PB1, PB2 |
| Range resistor | PC9, PC8 |
| PGA113 | SCLK PE5, DIO PE4, CS PE6 (voltage), CS PE3 (current) |
| CS1237 | DOUT PE0, SCLK PE1 |
| Debug UART | PA9 (USART1 TX) |

**Keys**, scanned every 10 ms. A short press fires on release. A long
press fires at 1 s.

| Key | Pin | Key | Pin |
|---|---|---|---|
| POWER | PB13 | X/D/Q | PA10 |
| FUNC | PB7 (active high) | LEFT | PB0 |
| HOLD | PC5 | RIGHT | PC7 |
| REL | PC4 | SETUP | PC6 |
| FREQ | PB15 | UP | PA6 |
| LEVEL | PB14 | DOWN | PA7 |
| SPEED | PA8 | | |

## Flash

![Where things live](img/hardware/flash-map.png)

| Region | Use |
|---|---|
| 0x08000000–0x08005FFF | the vendor's USB-Boot bootloader (read-protected, never touched) |
| 0x08006000–0x080FCFFF | the firmware (about 230 KB used) |
| 0x080FD000–0x080FDFFF | settings, two copies with CRC and a sequence number |
| 0x080FE000–0x080FEFFF | your own calibration, two copies |
| 0x080FF000–0x080FFFFF | the factory settings and calibration record (read only) |

Only `fw/src/nvstore.c` writes flash, and only bank 2 is ever unlocked. Each save goes to the older
of the two copies, so a power cut during a write leaves the other one intact.

## The bootloader

- **Entering USB-Boot:** power off, hold **X/D/Q**, press POWER. The meter appears as a USB drive.
  Copy a `.bin` onto it and it is flashed.
- **What it accepts:** a raw image linked at 0x08006000, starting with the vector table (initial SP,
  then the reset vector). It does not check a signature or a CRC. `tools/check_image.py` checks the
  image after every build.
- **What it keeps:** it does not erase the firmware's settings and calibration pages, or the factory
  record.
- **Rules for any image:**
  - link at 0x08006000 and set VTOR there;
  - never write flash below 0x08006000;
  - never touch the option bytes (they select the 224 KB SRAM mode);
  - never write the factory page at 0x080FF000.
- **SWD:** the chip is read-protected. Unlocking it mass-erases everything, including the bootloader
  and the factory calibration. Don't.
