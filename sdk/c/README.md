# zoyi (C)

Two files, `zoyi.h` and `zoyi.c`, for Linux, macOS and Windows: open the meter (by its USB id, or a named port), run any serial command ([docs/scpi.md](../../docs/scpi.md)), read values, press keys, take screenshots, read the decoders.

```c
zoyi_t *m = zoyi_open(NULL);                 /* or "/dev/ttyACM0", "COM5" */
zoyi_reading_t r;
zoyi_set_mode(m, "R");
if (zoyi_read(m, &r) == 0 && r.valid) printf("%s %g %s\n", r.parameter, r.value, r.unit);
char reply[256];
zoyi_query(m, "GEN 1000 0.01", reply, sizeof reply, 2000);   /* any command; reply lines joined by \n */
zoyi_close(m);
```

- `zoyi_list_ports`, `zoyi_open`, `zoyi_close`, `zoyi_error`
- `zoyi_query` (any command, reply lines), `zoyi_command` (a setting, checked against the error queue)
- `zoyi_identity`, `zoyi_read`, `zoyi_parse_reading`, `zoyi_mode`, `zoyi_set_mode`, `zoyi_key`, `zoyi_set_frequency`, `zoyi_set_level`, `zoyi_set_speed`, `zoyi_battery`
- `zoyi_screenshot` (320×240 RGB), `zoyi_write_ppm`, `zoyi_decoder_text`, `zoyi_on_record` (HOLD > Record on the meter)

Build the example: `make` (Linux, macOS), `make windows` (mingw-w64; links `-lsetupapi`). Port search: sysfs on Linux, SetupAPI on Windows, `cu.usbmodem*` on macOS (no USB id check there). Tested on Linux against a firmware simulator; the Windows build compiles, but has not been run on Windows.
