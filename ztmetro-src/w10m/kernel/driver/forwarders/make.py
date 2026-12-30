#!/usr/bin/env python3
"""The forwarding DLLs that Microsoft's ARM64 image has for 64-bit programs only (Windows\\System32\\forwarders), for 32-bit
ones. A program linked with kernel32.dll and not with the API sets does not start without them.

make.py WINDOWS OUT   writes OUT/NAME.def, NAME.s and NAME.rc for each of them, and the lists left-out.txt and added.txt
make.py WINDOWS OUT check   compares the DLLs that were built from these with the originals

Only names, ordinals and targets are taken from the originals. Most of their exports are forwards. The others are wrappers:
they call a function of the same name in an optional API set, loaded late, and give an error if the phone does not have it.
Here they are forwards to that set. A forward to something that 32-bit Windows does not have would only fail at another
place, so such an export is left out: who needs it does not start, and Windows names the function (0xC0000139).

Two exceptions, each one listed in added.txt:
 - Where the whole original is "load a constant, return", there is a function of ours that returns this constant. Whatever
   does anything more stays out, and so does what only returns, as it says nothing about a result.
 - INFERRED: a name that the 64-bit original does not have, but a real 32-bit program imports from this very DLL (its import
   table comes from the import library of Microsoft's tools), and a function of the same name in the 32-bit ntdll or
   kernelbase of this image. Nothing else is added."""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
from pe import PE  # noqa: E402

INFERRED = {'kernel32.dll': {'__C_specific_handler': ('NTDLL', 'imported from KERNEL32.dll by rhenium_shell.exe (ARM32, Rhenium 0.5.0)')}}

windows, out = sys.argv[1:3]
S64, S32 = os.path.join(windows, 'System32'), os.path.join(windows, 'SysArm32')


def files(directory):
    return {f.lower(): os.path.join(directory, f) for f in os.listdir(directory) if f.lower().endswith(('.dll', '.drv'))}


class Image(PE):
    def table(self):
        """{ordinal: (name or None, forwarder or None)}, and the DLL's own name"""
        rva, size = self.dirs[0]
        if not rva:
            return {}, ''
        _, _, _, own, base, nf, nn, af, an, ao = struct.unpack_from('<IIIIIIIIII', self.b, self.off(rva))
        names = {struct.unpack_from('<H', self.b, self.off(ao + 2 * i))[0]: self.cstr(self.u32(an + 4 * i)) for i in range(nn)}
        t = {}
        for i in range(nf):
            f = self.u32(af + 4 * i)
            if f:
                t[base + i] = (names.get(i), self.cstr(f) if rva <= f < rva + size else None)
        return t, self.cstr(own)

    def address(self, ordinal):
        o = self.off(self.dirs[0][0])
        base, _, _, af = struct.unpack_from('<IIII', self.b, o + 16)
        return self.u32(af + 4 * (ordinal - base))

    def late(self):
        """{function: DLL} of what is loaded late"""
        rva, found = self.dirs[13][0], {}
        while rva and self.u32(rva + 4):
            dll, t = self.cstr(self.u32(rva + 4)).lower(), self.u32(rva + 16)
            while (v := struct.unpack_from('<Q', self.b, self.off(t))[0]):
                if not v >> 63:
                    found.setdefault(self.cstr((v & 0x7fffffff) + 2), dll.rsplit('.', 1)[0])
                t += 8
            rva += 32
        return found

    def version(self):
        """The four numbers of the file's version (VS_FIXEDFILEINFO)"""
        at = self.b.index(struct.pack('<II', 0xFEEF04BD, 0x10000))
        hi, lo = struct.unpack_from('<II', self.b, at + 8)
        return hi >> 16, hi & 0xffff, lo >> 16, lo & 0xffff


def constant(image, rva):
    """(bits, value, instructions) if the ARM64 function is nothing but the loading of a constant and a return"""
    first, second = image.u32(rva), image.u32(rva + 4)
    if second != 0xD65F03C0 or first & 0x1f:  # ret; the first one has to write w0 or x0
        return None
    bits = 64 if first >> 31 else 32
    r, mask = 'x0' if bits == 64 else 'w0', (1 << bits) - 1
    if first & 0x7F800000 in (0x52800000, 0x12800000):  # movz, movn
        shift, part = (first >> 21 & 3) * 16, first >> 5 & 0xffff
        value = part << shift if first >> 30 & 1 else ~(part << shift) & mask
        return bits, value, 'mov %s, #%#x; ret' % (r, value)
    if first & 0xBF000000 == 0x18000000:  # ldr from beside the code
        bits, at = (64, 8) if first >> 30 & 1 else (32, 4)
        o = image.off(rva + ((first >> 5 & 0x7ffff ^ 0x40000) - 0x40000) * 4)
        value = int.from_bytes(image.b[o:o + at], 'little')
        return bits, value, 'ldr %s, =%#x; ret' % ('x0' if bits == 64 else 'w0', value)
    return None


def thumb(bits, value):
    """The same for 32-bit code. What has 64 bits is a pointer, of which r0 is all, or a number in r0 and r1."""
    lines = []
    for r, v in [('r0', value & 0xffffffff), ('r1', value >> 32)][:bits // 32]:
        lines.append('movw %s, #%d' % (r, v & 0xffff))
        if v >> 16:
            lines.append('movt %s, #%d' % (r, v >> 16))
    return lines + ['bx lr']


def returns(lines):
    """The name of our function"""
    return 'returns_' + '_'.join(x.split('#')[1] for x in lines if '#' in x)


def encoded(lines):
    code = b''
    for line in lines:
        if line == 'bx lr':
            code += struct.pack('<H', 0x4770)
            continue
        op, r, v = line.replace(',', '').split()
        v, r = int(v[1:]), int(r[1:])
        code += struct.pack('<HH', (0xF240 if op == 'movw' else 0xF2C0) | (v >> 11 & 1) << 10 | v >> 12, (v >> 8 & 7) << 12 | r << 8 | v & 0xff)
    return code


def api_sets():
    b = PE(os.path.join(S64, 'apisetschema.dll')).section('.apiset')
    version, _, _, count, entries = struct.unpack_from('<5I', b)
    assert version == 6
    text = lambda at, n: b[at:at + n].decode('utf-16le').lower()  # noqa: E731
    sets = {}
    for i in range(count):
        _, name, _, length, values, n = struct.unpack_from('<6I', b, entries + 24 * i)
        host = struct.unpack_from('<5I', b, values)[3:] if n else (0, 0)
        sets[text(name, length)] = text(*host)
    return sets


SETS, BESIDE, cache = api_sets(), files(S32), {}


def missing(target, depth=0):
    """Why 32-bit Windows does not have this target, or None if it does"""
    dll, function = target.rsplit('.', 1)
    dll = dll.lower()
    if dll.startswith(('api-', 'ext-')):
        host = SETS.get(dll.rsplit('-', 1)[0])
        if not host:
            return 'the phone has no ' + dll
        dll = host
    dll = dll if '.' in dll else dll + '.dll'
    if dll not in BESIDE:
        return 'no 32-bit ' + dll
    if dll not in cache:
        t = Image(BESIDE[dll]).table()[0]
        cache[dll] = {**{f'#{n}': f for n, (_, f) in t.items()}, **{name: f for name, f in t.values() if name}}
    if function not in cache[dll]:
        return '32-bit %s has no %s' % (dll, function)
    onward = cache[dll][function]
    return missing(onward, depth + 1) if onward and depth < 8 else None


left_out, added, total, wrong = [], [], 0, 0
for f in sorted(os.listdir(os.path.join(S64, 'forwarders'))):
    image = Image(os.path.join(S64, 'forwarders', f))
    (table, own), late = image.table(), image.late()
    wanted, code = {}, {}  # {ordinal: (name, forwarder or None)}, {ordinal: Thumb instructions}
    for ordinal, (name, target) in sorted(table.items()):
        total += 1
        label = '%s!%s @%d' % (f, name or 'without a name', ordinal)
        if not target and name in late:
            target = late[name] + '.' + name
        if target:
            why = missing(target)
        elif known := constant(image, image.address(ordinal)):
            code[ordinal], why = thumb(*known[:2]), None
            added.append('%s: returns %#x, a function of ours; the original: %s' % (label, known[1], known[2]))
        else:
            why = 'a function of the original itself'
        if why:
            left_out.append('%s: %s' % (label, why))
        else:
            wanted[ordinal] = (name, target)
    for name, (dll, why) in INFERRED.get(f, {}).items():
        assert not missing(dll + '.' + name) and name not in {n for n, _ in table.values()}
        ordinal = max(max(table), *wanted) + 1  # a number that the original does not use
        wanted[ordinal] = (name, dll + '.' + name)
        added.append('%s!%s @%d: inferred, a forward to %s; %s' % (f, name, ordinal, dll, why))
    stem = os.path.join(out, f[:-4])
    if sys.argv[3:] == ['check']:
        dll = Image(stem + '.dll')
        made, made_own = dll.table()
        good = made == wanted and (not made or made_own.lower() == own.lower()) and dll.machine == 0x1C4  # nothing left: no table, no name
        for ordinal, lines in code.items():
            rva, bytes_ = dll.address(ordinal), encoded(lines)
            good = good and rva & 1 and dll.b[dll.off(rva - 1):][:len(bytes_)] == bytes_  # odd: Thumb
        wrong += not good
        print('%-14s %4d of %4d exports%s%s' % (f, len(made), len(table), ', %d of them constants' % len(code) if code else '', '' if good else '  NOT AS WANTED'))
        continue
    with open(stem + '.s', 'w') as a:
        print('.syntax unified\n.thumb\n.text', file=a)
        for lines in sorted(set(map(tuple, code.values()))):
            print('.p2align 2\n.globl %s\n.def %s; .scl 2; .type 32; .endef\n.thumb_func\n%s:\n    %s' % ((returns(lines),) * 3 + ('\n    '.join(lines),)), file=a)
    with open(stem + '.def', 'w') as d:
        print('LIBRARY', own, file=d)
        print('EXPORTS', file=d)
        # DATA: for ARM, lld sets the lowest bit in the address of every other export, the mark of Thumb code, and does so
        # with the address of a forward's text, too, which then lacks its first letter.
        for ordinal, (name, target) in wanted.items():
            print('    %s=%s @%d%s%s' % (name or 'unnamed%d' % ordinal, target or returns(code[ordinal]), ordinal, '' if name else ' NONAME', ' DATA' if target else ''), file=d)
    with open(stem + '.rc', 'w') as r:
        numbers = '%d,%d,%d,%d' % image.version()
        print('1 VERSIONINFO\nFILEVERSION %s\nPRODUCTVERSION %s\nFILEOS 0x40004\nFILETYPE 2\nBEGIN\n BLOCK "StringFileInfo"\n BEGIN\n  BLOCK "040904B0"\n'
              '  BEGIN\n   VALUE "CompanyName", "PocketNT"\n   VALUE "FileDescription", "Forwards for 32-bit programs"\n   VALUE "FileVersion", "%s"\n'
              '   VALUE "OriginalFilename", "%s"\n  END\n END\n BLOCK "VarFileInfo"\n BEGIN\n  VALUE "Translation", 0x409, 1200\n END\nEND'
              % (numbers, numbers, numbers.replace(',', '.'), own), file=r)
if sys.argv[3:] != ['check']:
    for name, lines in ('left-out.txt', left_out), ('added.txt', added):
        with open(os.path.join(out, name), 'w') as t:
            t.write('\n'.join(lines) + '\n')
    print('%d exports, %d left out, %d added that are no forward of the original' % (total, len(left_out), len(added)))
sys.exit(wrong > 0)
