package meter

import (
	"os"
	"testing"
	"time"
)

// TestHardware talks to a real meter: ZOYI_PORT=/dev/ttyACM0 go test -run Hardware ./internal/meter
// It only reads, plus one RECORD.
func TestHardware(t *testing.T) {
	port := os.Getenv("ZOYI_PORT")
	if port == "" {
		t.Skip("ZOYI_PORT not set")
	}
	if port == "auto" {
		port = ""
	}
	l := NewLink(port)
	done := make(chan struct{})
	go func() { l.Run(); close(done) }()
	end := time.Now().Add(8 * time.Second)
	for l.Snapshot().Ident == "" && time.Now().Before(end) {
		time.Sleep(20 * time.Millisecond)
	}
	s := l.Snapshot()
	t.Logf("%s / %s / frame %v", s.Status, s.Ident, s.Frame != nil)
	if s.Ident == "" {
		t.Error("no identification")
	}
	l.Send("RECORD")
	var r []Reading
	for len(r) == 0 && time.Now().Before(end) {
		time.Sleep(20 * time.Millisecond)
		r = l.Readings()
	}
	if len(r) == 0 {
		t.Error("no record")
	} else {
		t.Logf("%s", r[0].Raw)
	}
	time.Sleep(time.Second)
	if s = l.Snapshot(); s.Frame != nil {
		t.Logf("%d drawing calls", len(s.Frame.Ops))
	}
	t0 := time.Now()
	l.Close()
	<-done
	if d := time.Since(t0); d > 3*time.Second {
		t.Errorf("closing took %v", d)
	}
}
