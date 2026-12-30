#!/usr/bin/env python3
"""Names for the addresses in a kernel log.

symbolize.py LOG [PID]     prints the log's lines with "dll+rva" resolved from the PDBs in work/symbols, and plain
                           addresses from the "[image] X at Y" and "[boot] X at Y" lines of the log"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from disasm import Image  # noqa: E402

SYSTEM32 = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../work/rootfs/core/c/Windows/System32')
images, bases = {}, {}


def name(module, rva):
    if module not in images:
        path = os.path.join(SYSTEM32, module)
        images[module] = Image(path) if os.path.exists(path) else None
    i = images[module]
    return f'{module}!{i.name(rva)}' if i else f'{module}+{rva:x}'


def address(m):
    a = int(m[0], 16)
    base = max((b for b in bases if b <= a), default=None)
    return m[0] if base is None or a - base > 0x2000000 else f'{m[0]} {name(bases[base], a - base)}'


for line in open(sys.argv[1], errors='replace'):
    for m in re.finditer(r'(\S+) at ([0-9a-f]{8,})\b', line):
        if '\\' in m[1]:
            bases[int(m[2], 16)] = m[1].split('\\')[-1].lower()
    m = re.search(r'ntdll at ([0-9a-f]+)', line)
    if m:
        bases[int(m[1], 16)] = 'ntdll.dll'
    if len(sys.argv) > 2 and not line.startswith(f'<{sys.argv[2]}>'):
        continue
    if not re.search(r'\] \S+ at |\[boot\]', line):
        line = re.sub(r'\b2[01][0-9a-f]{8}\b', address, line)
    line = re.sub(r'\b([\w.-]+\.(?:dll|exe))\+([0-9a-f]+)\b', lambda m: name(m[1].lower(), int(m[2], 16)), line, flags=re.I)
    print(line, end='')
