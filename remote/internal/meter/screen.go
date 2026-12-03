package meter

import (
	"fmt"
	"image"
	"image/color"
	"strconv"
	"strings"
)

// DecodeScreen turns the reply of SCREEN? (palette + run-length pixels) into a picture.
func DecodeScreen(lines []string) (*image.RGBA, error) {
	var f []string
	for _, l := range lines {
		f = append(f, strings.Fields(l)...)
	}
	i := 0
	for i < len(f) && f[i] != "SCREEN" {
		i++
	}
	if len(f) < i+5 {
		return nil, fmt.Errorf("no screen in the reply")
	}
	w, _ := strconv.Atoi(f[i+1])
	h, _ := strconv.Atoi(f[i+2])
	n, _ := strconv.Atoi(f[i+3])
	if w <= 0 || h <= 0 || n <= 0 || n > 256 || f[i+4] != "PAL" || len(f) < i+5+n {
		return nil, fmt.Errorf("bad screen header")
	}
	pal := make([]color.RGBA, n)
	for k := range n {
		v, err := strconv.ParseUint(f[i+5+k], 16, 16)
		if err != nil {
			return nil, fmt.Errorf("bad palette")
		}
		pal[k] = color.RGBA{uint8(v >> 11 * 255 / 31), uint8((v >> 5 & 63) * 255 / 63), uint8((v & 31) * 255 / 31), 255}
	}
	img := image.NewRGBA(image.Rect(0, 0, w, h))
	px := 0
	for _, t := range f[i+5+n:] {
		if t == "END" {
			break
		}
		for k := 0; k+4 <= len(t); k += 4 {
			cnt, err1 := strconv.ParseUint(t[k:k+2], 16, 8)
			idx, err2 := strconv.ParseUint(t[k+2:k+4], 16, 8)
			if err1 != nil || err2 != nil {
				return nil, fmt.Errorf("bad pixel data")
			}
			c := color.RGBA{255, 0, 255, 255}
			if int(idx) < n {
				c = pal[idx]
			}
			for ; cnt > 0 && px < w*h; cnt-- {
				img.SetRGBA(px%w, px/w, c)
				px++
			}
		}
	}
	if px != w*h {
		return nil, fmt.Errorf("screen: %d of %d pixels", px, w*h)
	}
	return img, nil
}
