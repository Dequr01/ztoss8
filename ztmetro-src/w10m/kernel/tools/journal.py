#!/usr/bin/env python3
"""What the registry's journal (config/POCKETNT.JOURNAL) says.

journal.py FILE [TEXT]   its records, those with TEXT in them"""
import struct
import sys

OPS = {1: 'create', 2: 'delete', 3: 'set', 4: 'delete value', 5: 'rename', 6: 'compacted', 7: 'load', 8: 'unload'}
b = open(sys.argv[1], 'rb').read()
want = sys.argv[2].lower() if len(sys.argv) > 2 else ''
at = 0
while at + 20 <= len(b):
    first = at
    op, kind = struct.unpack_from('<II', b, at)
    at += 8
    parts = []
    for _ in range(3):
        n, = struct.unpack_from('<I', b, at)
        parts.append(b[at + 4:at + 4 + n])
        at += 4 + n
    key, name = (p.decode('utf-16le', 'replace') for p in parts[:2])
    data = parts[2]
    if kind in (1, 2, 6, 7):
        text = repr(data.decode('utf-16le', 'replace').rstrip('\0'))
    elif kind == 4 and len(data) == 4:
        text = hex(struct.unpack('<I', data)[0])
    else:
        text = data[:32].hex()
    line = f'{first:#x} {OPS.get(op & 0xff, op)}{" volatile" if op & 0x100 else ""} {key} [{name}] {text[:200] if op & 0xff == 3 else ""}'
    if want in line.lower():
        print(line)
