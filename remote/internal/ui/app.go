// Package ui lays out the window: the meter's screen, its keys and the record window.
package ui

import (
	"fmt"
	"time"

	"github.com/go-gl/glfw/v3.3/glfw"

	"zoyi-dq02/internal/config"
	"zoyi-dq02/internal/meter"
	"zoyi-dq02/internal/render"
	"zoyi-dq02/internal/svc"
)

// Window size at scale 2 (the meter screen at 640x480).
const (
	WindowW  = 1000
	WindowH  = 528
	barH     = 24
	panelW   = 344
	longHold = time.Second
)

var (
	cBar    = render.RGBA(23, 23, 31, 255)
	cText   = render.RGBA(214, 214, 224, 255)
	cDim    = render.RGBA(128, 128, 143, 255)
	cAccent = render.RGBA(69, 176, 235, 255)
	cBtn    = render.RGBA(36, 36, 46, 255)
	cHover  = render.RGBA(51, 51, 66, 255)
	cEdge   = render.RGBA(71, 71, 87, 255)
	cActive = render.RGBA(38, 89, 128, 255)
	cRed    = render.RGBA(230, 80, 80, 255)
	cGreen  = render.RGBA(74, 199, 112, 255)
)

type rect struct{ x, y, w, h float32 }

func (r rect) has(x, y float32) bool { return x >= r.x && x < r.x+r.w && y >= r.y && y < r.y+r.h }

type keyDef struct {
	name, label string
	col, row    float32 // key grid of the panel, 4 columns
	key         glfw.Key
	help        string
	holdOnly    bool // must be held, so it cannot be hit by accident
}

var keys = []keyDef{
	{"FUNC", "FUNC", 0, 0, glfw.KeyEnter, "Enter", false}, {"XDQ", "X/D/Q", 1, 0, glfw.KeyX, "X", false},
	{"HOLD", "HOLD", 2, 0, glfw.KeyH, "H", false}, {"REL", "REL/TOL", 3, 0, glfw.KeyR, "R", false},
	{"FREQ", "FREQ", 0, 1, glfw.KeyF, "F", false}, {"LEVEL", "LEVEL", 1, 1, glfw.KeyL, "L", false},
	{"SPEED", "SPEED", 2, 1, glfw.KeyS, "S", false}, {"SETUP", "SETUP", 3, 1, glfw.KeyEscape, "Esc", false},
	{"UP", "UP", 1.5, 2.4, glfw.KeyUp, "", false}, {"LEFT", "LEFT", 0.5, 3.4, glfw.KeyLeft, "", false},
	{"RIGHT", "RIGHT", 2.5, 3.4, glfw.KeyRight, "", false}, {"DOWN", "DOWN", 1.5, 4.4, glfw.KeyDown, "", false},
	{"POWER", "POWER", 3, 5.8, 0, "hold 1 s", true},
}

type press struct {
	key  int
	at   time.Time
	long bool // LONG already sent
}

type App struct {
	Link *meter.Link
	R    *render.Renderer
	Rec  Recorder
	// Dirty asks for a redraw, Screenshot for a PNG of the next one.
	Dirty, Screenshot, Quit bool

	mx, my   float32
	mouse    *press
	kbd      map[glfw.Key]*press
	keyRects [13]rect
	recOpen  bool
	scroll   int
	note     string
	noteTill time.Time
	btns     map[string]rect
	saveDir  string

	Cfg      *config.Config
	Services string // API / MQTT state, shown under the keys
	portOpen bool   // the port list is open
	portAll  bool   // ... with every port, not only the meter's
	ports    []meter.PortInfo
	portRows []rect
	fetched  chan fetchResult
}

type fetchResult struct {
	rd meter.Reading
	ok bool
}

func New(l *meter.Link, r *render.Renderer, saveDir string, cfg *config.Config) *App {
	a := &App{Link: l, R: r, Dirty: true, kbd: map[glfw.Key]*press{}, btns: map[string]rect{}, saveDir: saveDir, Cfg: cfg,
		fetched: make(chan fetchResult, 4)}
	a.Rec.Every = time.Duration(cfg.RecordEvery * float64(time.Second))
	if a.Rec.Every <= 0 {
		a.Rec.Every = time.Second
	}
	a.Rec.Auto = cfg.AutoLog
	return a
}

// SaveConfig stores what the window changed.
func (a *App) SaveConfig() {
	a.Cfg.RecordEvery, a.Cfg.AutoLog = a.Rec.Every.Seconds(), a.Rec.Auto
	a.Cfg.Port = a.Link.Path()
	config.Save(*a.Cfg)
}

func (a *App) say(s string) { a.note, a.noteTill, a.Dirty = s, time.Now().Add(4*time.Second), true }

// Tick handles time: long presses, auto-log, incoming readings. Call it every loop pass.
func (a *App) Tick(now time.Time) {
	for _, p := range a.presses() {
		if !p.long && now.Sub(p.at) >= longHold {
			p.long = true
			a.Dirty = true
			if keys[p.key].holdOnly {
				a.Link.Key(keys[p.key].name, false)
			} else {
				a.Link.Key(keys[p.key].name, true)
			}
		}
	}
	for _, rd := range a.Link.Readings() {
		if a.Rec.Add(rd) {
			a.recOpen = true // recorded on the meter: show it
		}
		a.Dirty = true
	}
	if a.Rec.Due(now) {
		go func() {
			r, err := svc.Read(a.Link)
			a.fetched <- fetchResult{r, err == nil}
		}()
	}
	for len(a.fetched) > 0 {
		f := <-a.fetched
		a.Rec.Done()
		if f.ok {
			a.Rec.Add(f.rd)
		}
		a.Dirty = true
	}
	if a.note != "" && now.After(a.noteTill) {
		a.note, a.Dirty = "", true
	}
	if a.Link.Fresh() {
		a.Dirty = true
	}
}

func (a *App) presses() []*press {
	var out []*press
	if a.mouse != nil {
		out = append(out, a.mouse)
	}
	for _, p := range a.kbd {
		out = append(out, p)
	}
	return out
}

// NextWake is how long the main loop may sleep.
func (a *App) NextWake() float64 {
	if len(a.presses()) > 0 {
		return 0.02
	}
	if a.Rec.Auto {
		return 0.05
	}
	return 0.25
}

func (a *App) release(p *press) {
	if !p.long && !keys[p.key].holdOnly {
		a.Link.Key(keys[p.key].name, false)
	}
	a.Dirty = true
}

func (a *App) OnCursor(_ *glfw.Window, x, y float64) {
	a.mx, a.my, a.Dirty = float32(x), float32(y), true
}

func (a *App) OnMouse(_ *glfw.Window, b glfw.MouseButton, act glfw.Action, mods glfw.ModifierKey) {
	a.Dirty = true
	if act == glfw.Release {
		if a.mouse != nil && b == glfw.MouseButtonLeft {
			a.release(a.mouse)
			a.mouse = nil
		}
		return
	}
	if act != glfw.Press {
		return
	}
	if a.portOpen {
		a.pickPort(b)
		return
	}
	for name, r := range a.btns {
		if r.has(a.mx, a.my) {
			if b == glfw.MouseButtonLeft {
				a.button(name)
			} else if b == glfw.MouseButtonRight && name == "every" {
				a.Rec.StepInterval(-1)
			}
			return
		}
	}
	if a.recOpen && a.recRect().has(a.mx, a.my) {
		return // the record window covers the keys below it
	}
	for i, r := range a.keyRects {
		if !r.has(a.mx, a.my) {
			continue
		}
		long := b == glfw.MouseButtonRight || (b == glfw.MouseButtonLeft && mods&(glfw.ModControl|glfw.ModShift|glfw.ModAlt) != 0)
		switch {
		case long && !keys[i].holdOnly: // shortcuts for a long press
			a.Link.Key(keys[i].name, true)
		case b == glfw.MouseButtonLeft:
			a.mouse = &press{key: i, at: time.Now()}
		}
	}
}

func (a *App) OnScroll(_ *glfw.Window, _, dy float64) {
	a.Dirty = true
	if a.recOpen && a.recRect().has(a.mx, a.my) {
		a.scroll = max(0, a.scroll+int(dy*3))
		return
	}
	// wheel over the meter's screen: UP/DOWN
	if a.screenRect().has(a.mx, a.my) {
		if dy > 0 {
			a.Link.Key("UP", false)
		} else if dy < 0 {
			a.Link.Key("DOWN", false)
		}
	}
}

func (a *App) OnKey(_ *glfw.Window, k glfw.Key, _ int, act glfw.Action, mods glfw.ModifierKey) {
	a.Dirty = true
	if act == glfw.Press && mods&glfw.ModControl != 0 {
		switch k {
		case glfw.KeyQ:
			a.Quit = true
		case glfw.KeyS:
			a.button("save")
		case glfw.KeyR:
			a.button("records")
		}
		return
	}
	switch {
	case act == glfw.Press && k == glfw.KeyF12:
		a.Screenshot = true
	case act == glfw.Press && k == glfw.KeySpace:
		a.button("record")
	}
	for i, d := range keys {
		if d.key == 0 || d.key != k {
			continue
		}
		switch act {
		case glfw.Press:
			a.kbd[k] = &press{key: i, at: time.Now()}
		case glfw.Release:
			if p := a.kbd[k]; p != nil {
				a.release(p)
				delete(a.kbd, k)
			}
		}
	}
}

// OnFocus drops held keys when the window loses focus, so nothing stays pressed.
func (a *App) OnFocus(_ *glfw.Window, focused bool) {
	if !focused {
		a.kbd, a.mouse = map[glfw.Key]*press{}, nil
	}
}

func (a *App) button(name string) {
	switch name {
	case "records":
		a.recOpen = !a.recOpen
		a.scroll = 0
	case "record":
		if a.Link.Snapshot().Connected {
			a.Link.Send("RECORD")
		} else {
			a.say("not connected")
		}
	case "auto":
		a.Rec.Toggle()
		a.SaveConfig()
	case "every":
		a.Rec.StepInterval(1)
		a.SaveConfig()
	case "port":
		a.portOpen = true
		a.ports, _ = meter.ListPorts(!a.portAll)
	case "clear":
		a.Rec.Clear()
	case "save":
		switch {
		case len(a.Rec.Rows) == 0:
			a.say("nothing recorded yet")
		default:
			if err := a.Rec.Save(a.saveDir, time.Now()); err != nil {
				a.say(err.Error())
			} else {
				a.say("saved " + a.Rec.Saved)
			}
		}
	case "close":
		a.recOpen = false
	case "shot":
		a.Screenshot = true
	}
}

// ---- layout and drawing ----

// scale: whole half-steps keep the text sharp.
func (a *App) scale() float32 {
	w, h := float32(a.R.W-panelW-16), float32(a.R.H-barH-16)
	s := min(w/meter.ScreenW, h/meter.ScreenH)
	s = float32(int(s*4)) / 4
	return max(s, 1)
}

func (a *App) screenRect() rect {
	s := a.scale()
	return rect{8, barH + 8, meter.ScreenW * s, meter.ScreenH * s}
}

func (a *App) recRect() rect {
	w, h := float32(min(a.R.W-40, 760)), float32(min(a.R.H-70, 420))
	return rect{(float32(a.R.W) - w) / 2, barH + 18, w, h}
}

func (a *App) drawButton(r rect, label, sub string, active, enabled bool) {
	bg, edge, tx := cBtn, cEdge, cText
	switch {
	case !enabled:
		tx = cDim
	case active:
		bg, edge, tx = cActive, cAccent, render.RGBA(255, 255, 255, 255)
	case r.has(a.mx, a.my):
		bg = cHover
	}
	a.R.Fill(r.x, r.y, r.w, r.h, bg)
	a.R.Border(r.x, r.y, r.w, r.h, 1, edge)
	ty := r.y + (r.h-16)/2
	if sub != "" {
		ty -= 8
		a.R.Text(r.x+(r.w-a.R.TextWidth(sub, render.FUI))/2, ty+17, sub, render.FUI, cDim)
	}
	a.R.Text(r.x+(r.w-a.R.TextWidth(label, render.FUI))/2, ty, label, render.FUI, tx)
}

func (a *App) uiButton(name string, r rect, label string, active bool) {
	a.btns[name] = r
	a.drawButton(r, label, "", active, true)
}

// Draw renders the window; the caller swaps buffers.
func (a *App) Draw(now time.Time) error {
	s := a.scale()
	if err := a.R.SetScale(s); err != nil {
		return err
	}
	snap := a.Link.Snapshot()
	a.btns = map[string]rect{}
	R := a.R
	R.Begin()

	// top bar
	R.Fill(0, 0, float32(R.W), barH, cBar)
	dot := cRed
	if snap.Connected {
		dot = cGreen
	}
	R.Disc(14, barH/2, 5, dot)
	st := snap.Status
	if snap.Connected && snap.Ident != "" {
		st = snap.Ident
	}
	if a.note != "" {
		st = a.note
	}
	pr := rect{float32(R.W) - 260, 2, 256, barH - 4}
	p := a.Link.Path()
	if p == "" {
		p = "automatic"
	} else if r := []rune(p); len(r) > 22 {
		p = "..." + string(r[len(r)-19:])
	}
	a.uiButton("port", pr, "Port: "+p+"   ", a.portOpen)
	for i := float32(0); i < 5; i++ { // a small down arrow
		R.Fill(pr.x+pr.w-22+i, pr.y+9+i, 11-2*i, 1, cText)
	}
	R.Clip(0, 0, pr.x-8, barH)
	R.Text(26, 4, st, render.FUI, cText)
	R.Clip(0, 0, 0, 0)

	// the meter's screen
	sr := a.screenRect()
	R.Fill(sr.x-2, sr.y-2, sr.w+4, sr.h+4, cEdge)
	R.Fill(sr.x, sr.y, sr.w, sr.h, render.RGBA(0, 0, 0, 255))
	if snap.Frame != nil {
		R.MeterScreen(snap.Frame, snap.Palette, sr.x, sr.y, s)
	} else {
		msg := snap.Status
		if snap.Connected {
			msg = "waiting for the screen (firmware v1.0.0-rc3 or later)"
		}
		R.Text(sr.x+(sr.w-R.TextWidth(msg, render.FUI))/2, sr.y+sr.h/2-8, msg, render.FUI, cDim)
	}

	// key panel
	px := float32(R.W) - panelW
	const kw, kh, gapK = 78, 50, 6
	for i, k := range keys {
		r := rect{px + 4 + k.col*(kw+gapK), barH + 12 + k.row*(kh+gapK), kw, kh}
		a.keyRects[i] = r
		active := false
		for _, p := range a.presses() {
			active = active || p.key == i
		}
		a.drawButton(r, k.label, k.help, active, snap.Connected)
	}
	by := float32(barH + 12 + 5.8*(kh+gapK))
	a.uiButton("record", rect{px + 4, by, kw + 10, kh}, "Record", false)
	a.uiButton("records", rect{px + 4 + kw + 16, by, kw + 30, kh}, fmt.Sprintf("Records %d", len(a.Rec.Rows)), a.recOpen)
	R.Text(px+4, by+kh+10, "long press: hold 1 s, right click,", render.FUI, cDim)
	R.Text(px+4, by+kh+28, "or Ctrl / Shift / Alt + click", render.FUI, cDim)
	R.Text(px+4, by+kh+46, "Space record   F12 screenshot", render.FUI, cDim)
	R.Text(px+4, by+kh+64, "Ctrl+R records  Ctrl+S save CSV", render.FUI, cDim)
	if a.Services != "" {
		R.Text(px+4, by+kh+88, a.Services, render.FUI, cDim)
	}

	if a.recOpen {
		a.drawRecords()
	}
	if a.portOpen {
		a.drawPorts()
	}
	R.End()
	return nil
}

func (a *App) drawRecords() {
	R, r := a.R, a.recRect()
	R.Fill(r.x+5, r.y+5, r.w, r.h, render.RGBA(0, 0, 0, 120))
	R.Fill(r.x, r.y, r.w, r.h, render.RGBA(20, 30, 44, 255))
	R.Border(r.x, r.y, r.w, r.h, 1, cAccent)
	R.Fill(r.x, r.y, r.w, 26, cActive)
	R.Text(r.x+10, r.y+5, "Records", render.FUI, cText)
	a.uiButton("close", rect{r.x + r.w - 58, r.y + 2, 54, 22}, "Close", false)

	by := r.y + r.h - 36
	a.uiButton("record", rect{r.x + 10, by, 84, 28}, "Record", false)
	a.uiButton("auto", rect{r.x + 102, by, 128, 28}, a.Rec.AutoText(), a.Rec.Auto)
	a.uiButton("every", rect{r.x + 236, by, 110, 28}, a.Rec.IntervalText(), false)
	a.uiButton("save", rect{r.x + 352, by, 94, 28}, "Save CSV", false)
	a.uiButton("clear", rect{r.x + 452, by, 70, 28}, "Clear", false)
	if a.Rec.Saved != "" {
		R.Clip(r.x+530, by, r.w-540, 28)
		R.Text(r.x+530, by+6, a.Rec.Saved, render.FUI, cGreen)
		R.Clip(0, 0, 0, 0)
	}

	cols := []float32{10, 60, 160, 220, 350, 400, 520, 590, 660}
	for i, h := range []string{"#", "Time", "Mode", "Value", "", "Second", "Freq", "Level", "Src"} {
		R.Text(r.x+cols[i], r.y+32, h, render.FUI, cDim)
	}
	const rh = 19
	top := r.y + 52
	rows := int((by - 6 - top) / rh)
	n := len(a.Rec.Rows)
	a.scroll = min(a.scroll, max(0, n-rows)) // 0 = newest at the bottom
	first := max(0, n-rows-a.scroll)
	for i := first; i < min(n, first+rows); i++ {
		x := a.Rec.Rows[i]
		y := top + float32(i-first)*rh
		c := cText
		src := "auto"
		if x.Recorded {
			src = "rec"
		} else {
			c = render.RGBA(170, 170, 185, 255)
		}
		sub := x.Sub
		if sub == "P" {
			sub = "θ"
		}
		for k, t := range []string{fmt.Sprint(i + 1), x.Time.Format("15:04:05.0"), x.Function, meter.FormatSI(x.Value, meter.Unit(x.Param)), sub,
			meter.FormatSI(x.Second, meter.Unit(x.Sub)), freqText(x.FreqHz), fmt.Sprintf("%.1fV", x.LevelMV/1000), src} {
			R.Text(r.x+cols[k], y, t, render.FUI, c)
		}
	}
	if n == 0 {
		R.Text(r.x+10, top, "Press Record here, or choose HOLD > Record on the meter.", render.FUI, cDim)
	}
}

func freqText(hz float64) string {
	if hz >= 1000 {
		return fmt.Sprintf("%gkHz", hz/1000)
	}
	return fmt.Sprintf("%gHz", hz)
}

func (a *App) ShowRecords() { a.recOpen = true }

func (a *App) SaveScreenshot() {
	path := a.saveDir + "/" + time.Now().Format("zoyi-20060102-150405.png")
	if err := a.R.SaveScreenshot(path); err != nil {
		a.say(err.Error())
	} else {
		a.say("saved " + path)
	}
}

// ---- port list ----

func (a *App) portRect() rect {
	n := float32(len(a.ports) + 2)
	return rect{float32(a.R.W) - 420, barH, 416, 8 + n*26}
}

func (a *App) drawPorts() {
	R, r := a.R, a.portRect()
	R.Fill(r.x+4, r.y+4, r.w, r.h, render.RGBA(0, 0, 0, 120))
	R.Fill(r.x, r.y, r.w, r.h, render.RGBA(20, 30, 44, 255))
	R.Border(r.x, r.y, r.w, r.h, 1, cAccent)
	cur := a.Link.Path()
	rows := []string{"Automatic: the first port with USB id 2E3C:5740"}
	for _, p := range a.ports {
		rows = append(rows, p.String())
	}
	if a.portAll {
		rows = append(rows, "Show only the meter's ports")
	} else {
		rows = append(rows, "Show all serial ports")
	}
	a.portRows = a.portRows[:0]
	for i, t := range rows {
		rr := rect{r.x + 4, r.y + 4 + float32(i)*26, r.w - 8, 24}
		a.portRows = append(a.portRows, rr)
		sel := (i == 0 && cur == "") || (i > 0 && i <= len(a.ports) && a.ports[i-1].Name == cur)
		bg := render.RGBA(20, 30, 44, 255)
		if sel {
			bg = cActive
		} else if rr.has(a.mx, a.my) {
			bg = cHover
		}
		R.Fill(rr.x, rr.y, rr.w, rr.h, bg)
		c := cText
		if i == len(rows)-1 {
			c = cAccent
		}
		R.Clip(rr.x, rr.y, rr.w, rr.h)
		R.Text(rr.x+6, rr.y+4, t, render.FUI, c)
		R.Clip(0, 0, 0, 0)
	}
	if len(a.ports) == 0 {
		R.Text(r.x+10, r.y+r.h+4, "no port with the meter's USB id", render.FUI, cDim)
	}
}

func (a *App) pickPort(b glfw.MouseButton) {
	if b != glfw.MouseButtonLeft || !a.portRect().has(a.mx, a.my) {
		a.portOpen = false
		return
	}
	for i, r := range a.portRows {
		if !r.has(a.mx, a.my) {
			continue
		}
		switch {
		case i == 0:
			a.Link.SetPath("")
		case i == len(a.portRows)-1:
			a.portAll = !a.portAll
			a.ports, _ = meter.ListPorts(!a.portAll)
			return
		default:
			a.Link.SetPath(a.ports[i-1].Name)
		}
		a.portOpen = false
		a.SaveConfig()
		return
	}
}
