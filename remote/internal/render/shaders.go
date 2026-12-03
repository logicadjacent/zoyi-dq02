package render

import (
	"fmt"

	"github.com/go-gl/gl/v2.1/gl"
)

// One program draws everything: per-vertex colour times the atlas texel (glyphs and icons
// are white with coverage in alpha, flat shapes use the white block, pictures their colours).
const vertSrc = `#version 120
attribute vec2 a_position;
attribute vec2 a_uv;
attribute vec4 a_color;
uniform vec2 u_scale;
varying vec2 v_uv;
varying vec4 v_color;
void main(){
	vec2 p = a_position * u_scale - vec2(1.0, 1.0);
	gl_Position = vec4(p.x, -p.y, 0.0, 1.0);
	v_uv = a_uv;
	v_color = a_color;
}` + "\x00"

const fragSrc = `#version 120
uniform sampler2D u_texture;
varying vec2 v_uv;
varying vec4 v_color;
void main(){
	gl_FragColor = v_color * texture2D(u_texture, v_uv);
}` + "\x00"

const (
	attrPosition = 0
	attrUV       = 1
	attrColor    = 2
)

type program struct {
	id       uint32
	uScale   int32
	uTexture int32
}

func compileProgram() (*program, error) {
	vs, err := compileShader(gl.VERTEX_SHADER, vertSrc)
	if err != nil {
		return nil, fmt.Errorf("vertex shader: %w", err)
	}
	fs, err := compileShader(gl.FRAGMENT_SHADER, fragSrc)
	if err != nil {
		return nil, fmt.Errorf("fragment shader: %w", err)
	}
	id := gl.CreateProgram()
	gl.AttachShader(id, vs)
	gl.AttachShader(id, fs)
	gl.BindAttribLocation(id, attrPosition, gl.Str("a_position\x00"))
	gl.BindAttribLocation(id, attrUV, gl.Str("a_uv\x00"))
	gl.BindAttribLocation(id, attrColor, gl.Str("a_color\x00"))
	gl.LinkProgram(id)
	gl.DeleteShader(vs)
	gl.DeleteShader(fs)
	var status int32
	gl.GetProgramiv(id, gl.LINK_STATUS, &status)
	if status == gl.FALSE {
		var n int32
		gl.GetProgramiv(id, gl.INFO_LOG_LENGTH, &n)
		log := make([]byte, n+1)
		gl.GetProgramInfoLog(id, n, nil, &log[0])
		return nil, fmt.Errorf("link: %s", log)
	}
	return &program{
		id:       id,
		uScale:   gl.GetUniformLocation(id, gl.Str("u_scale\x00")),
		uTexture: gl.GetUniformLocation(id, gl.Str("u_texture\x00")),
	}, nil
}

func compileShader(kind uint32, src string) (uint32, error) {
	sh := gl.CreateShader(kind)
	csrc, free := gl.Strs(src)
	gl.ShaderSource(sh, 1, csrc, nil)
	free()
	gl.CompileShader(sh)
	var status int32
	gl.GetShaderiv(sh, gl.COMPILE_STATUS, &status)
	if status == gl.FALSE {
		var n int32
		gl.GetShaderiv(sh, gl.INFO_LOG_LENGTH, &n)
		log := make([]byte, n+1)
		gl.GetShaderInfoLog(sh, n, nil, &log[0])
		gl.DeleteShader(sh)
		return 0, fmt.Errorf("compile: %s", log)
	}
	return sh, nil
}
