// zoyi-dq02-gui mirrors and controls a ZT-DQ02 running the open firmware over USB.
package main

import (
	"flag"
	"fmt"
	"log"
	"os"
	"os/signal"
	"runtime"
	"sync"
	"syscall"
	"time"

	"github.com/go-gl/gl/v2.1/gl"
	"github.com/go-gl/glfw/v3.3/glfw"

	"zoyi-dq02/internal/config"
	"zoyi-dq02/internal/meter"
	"zoyi-dq02/internal/render"
	"zoyi-dq02/internal/svc"
	"zoyi-dq02/internal/ui"
)

const version = "1.2.0"

var cfg = config.Load()

func main() {
	port := flag.String("port", cfg.Port, "serial device, \"\" = search for the meter by its USB id (default: the last one chosen)")
	dir := flag.String("dir", cfg.Dir, "where CSV files and screenshots go")
	replay := flag.String("replay", "", "show a saved mirror stream instead of a meter")
	shot := flag.String("shot", "", "with -replay: save one picture and exit")
	records := flag.Bool("records", false, "open the record window")
	size := flag.String("size", "", "window size, e.g. 1320x760")
	api := flag.String("api", cfg.APIAddr, "API for zoyi-dq02-cli and MCP over HTTP at /mcp (\"\" = off)")
	broker := flag.String("mqtt", cfg.MQTT.Broker, "MQTT broker, e.g. tcp://homeassistant.local:1883 (\"\" = off; zoyi-dq02-cli config set mqtt.broker ...)")
	flag.Parse()
	cfg.Port, cfg.Dir, cfg.APIAddr, cfg.MQTT.Broker = *port, *dir, *api, *broker
	if err := run(*port, *dir, *replay, *shot, *size, *records); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

// services: the API (and MCP) and MQTT, as configured; returns a summary and the stop function.
func services(l *meter.Link) (string, func()) {
	var info string
	var mu sync.Mutex
	var stops []func()
	if cfg.APIAddr != "" {
		stop, err := svc.Serve(cfg.APIAddr, svc.API(l, &svc.MCP{Dev: l, Name: "zoyi-dq02", Version: version}))
		if err != nil {
			info = "API: " + err.Error()
		} else {
			info = "API + MCP: http://" + cfg.APIAddr
			stops = append(stops, stop)
		}
	}
	if cfg.MQTT.Broker != "" {
		b := &svc.Bridge{Dev: l, Cfg: cfg.MQTT, Version: version, Log: log.New(os.Stderr, "", log.LstdFlags)}
		go func() {
			l.WaitConnected(time.Minute)
			if b.Start() == nil {
				mu.Lock()
				stops = append(stops, b.Stop)
				mu.Unlock()
			}
		}()
		info += "   MQTT: " + cfg.MQTT.Broker
	}
	return info, func() {
		mu.Lock()
		defer mu.Unlock()
		for _, s := range stops {
			s()
		}
	}
}

func run(port, dir, replay, shot, size string, records bool) error {
	runtime.LockOSThread()
	if err := glfw.Init(); err != nil {
		return fmt.Errorf("GLFW: %w", err)
	}
	defer glfw.Terminate()
	glfw.WindowHint(glfw.ContextVersionMajor, 2)
	glfw.WindowHint(glfw.ContextVersionMinor, 1)
	glfw.WindowHint(glfw.Resizable, glfw.True)
	glfw.WindowHint(glfw.DoubleBuffer, glfw.True)
	glfw.WindowHint(glfw.DepthBits, 0)
	w, h := ui.WindowW, ui.WindowH
	if cfg.WindowW >= 720 && cfg.WindowH >= 440 {
		w, h = cfg.WindowW, cfg.WindowH
	}
	if size != "" {
		if _, err := fmt.Sscanf(size, "%dx%d", &w, &h); err != nil {
			return fmt.Errorf("-size: %w", err)
		}
	}
	win, err := glfw.CreateWindow(w, h, "ZoYi ZT-DQ02", nil, nil)
	if err != nil {
		return fmt.Errorf("window: %w", err)
	}
	win.SetSizeLimits(720, 440, glfw.DontCare, glfw.DontCare)
	win.MakeContextCurrent()
	if err := gl.Init(); err != nil {
		return fmt.Errorf("OpenGL: %w", err)
	}
	glfw.SwapInterval(1)
	r, err := render.New()
	if err != nil {
		return err
	}
	defer r.Destroy()
	r.Resize(win.GetFramebufferSize())

	link := meter.NewLink(port)
	link.Wake = glfw.PostEmptyEvent
	app := ui.New(link, r, dir, &cfg)
	if replay != "" {
		f, err := os.Open(replay)
		if err != nil {
			return err
		}
		link.Feed(f)
		f.Close()
	} else {
		done := make(chan struct{})
		go func() { link.Run(); close(done) }()
		defer func() { link.Close(); <-done }()
		info, stop := services(link)
		app.Services = info
		defer stop()
	}
	defer func() {
		if replay == "" {
			cfg.WindowW, cfg.WindowH = win.GetSize()
			app.SaveConfig()
		}
	}()
	if records {
		app.ShowRecords()
	}

	// Ctrl+C / kill: leave through the main loop, so the settings are saved
	sig := make(chan os.Signal, 1)
	signal.Notify(sig, os.Interrupt, syscall.SIGTERM)
	go func() { <-sig; app.Quit = true; glfw.PostEmptyEvent() }()

	win.SetCursorPosCallback(app.OnCursor)
	win.SetMouseButtonCallback(app.OnMouse)
	win.SetScrollCallback(app.OnScroll)
	win.SetKeyCallback(app.OnKey)
	win.SetFocusCallback(app.OnFocus)
	win.SetFramebufferSizeCallback(func(_ *glfw.Window, w, h int) {
		if w > 0 && h > 0 {
			r.Resize(w, h)
		}
		app.Dirty = true
	})
	win.SetRefreshCallback(func(*glfw.Window) { app.Dirty = true })

	for !win.ShouldClose() && !app.Quit {
		glfw.WaitEventsTimeout(app.NextWake()) // woken by input and by new frames
		app.Tick(time.Now())
		if !app.Dirty {
			continue
		}
		app.Dirty = false
		if err := app.Draw(time.Now()); err != nil {
			return err
		}
		if shot != "" {
			return r.SaveScreenshot(shot)
		}
		if app.Screenshot {
			app.Screenshot = false
			app.SaveScreenshot()
		}
		win.SwapBuffers()
	}
	return nil
}
