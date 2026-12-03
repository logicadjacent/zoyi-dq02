package meter

import (
	"fmt"
	"math"
	"strconv"
	"strings"
	"time"
)

// Reading is one FETCh? line (17 fields), with the RECORD prefix if the meter sent it unasked.
type Reading struct {
	Time          time.Time
	Recorded      bool // from RECORD (meter or button), not from auto-logging
	No            int  // record number of the meter
	Value, Second float64
	OL            bool
	Function      string
	Param, Sub    string
	Circuit       string
	Speed, Range  string
	FreqHz        float64
	LevelMV       float64
	BiasMV        float64
	Raw           string
}

const fetchFields = 17

// ParseReading accepts "RECORD,n,ms,<fetch>" and bare FETCh? lines.
func ParseReading(line string, now time.Time) (Reading, bool) {
	r := Reading{Time: now, Raw: line}
	f := strings.Split(line, ",")
	if f[0] == "RECORD" {
		if len(f) != fetchFields+3 {
			return r, false
		}
		no, err := strconv.Atoi(f[1])
		if err != nil {
			return r, false
		}
		r.Recorded, r.No = true, no
		f = f[3:]
	}
	if len(f) != fetchFields {
		return r, false
	}
	var errs [5]error
	r.Value, errs[0] = strconv.ParseFloat(f[0], 64)
	r.Second, errs[1] = strconv.ParseFloat(f[1], 64)
	r.FreqHz, errs[2] = strconv.ParseFloat(f[9], 64)
	r.LevelMV, errs[3] = strconv.ParseFloat(f[10], 64)
	r.BiasMV, errs[4] = strconv.ParseFloat(f[11], 64)
	for _, e := range errs {
		if e != nil {
			return r, false
		}
	}
	r.OL = math.Abs(r.Value) > 9e36
	r.Function, r.Param, r.Sub, r.Circuit, r.Speed, r.Range = f[2], f[3], f[4], f[6], f[7], f[8]
	return r, true
}

// Unit of a FETCh? parameter letter.
func Unit(p string) string {
	switch p {
	case "C":
		return "F"
	case "L":
		return "H"
	case "V":
		return "V"
	case "P":
		return "°"
	case "D", "Q":
		return ""
	case "T":
		return "°C"
	}
	return "Ω"
}

// FormatSI follows the meter's unit policy: plain Ω and V, farads and henries with prefixes.
func FormatSI(v float64, unit string) string {
	if math.Abs(v) > 9e36 {
		return "OL"
	}
	a := math.Abs(v)
	type rng struct {
		from, div float64
		pre       string
	}
	tab := []rng{{0, 1, ""}}
	switch unit {
	case "Ω":
		tab = []rng{{0, 1, ""}, {1e3, 1e3, "k"}, {1e6, 1e6, "M"}}
	case "F":
		tab = []rng{{0, 1e-12, "p"}, {1e-9, 1e-9, "n"}, {1e-6, 1e-6, "µ"}, {0.1, 1e-3, "m"}}
	case "H":
		tab = []rng{{0, 1e-6, "µ"}, {1e-3, 1e-3, "m"}, {1, 1, ""}}
	}
	e := tab[0]
	for _, t := range tab {
		if a >= t.from {
			e = t
		}
	}
	x := v / e.div
	dec := 4
	for t := math.Abs(x); t >= 10 && dec > 0; t /= 10 {
		dec--
	}
	s := strconv.FormatFloat(x, 'f', dec, 64)
	if unit == "" && e.pre == "" {
		return s
	}
	if unit == "°" {
		return s + unit
	}
	return fmt.Sprintf("%s %s%s", s, e.pre, unit)
}
