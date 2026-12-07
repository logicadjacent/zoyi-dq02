#!/usr/bin/env python3
"""Generate label files for the Ghidra import: vector names and SVD register addresses.
Usage: gen_labels.py <startup_gcc.s> <svd> <outdir>"""
import re, sys, struct, xml.etree.ElementTree as ET
startup, svd, out = sys.argv[1:4]
words = re.findall(r'^\s*\.word\s+(\S+)', open(startup).read(), re.M)
vec = words[words.index('_estack'):]
with open(f'{out}/vectors.txt', 'w') as f:
    for i, n in enumerate(vec):
        f.write(f'{i} {n}\n')
root = ET.parse(svd).getroot()
periphs = {p.findtext('name'): p for p in root.iter('peripheral')}
lines = []
for name, p in periphs.items():
    base = int(p.findtext('baseAddress'), 0)
    src = p
    if p.get('derivedFrom'):
        src = periphs[p.get('derivedFrom')]
    lines.append((base, name))
    for r in src.iter('register'):
        off = int(r.findtext('addressOffset'), 0)
        lines.append((base + off, f'{name}_{r.findtext("name")}'))
with open(f'{out}/svd_labels.txt', 'w') as f:
    seen = set()
    for a, n in sorted(lines):
        if (a, n) in seen: continue
        seen.add((a, n)); f.write(f'{a:#010x} {n}\n')
print(len(vec), 'vectors', len(lines), 'svd labels')
