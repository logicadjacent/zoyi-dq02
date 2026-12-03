package render

import (
	"bytes"
	"image"
	"image/draw"
	_ "image/png"

	"github.com/go-gl/gl/v2.1/gl"
	xdraw "golang.org/x/image/draw"
	"golang.org/x/image/font"
	"golang.org/x/image/font/opentype"
	"golang.org/x/image/font/sfnt"
	"golang.org/x/image/math/fixed"

	"zoyi-dq02/internal/assets"
)

type glyph struct {
	ok             bool
	x0, y0, x1, y1 float32
	u0, v0, u1, v1 float32
	advance        float32
}

// Font is one baked size. base is the offset from a cell's top to the baseline.
type Font struct {
	glyphs map[rune]glyph
	base   float32
}

// Meter fonts (same sizes as tools/gen_font.py), then the application's own.
const (
	F8 = iota
	F12
	F16
	FBig
	FUI
	fontCount
)

type fontSpec struct {
	bold  bool
	size  float64 // points at scale 1
	cellH float64
	adv   float64 // fixed advance, 0 = proportional
	big   bool    // digits only, centred on their own height
}

var specs = [fontCount]fontSpec{
	{size: 13, cellH: 16, adv: 8}, {size: 20, cellH: 24, adv: 12}, {size: 27, cellH: 32, adv: 16},
	{bold: true, size: 52, cellH: 52, big: true}, {size: 13, cellH: 16, adv: 8},
}

const (
	extra    = "ΩµθΔ°±∞▲▼×"
	bigChars = " +-.0123456789:OL"
	iconCols = 8
	iconSrc  = 56
)

// Atlas is one RGBA texture: white block, all fonts and the icons (white, coverage in alpha)
// and the colour pictures, at the current scale.
type Atlas struct {
	Texture        uint32
	Fonts          [fontCount]*Font
	whiteU, whiteV float32
	icons          []glyph
	images         []glyph
	Scale          float32
}

// BakeAtlas renders everything for a meter scale (pixels per meter pixel) and the UI scale.
func BakeAtlas(scale, uiScale float32) (*Atlas, error) {
	mono, err := opentype.Parse(assets.MonoTTF)
	if err != nil {
		return nil, err
	}
	bold, err := opentype.Parse(assets.BoldTTF)
	if err != nil {
		return nil, err
	}
	for size := 512; ; size *= 2 {
		img := image.NewNRGBA(image.Rect(0, 0, size, size))
		draw.Draw(img, image.Rect(0, 0, 4, 4), image.White, image.Point{}, draw.Src)
		a := &Atlas{whiteU: 2 / float32(size), whiteV: 2 / float32(size), Scale: scale}
		pk := &packer{img: img, size: size, x: 6, rowH: 4}
		ok := true
		for i, sp := range specs {
			s := float64(scale)
			if i == FUI {
				s = float64(uiScale)
			}
			src := mono
			if sp.bold {
				src = bold
			}
			if a.Fonts[i], ok = bakeFont(pk, src, bold, sp, s); !ok {
				break
			}
		}
		if ok {
			ok = a.bakeIcons(pk, scale)
		}
		if ok {
			ok = a.bakeImages(pk, scale)
		}
		if !ok && size < 4096 {
			continue // too small: next power of two
		}
		gl.GenTextures(1, &a.Texture)
		gl.BindTexture(gl.TEXTURE_2D, a.Texture)
		gl.PixelStorei(gl.UNPACK_ALIGNMENT, 1)
		gl.TexImage2D(gl.TEXTURE_2D, 0, gl.RGBA, int32(size), int32(size), 0, gl.RGBA, gl.UNSIGNED_BYTE, gl.Ptr(img.Pix))
		gl.TexParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR)
		gl.TexParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR)
		gl.TexParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE)
		gl.TexParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE)
		return a, nil
	}
}

type packer struct {
	img        *image.NRGBA
	size, x, y int
	rowH       int
}

func (p *packer) place(w, h int) (int, int, bool) {
	if p.x+w >= p.size {
		p.x, p.y, p.rowH = 0, p.y+p.rowH+1, 0
	}
	if w >= p.size || p.y+h >= p.size {
		return 0, 0, false
	}
	x, y := p.x, p.y
	p.x += w + 1
	p.rowH = max(p.rowH, h)
	return x, y, true
}

func (p *packer) uv(g *glyph, x, y, w, h int) {
	s := float32(p.size)
	g.u0, g.v0, g.u1, g.v1 = float32(x)/s, float32(y)/s, float32(x+w)/s, float32(y+h)/s
}

// alt supplies the glyphs src lacks (Droid Sans Mono has no ▲▼; the firmware takes them from DejaVu too).
func bakeFont(p *packer, src, alt *opentype.Font, sp fontSpec, scale float64) (*Font, bool) {
	opt := &opentype.FaceOptions{Size: sp.size * scale, DPI: 72, Hinting: font.HintingNone}
	face, err := opentype.NewFace(src, opt)
	if err != nil {
		return nil, false
	}
	defer face.Close()
	altFace, err := opentype.NewFace(alt, opt)
	if err != nil {
		return nil, false
	}
	defer altFace.Close()
	var sb sfnt.Buffer
	f := &Font{glyphs: map[rune]glyph{}}
	m := face.Metrics()
	asc, desc := float64(m.Ascent)/64, float64(m.Descent)/64
	cell := sp.cellH * scale
	f.base = float32((cell-asc-desc)/2 + asc)
	chars := []rune(extra)
	for c := rune(32); c < 127; c++ {
		chars = append(chars, c)
	}
	if sp.big {
		chars = []rune(bigChars)
		b, _, _ := face.GlyphBounds('8')
		capH := float64(b.Max.Y-b.Min.Y) / 64
		f.base = float32((cell+capH)/2 - float64(b.Max.Y)/64)
	}
	for _, ch := range chars {
		fc := face
		if gi, err := src.GlyphIndex(&sb, ch); err == nil && gi == 0 {
			fc = altFace
		}
		dr, mask, maskp, adv, ok := fc.Glyph(fixed.Point26_6{}, ch)
		if !ok {
			continue
		}
		g := glyph{ok: true, advance: float32(adv) / 64}
		var dx float32
		if sp.adv > 0 { // centre in the meter's fixed cell
			cellW := float32(sp.adv * scale)
			dx = (cellW - g.advance) / 2
			g.advance = cellW
		} else {
			// the firmware rounds advances to whole meter pixels, '-' gets a little air
			w := float32(int(float64(adv)/64/scale + 0.5))
			if ch == '-' {
				w = float32(int(float64(adv)/64/scale)) + 2
			}
			dx = (w*float32(scale) - g.advance) / 2
			g.advance = w * float32(scale)
		}
		if w, h := dr.Dx(), dr.Dy(); w > 0 && h > 0 {
			x, y, ok := p.place(w, h)
			if !ok {
				return nil, false
			}
			p.coverage(x, y, w, h, mask, maskp)
			g.x0, g.y0 = float32(dr.Min.X)+dx, float32(dr.Min.Y)
			g.x1, g.y1 = g.x0+float32(w), g.y0+float32(h)
			p.uv(&g, x, y, w, h)
		}
		f.glyphs[ch] = g
	}
	return f, true
}

func (a *Atlas) bakeIcons(p *packer, scale float32) bool {
	src, _, err := image.Decode(bytes.NewReader(assets.IconsPNG))
	if err != nil {
		return true // no icons, everything else still works
	}
	n := int(28*scale + 0.5)
	rows := src.Bounds().Dy() / iconSrc
	for k := range rows * iconCols {
		x, y, ok := p.place(n, n)
		if !ok {
			return false
		}
		cell := image.NewGray(image.Rect(0, 0, n, n))
		sx, sy := k%iconCols*iconSrc, k/iconCols*iconSrc
		xdraw.CatmullRom.Scale(cell, cell.Bounds(), src, image.Rect(sx, sy, sx+iconSrc, sy+iconSrc), draw.Src, nil)
		p.coverage(x, y, n, n, cell, image.Point{})
		g := glyph{ok: true}
		p.uv(&g, x, y, n, n)
		a.icons = append(a.icons, g)
	}
	return true
}

// coverage puts white with the mask's coverage as alpha (glyphs, icons).
func (p *packer) coverage(x, y, w, h int, mask image.Image, mp image.Point) {
	for yy := range h {
		for xx := range w {
			_, _, _, a := mask.At(mp.X+xx, mp.Y+yy).RGBA()
			if g, ok := mask.(*image.Gray); ok {
				a = uint32(g.GrayAt(mp.X+xx, mp.Y+yy).Y) * 0x101
			}
			o := (y+yy)*p.img.Stride + (x+xx)*4
			p.img.Pix[o], p.img.Pix[o+1], p.img.Pix[o+2], p.img.Pix[o+3] = 255, 255, 255, uint8(a>>8)
		}
	}
}

// bakeImages: the colour pictures (About screen), 56 meter pixels square.
func (a *Atlas) bakeImages(p *packer, scale float32) bool {
	n := int(56*scale + 0.5)
	for _, b := range assets.Images {
		src, _, err := image.Decode(bytes.NewReader(b))
		if err != nil {
			a.images = append(a.images, glyph{})
			continue
		}
		x, y, ok := p.place(n, n)
		if !ok {
			return false
		}
		cell := image.NewNRGBA(image.Rect(0, 0, n, n))
		xdraw.CatmullRom.Scale(cell, cell.Bounds(), src, src.Bounds(), draw.Src, nil)
		for yy := range n {
			copy(p.img.Pix[(y+yy)*p.img.Stride+x*4:], cell.Pix[yy*cell.Stride:yy*cell.Stride+n*4])
		}
		g := glyph{ok: true}
		p.uv(&g, x, y, n, n)
		a.images = append(a.images, g)
	}
	return true
}

func (a *Atlas) Cleanup() { gl.DeleteTextures(1, &a.Texture) }
