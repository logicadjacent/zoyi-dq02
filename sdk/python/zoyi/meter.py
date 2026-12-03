"""Serial access to a ZOYI ZT-DQ02 running the open firmware.

Every reply is fenced with a ``SYNC`` marker, so commands and their answers never get mixed up,
even while the meter sends its screen (MIRROR) or a reading recorded on the meter (RECORD).
Command reference: docs/scpi.md of the project.
"""
from __future__ import annotations

import itertools
import math
import threading
import time
from dataclasses import dataclass, field
from typing import Callable, Iterator, Optional

import serial
import serial.tools.list_ports

from .screen import Screen, decode_screen

USB_VID, USB_PID = 0x2E3C, 0x5740

MODES = ("AUTO", "R", "C", "L", "Z", "ECAP", "BATT", "THERM", "GEN", "SCOPE", "LOGIC", "FFT", "SWEEP", "LAT", "DTMF", "IR", "HAM", "TIMER")
KEYS = ("FUNC", "HOLD", "REL", "FREQ", "LEVEL", "SPEED", "XDQ", "LEFT", "RIGHT", "SETUP", "UP", "DOWN", "POWER")
HAM_MODES = ("CW", "RTTY", "PSK", "APRS", "HELL", "SSTV")
UNITS = {"R": "Ω", "Z": "Ω", "X": "Ω", "ESR": "Ω", "C": "F", "L": "H", "V": "V", "P": "°", "T": "°C", "D": "", "Q": ""}
OVERLOAD = 9e36


class MeterError(Exception):
    """The meter answered with an error, or did not answer."""


@dataclass
class Reading:
    """One FETCh? line. Values are in base units (ohm, farad, henry, volt, degree C); None = OL."""
    value: Optional[float]
    second: Optional[float]
    function: str           # AUTO, R, C, L, Z, ECAP, BATT, THERM
    parameter: str          # R, C, L, Z, V, T
    secondary: str          # P (phase), D, Q, R (ESR), X, Z
    circuit_set: str
    circuit: str            # SER / PAR
    speed: str
    range: str
    frequency: float        # Hz
    level: float            # V
    bias: float             # V
    tolerance_on: bool
    nominal: float
    tolerance_pct: float
    passed: Optional[bool]
    raw: str = ""
    time: float = field(default_factory=time.time)
    recorded: int = 0       # RECORD number, 0 = asked for

    @property
    def unit(self) -> str:
        return UNITS.get(self.parameter, "")

    @property
    def second_unit(self) -> str:
        return UNITS.get(self.secondary, "")

    @property
    def valid(self) -> bool:
        return self.value is not None

    def __str__(self) -> str:
        if self.value is None:
            return f"{self.parameter} OL"
        return f"{self.parameter} {format_si(self.value, self.unit)}  {self.secondary} {format_si(self.second, self.second_unit)}"


def _num(s: str) -> Optional[float]:
    v = float(s)
    return None if abs(v) > OVERLOAD or math.isnan(v) else v


def parse_reading(line: str) -> Reading:
    f = line.strip().split(",")
    rec = 0
    if f[0] == "RECORD":
        rec, f = int(f[1]), f[3:]
    if len(f) != 17:
        raise MeterError(f"not a reading: {line!r}")
    return Reading(_num(f[0]), _num(f[1]), f[2], f[3], f[4], f[5], f[6], f[7], f[8], float(f[9]), float(f[10]) / 1000,
                   float(f[11]) / 1000, f[12] == "1", float(f[14]), float(f[15]), None if f[12] != "1" else f[16] == "1",
                   raw=line.strip(), recorded=rec)


def format_si(v: Optional[float], unit: str, digits: int = 5) -> str:
    if v is None:
        return "OL"
    if unit in ("°", "°C", "", "%"):
        return f"{v:.{max(0, digits - 3)}f}{unit}" if unit else f"{v:.5g}"
    a = abs(v)
    for p, k in (("G", 1e9), ("M", 1e6), ("k", 1e3), ("", 1), ("m", 1e-3), ("µ", 1e-6), ("n", 1e-9), ("p", 1e-12)):
        if a >= k or k == 1e-12:
            return f"{v / k:.{digits}g} {p}{unit}"
    return f"{v} {unit}"


def list_ports(meter_only: bool = True) -> list:
    """Serial ports (pyserial ListPortInfo), the meter's (USB id 2E3C:5740) first."""
    ports = list(serial.tools.list_ports.comports())
    mine = [p for p in ports if p.vid == USB_VID and p.pid == USB_PID]
    return mine if meter_only else mine + [p for p in ports if p not in mine]


def find_meter() -> Optional[str]:
    p = list_ports(True)
    return p[0].device if p else None


class Meter:
    """A connection to the meter.

    >>> with Meter() as m:              # finds the meter by its USB id
    ...     print(m.read())
    """

    def __init__(self, port: Optional[str] = None, timeout: float = 3.0):
        port = port or find_meter()
        if not port:
            raise MeterError("meter not found (USB id 2E3C:5740)")
        self.port = port
        self.timeout = timeout
        self._s = serial.Serial(port, 115200, timeout=0.05)
        self._lock = threading.Lock()
        self._buf = b""
        self._tok = itertools.count(1)
        self.on_record: Optional[Callable[[Reading], None]] = None   # readings recorded on the meter
        self.on_line: Optional[Callable[[str], None]] = None         # other unsolicited lines (STREAM, MIRROR)
        self._s.write(b"\r\nMIRROR OFF\r\nSTREAM OFF\r\n")
        self.query("*IDN?")

    def close(self) -> None:
        self._s.close()

    def __enter__(self) -> "Meter":
        return self

    def __exit__(self, *a) -> None:
        self.close()

    # ---- lines ----
    def _line(self, deadline: float) -> Optional[str]:
        while True:
            i = self._buf.find(b"\n")
            if i >= 0:
                l, self._buf = self._buf[:i], self._buf[i + 1:]
                return l.decode("utf-8", "replace").rstrip("\r")
            if time.time() > deadline:
                return None
            self._buf += self._s.read(self._s.in_waiting or 1)

    def _unsolicited(self, l: str) -> bool:
        if l.startswith("RECORD,"):
            if self.on_record:
                self.on_record(parse_reading(l))
            return True
        if l.startswith("@"):
            if self.on_line:
                self.on_line(l)
            return True
        return False

    def query(self, cmd: str, timeout: Optional[float] = None) -> list:
        """Send one command line; return its reply lines (empty for most settings)."""
        tok = f"p{next(self._tok)}"
        with self._lock:
            self._s.write(f"{cmd}\r\nSYNC {tok}\r\n".encode())
            deadline = time.time() + (timeout or self.timeout)
            out = []
            while True:
                l = self._line(deadline)
                if l is None:
                    raise MeterError(f"{cmd}: no answer")
                if l == f"SYNC {tok}":
                    return out
                if l and not self._unsolicited(l):
                    out.append(l)

    def ask(self, cmd: str, timeout: Optional[float] = None) -> str:
        """A query with one line of answer."""
        r = self.query(cmd, timeout)
        if not r:
            raise MeterError(f"{cmd}: empty reply")
        if r[-1].startswith("ERR"):
            raise MeterError(f"{cmd}: {r[-1]}")
        return r[-1]

    def send(self, cmd: str) -> list:
        """A setting: raises MeterError if the meter did not take it. Returns other reply lines."""
        r = self.query(f"*CLS;{cmd};SYST:ERR?")
        if not r or not r[-1].startswith("0,"):
            raise MeterError(f"{cmd}: {r[-1] if r else 'no answer'}")
        for l in r[:-1]:
            if l.startswith("ERR"):
                raise MeterError(f"{cmd}: {l}")
        return r[:-1]

    # ---- identity, system ----
    def identity(self) -> str:
        return self.ask("*IDN?")

    def battery(self) -> float:
        """Meter supply in volts."""
        return float(self.ask("SYST:BATT?"))

    def beep(self) -> None:
        self.send("SYST:BEEP")

    def brightness(self, percent: int) -> None:
        self.send(f"DISP:BRIG {int(percent)}")

    # ---- modes and settings ----
    def mode(self) -> str:
        return self.ask("MODE?")

    def set_mode(self, mode: str) -> None:
        mode = mode.upper()
        if mode not in MODES:
            raise ValueError(f"mode: one of {MODES}")
        self.send(f"MODE {mode}")

    def set_frequency(self, hz: float) -> None:
        self.send(f"FREQ {hz:g}")

    def frequency(self) -> float:
        return float(self.ask("FREQ?"))

    def set_level(self, volts: float) -> None:
        self.send(f"VOLT {volts:g}")

    def level(self) -> float:
        return float(self.ask("VOLT?"))

    def set_speed(self, speed: str) -> None:
        self.send(f"APER {speed.upper()}")

    def speed(self) -> str:
        return self.ask("APER?")

    def set_range(self, r: str | int) -> None:
        """AUTO, 100, 1000, 10000, 100000, HIGH, or 'STEP n'."""
        self.send(f"FUNC:IMP:RANG {r}")

    def set_circuit(self, c: str) -> None:
        """AUTO, SER or PAR."""
        self.send(f"FUNC:IMP:MODEL {c.upper()}")

    def set_bias(self, volts: float) -> None:
        self.send(f"BIAS:VOLT {volts:g}")

    def set_secondary(self, p: str) -> None:
        """TH, D, Q, ESR, X, R, Z."""
        self.send(f"FUNC:IMP:SUB {p.upper()}")

    def hold(self, on: bool = True) -> None:
        self.send(f"HOLD {'ON' if on else 'OFF'}")

    def average(self, ms: int) -> None:
        """Readout window in ms; 0 = the speed setting."""
        self.send(f"AVG {int(ms)}")

    def corrections(self, on: bool = True) -> None:
        self.send(f"CAL {'ON' if on else 'OFF'}")

    def tolerance(self, on: bool, nominal: Optional[float] = None, percent: Optional[float] = None) -> None:
        if nominal is not None:
            self.send(f"COMP:NOM {nominal:g}")
        if percent is not None:
            self.send(f"COMP:RANG {percent:g}")
        self.send(f"COMP {'ON' if on else 'OFF'}")

    def thermistor(self, type_index: Optional[int] = None) -> str:
        """Thermistor type (0..11); returns 'n,name'."""
        if type_index is not None:
            self.send(f"THERM:TYPE {int(type_index)}")
        return self.ask("THERM:TYPE?")

    # ---- keys ----
    def key(self, name: str, long: bool = False) -> None:
        name = name.upper()
        if name not in KEYS:
            raise ValueError(f"key: one of {KEYS}")
        self.send(f"KEY {name}{' LONG' if long else ''}")

    # ---- readings ----
    def read(self) -> Reading:
        """The current reading (FETCh?)."""
        return parse_reading(self.ask("FETC?"))

    def record(self) -> Reading:
        """Like HOLD > Record on the meter: a numbered reading."""
        got = []
        old, self.on_record = self.on_record, got.append
        try:
            self.query("RECORD")
        finally:
            self.on_record = old
        if not got:
            raise MeterError("RECORD: no reading")
        return got[0]

    def readings(self, every: float = 0.5, count: Optional[int] = None) -> Iterator[Reading]:
        n = 0
        while count is None or n < count:
            yield self.read()
            n += 1
            time.sleep(every)

    def measure_raw(self) -> dict:
        """The engine's diagnostic line (MEAS?): column name -> value."""
        l = self.query("MEAS?")
        if len(l) < 2:
            raise MeterError("MEAS?: no data")
        head, vals = l[-2].split(","), l[-1].split(",")
        out = {}
        for k, v in zip(head, vals):
            try:
                out[k] = float(v)
            except ValueError:
                out[k] = v
        return out

    def diagnostics(self) -> list:
        return self.query("DIAG?")

    # ---- screen ----
    def screenshot(self) -> Screen:
        """The screen: .width, .height, .rgb (bytes), .save_png(path)."""
        return decode_screen(self.query("SCREEN?", timeout=15))

    # ---- signal tools ----
    def tool(self, name: str) -> None:
        """GEN, SCOPE, FFT, SWEEP, LAT, DTMF, IR, HAM, or OFF."""
        self.send(f"TOOL {name.upper()}")

    def generator(self, hz: float, volts: float = 0.2) -> float:
        """Inside a tool: start the generator; returns the real frequency."""
        return float(self.ask(f"GEN {hz:g} {volts:g}"))

    def generator_off(self) -> None:
        self.query("GEN OFF")

    def tool_input(self, n: int) -> None:
        """0 Kelvin clips, 1 battery input x35, 2 battery input x385."""
        self.send(f"TOOL:INP {int(n)}")

    def tool_status(self) -> str:
        return self.ask("TOOL:STAT?")

    def capture(self) -> tuple:
        """The last capture: (samples, sample rate, volts per count)."""
        l = self.query("CAP?")
        head = l[0].split()
        n, fs, lsb = int(head[1]), float(head[3]), float(head[5])
        xs = [int(v) for row in l[1:] if row != "END" for v in row.split()]
        return xs[:n], fs, lsb

    def sweep(self) -> list:
        """Sweep table: [(Hz, dB)]."""
        out = []
        for l in self.query("SWEEP?"):
            if l == "END":
                break
            p = l.replace(",", " ").split()
            try:
                out.append((float(p[0]), float(p[1])))
            except (ValueError, IndexError):
                pass
        return out

    # ---- decoders ----
    def decoder_text(self) -> str:
        r = self.query("DEC:TEXT?")          # no line at all when there is no text yet
        return r[-1].replace("\\n", "\n").replace("\\\\", "\\") if r else ""

    def decoder_clear(self) -> None:
        self.send("DEC:CLEAR")

    def decoder_status(self) -> str:
        return self.ask("DEC:STAT?")

    def ir_last(self) -> Optional[dict]:
        r = self.ask("IR?")
        if r == "NONE":
            return None
        p = r.split(",")
        return {"protocol": p[0], "address": int(p[1], 16), "command": int(p[2], 16), "repeat": p[3] == "1", "bits": int(p[4])}

    def dtmf(self) -> Optional[str]:
        r = self.ask("DTMF?")
        return None if r == "-" else r

    def logic_status(self) -> str:
        return self.ask("LOGIC:STAT?")

    def logic_set(self, what: str, value) -> None:
        """PROTO (UART I2C SPI 1-WIRE CAN TIMING), BAUD (0 = automatic), RATE, INV (0-3), CAN (bit rate), TEST (UART/OFF)."""
        self.send(f"LOGIC:SET {what} {value}")

    def timer(self) -> dict:
        """The timer (it runs in any mode): mode TIMER/WATCH, state IDLE/RUN/PAUSE/DONE, stage (1-based),
        ms (left in the stage; stopwatch: elapsed), cycles, repeat."""
        mode, state, stage, ms, cycles, rep = self.ask("TIMER?").split(",")
        return {"mode": mode, "state": state, "stage": int(stage), "ms": int(ms), "cycles": int(cycles), "repeat": rep == "1"}

    def timer_start(self, stages=None, repeat: Optional[bool] = None) -> None:
        """Start (or continue) the timer; stages: seconds per stage, e.g. [30, 60]."""
        if stages:
            self.send("TIMER:STAGES " + ",".join(str(int(s)) for s in stages))
        if repeat is not None:
            self.send(f"TIMER:REPEAT {'ON' if repeat else 'OFF'}")
        self.send("TIMER START")

    def timer_pause(self) -> None:
        self.send("TIMER PAUSE")

    def timer_reset(self) -> None:
        self.send("TIMER RESET")

    def ham_mode(self, mode: Optional[str] = None) -> str:
        if mode:
            if mode.upper() not in HAM_MODES:
                raise ValueError(f"ham mode: one of {HAM_MODES}")
            self.send(f"HAM:MODE {mode.upper()}")
        return self.ask("HAM:MODE?")

    def ham_tone(self, hz: Optional[float] = None) -> float:
        """Set the tone (Hz), 0 = automatic; returns the tone in use."""
        if hz is not None:
            self.send(f"HAM:TONE {hz:g}" if hz else "HAM:TONE AUTO")
        return float(self.ask("HAM:TONE?"))

    # ---- calibration ----
    def calibration_state(self) -> str:
        return self.ask("CAL:STATE?")

    def calibration_export(self) -> str:
        """Our calibration record as text (back it up)."""
        return "\n".join(self.query("CAL:EXPORT?", timeout=10))

    def calibration_import(self, text: str) -> None:
        """Restore a record from calibration_export(). Writes the meter's flash."""
        lines = [l.strip() for l in text.splitlines() if l.strip()]
        if not lines or not lines[0].startswith("CALDATA"):
            raise MeterError("not a CAL:EXPORT? record")
        version, crc = lines[0].split()[1], lines[0].split()[3]
        self.send(f"CAL:IMPORT BEGIN {version}")
        for l in lines[1:]:
            if l == "END":
                break
            self.send(f"CAL:IMPORT {l}")
        r = self.send(f"CAL:IMPORT COMMIT {crc}")
        if not r or r[-1] != "OK":
            raise MeterError(f"import: {r}")

    # ---- remote screen ----
    def mirror(self, seconds: float) -> list:
        """The drawing calls of the screen for a while ('@...' lines, docs/scpi.md)."""
        got = []
        old, self.on_line = self.on_line, got.append
        try:
            self._s.write(b"MIRROR ON\r\n")
            end = time.time() + seconds
            with self._lock:
                while time.time() < end:
                    l = self._line(end)
                    if l is not None:
                        self._unsolicited(l)
            self._s.write(b"MIRROR OFF\r\n")
            self.query("*OPC?")
        finally:
            self.on_line = old
        return got
