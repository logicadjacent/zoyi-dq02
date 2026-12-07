// Package meter talks to the open ZT-DQ02 firmware: serial link, remote screen protocol
// (docs/scpi.md) and readings.
package meter

import (
	"strconv"
	"strings"
)

// Screen size of the meter.
const (
	ScreenW = 320
	ScreenH = 240
	gap     = 255
)

type OpKind byte

const (
	OpClear OpKind = 'C'
	OpRect  OpKind = 'R'
	OpFrame OpKind = 'F'
	OpText  OpKind = 'T'
	OpIcon  OpKind = 'I'
	OpLine  OpKind = 'L'
	OpDisc  OpKind = 'D'
	OpTrace OpKind = 'G'
	OpBars  OpKind = 'H'
	OpClip  OpKind = 'X' // x y w h, w = 0: whole screen
	OpBits  OpKind = 'K' // x y w h scale colour, then the bits as hex (QR codes)
	OpImage OpKind = 'M' // x y id: a built-in picture (assets img_*.png)
	OpCells OpKind = 'W' // x y cw ch cols rows, then 16 colours (2 hex digits each) and one hex digit per cell (waterfall)
)

// Op is one drawing call of the meter. A holds the integer arguments in protocol order.
type Op struct {
	Kind OpKind
	A    [6]int
	Text string
	Ys   []byte   // trace/bars: y per column, 255 = gap; bits: the bitmap, MSB first; cells: index per cell
	Ramp [16]byte // cells: the palette index of each cell value
}

// Gap reports whether column i of a trace is a gap.
func (o *Op) Gap(i int) bool { return o.Ys[i] == gap }

// Frame is one complete screen.
type Frame struct{ Ops []Op }

type RGB struct{ R, G, B uint8 }

// Parser turns protocol lines into frames. Anything not starting with '@' is not its business.
type Parser struct {
	Palette []RGB
	cur     []Op
	open    bool
}

var argc = map[OpKind]int{OpClear: 1, OpRect: 5, OpFrame: 5, OpText: 4, OpIcon: 4, OpLine: 5, OpDisc: 4, OpTrace: 3, OpBars: 4,
	OpClip: 4, OpBits: 6, OpImage: 3, OpCells: 6}

// Line handles one line without its terminator. It returns a frame when one is complete and
// whether the line belonged to the screen protocol.
func (p *Parser) Line(s string) (*Frame, bool) {
	if len(s) < 2 || s[0] != '@' {
		return nil, false
	}
	kind, rest := OpKind(s[1]), strings.TrimPrefix(s[2:], " ")
	switch kind {
	case 'B':
		p.cur, p.open = make([]Op, 0, 64), true
		return nil, true
	case 'E':
		if !p.open {
			return nil, true
		}
		p.open = false
		return &Frame{Ops: p.cur}, true
	case 'P':
		var pal []RGB
		for _, f := range strings.Fields(rest) {
			v, err := strconv.ParseUint(f, 16, 16)
			if err != nil {
				return nil, true
			}
			pal = append(pal, RGB{uint8(v >> 11 * 255 / 31), uint8((v >> 5 & 63) * 255 / 63), uint8((v & 31) * 255 / 31)})
		}
		p.Palette = pal
		return nil, true
	}
	n, ok := argc[kind]
	if !ok || !p.open {
		return nil, true
	}
	op := Op{Kind: kind}
	for i := range n {
		f := rest
		if k := strings.IndexByte(rest, ' '); k >= 0 {
			f, rest = rest[:k], rest[k+1:]
		} else {
			rest = ""
		}
		v, err := strconv.Atoi(f)
		if err != nil {
			return nil, true // damaged line: skip this drawing call only
		}
		op.A[i] = v
	}
	switch kind {
	case OpText:
		op.Text = rest
	case OpCells:
		ramp, cells, ok := strings.Cut(rest, " ")
		if !ok || len(ramp) != 32 || op.A[4] < 0 || op.A[5] < 0 || len(cells) != op.A[4]*op.A[5] {
			return nil, true
		}
		for i := range op.Ramp {
			v, err := strconv.ParseUint(ramp[2*i:2*i+2], 16, 8)
			if err != nil {
				return nil, true
			}
			op.Ramp[i] = byte(v)
		}
		op.Ys = make([]byte, len(cells))
		for i := range op.Ys {
			v, err := strconv.ParseUint(cells[i:i+1], 16, 8)
			if err != nil {
				return nil, true
			}
			op.Ys[i] = byte(v)
		}
	case OpTrace, OpBars, OpBits:
		if len(rest)%2 != 0 {
			return nil, true
		}
		op.Ys = make([]byte, len(rest)/2)
		for i := range op.Ys {
			v, err := strconv.ParseUint(rest[2*i:2*i+2], 16, 8)
			if err != nil {
				return nil, true
			}
			op.Ys[i] = byte(v)
		}
	}
	p.cur = append(p.cur, op)
	return nil, true
}
