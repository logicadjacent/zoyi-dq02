#!/usr/bin/env python3
"""Draw the UI icons (28x28, 2 bpp coverage, one colour each). Usage: gen_icons.py out.c out.h [atlas.png]"""
import math, sys
from PIL import Image, ImageDraw
N, S = 28, 8
W = 2.3 * S
def canvas():
    im = Image.new('L', (N * S, N * S), 0); return im, ImageDraw.Draw(im)
def P(*pts): return [(x * S, y * S) for x, y in pts]
def line(d, *pts, w=W): d.line(P(*pts), fill=255, width=int(w), joint='curve'); [d.ellipse((x*S-w/2, y*S-w/2, x*S+w/2, y*S+w/2), fill=255) for x, y in pts]
def circ(d, x, y, r, fill=None, w=W): d.ellipse((x*S-r*S, y*S-r*S, x*S+r*S, y*S+r*S), outline=255, fill=fill, width=int(w))
def rect(d, x0, y0, x1, y1, fill=None, w=W): d.rounded_rectangle((x0*S, y0*S, x1*S, y1*S), radius=2*S, outline=255, fill=fill, width=int(w))
def curve(d, f, x0=2, x1=26, w=W): line(d, *[(x0 + (x1 - x0) * i / 60, f(i / 60)) for i in range(61)], w=w)
def letter(d, t):
    from PIL import ImageFont
    f = ImageFont.truetype('/usr/share/fonts/TTF/DejaVuSans-Bold.ttf', 20 * S); d.text((14 * S, 14 * S), t, font=f, fill=255, anchor='mm')
def i_auto(d): circ(d, 14, 14, 11.5); letter(d, 'A')
def i_r(d): line(d, (1, 14), (5, 14), (7, 8), (11, 20), (15, 8), (19, 20), (21, 14), (27, 14))
def i_c(d): line(d, (1, 14), (11, 14)); line(d, (17, 14), (27, 14)); line(d, (11, 5), (11, 23), w=3*S); line(d, (17, 5), (17, 23), w=3*S)
def i_l(d):
    line(d, (1, 17), (4, 17)); line(d, (24, 17), (27, 17))
    for k in range(4): d.arc((S*(4+5*k), S*11, S*(9+5*k), S*23), 180, 360, fill=255, width=int(W))
def i_z(d): letter(d, 'Z')
def i_ecap(d): line(d, (1, 14), (10, 14)); line(d, (18, 14), (27, 14)); line(d, (10, 5), (10, 23), w=3*S); d.arc((17*S, 4*S, 33*S, 24*S), 110, 250, fill=255, width=3*S); line(d, (4, 7), (8, 7), w=1.6*S); line(d, (6, 5), (6, 9), w=1.6*S)
def i_batt(d): rect(d, 2, 8, 24, 20); rect(d, 24, 11, 26, 17, 255); d.rectangle((5*S, 11*S, 15*S, 17*S), fill=255)
def i_gen(d): curve(d, lambda t: 14 - 9 * math.sin(2 * math.pi * t * 1.5))
def i_scope(d): rect(d, 1, 3, 27, 25, w=1.6*S); curve(d, lambda t: 14 - 6 * math.sin(2 * math.pi * t * 2), 4, 24)
def i_fft(d):
    for k, h in enumerate((8, 20, 12, 16, 6, 10, 4)): d.rectangle(((2 + 3.6 * k) * S, (25 - h) * S, (4.4 + 3.6 * k) * S, 25 * S), fill=255)
def i_sweep(d): line(d, (3, 2), (3, 25), (27, 25), w=1.6*S); curve(d, lambda t: 8 if t < .55 else 8 + 14 * ((t - .55) / .45) ** 1.3, 4, 26)
def i_lat(d): circ(d, 14, 15, 10.5); line(d, (14, 15), (14, 8)); line(d, (14, 15), (19, 18)); line(d, (11, 2), (17, 2))
def i_ripple(d): line(d, (2, 22), (26, 22), w=1.6*S); curve(d, lambda t: 11 - 3 * math.sin(2 * math.pi * t * 4) - 2 * math.sin(2 * math.pi * t))
def i_rel(d): line(d, (4, 24), (14, 4), (24, 24), (4, 24))
def i_tol(d): line(d, (3, 15), (10, 23), (25, 5), w=3*S)
def i_game(d): rect(d, 2, 8, 26, 21); line(d, (8, 12), (8, 17), w=1.8*S); line(d, (5.5, 14.5), (10.5, 14.5), w=1.8*S); circ(d, 19, 13, 1.4, 255); circ(d, 22, 17, 1.4, 255)
def i_rec(d): circ(d, 14, 14, 11); circ(d, 14, 14, 6, 255)
def i_bands(d):
    line(d, (1, 14), (27, 14), w=1.6*S); rect(d, 5, 8, 23, 20, 0)
    for x in (9, 13, 18): d.rectangle((x * S, 8 * S, (x + 1.8) * S, 20 * S), fill=255)
def i_table(d):
    rect(d, 2, 4, 26, 24, w=1.6*S)
    for y in (10.5, 17): line(d, (3, y), (25, y), w=1.4*S)
    line(d, (12, 5), (12, 23), w=1.4*S)
def i_beep(d): d.polygon(P((3, 11), (8, 11), (14, 5), (14, 23), (8, 17), (3, 17)), fill=255); d.arc((10*S, 8*S, 21*S, 20*S), -55, 55, fill=255, width=int(W)); d.arc((10*S, 3*S, 27*S, 25*S), -55, 55, fill=255, width=int(W))
def i_hold(d): rect(d, 7, 5, 11, 23, 255); rect(d, 17, 5, 21, 23, 255)
def i_speed(d): d.arc((2*S, 5*S, 26*S, 29*S), 180, 360, fill=255, width=int(W)); line(d, (14, 17), (20, 10)); circ(d, 14, 17, 2, 255)
def i_gear(d):
    circ(d, 14, 14, 7.5, w=3*S)
    for k in range(8):
        a = k * math.pi / 4; line(d, (14 + 8.5 * math.cos(a), 14 + 8.5 * math.sin(a)), (14 + 11.5 * math.cos(a), 14 + 11.5 * math.sin(a)), w=3.4*S)
def i_cal(d): circ(d, 14, 14, 8); [line(d, p, q) for p, q in (((14, 1), (14, 9)), ((14, 19), (14, 27)), ((1, 14), (9, 14)), ((19, 14), (27, 14)))]
def i_sun(d):
    circ(d, 14, 14, 5, 255)
    for k in range(8):
        a = k * math.pi / 4; line(d, (14 + 8 * math.cos(a), 14 + 8 * math.sin(a)), (14 + 11.5 * math.cos(a), 14 + 11.5 * math.sin(a)))
def i_power(d): d.arc((4*S, 5*S, 24*S, 25*S), -55, 235, fill=255, width=int(W)); line(d, (14, 2), (14, 13))
def i_info(d): circ(d, 14, 14, 11.5); circ(d, 14, 8.5, 1.7, 255); line(d, (14, 13), (14, 20))
def i_limit(d): line(d, (3, 4), (25, 4)); line(d, (3, 24), (25, 24)); line(d, (14, 8), (14, 20)); line(d, (10, 12), (14, 8), (18, 12)); line(d, (10, 16), (14, 20), (18, 16))
def i_therm(d):
    d.rounded_rectangle((11*S, 2*S, 17*S, 19*S), radius=3*S, outline=255, width=int(1.8*S)); circ(d, 14, 21.5, 4.5, 255)
    line(d, (14, 8), (14, 20), w=2.4*S)
    for y in (6, 10, 14): line(d, (19, y), (22, y), w=1.4*S)
def i_dtmf(d):
    for r in range(4):
        for k in range(3): d.rounded_rectangle(((4 + 7 * k) * S, (2 + 6.4 * r) * S, (9.6 + 7 * k) * S, (7 + 6.4 * r) * S), radius=S, fill=255)
def i_ir(d):
    d.rounded_rectangle((3*S, 9*S, 12*S, 27*S), radius=2*S, outline=255, width=int(1.8*S)); circ(d, 7.5, 13.5, 1.6, 255)
    for r in (5, 9, 13): d.arc(((7.5 - r) * S, (13.5 - r) * S, (7.5 + r) * S, (13.5 + r) * S), -70, -20, fill=255, width=int(1.8*S))
def i_ham(d):
    line(d, (14, 10), (14, 27)); line(d, (8, 27), (20, 27)); line(d, (14, 10), (9, 26), w=1.4*S); line(d, (14, 10), (19, 26), w=1.4*S)
    circ(d, 14, 8, 2, 255)
    for r in (5, 9): d.arc(((14 - r) * S, (8 - r) * S, (14 + r) * S, (8 + r) * S), 200, 250, fill=255, width=int(1.8*S)); d.arc(((14 - r) * S, (8 - r) * S, (14 + r) * S, (8 + r) * S), 290, 340, fill=255, width=int(1.8*S))
def i_qr(d):
    for x, y in ((2, 2), (17, 2), (2, 17)): d.rectangle((x*S, y*S, (x+9)*S, (y+9)*S), outline=255, width=int(2*S)); d.rectangle(((x+3)*S, (y+3)*S, (x+6)*S, (y+6)*S), fill=255)
    for x, y in ((17, 17), (22, 17), (17, 22), (22, 22), (19.5, 19.5), (13, 13), (13, 4), (4, 13)): d.rectangle((x*S, y*S, (x+3)*S, (y+3)*S), fill=255)
def i_eye(d): d.ellipse((2*S, 7*S, 26*S, 21*S), outline=255, width=int(W)); circ(d, 14, 14, 4, 255)
def i_nav(d):
    for a, b, c in (((14, 2), (9, 8), (19, 8)), ((14, 26), (9, 20), (19, 20)), ((2, 14), (8, 9), (8, 19)), ((26, 14), (20, 9), (20, 19))): d.polygon(P(a, b, c), fill=255)
    circ(d, 14, 14, 3, 255)
def i_ok(d): rect(d, 2, 6, 26, 22, w=1.6*S); letter_small(d, 'OK')
def letter_small(d, t):
    from PIL import ImageFont
    f = ImageFont.truetype('/usr/share/fonts/TTF/DejaVuSans-Bold.ttf', 11 * S); d.text((14 * S, 14 * S), t, font=f, fill=255, anchor='mm')
def i_logic(d):
    line(d, (2, 11), (6, 11), (6, 4), (12, 4), (12, 11), (16, 11), (16, 4), (22, 4), (22, 11), (26, 11), w=1.8*S)
    line(d, (2, 24), (9, 24), (9, 17), (19, 17), (19, 24), (26, 24), w=1.8*S)
def i_help(d): circ(d, 14, 14, 11.5); letter_small(d, '?')
def i_timer(d):
    line(d, (6, 3), (22, 3)); line(d, (6, 25), (22, 25))
    line(d, (8, 3), (8, 7), (14, 14), (8, 21), (8, 25), w=1.8*S); line(d, (20, 3), (20, 7), (14, 14), (20, 21), (20, 25), w=1.8*S)
    d.polygon(P((10.5, 8), (17.5, 8), (14, 12)), fill=255); d.polygon(P((14, 18), (19, 23), (9, 23)), fill=255)
NAMES = 'auto r c l z ecap batt gen scope fft sweep lat ripple rel tol game rec bands table beep hold speed gear cal sun power info limit therm dtmf ir ham qr eye nav ok help logic timer'.split()
def atlas(path, n=56, cols=8):
    """Alpha PNG for the remote app: 8 columns of 56x56 icons, in enum order."""
    rows = (len(NAMES) + cols - 1) // cols
    out = Image.new('L', (cols * n, rows * n), 0)
    for k, name in enumerate(NAMES):
        im, d = canvas(); globals()['i_' + name](d)
        out.paste(im.resize((n, n), Image.BOX), ((k % cols) * n, (k // cols) * n))
    out.save(path)

def main():
    c = ['/* Generated by tools/gen_icons.py - do not edit. */', '#include "icons.h"', f'const uint8_t icon_data[][{N * (N // 4)}] = {{']
    h = ['/* Generated by tools/gen_icons.py - do not edit. */', '#ifndef ICONS_H', '#define ICONS_H', '#include <stdint.h>', f'#define ICON_N {N}', 'enum {']
    for n in NAMES:
        im, d = canvas(); globals()['i_' + n](d)
        im = im.resize((N, N), Image.BOX); out = []
        for y in range(N):
            for bi in range(N // 4): out.append(sum(min(3, (im.getpixel((bi * 4 + k, y)) + 42) // 85) << (6 - 2 * k) for k in range(4)))
        c.append('  { ' + ','.join(f'0x{b:02x}' for b in out) + f' }}, /* {n} */'); h.append(f'    IC_{n.upper()},')
    c.append('};'); h += ['    IC_COUNT', '};', f'extern const uint8_t icon_data[][{N * (N // 4)}];', '#endif']
    open(sys.argv[1], 'w').write('\n'.join(c) + '\n'); open(sys.argv[2], 'w').write('\n'.join(h) + '\n')
main()
if len(sys.argv) > 3: atlas(sys.argv[3])
