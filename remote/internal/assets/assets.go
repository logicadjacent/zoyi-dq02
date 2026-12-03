// Package assets embeds the fonts and icons, so the program needs no files at run time.
package assets

import _ "embed"

// MonoTTF is Droid Sans Mono (Apache-2.0), BoldTTF DejaVu Sans Bold (Bitstream Vera licence):
// the same fonts the firmware bitmaps are rendered from.

//go:embed DroidSansMono.ttf
var MonoTTF []byte

//go:embed DejaVuSans-Bold.ttf
var BoldTTF []byte

// IconsPNG is an 8-column atlas of 56x56 greyscale icons (tools/gen_icons.py).
//
//go:embed icons.png
var IconsPNG []byte

// Images are the colour pictures in the order of the firmware's gen/images.h (tools/gen_images.py).
var Images = [][]byte{imgLogicAdjacent, imgClaude}

//go:embed img_logicadjacent.png
var imgLogicAdjacent []byte

//go:embed img_claude.png
var imgClaude []byte
