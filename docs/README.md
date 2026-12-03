# Deep dive

What the firmware does, how to use every part of it, and how it works inside. To install it, see
[INSTALL.md](../INSTALL.md).

**Using the meter**
- [Keys, screens and readings](usage.md): every key (short and long press), the popups, what the
  numbers mean, when a reading counts.
- [Measuring parts](measuring.md): wiring, the LCR modes, ECAP, BATT, the thermistor, tolerance,
  QR, continuity and colour codes.
- [Settings](settings.md): every entry of the settings menu.
- [Signal tools and decoders](tools.md): the generator, scope, logic analyzer, spectrum, sweep,
  latency, DTMF, IR, ham radio and timer.

**On the PC**
- [Serial commands](scpi.md): the USB command set and the remote screen protocol.
- [PC programs](../remote/README.md), [Python SDK](../sdk/python/README.md), [C SDK](../sdk/c/README.md).

**Inside**
- [Hardware](hardware.md): the board, the analog front end, the pins, the flash map and the
  bootloader.
- [How a reading is made](measurement.md): stimulus, sampling, ranging, the hardware model and the
  known limits.
- [Calibration](calibration.md): the corrections, your own calibration and where it is stored.
- [Building](building.md): toolchain, firmware, PC programs, SDKs and CI.
