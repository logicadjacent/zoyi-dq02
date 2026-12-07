// Package render draws with OpenGL 2.1 / GLSL 1.20, like scope-adjacent: every primitive goes
// into one vertex batch, drawn with a single call per clip region.
package render

import (
	"fmt"
	"image"
	"image/png"
	"math"
	"os"
	"unsafe"

	"github.com/go-gl/gl/v2.1/gl"

	"zoyi-dq02/internal/meter"
)

type vertex struct {
	x, y, u, v float32
	c          uint32
}

const (
	vertexSize     = 20
	maxBatchVertex = 1 << 17
)

type Color uint32

func RGBA(r, g, b, a uint8) Color {
	return Color(uint32(r) | uint32(g)<<8 | uint32(b)<<16 | uint32(a)<<24)
}

type Renderer struct {
	prog  *program
	atlas *Atlas
	vbo   uint32
	verts []vertex
	W, H  int
	// UI is the size factor of the application's own controls.
	UI float32
}

func New() (*Renderer, error) {
	prog, err := compileProgram()
	if err != nil {
		return nil, fmt.Errorf("shader: %w", err)
	}
	r := &Renderer{prog: prog, verts: make([]vertex, 0, 1<<14), UI: 1}
	gl.GenBuffers(1, &r.vbo)
	gl.Enable(gl.BLEND)
	gl.BlendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA)
	gl.Disable(gl.DEPTH_TEST)
	gl.Disable(gl.CULL_FACE)
	return r, nil
}

func (r *Renderer) Resize(w, h int) { r.W, r.H = w, h }

// SetScale rebakes the atlas when the meter screen changes size.
func (r *Renderer) SetScale(s float32) error {
	if r.atlas != nil && r.atlas.Scale == s {
		return nil
	}
	a, err := BakeAtlas(s, r.UI)
	if err != nil {
		return err
	}
	if r.atlas != nil {
		r.atlas.Cleanup()
	}
	r.atlas = a
	return nil
}

func (r *Renderer) Destroy() {
	if r.atlas != nil {
		r.atlas.Cleanup()
	}
	gl.DeleteBuffers(1, &r.vbo)
	gl.DeleteProgram(r.prog.id)
}

func (r *Renderer) Begin() {
	gl.Viewport(0, 0, int32(r.W), int32(r.H))
	gl.Disable(gl.SCISSOR_TEST)
	gl.ClearColor(0.11, 0.11, 0.14, 1)
	gl.Clear(gl.COLOR_BUFFER_BIT)
	gl.UseProgram(r.prog.id)
	gl.Uniform2f(r.prog.uScale, 2/float32(r.W), 2/float32(r.H))
	gl.Uniform1i(r.prog.uTexture, 0)
	gl.ActiveTexture(gl.TEXTURE0)
	gl.BindTexture(gl.TEXTURE_2D, r.atlas.Texture)
	gl.BindBuffer(gl.ARRAY_BUFFER, r.vbo)
	gl.EnableVertexAttribArray(attrPosition)
	gl.EnableVertexAttribArray(attrUV)
	gl.EnableVertexAttribArray(attrColor)
	r.verts = r.verts[:0]
}

func (r *Renderer) flush() {
	n := len(r.verts)
	if n == 0 {
		return
	}
	gl.BufferData(gl.ARRAY_BUFFER, n*vertexSize, unsafe.Pointer(&r.verts[0]), gl.STREAM_DRAW)
	gl.VertexAttribPointerWithOffset(attrPosition, 2, gl.FLOAT, false, vertexSize, 0)
	gl.VertexAttribPointerWithOffset(attrUV, 2, gl.FLOAT, false, vertexSize, 8)
	gl.VertexAttribPointerWithOffset(attrColor, 4, gl.UNSIGNED_BYTE, true, vertexSize, 16)
	gl.DrawArrays(gl.TRIANGLES, 0, int32(n))
	r.verts = r.verts[:0]
}

// Clip restricts drawing to a rectangle until the next Clip; w = 0 lifts it.
func (r *Renderer) Clip(x, y, w, h float32) {
	r.flush()
	if w <= 0 {
		gl.Disable(gl.SCISSOR_TEST)
		return
	}
	gl.Enable(gl.SCISSOR_TEST)
	gl.Scissor(int32(x), int32(float32(r.H)-y-h), int32(w), int32(h))
}

func (r *Renderer) End() {
	r.flush()
	gl.DisableVertexAttribArray(attrPosition)
	gl.DisableVertexAttribArray(attrUV)
	gl.DisableVertexAttribArray(attrColor)
	gl.BindBuffer(gl.ARRAY_BUFFER, 0)
}

func (r *Renderer) quad(x0, y0, x1, y1, u0, v0, u1, v1 float32, c Color) {
	if len(r.verts)+6 > maxBatchVertex {
		r.flush()
	}
	k := uint32(c)
	r.verts = append(r.verts,
		vertex{x0, y0, u0, v0, k}, vertex{x1, y0, u1, v0, k}, vertex{x1, y1, u1, v1, k},
		vertex{x0, y0, u0, v0, k}, vertex{x1, y1, u1, v1, k}, vertex{x0, y1, u0, v1, k})
}

func (r *Renderer) Fill(x, y, w, h float32, c Color) {
	u, v := r.atlas.whiteU, r.atlas.whiteV
	r.quad(x, y, x+w, y+h, u, v, u, v, c)
}

func (r *Renderer) Border(x, y, w, h, lw float32, c Color) {
	r.Fill(x, y, w, lw, c)
	r.Fill(x, y+h-lw, w, lw, c)
	r.Fill(x, y+lw, lw, h-2*lw, c)
	r.Fill(x+w-lw, y+lw, lw, h-2*lw, c)
}

func (r *Renderer) Line(x0, y0, x1, y1, lw float32, c Color) {
	dx, dy := x1-x0, y1-y0
	l := float32(math.Hypot(float64(dx), float64(dy)))
	if l < 1e-6 {
		r.Fill(x0-lw/2, y0-lw/2, lw, lw, c)
		return
	}
	nx, ny := -dy/l*lw/2, dx/l*lw/2
	u, v, k := r.atlas.whiteU, r.atlas.whiteV, uint32(c)
	if len(r.verts)+6 > maxBatchVertex {
		r.flush()
	}
	a, b := vertex{x0 + nx, y0 + ny, u, v, k}, vertex{x1 + nx, y1 + ny, u, v, k}
	d, e := vertex{x0 - nx, y0 - ny, u, v, k}, vertex{x1 - nx, y1 - ny, u, v, k}
	r.verts = append(r.verts, a, b, e, a, e, d)
}

func (r *Renderer) Disc(x, y, rad float32, c Color) {
	u, v, k := r.atlas.whiteU, r.atlas.whiteV, uint32(c)
	const n = 20
	if len(r.verts)+3*n > maxBatchVertex {
		r.flush()
	}
	for i := range n {
		a0, a1 := 2*math.Pi*float64(i)/n, 2*math.Pi*float64(i+1)/n
		r.verts = append(r.verts, vertex{x, y, u, v, k},
			vertex{x + rad*float32(math.Cos(a0)), y + rad*float32(math.Sin(a0)), u, v, k},
			vertex{x + rad*float32(math.Cos(a1)), y + rad*float32(math.Sin(a1)), u, v, k})
	}
}

// Text draws with the top of the cell at y; returns the end of the line.
func (r *Renderer) Text(x, y float32, s string, fi int, c Color) float32 {
	f := r.atlas.Fonts[fi]
	base := y + f.base
	for _, ch := range s {
		g, ok := f.glyphs[ch]
		if !ok {
			g = f.glyphs['?']
		}
		if g.x1 > g.x0 {
			// whole pixels keep unhinted glyphs sharp
			gx, gy := float32(math.Round(float64(x+g.x0))), float32(math.Round(float64(base+g.y0)))
			r.quad(gx, gy, gx+g.x1-g.x0, gy+g.y1-g.y0, g.u0, g.v0, g.u1, g.v1, c)
		}
		x += g.advance
	}
	return x
}

func (r *Renderer) TextWidth(s string, fi int) float32 {
	var w float32
	for _, ch := range s {
		w += r.atlas.Fonts[fi].glyphs[ch].advance
	}
	return w
}

// MeterScreen replays one frame of the meter at (x, y) with s pixels per meter pixel.
func (r *Renderer) MeterScreen(fr *meter.Frame, pal []meter.RGB, x, y, s float32) {
	col := func(i int) Color {
		if i < 0 || i >= len(pal) {
			return RGBA(255, 0, 255, 255)
		}
		p := pal[i]
		return RGBA(p.R, p.G, p.B, 255)
	}
	X := func(v int) float32 { return x + float32(v)*s }
	Y := func(v int) float32 { return y + float32(v)*s }
	r.Clip(x, y, meter.ScreenW*s, meter.ScreenH*s)
	for i := range fr.Ops {
		o := &fr.Ops[i]
		a := o.A
		switch o.Kind {
		case meter.OpClear:
			r.Fill(x, y, meter.ScreenW*s, meter.ScreenH*s, col(a[0]))
		case meter.OpRect:
			r.Fill(X(a[0]), Y(a[1]), float32(a[2])*s, float32(a[3])*s, col(a[4]))
		case meter.OpFrame:
			r.Border(X(a[0]), Y(a[1]), float32(a[2])*s, float32(a[3])*s, s, col(a[4]))
		case meter.OpText:
			if a[2] >= 0 && a[2] <= FBig {
				r.Text(X(a[0]), Y(a[1]), o.Text, a[2], col(a[3]))
			}
		case meter.OpIcon:
			if a[2] >= 0 && a[2] < len(r.atlas.icons) {
				g, n := r.atlas.icons[a[2]], float32(int(28*s+0.5))
				gx, gy := float32(math.Round(float64(X(a[0])))), float32(math.Round(float64(Y(a[1]))))
				r.quad(gx, gy, gx+n, gy+n, g.u0, g.v0, g.u1, g.v1, col(a[3]))
			}
		case meter.OpLine:
			r.Line(X(a[0])+s/2, Y(a[1])+s/2, X(a[2])+s/2, Y(a[3])+s/2, 1.2*s, col(a[4]))
		case meter.OpDisc:
			r.Disc(X(a[0])+s/2, Y(a[1])+s/2, (float32(a[2])+0.5)*s, col(a[3]))
		case meter.OpTrace:
			lw := 1.2 * s
			if a[2] != 0 {
				lw = 1.8 * s
			}
			c := col(a[1])
			for k := range o.Ys {
				if o.Gap(k) {
					continue
				}
				x1, y1 := X(a[0]+k)+s/2, Y(int(o.Ys[k]))+s/2
				if k > 0 && !o.Gap(k-1) {
					r.Line(x1-s, Y(int(o.Ys[k-1]))+s/2, x1, y1, lw, c)
				} else {
					r.Fill(x1-lw/2, y1-lw/2, lw, lw, c)
				}
			}
		case meter.OpClip:
			if a[2] <= 0 || a[3] <= 0 {
				r.Clip(x, y, meter.ScreenW*s, meter.ScreenH*s)
			} else {
				r.Clip(X(a[0]), Y(a[1]), float32(a[2])*s, float32(a[3])*s)
			}
		case meter.OpImage:
			if a[2] >= 0 && a[2] < len(r.atlas.images) && r.atlas.images[a[2]].ok {
				g, n := r.atlas.images[a[2]], float32(int(56*s+0.5))
				gx, gy := float32(math.Round(float64(X(a[0])))), float32(math.Round(float64(Y(a[1]))))
				r.quad(gx, gy, gx+n, gy+n, g.u0, g.v0, g.u1, g.v1, RGBA(255, 255, 255, 255))
			}
		case meter.OpCells:
			cw, ch, cols := float32(a[2])*s, float32(a[3])*s, a[4]
			for row := range a[5] {
				for k := 0; k < cols; { // a run of one colour is one rectangle
					c := o.Ramp[o.Ys[row*cols+k]&15]
					e := k + 1
					for e < cols && o.Ramp[o.Ys[row*cols+e]&15] == c {
						e++
					}
					r.Fill(X(a[0])+float32(k)*cw, Y(a[1])+float32(row)*ch, float32(e-k)*cw, ch, col(int(c)))
					k = e
				}
			}
		case meter.OpBits:
			w, h, sc, c := a[2], a[3], float32(a[4]), col(a[5])
			for row := range h {
				for k := 0; k < w; {
					i := row*w + k
					if i/8 >= len(o.Ys) || o.Ys[i/8]&(0x80>>(i%8)) == 0 {
						k++
						continue
					}
					e := k // a run of set bits is one rectangle
					for e < w && (row*w+e)/8 < len(o.Ys) && o.Ys[(row*w+e)/8]&(0x80>>((row*w+e)%8)) != 0 {
						e++
					}
					r.Fill(X(a[0])+float32(k)*sc*s, Y(a[1])+float32(row)*sc*s, float32(e-k)*sc*s, sc*s, c)
					k = e
				}
			}
		case meter.OpBars:
			for k, v := range o.Ys {
				r.Fill(X(a[0]+k), Y(int(v)), s, float32(a[1]-int(v)+1)*s, col(a[2]))
				r.Fill(X(a[0]+k), Y(int(v)), s, s, col(a[3]))
			}
		}
	}
	r.Clip(0, 0, 0, 0)
}

// SaveScreenshot writes the back buffer to a PNG; call it before SwapBuffers.
func (r *Renderer) SaveScreenshot(path string) error {
	img := image.NewRGBA(image.Rect(0, 0, r.W, r.H))
	gl.PixelStorei(gl.PACK_ALIGNMENT, 1)
	gl.ReadPixels(0, 0, int32(r.W), int32(r.H), gl.RGBA, gl.UNSIGNED_BYTE, gl.Ptr(img.Pix))
	tmp := make([]byte, img.Stride)
	for y := range r.H / 2 {
		a, b := img.Pix[y*img.Stride:(y+1)*img.Stride], img.Pix[(r.H-1-y)*img.Stride:(r.H-y)*img.Stride]
		copy(tmp, a)
		copy(a, b)
		copy(b, tmp)
	}
	for i := 3; i < len(img.Pix); i += 4 {
		img.Pix[i] = 255
	}
	f, err := os.Create(path)
	if err != nil {
		return err
	}
	if err := png.Encode(f, img); err != nil {
		f.Close()
		return err
	}
	return f.Close()
}
