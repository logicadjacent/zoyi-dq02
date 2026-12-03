# zoyi (Python)

USB access to a ZOYI ZT-DQ02 running the open firmware: everything the serial port offers ([docs/scpi.md](../../docs/scpi.md)). Needs `pyserial`.

```python
from zoyi import Meter

with Meter() as m:                    # finds the meter by its USB id 2E3C:5740; or Meter("COM5")
    print(m.identity(), m.battery())
    m.set_mode("C"); m.set_frequency(1000); m.set_speed("SLOW")
    r = m.read()                      # Reading: value in F, secondary, frequency, level, ...
    print(r, r.value, r.unit, r.valid)
    m.key("HOLD", long=True)          # front-panel keys
    m.screenshot().save_png("meter.png", scale=2)
```

| Area | Methods |
|---|---|
| connection | `Meter(port=None, timeout=3)`, `list_ports()`, `find_meter()`, `query(cmd)` (reply lines), `ask(cmd)` (one line), `send(cmd)` (a setting; raises `MeterError` if refused) |
| system | `identity()`, `battery()`, `beep()`, `brightness(%)` |
| measurement | `mode()`, `set_mode()`, `set_frequency()`, `set_level()`, `set_speed()`, `set_range()`, `set_circuit()`, `set_bias()`, `set_secondary()`, `hold()`, `average(ms)`, `corrections()`, `tolerance()`, `thermistor(type)` |
| readings | `read()`, `readings(every, count)`, `record()`, `on_record` callback (HOLD > Record on the meter), `measure_raw()` (`MEAS?`), `diagnostics()` |
| keys, screen | `key(name, long)`, `screenshot()` → `Screen` (`.rgb`, `.png()`, `.save_png()`), `mirror(seconds)` (drawing calls) |
| tools | `tool(name)`, `generator(hz, volts)`, `generator_off()`, `tool_input(n)`, `tool_status()`, `capture()`, `sweep()` |
| decoders | `decoder_text()`, `decoder_clear()`, `decoder_status()`, `ir_last()`, `dtmf()`, `ham_mode()`, `ham_tone()` |
| calibration | `calibration_state()`, `calibration_export()`, `calibration_import(text)` (writes the meter's flash) |

Every command is followed by a `SYNC` marker, so replies never mix with the screen stream or recorded readings. Values are in base units (Ω, F, H, V, °C); an overload reads as `None`.

Install: `pip install ./sdk/python`. Example: `python examples/log.py` (CSV log). Tests: `ZOYI_PORT=/dev/ttyACM0 python -m pytest tests` (needs a meter; skipped without `ZOYI_PORT`).
