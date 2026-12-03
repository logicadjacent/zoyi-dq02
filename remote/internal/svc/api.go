package svc

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"net"
	"net/http"
	"time"
)

// API is the HTTP interface of a program that holds the serial port (daemon or window), so
// the command line can share the meter: POST /api/query, GET /api/status, GET /api/screenshot.png,
// and the MCP server at /mcp. It listens on localhost only unless told otherwise.
func API(dev Device, mcp *MCP) http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("/api/query", func(w http.ResponseWriter, r *http.Request) {
		if r.Method != http.MethodPost {
			http.Error(w, "POST only", http.StatusMethodNotAllowed)
			return
		}
		var q struct {
			Cmd       string `json:"cmd"`
			TimeoutMS int    `json:"timeout_ms"`
		}
		if err := json.NewDecoder(r.Body).Decode(&q); err != nil || q.Cmd == "" {
			http.Error(w, "want {\"cmd\": ...}", http.StatusBadRequest)
			return
		}
		t := time.Duration(q.TimeoutMS) * time.Millisecond
		if t <= 0 || t > time.Minute {
			t = T
		}
		lines, err := dev.Query(q.Cmd, t)
		res := map[string]any{"lines": lines}
		if err != nil {
			res["error"] = err.Error()
		}
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(res)
	})
	mux.HandleFunc("/api/status", func(w http.ResponseWriter, r *http.Request) {
		s, err := GetStatus(dev)
		w.Header().Set("Content-Type", "application/json")
		if err != nil {
			w.WriteHeader(http.StatusServiceUnavailable)
			json.NewEncoder(w).Encode(map[string]string{"error": err.Error()})
			return
		}
		json.NewEncoder(w).Encode(s)
	})
	mux.HandleFunc("/api/screenshot.png", func(w http.ResponseWriter, r *http.Request) {
		b, err := Screenshot(dev)
		if err != nil {
			http.Error(w, err.Error(), http.StatusServiceUnavailable)
			return
		}
		w.Header().Set("Content-Type", "image/png")
		w.Write(b)
	})
	if mcp != nil {
		mux.Handle("/mcp", mcp)
	}
	return mux
}

// Serve starts the API on addr in the background; the returned function stops it.
func Serve(addr string, h http.Handler) (func(), error) {
	ln, err := net.Listen("tcp", addr)
	if err != nil {
		return nil, err
	}
	srv := &http.Server{Handler: h, ReadHeaderTimeout: 5 * time.Second}
	go srv.Serve(ln)
	return func() { srv.Close() }, nil
}

// Remote is a Device behind another program's API.
type Remote struct {
	Base string // http://127.0.0.1:8765
	c    http.Client
}

func NewRemote(addr string) *Remote {
	return &Remote{Base: "http://" + addr, c: http.Client{Timeout: time.Minute}}
}

func (r *Remote) Query(cmd string, timeout time.Duration) ([]string, error) {
	b, _ := json.Marshal(map[string]any{"cmd": cmd, "timeout_ms": timeout.Milliseconds()})
	resp, err := r.c.Post(r.Base+"/api/query", "application/json", bytes.NewReader(b))
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("daemon: %s", resp.Status)
	}
	var res struct {
		Lines []string `json:"lines"`
		Error string   `json:"error"`
	}
	if err := json.NewDecoder(resp.Body).Decode(&res); err != nil {
		return nil, err
	}
	if res.Error != "" {
		return res.Lines, errors.New(res.Error)
	}
	return res.Lines, nil
}

// Alive reports whether a program answers at addr.
func Alive(addr string) bool {
	c := http.Client{Timeout: 700 * time.Millisecond}
	resp, err := c.Post("http://"+addr+"/api/query", "application/json", bytes.NewReader([]byte(`{"cmd":"*IDN?","timeout_ms":500}`)))
	if err != nil {
		return false
	}
	resp.Body.Close()
	return resp.StatusCode == http.StatusOK
}
