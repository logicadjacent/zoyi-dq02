package svc

import (
	"encoding/json"
	"strings"
	"testing"
	"time"
)

// fake answers like the firmware does.
type fake struct{ sent []string }

func (f *fake) Query(cmd string, _ time.Duration) ([]string, error) {
	f.sent = append(f.sent, cmd)
	switch cmd {
	case "*IDN?":
		return []string{"ZOYI,ZT-DQ02,0A1B2C3D,OPEN-V1.1.0"}, nil
	case "MODE?":
		return []string{"R"}, nil
	case "SYST:BATT?":
		return []string{"3.910"}, nil
	case "FETC?":
		return []string{"4.70074E+03,1.2E-03,R,R,P,AUTO,SER,QUICK,AUTO,1000,600,0,0,R,0,5.0,0"}, nil
	case "DEC:TEXT?":
		return nil, nil
	case "SCREEN?":
		return []string{"SCREEN 320 240 2", "PAL 0000 FFFF", strings.Repeat("FF00", 301) + "2D01", "END"}, nil
	}
	return nil, nil
}

func TestStatus(t *testing.T) {
	s, err := GetStatus(&fake{})
	if err != nil || s.Mode != "R" || !s.Valid || *s.Value != 4700.74 || s.Unit != "Ω" || s.Text != "4.7007 kΩ" || s.Secondary != "θ" || s.Battery != 3.91 {
		t.Fatalf("%+v %v", s, err)
	}
	if txt, err := DecoderText(&fake{}); err != nil || txt != "" {
		t.Error("empty decoder text", txt, err)
	}
	if err := SetMode(&fake{}, "nope"); err == nil {
		t.Error("bad mode accepted")
	}
	f := &fake{}
	if err := Set(f, "frequency", "10000"); err != nil || f.sent[0] != "FREQ 10000" {
		t.Error(err, f.sent)
	}
	if err := Key(f, "hold", true); err != nil || f.sent[1] != "KEY HOLD LONG" {
		t.Error(err, f.sent)
	}
	if b, err := Screenshot(&fake{}); err != nil || len(b) < 100 {
		t.Error("screenshot", err)
	}
}

func TestMCP(t *testing.T) {
	m := &MCP{Dev: &fake{}, Name: "zoyi", Version: "t"}
	call := func(s string) map[string]any {
		out := m.handle([]byte(s))
		if out == nil {
			return nil
		}
		var r map[string]any
		if err := json.Unmarshal(out, &r); err != nil {
			t.Fatal(err)
		}
		return r
	}
	r := call(`{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}}`)
	if r["result"].(map[string]any)["protocolVersion"] != "2025-03-26" {
		t.Error("version negotiation", r)
	}
	if call(`{"jsonrpc":"2.0","method":"notifications/initialized"}`) != nil {
		t.Error("a notification has no answer")
	}
	r = call(`{"jsonrpc":"2.0","id":2,"method":"tools/list"}`)
	if n := len(r["result"].(map[string]any)["tools"].([]any)); n != 7 {
		t.Error("tools", n)
	}
	r = call(`{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"meter_status","arguments":{}}}`)
	c := r["result"].(map[string]any)["content"].([]any)[0].(map[string]any)
	if !strings.Contains(c["text"].(string), `"text": "4.7007 kΩ"`) {
		t.Error(c)
	}
	r = call(`{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"meter_set","arguments":{"setting":"level","value":"7"}}}`)
	if r["result"].(map[string]any)["isError"] != true {
		t.Error("a bad value must be a tool error", r)
	}
	r = call(`{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"meter_screenshot","arguments":{}}}`)
	if c := r["result"].(map[string]any)["content"].([]any)[0].(map[string]any); c["type"] != "image" || c["mimeType"] != "image/png" {
		t.Error(c)
	}
	if r = call(`{"jsonrpc":"2.0","id":6,"method":"nope"}`); r["error"] == nil {
		t.Error("unknown method")
	}
}
