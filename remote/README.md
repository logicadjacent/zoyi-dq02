# zoyi-dq02-gui and zoyi-dq02-cli

PC programs for a ZT-DQ02 with the open firmware (v1.2.0; most of it also works with v1.1 and the window with v1.0) over USB, for Linux and Windows:

- **zoyi-dq02-gui**: a window that mirrors the meter's screen and works its keys, with a record window. Same base as scope-adjacent: Go, GLFW, OpenGL 2.1 / GLSL 1.20, one vertex batch, no drawing while nothing changes.
- **zoyi-dq02-cli**: the command line: readings, settings, keys, screenshots, decoder text, any serial command; a **daemon** that holds the port and serves the others; an **MCP server** for language models; an **MQTT** bridge with Home Assistant discovery.

Both share one settings file: `~/.config/zoyi-dq02/config.json` (Linux), `%AppData%\zoyi-dq02\config.json` (Windows), `zoyi-dq02-cli config path` shows it, `ZOYI_CONFIG` overrides it. It keeps the last port, the folder for files, the record window's interval, the window size, and the API/MCP/MQTT settings.

## Build
Go 1.26+. `make` (Linux: needs a C compiler and the X11/GL development packages for GLFW), `make test`.
- Windows, cross-built on Linux with mingw-w64: `make windows` → `dist/zoyi-dq02-gui.exe` (needs only Windows' own DLLs and the Universal CRT of Windows 10/11) and `dist/zoyi-dq02-cli.exe`.
- Serial access on Linux needs the group of `/dev/ttyACM0` (dialout or uucp).

## Finding the meter
The meter's USB id is 2E3C:5740. Without a port both programs use the last one chosen if it is still there, else the first port with that id.
- **Window:** the **Port** button at the top right lists the ports with the meter's id (or all of them) and *Automatic*.
- **Command line:** `-port /dev/ttyACM0` or `-port COM5`; `-port ask` lists the matching ports (all ports if none match) and lets you pick one; `zoyi-dq02-cli ports [-all]` lists them.

## Window
`./zoyi-dq02-gui` finds the meter and reconnects by itself. Options: `-port`, `-dir` (CSV and screenshots), `-size 1320x760`, `-replay file`, `-api ADDR`, `-mqtt URL`.

| Input | Action |
|---|---|
| click a key / hold 1 s / right click / Ctrl, Shift or Alt + click | short press / long press / long press / long press |
| Enter, X, H, R, F, L, S, Esc, arrows | FUNC, X/D/Q, HOLD, REL, FREQ, LEVEL, SPEED, SETUP, arrows; hold for a long press |
| wheel over the screen | UP / DOWN |
| POWER | must be held 1 s; switches the meter off |
| Space | Record |
| Ctrl+R, Ctrl+S, F12, Ctrl+Q | record window, save CSV, screenshot, quit |

**Record window:** opens by itself when HOLD > Record is used on the meter. *Auto log* switches the automatic log on and off; the button next to it sets its interval (0.5 s to 5 min; right click steps back). Save CSV writes a new file, never overwriting one.

While the window runs it also serves the API and MCP (default `127.0.0.1:8765`) and, with a broker configured, MQTT, exactly like the daemon below: `zoyi-dq02-cli` then works through the window. The line under the keys says what is running.

## Command line
```
zoyi-dq02-cli ports                        # the meter's ports
zoyi-dq02-cli status                       # mode and reading
zoyi-dq02-cli read -n 10 -every 500ms -csv
zoyi-dq02-cli mode C ; zoyi-dq02-cli set frequency 10000 ; zoyi-dq02-cli key HOLD long
zoyi-dq02-cli screenshot meter.png
zoyi-dq02-cli decode -follow               # DTMF / IR / ham text as it comes
zoyi-dq02-cli send 'GEN 1000 0.01'         # any command of docs/scpi.md
zoyi-dq02-cli shell
```
If a daemon or the window holds the meter (API answering at the configured address), `zoyi-dq02-cli` goes through it; `-direct` opens the port itself.

## Daemon, MCP, MQTT
```
zoyi-dq02-cli daemon                                    # API + MCP on 127.0.0.1:8765
zoyi-dq02-cli daemon -mqtt tcp://homeassistant.local:1883 -mqtt-user zoyi -mqtt-pass secret
zoyi-dq02-cli config set mqtt.broker tcp://homeassistant.local:1883   # remembered for the daemon and the window
```
- **API** (localhost unless `-listen` says otherwise; no authentication, so keep it local): `POST /api/query {"cmd": "FETC?"}` → `{"lines": [...]}`, `GET /api/status`, `GET /api/screenshot.png`.
- **MCP** (Model Context Protocol): tools `meter_status`, `meter_screenshot` (the screen as an image), `meter_set_mode`, `meter_set`, `meter_key`, `meter_decoder_text`, `meter_command`.
  - stdio, for clients that start the server: `zoyi-dq02-cli mcp` (uses a running daemon or window, else the port). Example client entry: `{"command": "zoyi-dq02-cli", "args": ["mcp"]}`.
  - HTTP (streamable HTTP, JSON replies): `http://127.0.0.1:8765/mcp` while the daemon or the window runs.
- **MQTT:** `zoyi/<id>/status` (online/offline, retained), `zoyi/<id>/state` (JSON every `-interval` s), commands on `zoyi/<id>/cmd/mode`, `cmd/key` (`HOLD`, `HOLD LONG`), `cmd/set/<setting>`, `cmd/scpi` (reply on `zoyi/<id>/reply`), errors on `zoyi/<id>/error`. `<id>` is the meter's serial from `*IDN?`.
- **Home Assistant:** discovery under `homeassistant/` (`-discovery ""` turns it off): one device with sensors for resistance, impedance, capacitance, inductance, battery voltage, thermistor temperature, the formatted reading, the secondary value, the meter's battery and the decoder state; a mode select; buttons for the main keys.

## Remote screen
The meter sends its drawing calls (text, boxes, icons, curves, QR codes, pictures), not pixels. The window replays them with the same fonts at any size, so every screen works, including popups, tools and the game. A measuring screen is about 10 KB/s. The meter stops by itself 5 s after the last keep-alive. SSTV pictures are not part of the stream (the status line is): `zoyi-dq02-cli screenshot` gets them. Protocol: [docs/scpi.md](../docs/scpi.md).

## Tests
`make test`. Hardware check: `ZOYI_PORT=/dev/ttyACM0 go test -v -run Hardware ./internal/meter`.

Tested on Linux against a firmware simulator (CLI, daemon, API, MCP over stdio and HTTP, MQTT with mosquitto, the window's replay). Windows: both programs build; the window starts and draws under Wine; serial on real Windows has not been tried.

Fonts: Droid Sans Mono (Apache-2.0), DejaVu Sans Bold (Bitstream Vera licence).
