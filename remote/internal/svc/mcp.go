package svc

import (
	"bufio"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"strings"
	"sync"
	"time"
)

// MCP server (Model Context Protocol, JSON-RPC 2.0): tools/list and tools/call, over stdio
// (one JSON message per line) or HTTP (POST, JSON reply).

const mcpVersion = "2025-06-18"

type rpcReq struct {
	JSONRPC string          `json:"jsonrpc"`
	ID      json.RawMessage `json:"id,omitempty"`
	Method  string          `json:"method"`
	Params  json.RawMessage `json:"params,omitempty"`
}

type rpcErr struct {
	Code    int    `json:"code"`
	Message string `json:"message"`
}

type rpcResp struct {
	JSONRPC string          `json:"jsonrpc"`
	ID      json.RawMessage `json:"id"`
	Result  any             `json:"result,omitempty"`
	Error   *rpcErr         `json:"error,omitempty"`
}

type tool struct {
	Name        string         `json:"name"`
	Description string         `json:"description"`
	InputSchema map[string]any `json:"inputSchema"`
	run         func(d Device, a map[string]any) ([]map[string]any, error)
}

func obj(props map[string]any, req ...string) map[string]any {
	s := map[string]any{"type": "object", "properties": props}
	if len(req) > 0 {
		s["required"] = req
	}
	return s
}

func str(desc string, enum ...string) map[string]any {
	m := map[string]any{"type": "string", "description": desc}
	if len(enum) > 0 {
		m["enum"] = enum
	}
	return m
}

func text(s string) []map[string]any { return []map[string]any{{"type": "text", "text": s}} }

func jsonText(v any) []map[string]any {
	b, _ := json.MarshalIndent(v, "", "  ")
	return text(string(b))
}

func arg(a map[string]any, k string) string {
	switch v := a[k].(type) {
	case string:
		return v
	case float64:
		return fmt.Sprint(v)
	case bool:
		if v {
			return "true"
		}
		return "false"
	}
	return ""
}

var settingNames = func() []string {
	var l []string
	for k := range Settings {
		l = append(l, k)
	}
	return l
}()

var tools = []tool{
	{Name: "meter_status", Description: "Current mode of the ZOYI ZT-DQ02 LCR meter and, in the measurement modes, the reading: primary value in base units (ohm, farad, henry, volt, degrees C) with unit and formatted text, the secondary value, test frequency, level, circuit model, speed, range, and the meter's battery voltage. In the decoder tools: the decoder state.",
		InputSchema: obj(map[string]any{}),
		run: func(d Device, a map[string]any) ([]map[string]any, error) {
			s, err := GetStatus(d)
			if err != nil {
				return nil, err
			}
			return jsonText(s), nil
		}},
	{Name: "meter_screenshot", Description: "Picture of the meter's 320x240 screen (PNG), to see exactly what it shows.",
		InputSchema: obj(map[string]any{}),
		run: func(d Device, a map[string]any) ([]map[string]any, error) {
			b, err := Screenshot(d)
			if err != nil {
				return nil, err
			}
			return []map[string]any{{"type": "image", "data": base64.StdEncoding.EncodeToString(b), "mimeType": "image/png"}}, nil
		}},
	{Name: "meter_set_mode", Description: "Switch the mode. Measurement: AUTO, R, C, L, Z, ECAP (electrolytic with DC bias), BATT (battery voltage and internal resistance), THERM (thermistor temperature). Tools: GEN (signal generator), SCOPE, LOGIC (logic analyzer: UART, I2C, SPI, 1-Wire, CAN, timing), FFT (spectrum), SWEEP (frequency response), LAT (latency), DTMF, IR (remote control decoder), HAM (CW/RTTY/PSK/APRS/Hellschreiber/SSTV decoders), TIMER (multi-stage timer / stopwatch; it keeps running in other modes, control it with meter_command: TIMER START|PAUSE|RESET, TIMER:STAGES 30,60, TIMER?).",
		InputSchema: obj(map[string]any{"mode": str("mode", Modes...)}, "mode"),
		run: func(d Device, a map[string]any) ([]map[string]any, error) {
			if err := SetMode(d, arg(a, "mode")); err != nil {
				return nil, err
			}
			return text("ok"), nil
		}},
	{Name: "meter_set", Description: "Change a measurement setting: frequency (Hz: 100, 120, 1000, 10000, 100000), level (V: 0.6, 0.3, 0.1), speed (QUICK, FAST, MED, SLOW), range (AUTO, 100, 1000, 10000, 100000, HIGH), circuit (AUTO, SER, PAR), bias (0, 0.5), secondary (TH, D, Q, ESR, X, R, Z), hold (ON, OFF), ham_mode (CW, RTTY, PSK, APRS, HELL, SSTV), thermistor (type number 0-11).",
		InputSchema: obj(map[string]any{"setting": str("which setting", settingNames...), "value": str("new value")}, "setting", "value"),
		run: func(d Device, a map[string]any) ([]map[string]any, error) {
			if err := Set(d, arg(a, "setting"), arg(a, "value")); err != nil {
				return nil, err
			}
			return text("ok"), nil
		}},
	{Name: "meter_key", Description: "Press a front-panel key, as a person would. long = hold for 1 s (opens the key's menu: FUNC long = mode list, SETUP long = settings, HOLD long = QR code/record/continuity, ...). POWER switches the meter off.",
		InputSchema: obj(map[string]any{"key": str("key", Keys...), "long": map[string]any{"type": "boolean", "description": "long press"}}, "key"),
		run: func(d Device, a map[string]any) ([]map[string]any, error) {
			if err := Key(d, arg(a, "key"), arg(a, "long") == "true"); err != nil {
				return nil, err
			}
			return text("ok"), nil
		}},
	{Name: "meter_decoder_text", Description: "Text decoded so far by the DTMF, IR or ham radio tool (digits, remote codes, CW/RTTY/PSK text, APRS packets), and the decoder state.",
		InputSchema: obj(map[string]any{}),
		run: func(d Device, a map[string]any) ([]map[string]any, error) {
			t, err := DecoderText(d)
			if err != nil {
				return nil, err
			}
			st, _ := one(d, "DEC:STAT?")
			return text("state: " + st + "\ntext:\n" + t), nil
		}},
	{Name: "meter_command", Description: "Run any serial (SCPI-like) command of the open firmware and return its reply lines, e.g. FETC?, GEN 1000 0.3, TOOL:STAT?, IR?, CAL:STATE?, SWEEP?. Reference: docs/scpi.md of the project.",
		InputSchema: obj(map[string]any{"command": str("the command line")}, "command"),
		run: func(d Device, a map[string]any) ([]map[string]any, error) {
			c := strings.TrimSpace(arg(a, "command"))
			if strings.HasPrefix(strings.ToUpper(c), "MIRROR") || strings.HasPrefix(strings.ToUpper(c), "CAL:IMPORT") {
				return nil, fmt.Errorf("%s is not available here", c)
			}
			l, err := d.Query(c, 10*time.Second)
			if err != nil {
				return nil, err
			}
			if len(l) == 0 {
				return text("(no reply)"), nil
			}
			return text(strings.Join(l, "\n")), nil
		}},
}

// MCP serves one device; Version is reported to the client.
type MCP struct {
	Dev     Device
	Name    string
	Version string
	mu      sync.Mutex
}

func (m *MCP) handle(raw []byte) []byte {
	var q rpcReq
	if err := json.Unmarshal(raw, &q); err != nil {
		b, _ := json.Marshal(rpcResp{JSONRPC: "2.0", ID: json.RawMessage("null"), Error: &rpcErr{-32700, "parse error"}})
		return b
	}
	if len(q.ID) == 0 { // a notification: no answer
		return nil
	}
	r := rpcResp{JSONRPC: "2.0", ID: q.ID}
	switch q.Method {
	case "initialize":
		var p struct {
			ProtocolVersion string `json:"protocolVersion"`
		}
		_ = json.Unmarshal(q.Params, &p)
		v := mcpVersion
		if p.ProtocolVersion != "" && p.ProtocolVersion < mcpVersion {
			v = p.ProtocolVersion
		}
		r.Result = map[string]any{
			"protocolVersion": v,
			"capabilities":    map[string]any{"tools": map[string]any{}},
			"serverInfo":      map[string]any{"name": m.Name, "version": m.Version},
			"instructions":    "Controls a ZOYI ZT-DQ02 LCR meter running the open firmware over USB. Use meter_status to read it, meter_screenshot to see its screen, meter_set_mode / meter_set / meter_key to operate it.",
		}
	case "ping":
		r.Result = map[string]any{}
	case "tools/list":
		r.Result = map[string]any{"tools": tools}
	case "tools/call":
		var p struct {
			Name      string         `json:"name"`
			Arguments map[string]any `json:"arguments"`
		}
		if err := json.Unmarshal(q.Params, &p); err != nil {
			r.Error = &rpcErr{-32602, "bad parameters"}
			break
		}
		var t *tool
		for i := range tools {
			if tools[i].Name == p.Name {
				t = &tools[i]
			}
		}
		if t == nil {
			r.Error = &rpcErr{-32602, "unknown tool " + p.Name}
			break
		}
		m.mu.Lock()
		content, err := t.run(m.Dev, p.Arguments)
		m.mu.Unlock()
		if err != nil {
			r.Result = map[string]any{"content": text(err.Error()), "isError": true}
		} else {
			r.Result = map[string]any{"content": content}
		}
	default:
		r.Error = &rpcErr{-32601, "method not found: " + q.Method}
	}
	b, _ := json.Marshal(r)
	return b
}

// ServeStdio answers requests read from r on w until r ends.
func (m *MCP) ServeStdio(r io.Reader, w io.Writer) error {
	sc := bufio.NewScanner(r)
	sc.Buffer(make([]byte, 1<<20), 16<<20)
	for sc.Scan() {
		line := strings.TrimSpace(sc.Text())
		if line == "" {
			continue
		}
		if out := m.handle([]byte(line)); out != nil {
			if _, err := w.Write(append(out, '\n')); err != nil {
				return err
			}
		}
	}
	return sc.Err()
}

// ServeHTTP is the streamable HTTP transport, answering with plain JSON.
func (m *MCP) ServeHTTP(w http.ResponseWriter, req *http.Request) {
	if req.Method != http.MethodPost {
		w.Header().Set("Allow", "POST")
		http.Error(w, "POST only", http.StatusMethodNotAllowed)
		return
	}
	if o := req.Header.Get("Origin"); o != "" && !localOrigin(o) {
		http.Error(w, "origin not allowed", http.StatusForbidden)
		return
	}
	body, err := io.ReadAll(io.LimitReader(req.Body, 1<<20))
	if err != nil {
		http.Error(w, err.Error(), http.StatusBadRequest)
		return
	}
	out := m.handle(body)
	if out == nil {
		w.WriteHeader(http.StatusAccepted)
		return
	}
	w.Header().Set("Content-Type", "application/json")
	w.Write(out)
}

func localOrigin(o string) bool {
	for _, p := range []string{"http://localhost", "http://127.0.0.1", "https://localhost", "https://127.0.0.1"} {
		if o == p || strings.HasPrefix(o, p+":") {
			return true
		}
	}
	return false
}
