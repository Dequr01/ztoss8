#!/usr/bin/env python3
"""Disassembles a function of an ARM64 image with names from its PDB, exports and imports.

disasm.py IMAGE SYMBOL|0xRVA [BYTES]      one function
disasm.py IMAGE -x SYMBOL|0xRVA           who calls it or takes its address (adrp + add/ldr)
disasm.py IMAGE -s TEXT                   symbols that contain TEXT
disasm.py IMAGE -u STRING                 who refers to this UTF-16 or ASCII string
The PDB is looked for in work/symbols (tools/fetch_symbols.py puts it there)."""
import bisect
import os
import re
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE  # noqa: E402

BIN = '/opt/homebrew/opt/llvm@22/bin/'
STORE = os.environ.get('SYMBOLS') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../work/symbols')


def sign(v, bits):
    return v - (1 << bits) if v >> (bits - 1) else v


class Image:
    def __init__(self, path):
        self.pe, self.path, self.names = PE(path), path, {}
        info = self.pe.pdb()
        pdb = info and os.path.join(STORE, info[0].split('\\')[-1], info[1], info[0].split('\\')[-1])
        self.has_pdb = bool(pdb and os.path.exists(pdb))
        if self.has_pdb:
            text = subprocess.run([BIN + 'llvm-pdbutil', 'dump', '--publics', pdb], capture_output=True, text=True).stdout
            for m in re.finditer(r'S_PUB32 \[size = \d+\] `(.*?)`\s+flags = .*?, addr = (\d+):(\d+)', text):
                s = int(m[2]) - 1
                if s < len(self.pe.sections):
                    self.names.setdefault(self.pe.sections[s][1] + int(m[3]), m[1])
        for name, rva, fwd in self.pe.exports():
            if fwd is None:
                self.names.setdefault(rva, name)
        self.imports()
        self.starts = sorted(self.names)
        self.by_name = {v: k for k, v in self.names.items()}
        rva, size = self.pe.dirs[3]
        self.funcs = sorted(self.pe.u32(rva + 8 * i) for i in range(size // 8))

    def imports(self):
        for d, size_entry, dll_at, int_at, iat_at in ((1, 20, 12, 0, 16), (13, 32, 4, 16, 12)):
            rva = self.pe.dirs[d][0] if len(self.pe.dirs) > d else 0
            while rva and self.pe.u32(rva + dll_at):
                t, a = self.pe.u32(rva + int_at), self.pe.u32(rva + iat_at)
                while t:
                    o = self.pe.off(t)
                    v = struct.unpack_from('<Q', self.pe.b, o)[0]
                    if not v:
                        break
                    self.names[a] = '__imp_' + ('#%d' % (v & 0xffff) if v >> 63 else self.pe.cstr((v & 0x7fffffff) + 2))
                    t, a = t + 8, a + 8
                rva += size_entry

    def name(self, rva):
        i = bisect.bisect_right(self.starts, rva) - 1
        if i < 0:
            return 'sub_%x' % rva
        base = self.starts[i]
        j = bisect.bisect_right(self.funcs, rva) - 1
        if j >= 0 and self.funcs[j] > base:  # a function without a name of its own
            return 'sub_%x%s' % (self.funcs[j], '+%#x' % (rva - self.funcs[j]) if rva != self.funcs[j] else '')
        return self.names[base] + ('+%#x' % (rva - base) if rva != base else '')

    def find(self, what):
        if what in self.by_name:
            return self.by_name[what]
        if re.match(r'(0x|sub_)', what):
            return int(what.replace('sub_', ''), 16)
        sys.exit('%s: no such symbol in %s' % (what, self.path))

    def end(self, rva):
        i = bisect.bisect_right(self.funcs, rva)
        return self.funcs[i] if i < len(self.funcs) else rva + 0x100

    def string(self, rva):
        o = self.pe.off(rva)
        if o is None:
            return ''
        raw = self.pe.b[o:o + 160]
        w = re.match(rb'(?:[\x20-\x7e]\0){3,}', raw)
        a = re.match(rb'[\x20-\x7e]{4,}', raw)
        return ' L"%s"' % w[0].decode('utf-16le') if w else ' "%s"' % a[0].decode() if a else ''

    def disassemble(self, rva, size):
        base = self.pe.base
        # objdump gives up on some export tables (psmsrv.dll's has no ordinals), and does not need them.
        with tempfile.NamedTemporaryFile(suffix='.dll') as f:
            image = bytearray(self.pe.b)
            at = struct.unpack_from('<I', image, 0x3c)[0] + 24 + 112
            image[at:at + 8] = bytes(8)
            f.write(image)
            f.flush()
            text = subprocess.run([BIN + 'llvm-objdump', '-d', '--no-show-raw-insn', '--start-address=%#x' % (base + rva),
                                   '--stop-address=%#x' % (base + rva + size), f.name], capture_output=True, text=True).stdout
        page = {}
        for line in text.splitlines():
            m = re.match(r'\s*([0-9a-f]+):\s+(\S+)\s*(.*)', line)
            if not m:
                continue
            at, op, args = int(m[1], 16) - base, m[2], re.sub(r'\s*<.*?>|\s*//.*', '', m[3])
            note = ''
            t = re.search(r'0x([0-9a-f]+)$', args)
            if (op.startswith('b') or op.startswith(('cb', 'tb'))) and t:
                target = int(t[1], 16) - base
                args = args[:t.start()] + (self.name(target) if op == 'bl' or not rva <= target < rva + size else '%x' % target)
            elif op == 'adrp' and t:
                page[args.split(',')[0]] = int(t[1], 16) - base
            else:
                a = re.match(r'(\w+), (\w+), #(0x[0-9a-f]+|\d+)$', args) if op == 'add' else re.match(r'(\w+), \[(\w+)(?:, #(0x[0-9a-f]+|\d+))?\]', args)
                if a and a[2] in page:
                    target = page[a[2]] + int(a[3] or '0', 0)
                    note = '   ; ' + self.name(target) + (self.string(target) if op == 'add' else '')
                if a and a[1] in page and not op.startswith('st'):
                    page.pop(a[1])
            print('%8x  %-7s %s%s' % (at, op, args, note))

    def words(self):
        for n, va, vs, rp, rs in self.pe.sections:
            if n in ('.text', 'RT', 'PAGE', 'INIT') or n.startswith('.text'):
                size = min(vs, rs) & ~3
                yield va, struct.unpack_from('<%dI' % (size // 4), self.pe.b, rp)

    def references(self, target):
        for va, code in self.words():
            page = {}
            for i, w in enumerate(code):
                at = va + 4 * i
                if w & 0x7C000000 == 0x14000000 and at + 4 * sign(w & 0x3ffffff, 26) == target:
                    yield at
                elif w & 0x9F000000 == 0x90000000:
                    page[w & 31] = (at & ~0xfff) + (sign((w >> 5 & 0x7ffff) << 2 | w >> 29 & 3, 21) << 12)
                elif w & 0xFF800000 == 0x91000000 and w >> 5 & 31 in page:  # add
                    imm = (w >> 10 & 0xfff) << (12 if w >> 22 & 1 else 0)
                    if page[w >> 5 & 31] + imm == target:
                        yield at
                elif w & 0x3B000000 == 0x39000000 and w >> 5 & 31 in page:  # load or store, unsigned offset
                    if page[w >> 5 & 31] + ((w >> 10 & 0xfff) << (w >> 30)) == target:
                        yield at


if __name__ == '__main__':
    image, what = Image(sys.argv[1]), sys.argv[2]
    if what == '-s':
        for name, rva in sorted(image.by_name.items()):
            if sys.argv[3].lower() in name.lower():
                print('%8x  %s' % (rva, name))
    elif what in ('-x', '-u'):
        targets = [image.find(sys.argv[3])] if what == '-x' else []
        if what == '-u':
            for enc in ('utf-16le', 'latin1'):
                s, at = sys.argv[3].encode(enc), -1
                while (at := image.pe.b.find(s, at + 1)) >= 0:
                    targets += [va + at - rp for _, va, _, rp, rs in image.pe.sections if rp <= at < rp + rs]
        for t in targets:
            for at in image.references(t):
                print('%8x  %s  -> %x' % (at, image.name(at), t))
    else:
        start = image.find(what)
        image.disassemble(start, int(sys.argv[3], 0) if len(sys.argv) > 3 else image.end(start) - start)
