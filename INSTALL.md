# Installing the firmware

The meter has a bootloader, **USB-Boot**, that the firmware never touches. When you start USB-Boot,
the meter shows up as a USB drive. Copy a firmware file onto that drive and the meter flashes it. Use
the same steps to update, or to go back to stock.

You need:
- the meter, charged;
- a USB-C data cable (some charging cables have no data lines);
- a PC with any operating system that can copy a file to a USB drive.

## 1. Download the firmware

From [Releases](https://github.com/logicadjacent/zoyi-dq02/releases), download
**`zt-dq02-1.2.0.bin`**. It is about 230 KB.

## 2. Start with the meter switched off

![The meter, switched off](docs/img/install/1-off.png)

## 3. Plug in the USB cable

Connect the meter to the PC.

![Plug in the USB cable](docs/img/install/2-usb.png)

## 4. Hold X/D/Q and press POWER

Keep **X/D/Q** held down, then press **POWER**.

![Hold X/D/Q and press POWER](docs/img/install/3-keys.png)

## 5. The screen says USB-Boot

If the meter starts normally instead, switch it off and try again: X/D/Q must already be held
when you press POWER.

![The meter shows USB-Boot](docs/img/install/4-usb-boot.png)

## 6. A new drive appears on the PC

![A new drive appears](docs/img/install/5-drive.png)

## 7. Copy the .bin onto the drive

Drag `zt-dq02-1.2.0.bin` onto the drive, or copy and paste it. Don't rename it to anything other
than a `.bin` file.

![Drag the .bin onto the drive](docs/img/install/6-drag.png)

The meter shows the progress while it copies.

![Copying](docs/img/install/7-copying.png)

## 8. Done: it restarts with the new firmware

![The new firmware runs](docs/img/install/8-done.png)

To check the version, open Settings (hold SETUP) > About. It shows the version and its date.

## What survives an update

- **The factory calibration** lives on its own flash page. This firmware never writes it, and
  USB-Boot leaves it alone.
- **This firmware's settings and your own calibration** (short, open, load, battery) are kept
  across updates. A newer settings layout takes over the old values.
- **The first time:** this firmware does not read the stock settings, so it starts with its own
  defaults. The factory calibration is still used.

## Going back to stock

Do the same steps with the stock firmware file, `ZT-DQ02_v112.bin` (V1.1.2), from the
manufacturer. This project does not distribute it. The stock firmware still has its calibration,
because nothing here ever wrote it.

## The PC programs (optional)

Download the archive for your system from the same release:
- **Linux** (`zoyi-dq02-linux-amd64.tar.gz`): unpack it and run `./zoyi-dq02-gui`.
  - The serial port needs your user in the group that owns `/dev/ttyACM0`: `dialout` on
    Debian/Ubuntu, `uucp` on Arch. For example, `sudo usermod -aG dialout $USER`, then log out and
    back in.
  - The window needs OpenGL 2.1.
- **Windows** (`zoyi-dq02-windows-amd64.zip`): unpack it and run `zoyi-dq02-gui.exe`. Windows 10
  and 11 have the USB serial driver built in.
- **Python**: `pip install zoyi_dq02-1.2.0-py3-none-any.whl` (from the release), or
  `pip install ./sdk/python` from a checkout.

The meter appears as a serial port with USB id 2E3C:5740. The programs find it by themselves. See
[remote/README.md](remote/README.md).

## Troubleshooting

| What happens | What to do |
|---|---|
| No drive appears | Try another cable (it must carry data) and another USB port. The screen must say USB-Boot. |
| The copy finishes but the meter shows the old firmware | The file was not a `.bin` image of the app, or the copy was cut short. Download it again and repeat from step 2. |
| The meter does not start after the update | Hold POWER for a second. If it still stays dark, start USB-Boot again (steps 2–5): the bootloader is never overwritten, so it is always there. |
| A crash screen with registers | Please open an issue with a photo of the screen and what you were doing. POWER switches the meter off. |

**Never unlock the MCU over SWD** to "fix" anything. Unlocking erases the whole chip, including
USB-Boot and the factory calibration.
