#!/usr/bin/env python3
"""Where the system services are in an ntoskrnl.exe without symbols.

ssdt.py NTOSKRNL NTDLL [NAME...]   the RVA of each service, for disasm.py
The table is an array of RVAs in the order of the service numbers, which ntdll's stubs have; it is found by the
services that ntoskrnl exports."""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE  # noqa: E402

kernel, ntdll = PE(sys.argv[1]), PE(sys.argv[2])
numbers = {}
for name, rva, fwd in ntdll.exports():
    if fwd is None and name.startswith('Nt'):
        insn = ntdll.u32(rva)
        if insn & 0xFFE0001F == 0xD4000001:
            numbers[name] = insn >> 5 & 0xFFFF
exported = {n: r for n, r, f in kernel.exports() if f is None}
known = [(numbers[n], r) for n, r in exported.items() if n in numbers]
first, at = known[0], -1
while True:
    at = kernel.b.find(struct.pack('<I', first[1]), at + 1)
    if at < 0:
        sys.exit('no table')
    base = at - 4 * first[0]
    if base > 0 and sum(struct.unpack_from('<I', kernel.b, base + 4 * n)[0] == r for n, r in known) > len(known) * 0.8:
        break
for name in sys.argv[3:] or sorted(numbers):
    print(f'{struct.unpack_from("<I", kernel.b, base + 4 * numbers[name])[0]:#x} {name}')
