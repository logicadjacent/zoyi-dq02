package ui

import (
	"encoding/csv"
	"fmt"
	"io"
	"os"
	"strconv"
	"time"

	"zoyi-dq02/internal/meter"
)

// Recorder keeps the readings sent with Record and the automatic log.
type Recorder struct {
	Rows     []meter.Reading
	Auto     bool          // automatic log on
	Every    time.Duration // its interval
	lastAuto time.Time
	busy     bool // a FETCh? is on its way
	Saved    string
}

// Auto-log intervals, stepped by the interval button.
var intervals = []time.Duration{500 * time.Millisecond, time.Second, 2 * time.Second, 5 * time.Second, 10 * time.Second, 30 * time.Second, time.Minute, 5 * time.Minute}

// StepInterval moves to the next (d > 0) or previous interval.
func (r *Recorder) StepInterval(d int) {
	k := 1
	for i, v := range intervals {
		if v == r.Every {
			k = i
		}
	}
	k = (k + d + len(intervals)) % len(intervals)
	r.Every, r.lastAuto = intervals[k], time.Time{}
}

func (r *Recorder) Toggle() { r.Auto, r.lastAuto = !r.Auto, time.Time{} }

func (r *Recorder) IntervalText() string {
	if r.Every == 0 {
		r.Every = time.Second
	}
	return "every " + r.Every.String()
}

func (r *Recorder) AutoText() string {
	if r.Auto {
		return "Auto log: on"
	}
	return "Auto log: off"
}

// Due reports whether a FETCh? should be sent now; Done when it came back (or failed).
func (r *Recorder) Due(now time.Time) bool {
	if !r.Auto || r.busy || now.Sub(r.lastAuto) < r.Every {
		return false
	}
	r.lastAuto, r.busy = now, true
	return true
}

func (r *Recorder) Done() { r.busy = false }

// Add takes a reading; returns true if it came from Record.
func (r *Recorder) Add(rd meter.Reading) bool {
	r.Rows = append(r.Rows, rd)
	r.Saved = ""
	return rd.Recorded
}

func (r *Recorder) Clear() { r.Rows, r.Saved = nil, "" }

func (r *Recorder) WriteCSV(w io.Writer) error {
	c := csv.NewWriter(w)
	c.Write([]string{"time", "source", "function", "parameter", "value", "unit", "second", "second_value", "second_unit", "circuit", "freq_hz", "level_mv", "bias_mv", "speed", "range"})
	num := func(v float64) string {
		if v > 9e36 || v < -9e36 {
			return ""
		}
		return strconv.FormatFloat(v, 'g', -1, 64)
	}
	for _, x := range r.Rows {
		src := "auto"
		if x.Recorded {
			src = "record"
		}
		c.Write([]string{x.Time.Format("2006-01-02T15:04:05.000-07:00"), src, x.Function, x.Param, num(x.Value), meter.Unit(x.Param),
			x.Sub, num(x.Second), meter.Unit(x.Sub), x.Circuit, num(x.FreqHz), num(x.LevelMV), num(x.BiasMV), x.Speed, x.Range})
	}
	c.Flush()
	return c.Error()
}

// Save writes a new CSV file into dir and remembers its name.
func (r *Recorder) Save(dir string, now time.Time) error {
	path := fmt.Sprintf("%s/zoyi-%s.csv", dir, now.Format("20060102-150405"))
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o644)
	if err != nil {
		return err
	}
	if err := r.WriteCSV(f); err != nil {
		f.Close()
		return err
	}
	if err := f.Close(); err != nil {
		return err
	}
	r.Saved = path
	return nil
}
