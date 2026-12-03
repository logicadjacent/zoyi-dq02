"""Against a meter running the open firmware: ZOYI_PORT=/dev/ttyACM0 python -m pytest tests"""
import os
import time

import pytest

from zoyi import Meter, MeterError

PORT = os.environ.get("ZOYI_PORT")
pytestmark = pytest.mark.skipif(not PORT, reason="ZOYI_PORT not set")


@pytest.fixture(scope="module")
def m():
    with Meter(PORT) as meter:
        yield meter


def test_identity(m):
    assert ",ZT-DQ02," in m.identity()
    assert 3 < m.battery() < 5


def test_reading(m):
    m.set_mode("R")
    m.set_frequency(1000)
    m.set_speed("QUICK")
    for _ in range(30):
        r = m.read()
        if r.valid:
            break
        time.sleep(0.1)
    assert r.parameter == "R" and r.unit == "Ω" and r.value > 0 and r.frequency == 1000
    assert r.function == "R"


def test_settings_and_errors(m):
    m.set_level(0.3)
    assert m.level() == 0.3
    with pytest.raises(MeterError):
        m.set_frequency(7)
    with pytest.raises(ValueError):
        m.set_mode("XYZ")
    m.set_level(0.6)


def test_keys_and_screen(m):
    m.set_mode("R")
    m.key("HOLD", long=True)
    s = m.screenshot()
    assert (s.width, s.height) == (320, 240) and len(s.rgb) == 320 * 240 * 3
    assert s.png().startswith(b"\x89PNG")
    m.key("SETUP")


def test_record(m):
    r = m.record()
    assert r.recorded > 0


def test_modes_and_tools(m):
    m.set_mode("THERM")
    assert m.mode() == "THERM"
    assert m.thermistor(0).startswith("0,NTC")
    m.tool("GEN")
    assert abs(m.generator(1234.5, 0.3) - 1234.5) < 0.1
    m.tool("SCOPE")
    time.sleep(0.5)
    xs, fs, lsb = m.capture()
    assert len(xs) == 1024 and fs > 0 and lsb > 0
    m.tool("HAM")
    assert m.ham_mode("RTTY") == "RTTY"
    m.decoder_clear()
    assert m.decoder_text() == ""
    assert m.decoder_status().startswith("RTTY")
    m.tool("IR")
    assert m.ir_last() is None
    m.tool("OFF")
    m.set_mode("AUTO")


def test_mirror(m):
    ops = m.mirror(1.0)
    assert any(o.startswith("@B") for o in ops) and any(o.startswith("@T") for o in ops)


def test_calibration_roundtrip(m):
    t = m.calibration_export()
    assert t.startswith("CALDATA")
    m.calibration_import(t)
