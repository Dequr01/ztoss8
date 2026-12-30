#!/usr/bin/env python3
"""What the services of win32u.dll return: an NTSTATUS, or something whose failure is 0 (a BOOL, a handle, a count).

returns.py CORE_SYSTEM32 FULL_SYSTEM32 [-v]   FULL has win32kbase.sys and win32kmin.sys; about a minute

Neither win32u.dll nor the public symbols say it. Two things do: what callers do with the result (a test of bit 31 is one
for an NTSTATUS, a test for zero is not), and what the service itself does when it fails (it returns a status, or it sets
the last error). A service that extends the sign of its result returns no NTSTATUS: none of the 56 does that whose callers
test bit 31. Not to do so says nothing. NtGdiDdDDI* are the D3DKMT* functions, which are documented to return an NTSTATUS.
-v shows the evidence for each. The result is written down in src/win32k/returns.cpp; differences from it are shown last.
That a caller tests for zero is the weakest: an NTSTATUS can be tested so too."""
import collections
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from disasm import Image, sign  # noqa: E402
from pe import PE  # noqa: E402

SIGNED = {4, 5, 10, 11, 12, 13}  # conditions: mi pl ge lt gt le
ERRORS = {0x52800000 | e << 5 for e in (5, 6, 0x57, 0x7A, 0x578, 0x139F)}  # mov w0, #error
IMPORTED = (b'NtUser', b'NtGdi', b'NtDComp', b'NtRIM', b'NtMIT', b'NtCompos', b'NtModern', b'NtQueryComp', b'NtBind', b'NtHW', b'NtToken')


def is_call(w):
    return w & 0xFC000000 == 0x94000000 or w & 0xFFFFFC1F == 0xD63F0000


def use(code, i, status_to_error):
    """What becomes of w0 after the call at i: 'status', 'zero' or None"""
    held, compared = {0}, False
    for k in range(i + 1, min(i + 16, len(code))):
        w = code[k]
        rd, rn, rm = w & 31, w >> 5 & 31, w >> 16 & 31
        if w & 0x7FE0FFE0 == 0x2A0003E0:  # mov
            held = held | {rd} if rm in held else held - {rd}
        elif w & 0x7E000000 == 0x36000000 and rd in held:  # tbz, tbnz
            return 'status' if w >> 19 & 31 == 31 and not w >> 31 else None
        elif w & 0x7E000000 == 0x34000000 and rd in held:  # cbz, cbnz
            return 'zero'
        elif w & 0x7FFFFC1F == 0x7100001F and rn in held:  # cmp with 0
            compared = True
        elif compared and w & 0xFF000010 == 0x54000000:  # b.cond
            return 'status' if w & 15 in SIGNED else 'zero'
        elif compared and w & 0x7FE00800 == 0x1A800000:  # csel, cset
            return 'status' if w >> 12 & 15 in SIGNED else 'zero'
        elif w & 0xFFFFFC00 == 0x32040000 and rn in held:  # orr with 0x10000000: HRESULT_FROM_NT
            return 'status'
        elif k in status_to_error and 0 in held:
            return 'status'
        elif is_call(w):
            held -= set(range(18))
            if not held:
                return None
        elif w == 0xD65F03C0:
            return None
    return None


def callers(path, services, evidence):
    image = Image(path)
    slots = {rva: n[6:] for rva, n in image.names.items() if n.startswith('__imp_') and (n[6:] in services or n == '__imp_RtlNtStatusToDosError')}
    if not any(n in services for n in slots.values()):
        return
    for va, code in image.words():
        page, calls, errors = {}, [], set()
        for i, w in enumerate(code):
            if w & 0x9F000000 == 0x90000000:  # adrp
                page[w & 31] = (va + 4 * i & ~0xfff) + (sign((w >> 5 & 0x7ffff) << 2 | w >> 29 & 3, 21) << 12)
                continue
            rn = w >> 5 & 31
            if rn not in page:
                continue
            if w & 0xFFC00000 == 0x91000000:  # add
                at = page[rn] + (w >> 10 & 0xfff)
            elif w & 0xFFC00000 == 0xF9400000:  # ldr
                at = page[rn] + (w >> 10 & 0xfff) * 8
            else:
                continue
            name = slots.get(at)
            call = name and next((k for k in range(i + 1, min(i + 14, len(code))) if code[k] & 0xFFFFFC1F == 0xD63F0000), None)
            if not call:
                continue
            if name in services:
                calls.append((name, call))
            else:
                errors.add(call)
        for name, call in calls:
            what = use(code, call, errors)
            if what:
                evidence[name]['caller ' + what] += 1


def bodies(path, services, evidence):
    image = Image(path)
    for name in services & image.by_name.keys():
        rva = image.by_name[name]
        o = image.pe.off(rva)
        if o is None or name.startswith('__imp_'):
            continue
        code = struct.unpack_from('<%dI' % ((image.end(rva) - rva) // 4), image.pe.b, o)
        for i, w in enumerate(code[:-1]):
            # The function that sets it has no name; it is the one that gets these
            if w & 0xFC000000 == 0x94000000 and any(c in ERRORS for c in code[max(0, i - 2):i]):
                evidence[name]['sets the last error'] += 1
            if w & 0xFFFFFC1F == 0x93407C00 and 0xD65F03C0 in code[i:i + 12]:  # sxtw x0, before the end
                evidence[name]['extends its sign'] += 1
            if w & 0xFF000000 != 0x18000000:  # ldr w, literal
                continue
            if image.pe.u32(rva + 4 * i + 4 * sign(w >> 5 & 0x7ffff, 19)) >> 16 not in (0xC000, 0xC01E, 0xC026):
                continue
            reg = w & 31
            if not is_call(code[i + 1]) if not reg else any(c == 0x2A0003E0 | reg << 16 and not is_call(n) for c, n in zip(code, code[1:])):
                evidence[name]['returns a status'] += 1


def main():
    core, full = sys.argv[1:3]
    services = {n for n in PE(os.path.join(core, 'win32u.dll')).syscalls() if n.startswith('Nt')}
    evidence = {n: collections.Counter() for n in services}
    for f in ('win32kbase.sys', 'win32kmin.sys'):
        bodies(os.path.join(full, f), services, evidence)
    for f in sorted(os.listdir(core)):
        path = os.path.join(core, f)
        if not f.lower().endswith(('.dll', '.exe')) or not os.path.isfile(path):
            continue
        with open(path, 'rb') as h:
            raw = h.read()
        if not any(p in raw for p in IMPORTED):
            continue
        try:
            if PE(path).machine == 0xAA64:
                callers(path, services, evidence)
        except (struct.error, ValueError, TypeError, IndexError) as e:
            print('%s: %s' % (f, e), file=sys.stderr)
    found = collections.defaultdict(list)
    for n in sorted(services):
        e = evidence[n]
        status, zero = e['caller status'] + e['returns a status'], e['caller zero'] + e['sets the last error'] + e['extends its sign']
        found['NTSTATUS' if n.startswith('NtGdiDdDDI') or status and not zero else
              'evidence for both' if status and zero else '0 is failure' if zero else 'no evidence'].append(n)
    for title, names in found.items():
        print('%s: %d' % (title, len(names)))
        for n in names if '-v' in sys.argv or title in ('evidence for both', 'no evidence') else ():
            print('  %-46s %s' % (n, ', '.join('%s %d' % x for x in sorted(evidence[n].items()) if x[1])))
    src, handled = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../src'), set()
    for folder, _, files in os.walk(src):
        for name in files:
            with open(os.path.join(folder, name), encoding='utf-8') as f:
                handled.update(re.findall(r'\b(?:NTSYS|PASS_ON|SyscallRegistration \w+)\("?(Nt\w+)', f.read()))
    with open(os.path.join(src, 'win32k/returns.cpp')) as f:
        families, single = (re.findall(r'"(Nt\w+)"', part) for part in f.read().split('kServices[]', 1))
    for n in sorted(services - handled):
        written = n in single or n.startswith(tuple(families))
        if n in found['NTSTATUS'] and not written or n in found['0 is failure'] and written:
            print('returns.cpp says %s: %s' % ('NTSTATUS' if written else '0', n))


if __name__ == '__main__':
    main()
