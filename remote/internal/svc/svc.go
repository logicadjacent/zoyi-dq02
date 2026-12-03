// Package svc is what the programs offer on top of the serial link: a small device API, the
// daemon's HTTP API, the MCP server (for language models) and the MQTT bridge (Home Assistant).
package svc

import (
	"bytes"
	"errors"
	"fmt"
	"image/png"
	"math"
	"strconv"
	"strings"
	"time"

	"zoyi-dq02/internal/meter"
)

// Device runs one command on the meter and returns its reply lines.
type Device interface {
	Query(cmd string, timeout time.Duration) ([]string, error)
}

const T = 3 * time.Second

// Modes as the MODE command takes them.
var Modes = []string{"AUTO", "R", "C", "L", "Z", "ECAP", "BATT", "THERM", "GEN", "SCOPE", "LOGIC", "FFT", "SWEEP", "LAT", "DTMF", "IR", "HAM", "TIMER"}

// Keys as the KEY command takes them.
var Keys = []string{"FUNC", "HOLD", "REL", "FREQ", "LEVEL", "SPEED", "XDQ", "LEFT", "RIGHT", "SETUP", "UP", "DOWN", "POWER"}

// Settings: name -> command, allowed values (nil = free).
var Settings = map[string]struct {
	Cmd    string
	Values []string
}{
	"frequency":  {"FREQ", []string{"100", "120", "1000", "10000", "100000"}},
	"level":      {"VOLT", []string{"0.6", "0.3", "0.1"}},
	"speed":      {"APER", []string{"QUICK", "FAST", "MED", "SLOW"}},
	"range":      {"FUNC:IMP:RANG", []string{"AUTO", "100", "1000", "10000", "100000", "HIGH"}},
	"circuit":    {"FUNC:IMP:MODEL", []string{"AUTO", "SER", "PAR"}},
	"bias":       {"BIAS:VOLT", []string{"0", "0.5"}},
	"secondary":  {"FUNC:IMP:SUB", []string{"TH", "D", "Q", "ESR", "X", "R", "Z"}},
	"hold":       {"HOLD", []string{"ON", "OFF"}},
	"ham_mode":   {"HAM:MODE", []string{"CW", "RTTY", "PSK", "APRS", "HELL", "SSTV"}},
	"thermistor": {"THERM:TYPE", nil},
}

func one(d Device, cmd string) (string, error) {
	l, err := d.Query(cmd, T)
	if err != nil {
		return "", err
	}
	if len(l) == 0 {
		return "", fmt.Errorf("%s: empty reply", cmd)
	}
	return l[len(l)-1], nil
}

// Do runs a command that answers nothing, and reports an error reply.
func Do(d Device, cmd string) error {
	l, err := d.Query(cmd, T)
	if err != nil {
		return err
	}
	for _, s := range l {
		if strings.HasPrefix(s, "ERR") {
			return errors.New(s)
		}
	}
	return nil
}

func Ident(d Device) (string, error) { return one(d, "*IDN?") }
func Mode(d Device) (string, error)  { return one(d, "MODE?") }

// Read is the current reading of the measurement modes (FETCh?).
func Read(d Device) (meter.Reading, error) {
	s, err := one(d, "FETC?")
	if err != nil {
		return meter.Reading{}, err
	}
	r, ok := meter.ParseReading(s, time.Now())
	if !ok {
		return r, fmt.Errorf("unexpected reply: %q", s)
	}
	return r, nil
}

func SetMode(d Device, m string) error {
	m = strings.ToUpper(strings.TrimSpace(m))
	if !contains(Modes, m) {
		return fmt.Errorf("unknown mode %q (one of %s)", m, strings.Join(Modes, ", "))
	}
	return Do(d, "MODE "+m)
}

func Key(d Device, k string, long bool) error {
	k = strings.ToUpper(strings.TrimSpace(k))
	if !contains(Keys, k) {
		return fmt.Errorf("unknown key %q (one of %s)", k, strings.Join(Keys, ", "))
	}
	if long {
		return Do(d, "KEY "+k+" LONG")
	}
	return Do(d, "KEY "+k)
}

func Set(d Device, name, value string) error {
	s, ok := Settings[strings.ToLower(name)]
	if !ok {
		return fmt.Errorf("unknown setting %q", name)
	}
	v := strings.ToUpper(strings.TrimSpace(value))
	if s.Values != nil && !contains(s.Values, v) {
		return fmt.Errorf("%s: %q is not one of %s", name, value, strings.Join(s.Values, ", "))
	}
	return Do(d, s.Cmd+" "+v)
}

// Screenshot returns the meter's screen as PNG.
func Screenshot(d Device) ([]byte, error) {
	l, err := d.Query("SCREEN?", 10*time.Second)
	if err != nil {
		return nil, err
	}
	img, err := meter.DecodeScreen(l)
	if err != nil {
		return nil, err
	}
	var b bytes.Buffer
	if err := png.Encode(&b, img); err != nil {
		return nil, err
	}
	return b.Bytes(), nil
}

// DecoderText is the text of the DTMF / IR / ham decoders.
func DecoderText(d Device) (string, error) {
	l, err := d.Query("DEC:TEXT?", T)
	if err != nil || len(l) == 0 { // no line at all while there is no text
		return "", err
	}
	s := l[len(l)-1]
	return strings.ReplaceAll(strings.ReplaceAll(s, `\n`, "\n"), `\\`, `\`), nil
}

func contains(l []string, s string) bool {
	for _, x := range l {
		if x == s {
			return true
		}
	}
	return false
}

// Status is a summary for the MCP tool and MQTT.
type Status struct {
	Ident      string   `json:"ident,omitempty"`
	Mode       string   `json:"mode"`
	Valid      bool     `json:"valid"`
	Primary    string   `json:"primary,omitempty"` // parameter name: R, C, L, Z, V, T, ...
	Value      *float64 `json:"value,omitempty"`   // base units: ohm, farad, henry, volt, deg C
	Unit       string   `json:"unit,omitempty"`
	Text       string   `json:"text,omitempty"` // formatted, e.g. "100.03 kΩ"
	Secondary  string   `json:"secondary,omitempty"`
	Second     *float64 `json:"second_value,omitempty"`
	SecondUnit string   `json:"second_unit,omitempty"`
	Frequency  float64  `json:"frequency_hz,omitempty"`
	LevelV     float64  `json:"level_v,omitempty"`
	Circuit    string   `json:"circuit,omitempty"`
	Speed      string   `json:"speed,omitempty"`
	Range      string   `json:"range,omitempty"`
	Battery    float64  `json:"meter_battery_v,omitempty"`
	Timer      string   `json:"timer,omitempty"` // TIMER? while the timer runs or is paused (it runs in any mode)
	Decoder    string   `json:"decoder,omitempty"` // DEC:STATus? in the decoder tools
}

func num(v float64) *float64 {
	if math.IsNaN(v) || math.IsInf(v, 0) || math.Abs(v) > 9e36 {
		return nil
	}
	return &v
}

// GetStatus reads the mode and, in the measurement modes, the reading.
func GetStatus(d Device) (Status, error) {
	var s Status
	m, err := Mode(d)
	if err != nil {
		return s, err
	}
	s.Mode = m
	if b, err := one(d, "SYST:BATT?"); err == nil {
		s.Battery, _ = strconv.ParseFloat(b, 64)
	}
	if t, err := one(d, "TIMER?"); err == nil && (strings.Contains(t, ",RUN,") || strings.Contains(t, ",PAUSE,") || m == "TIMER") {
		s.Timer = t
	}
	switch m {
	case "GEN", "SCOPE", "FFT", "SWEEP", "LAT", "TIMER":
		return s, nil
	case "LOGIC":
		s.Decoder, _ = one(d, "LOGIC:STAT?")
		return s, nil
	case "DTMF", "IR", "HAM":
		s.Decoder, _ = one(d, "DEC:STAT?")
		return s, nil
	}
	r, err := Read(d)
	if err != nil {
		return s, err
	}
	s.Primary, s.Secondary = r.Param, r.Sub
	if r.Sub == "P" {
		s.Secondary = "θ"
	}
	s.Value, s.Second = num(r.Value), num(r.Second)
	s.Valid = s.Value != nil
	s.Unit, s.SecondUnit = meter.Unit(r.Param), meter.Unit(r.Sub)
	if s.Valid {
		s.Text = meter.FormatSI(r.Value, s.Unit)
	} else {
		s.Text = "OL"
	}
	s.Frequency, s.LevelV, s.Circuit, s.Speed, s.Range = r.FreqHz, r.LevelMV/1000, r.Circuit, r.Speed, r.Range
	return s, nil
}
