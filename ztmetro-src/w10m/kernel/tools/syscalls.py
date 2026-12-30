#!/usr/bin/env python3
"""Compares the services a build's ntdll.dll and win32u.dll offer with those the kernel handles.

syscalls.py SYSTEM32 KERNEL_SRC"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE  # noqa: E402

system32, src = sys.argv[1:3]
handled = {}
for d, _, files in os.walk(src):
    for f in files:
        if not f.endswith(('.cpp', '.hpp')):
            continue
        path = os.path.join(d, f)
        with open(path) as h:
            for n, line in enumerate(h, 1):
                for m in re.finditer(r'\b(?:NTSYS\w*|\w+)\((Nt[A-Z]\w+)\b', line):
                    if re.match(r'\s*(NTSYS|[A-Z_]+)\w*\(', line):
                        handled.setdefault(m[1], '%s:%d' % (os.path.relpath(path, src), n))
offered = {}
for dll in ('ntdll.dll', 'win32u.dll'):
    offered[dll] = {n: v for n, v in PE(os.path.join(system32, dll)).syscalls().items() if n[:2] == 'Nt'}
    missing = sorted(n for n in offered[dll] if n not in handled)
    print('%s: %d services, %d handled, %d missing' % (dll, len(offered[dll]), len(offered[dll]) - len(missing), len(missing)))
    print('  ' + ' '.join(missing))
every = set().union(*offered.values())
gone = sorted(n for n in handled if n not in every)
print('handled, but not offered by this build (%d):' % len(gone))
print('  ' + ' '.join(gone))
