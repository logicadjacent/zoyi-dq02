package ui

import (
	"os"
	"strings"
	"testing"
	"time"

	"zoyi-dq02/internal/meter"
)

const line = "0.512697,-0.00168643,R,R,P,AUTO,SER,QUICK,AUTO,1000,600,0,0,R,0.512671,5.0,0"

func rd(t *testing.T, s string) meter.Reading {
	r, ok := meter.ParseReading(s, time.Unix(0, 0).UTC())
	if !ok {
		t.Fatal(s)
	}
	return r
}

func TestRecorder(t *testing.T) {
	var r Recorder
	if !r.Add(rd(t, "RECORD,1,5,"+line)) || len(r.Rows) != 1 {
		t.Error("record")
	}
	now := time.Now()
	if r.Due(now) {
		t.Error("auto is off")
	}
	r.Every = time.Second
	r.StepInterval(-1) // 0.5 s
	r.Toggle()
	if !r.Due(now) || r.Due(now.Add(600*time.Millisecond)) {
		t.Error("one request at a time")
	}
	r.Done()
	if r.Due(now.Add(100*time.Millisecond)) || !r.Due(now.Add(600*time.Millisecond)) {
		t.Error("interval")
	}
	r.Done()
	if r.IntervalText() != "every 500ms" {
		t.Error(r.IntervalText())
	}
	if r.Add(rd(t, line)) || len(r.Rows) != 2 {
		t.Error("auto reading")
	}
	r.Add(rd(t, "RECORD,2,9,9.9E37,9.9E37,C,C,R,AUTO,SER,QUICK,AUTO,1000,600,0,0,C,0,5.0,0"))
	dir := t.TempDir()
	if err := r.Save(dir, now); err != nil {
		t.Fatal(err)
	}
	b, _ := os.ReadFile(r.Saved)
	l := strings.Split(strings.TrimSpace(string(b)), "\n")
	if len(l) != 4 || !strings.Contains(l[1], ",record,R,R,0.512697,Ω,P,-0.00168643,°,SER,1000,600,0,QUICK,AUTO") || !strings.Contains(l[2], ",auto,") || !strings.Contains(l[3], ",C,,F,R,,Ω,") {
		t.Errorf("csv:\n%s", b)
	}
	if err := r.Save(dir, now); err == nil {
		t.Error("an existing file must not be overwritten")
	}
}
