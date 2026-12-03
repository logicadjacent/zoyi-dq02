"""Log readings as CSV: python log.py [port] [seconds between readings]"""
import csv
import sys
import time

from zoyi import Meter

port = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] != "-" else None
every = float(sys.argv[2]) if len(sys.argv) > 2 else 1.0
with Meter(port) as m:
    w = csv.writer(sys.stdout)
    w.writerow(["time", "function", "parameter", "value", "unit", "secondary", "second", "second_unit", "frequency"])
    while True:
        r = m.read()
        w.writerow([time.strftime("%Y-%m-%dT%H:%M:%S"), r.function, r.parameter, "" if r.value is None else r.value, r.unit,
                    r.secondary, "" if r.second is None else r.second, r.second_unit, r.frequency])
        sys.stdout.flush()
        time.sleep(every)
