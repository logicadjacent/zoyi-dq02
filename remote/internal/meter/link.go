package meter

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"sync/atomic"
	"time"
)

// Link owns the connection: it finds the meter, reconnects when it disappears, keeps the
// remote screen alive and hands out frames and readings.
type Link struct {
	Wake   func()       // called from the reader when something new is available
	Mirror bool         // keep the remote screen running (the GUI); the command line does not need it
	OnLine func(string) // every line that is not part of the screen protocol (logging, tests)

	mu      sync.Mutex
	port    io.ReadWriteCloser
	path    string // fixed device, or "" to search
	status  string
	ident   string
	frame   *Frame
	palette []RGB
	fresh   bool
	reads   []Reading
	lines   chan string
	stop    chan struct{}
	qmu     sync.Mutex // one query at a time
	pend    *pending
	tok     atomic.Uint32
	conn    chan struct{} // closed when connected (replaced on disconnect)
}

type pending struct {
	cmd   string
	tok   string
	lines []string
	done  chan struct{}
}

func NewLink(path string) *Link {
	return &Link{path: path, status: "searching...", lines: make(chan string, 64), stop: make(chan struct{}), Mirror: true, conn: make(chan struct{})}
}

// Path is the device in use, or the one asked for.
func (l *Link) Path() string {
	l.mu.Lock()
	defer l.mu.Unlock()
	return l.path
}

// SetPath switches to another device ("" = search); the current connection is dropped.
func (l *Link) SetPath(p string) {
	l.mu.Lock()
	l.path = p
	port := l.port
	l.mu.Unlock()
	if port != nil {
		port.Close()
	}
}

// Find looks for the meter's USB id (2E3C:5740) among the ACM devices.
func Find(sysClass, dev string) string {
	ttys, _ := filepath.Glob(filepath.Join(sysClass, "ttyACM*"))
	for _, t := range ttys {
		// "device" is a symlink to the USB interface; its real parent is the USB device
		d, err := filepath.EvalSymlinks(filepath.Join(t, "device"))
		if err != nil {
			continue
		}
		d = filepath.Dir(d)
		v, _ := os.ReadFile(filepath.Join(d, "idVendor"))
		p, _ := os.ReadFile(filepath.Join(d, "idProduct"))
		if strings.TrimSpace(string(v)) == "2e3c" && strings.TrimSpace(string(p)) == "5740" {
			return filepath.Join(dev, filepath.Base(t))
		}
	}
	return ""
}

func (l *Link) setStatus(s string) {
	l.mu.Lock()
	changed := l.status != s
	l.status = s
	l.mu.Unlock()
	if changed {
		l.wake()
	}
}

func (l *Link) wake() {
	if l.Wake != nil {
		l.Wake()
	}
}

// Run connects and reconnects until Close.
func (l *Link) Run() {
	for {
		select {
		case <-l.stop:
			return
		default:
		}
		path := l.Path()
		if path == "" {
			path = FindMeter()
		}
		if path == "" {
			l.setStatus("meter not found")
		} else if port, err := openSerial(path); err != nil {
			l.setStatus(err.Error())
		} else {
			l.setStatus("connected to " + path)
			l.serve(port)
			l.setStatus("disconnected")
		}
		select {
		case <-l.stop:
			return
		case <-time.After(time.Second):
		}
	}
}

// serve handles one connection until it breaks.
func (l *Link) serve(port io.ReadWriteCloser) {
	l.mu.Lock()
	l.port = port
	conn := l.conn
	l.mu.Unlock()
	done := make(chan struct{})
	go func() {
		defer close(done)
		l.read(port)
	}()
	hello := "\r\nSTREAM OFF\r\n*IDN?\r\n"
	if l.Mirror {
		hello += "MIRROR ON\r\n"
	} else {
		hello += "MIRROR OFF\r\n"
	}
	fmt.Fprint(port, hello)
	close(conn)
	keep := time.NewTicker(1500 * time.Millisecond)
	defer keep.Stop()
	for run := true; run; {
		select {
		case <-done:
			run = false
		case <-l.stop:
			fmt.Fprint(port, "MIRROR OFF\r\n")
			run = false
		case s := <-l.lines:
			if _, err := io.WriteString(port, s+"\r\n"); err != nil {
				run = false
			}
		case <-keep.C:
			if !l.Mirror {
				continue
			}
			if _, err := io.WriteString(port, "MIRROR ON\r\n"); err != nil {
				run = false
			}
		}
	}
	port.Close()
	<-done
	l.mu.Lock()
	l.port, l.frame, l.ident, l.fresh = nil, nil, "", true
	l.conn = make(chan struct{})
	if l.pend != nil {
		close(l.pend.done)
		l.pend = nil
	}
	l.mu.Unlock()
}

// Feed processes a stream of lines (the serial port, or a saved capture).
func (l *Link) Feed(r io.Reader) {
	var p Parser
	sc := bufio.NewScanner(r)
	sc.Buffer(make([]byte, 64<<10), 1<<20)
	for sc.Scan() {
		line := strings.TrimRight(sc.Text(), "\r")
		f, mine := p.Line(line)
		if !mine && line != "" {
			if l.OnLine != nil {
				l.OnLine(line)
			}
			if l.reply(line) {
				continue
			}
		}
		switch {
		case f != nil:
			l.mu.Lock()
			l.frame, l.palette, l.fresh = f, p.Palette, true
			l.mu.Unlock()
			l.wake()
		case mine || line == "":
		case strings.Contains(line, ",ZT-DQ02,"):
			l.mu.Lock()
			l.ident, l.fresh = line, true
			l.mu.Unlock()
		default:
			if rd, ok := ParseReading(line, time.Now()); ok {
				l.mu.Lock()
				l.reads = append(l.reads, rd)
				l.mu.Unlock()
				l.wake()
			}
		}
	}
}

func (l *Link) read(port io.Reader) { l.Feed(port) }

// reply hands a line to a waiting Query; RECORD lines are never a reply.
func (l *Link) reply(line string) bool {
	if strings.HasPrefix(line, "RECORD,") {
		return false
	}
	l.mu.Lock()
	defer l.mu.Unlock()
	p := l.pend
	if p == nil {
		return false
	}
	if line == "SYNC "+p.tok {
		close(p.done)
		l.pend = nil
		return true
	}
	if strings.Contains(line, ",ZT-DQ02,") {
		l.ident = line
		if !strings.HasPrefix(strings.ToUpper(p.cmd), "*IDN") {
			return true // the answer to the hello sent on connecting
		}
	}
	p.lines = append(p.lines, line)
	return true
}

var ErrNotConnected = errors.New("meter not connected")

// WaitConnected waits up to d for a connection.
func (l *Link) WaitConnected(d time.Duration) error {
	l.mu.Lock()
	c := l.conn
	l.mu.Unlock()
	select {
	case <-c:
		return nil
	case <-time.After(d):
		return ErrNotConnected
	}
}

// Query sends a command and returns its reply lines (none for a setting). The meter answers
// in order, so a SYNC marker after the command ends the reply.
func (l *Link) Query(cmd string, timeout time.Duration) ([]string, error) {
	l.qmu.Lock()
	defer l.qmu.Unlock()
	l.mu.Lock()
	if l.port == nil {
		l.mu.Unlock()
		return nil, ErrNotConnected
	}
	p := &pending{cmd: cmd, tok: fmt.Sprintf("q%d", l.tok.Add(1)), done: make(chan struct{})}
	l.pend = p
	l.mu.Unlock()
	select {
	case l.lines <- cmd + "\r\nSYNC " + p.tok:
	case <-time.After(timeout):
	}
	select {
	case <-p.done:
	case <-time.After(timeout):
		l.mu.Lock()
		if l.pend == p {
			l.pend = nil
		}
		l.mu.Unlock()
		return p.lines, fmt.Errorf("%s: no answer within %v", cmd, timeout)
	}
	l.mu.Lock()
	defer l.mu.Unlock()
	if l.port == nil {
		return p.lines, ErrNotConnected
	}
	return p.lines, nil
}

// Send queues a command; it is dropped while disconnected.
func (l *Link) Send(cmd string) {
	l.mu.Lock()
	ok := l.port != nil
	l.mu.Unlock()
	if !ok {
		return
	}
	select {
	case l.lines <- cmd:
	default:
	}
}

// Key presses a front-panel key.
func (l *Link) Key(name string, long bool) {
	if long {
		l.Send("KEY " + name + " LONG")
	} else {
		l.Send("KEY " + name)
	}
}

type Snapshot struct {
	Frame     *Frame
	Palette   []RGB
	Status    string
	Ident     string
	Connected bool
}

func (l *Link) Snapshot() Snapshot {
	l.mu.Lock()
	defer l.mu.Unlock()
	l.fresh = false
	return Snapshot{l.frame, l.palette, l.status, l.ident, l.port != nil}
}

// Fresh reports whether a new frame arrived since the last Snapshot.
func (l *Link) Fresh() bool {
	l.mu.Lock()
	defer l.mu.Unlock()
	return l.fresh
}

// Readings returns and clears the readings received so far.
func (l *Link) Readings() []Reading {
	l.mu.Lock()
	defer l.mu.Unlock()
	r := l.reads
	l.reads = nil
	return r
}

func (l *Link) Close() { close(l.stop) }
