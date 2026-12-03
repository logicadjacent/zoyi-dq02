#!/usr/bin/env python3
"""Sanity-check a firmware image before flashing it through USB-Boot.
Usage: check_image.py <image.bin>"""
import struct, sys
d = open(sys.argv[1], 'rb').read()
sp, reset = struct.unpack_from('<II', d, 0)
errs = []
if not (0x20000000 < sp <= 0x2002FC30): errs.append(f'initial SP {sp:#x} outside RAM / above stock value 0x2002FC30')
if not (reset & 1): errs.append('reset vector is not Thumb')
if not (0x08006000 <= (reset & ~1) < 0x08006000 + len(d)): errs.append(f'reset vector {reset:#x} outside image')
if 0x08006000 + len(d) > 0x080FD000: errs.append('image overlaps our data pages at 0x080FD000')
print(f'{sys.argv[1]}: {len(d)} bytes, SP={sp:#010x}, reset={reset:#010x}', 'OK' if not errs else 'FAILED')
for e in errs: print('  ERROR:', e)
sys.exit(1 if errs else 0)
