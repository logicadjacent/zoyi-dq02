package meter

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func TestParserFrame(t *testing.T) {
	var p Parser
	var got *Frame
	for _, l := range strings.Split("@P 0000 FFFF\n@B\n@C 0\n@R 1 2 3 4 5\n@T 4 -8 2 1 0.5 Ω x\n@G 10 11 1 18FF20\n@Z junk\n@R 1 2 bad 4 5\n@E", "\n") {
		if f, mine := p.Line(l); !mine {
			t.Errorf("%q not recognised", l)
		} else if f != nil {
			got = f
		}
	}
	if got == nil || len(got.Ops) != 4 {
		t.Fatalf("frame: %+v", got)
	}
	if x := got.Ops[2]; x.Text != "0.5 Ω x" || x.A != [6]int{4, -8, 2, 1, 0, 0} {
		t.Errorf("text op: %+v", x)
	}
	if g := got.Ops[3]; len(g.Ys) != 3 || !g.Gap(1) || g.Ys[2] != 0x20 {
		t.Errorf("trace: %+v", g)
	}
	if len(p.Palette) != 2 || p.Palette[1] != (RGB{255, 255, 255}) {
		t.Errorf("palette: %v", p.Palette)
	}
	if _, mine := p.Line("RECORD,1,2"); mine {
		t.Error("RECORD is not a screen line")
	}
}

// The waterfall: 16 colours, then one hex digit per cell.
func TestParserCells(t *testing.T) {
	var p Parser
	var got *Frame
	ramp := "00090102030405060708080808080808 " // 16 colours
	for _, l := range []string{"@B", "@W 0 120 2 2 3 2 " + ramp + "0128F0", "@W 0 0 2 2 3 2 " + ramp + "012", "@E"} {
		if f, _ := p.Line(l); f != nil {
			got = f
		}
	}
	if got == nil || len(got.Ops) != 1 {
		t.Fatalf("frame: %+v", got)
	}
	o := got.Ops[0]
	if o.Kind != OpCells || o.A != [6]int{0, 120, 2, 2, 3, 2} || o.Ramp[1] != 9 || o.Ramp[15] != 8 || string(o.Ys) != "\x00\x01\x02\x08\x0f\x00" {
		t.Errorf("cells: %+v", o)
	}
}

// A line lost at the start (joining mid-frame) must not produce a partial frame.
func TestParserJoinMidFrame(t *testing.T) {
	var p Parser
	p.Line("@R 1 2 3 4 5")
	if f, _ := p.Line("@E"); f != nil {
		t.Error("frame without a start")
	}
}

func TestReadings(t *testing.T) {
	r, ok := ParseReading("RECORD,3,5460551,0.512697,-0.00168643,R,R,P,AUTO,SER,QUICK,AUTO,1000,600,0,0,R,0.512671,5.0,0", time.Now())
	if !ok || !r.Recorded || r.No != 3 || r.Value != 0.512697 || r.Param != "R" || r.Sub != "P" || r.FreqHz != 1000 || r.OL {
		t.Errorf("%v %+v", ok, r)
	}
	r, ok = ParseReading("9.9E37,9.9E37,R,R,P,AUTO,SER,QUICK,AUTO,1000,600,0,0,R,0,5.0,0", time.Now())
	if !ok || !r.OL || r.Recorded {
		t.Errorf("OL: %v %+v", ok, r)
	}
	for _, bad := range []string{"OK", "0,\"No error\"", "RECORD,x", "1,2,3"} {
		if _, ok := ParseReading(bad, time.Now()); ok {
			t.Errorf("accepted %q", bad)
		}
	}
}

func TestFormatSI(t *testing.T) {
	for _, c := range []struct {
		v    float64
		u, s string
	}{{0.5127, "Ω", "0.5127 Ω"}, {46750, "Ω", "46.750 kΩ"}, {296.6e-9, "F", "296.60 nF"}, {9.349e-5, "H", "93.490 µH"}, {12.0101, "V", "12.010 V"}, {-89.98, "°", "-89.980°"}, {0.00026, "", "0.0003"}, {9.9e37, "Ω", "OL"}} {
		if got := FormatSI(c.v, c.u); got != c.s {
			t.Errorf("%g %s -> %q, want %q", c.v, c.u, got, c.s)
		}
	}
}

func TestFind(t *testing.T) {
	d := t.TempDir()
	for i, id := range []string{"1234", "2e3c"} {
		u := filepath.Join(d, "usb", string(rune('a'+i)))
		os.MkdirAll(filepath.Join(u, "if"), 0o755)
		os.WriteFile(filepath.Join(u, "idVendor"), []byte(id+"\n"), 0o644)
		os.WriteFile(filepath.Join(u, "idProduct"), []byte("5740\n"), 0o644)
		c := filepath.Join(d, "class", "ttyACM"+string(rune('0'+i)))
		os.MkdirAll(c, 0o755)
		os.Symlink(filepath.Join(u, "if"), filepath.Join(c, "device"))
	}
	if got := Find(filepath.Join(d, "class"), "/dev"); got != "/dev/ttyACM1" {
		t.Errorf("found %q", got)
	}
}

// pipePort is an in-memory serial port.
type pipePort struct {
	in  chan []byte
	out chan string
	end chan struct{}
}

func (p *pipePort) Read(b []byte) (int, error) {
	select {
	case d := <-p.in:
		return copy(b, d), nil
	case <-p.end:
		return 0, os.ErrClosed
	}
}
func (p *pipePort) Write(b []byte) (int, error) { p.out <- string(b); return len(b), nil }
func (p *pipePort) Close() error {
	select {
	case <-p.end:
	default:
		close(p.end)
	}
	return nil
}

func TestLinkSession(t *testing.T) {
	p := &pipePort{make(chan []byte, 8), make(chan string, 64), make(chan struct{})}
	l := NewLink("x")
	woke := make(chan struct{}, 64)
	l.Wake = func() { woke <- struct{}{} }
	done := make(chan struct{})
	go func() { l.serve(p); close(done) }()
	if s := <-p.out; !strings.Contains(s, "MIRROR ON") {
		t.Errorf("greeting %q", s)
	}
	p.in <- []byte("ZOYI,ZT-DQ02,1,OPEN-V1\r\n@P 0000\n@B\n@C 0\n@E\nRECORD,1,2,1,2,R,R,P,AUTO,SER,QUICK,AUTO,1000,600,0,0,R,0,5.0,0\r\n")
	for len(woke) < 2 {
		time.Sleep(time.Millisecond)
	}
	if s := l.Snapshot(); s.Frame == nil || !s.Connected || s.Ident == "" {
		t.Errorf("%+v", s)
	}
	if r := l.Readings(); len(r) != 1 || r[0].Value != 1 {
		t.Errorf("%+v", r)
	}
	l.Key("FUNC", true)
	if s := <-p.out; s != "KEY FUNC LONG\r\n" {
		t.Errorf("key sent %q", s)
	}
	p.Close() // unplugged
	<-done
	if s := l.Snapshot(); s.Connected || s.Frame != nil {
		t.Errorf("after unplug: %+v", s)
	}
	l.Key("FUNC", false) // must not block or queue for later
	if len(l.lines) != 0 {
		t.Error("command queued while disconnected")
	}
}
