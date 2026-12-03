// Package config keeps the settings of both programs in one file in the user's config
// directory (zoyi-dq02/config.json).
package config

import (
	"encoding/json"
	"os"
	"path/filepath"
	"sync"
)

type MQTT struct {
	Broker    string  `json:"broker"` // tcp://host:1883, ssl://host:8883, ws://...
	User      string  `json:"user,omitempty"`
	Password  string  `json:"password,omitempty"`
	Topic     string  `json:"topic"`     // base topic, e.g. zoyi
	Discovery string  `json:"discovery"` // Home Assistant discovery prefix, "" = off
	Interval  float64 `json:"interval"`  // seconds between readings
}

type Config struct {
	Port        string            `json:"port"`         // "" = search by USB id
	Dir         string            `json:"dir"`          // CSV files and screenshots
	RecordEvery float64           `json:"record_every"` // auto-log interval, seconds
	AutoLog     bool              `json:"auto_log"`
	WindowW     int               `json:"window_w,omitempty"`
	WindowH     int               `json:"window_h,omitempty"`
	MCPAddr     string            `json:"mcp_http"` // MCP over HTTP, e.g. 127.0.0.1:8766; "" = off
	APIAddr     string            `json:"api_http"` // daemon API for the command line, e.g. 127.0.0.1:8765
	MQTT        MQTT              `json:"mqtt"`
	LastMode    string            `json:"last_mode,omitempty"`      // the meter's mode last seen
	Settings    map[string]string `json:"meter_settings,omitempty"` // last frequency, level, ... seen
}

func Default() Config {
	return Config{Dir: ".", RecordEvery: 1, APIAddr: "127.0.0.1:8765", MQTT: MQTT{Topic: "zoyi", Discovery: "homeassistant", Interval: 2}}
}

var mu sync.Mutex

// Path of the file: $XDG_CONFIG_HOME/zoyi-dq02/config.json, %AppData%\zoyi-dq02\config.json, ...
func Path() string {
	if p := os.Getenv("ZOYI_CONFIG"); p != "" {
		return p
	}
	d, err := os.UserConfigDir()
	if err != nil {
		d = "."
	}
	return filepath.Join(d, "zoyi-dq02", "config.json")
}

// Load reads the file; a missing or broken file gives the defaults.
func Load() Config {
	mu.Lock()
	defer mu.Unlock()
	c := Default()
	if b, err := os.ReadFile(Path()); err == nil {
		_ = json.Unmarshal(b, &c)
	}
	return c
}

// Save writes the file (through a temporary file, so a crash never leaves half of it).
func Save(c Config) error {
	mu.Lock()
	defer mu.Unlock()
	p := Path()
	if err := os.MkdirAll(filepath.Dir(p), 0o755); err != nil {
		return err
	}
	b, err := json.MarshalIndent(c, "", "  ")
	if err != nil {
		return err
	}
	tmp := p + ".tmp"
	if err := os.WriteFile(tmp, append(b, '\n'), 0o600); err != nil {
		return err
	}
	return os.Rename(tmp, p)
}
