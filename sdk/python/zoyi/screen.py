"""The meter's screen from SCREEN? (palette + run-length pixels), as RGB and as PNG."""
from __future__ import annotations

import struct
import zlib
from dataclasses import dataclass


@dataclass
class Screen:
    width: int
    height: int
    rgb: bytes          # width * height * 3

    def png(self, scale: int = 1) -> bytes:
        """PNG file contents, no other library needed."""
        w, h = self.width * scale, self.height * scale
        rows = []
        for y in range(h):
            src = self.rgb[(y // scale) * self.width * 3:(y // scale + 1) * self.width * 3]
            row = bytes(b for x in range(w) for b in src[(x // scale) * 3:(x // scale) * 3 + 3]) if scale > 1 else src
            rows.append(b"\x00" + row)
        def chunk(t, d):
            return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
        return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + chunk(b"IEND", b""))

    def save_png(self, path: str, scale: int = 1) -> None:
        with open(path, "wb") as f:
            f.write(self.png(scale))

    def pixel(self, x: int, y: int) -> tuple:
        i = (y * self.width + x) * 3
        return tuple(self.rgb[i:i + 3])


def decode_screen(lines: list) -> Screen:
    f = " ".join(lines).split()
    i = f.index("SCREEN")
    w, h, n = int(f[i + 1]), int(f[i + 2]), int(f[i + 3])
    pal = []
    for v in f[i + 5:i + 5 + n]:
        c = int(v, 16)
        pal.append(bytes(((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31)))
    out = bytearray()
    for t in f[i + 5 + n:]:
        if t == "END":
            break
        for k in range(0, len(t) - 3, 4):
            cnt, idx = int(t[k:k + 2], 16), int(t[k + 2:k + 4], 16)
            out += (pal[idx] if idx < n else b"\xff\x00\xff") * cnt
    if len(out) != w * h * 3:
        raise ValueError(f"screen: {len(out) // 3} of {w * h} pixels")
    return Screen(w, h, bytes(out))
