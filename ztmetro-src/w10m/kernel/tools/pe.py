"""A small reader for PE images: sections, exports, the debug directory, system call stubs."""
import struct


class PE:
    def __init__(self, path):
        with open(path, 'rb') as f:
            self.b = b = f.read()
        o = struct.unpack_from('<I', b, 0x3c)[0]
        self.machine, n, self.timestamp, _, _, so, _ = struct.unpack_from('<HHIIIHH', b, o + 4)
        opt = o + 24
        self.pe64 = struct.unpack_from('<H', b, opt)[0] == 0x20b
        self.base = struct.unpack_from('<Q' if self.pe64 else '<I', b, opt + (24 if self.pe64 else 28))[0]
        dd = opt + (112 if self.pe64 else 96)
        count = struct.unpack_from('<I', b, dd - 4)[0]
        self.dirs = [struct.unpack_from('<II', b, dd + 8 * i) for i in range(count)]
        self.sections = []
        for i in range(n):
            name, vs, va, rs, rp = struct.unpack_from('<8sIIII', b, opt + so + 40 * i)
            self.sections.append((name.rstrip(b'\0').decode('latin1'), va, vs, rp, rs))

    def off(self, rva):
        for _, va, vs, rp, rs in self.sections:
            if va <= rva < va + max(vs, rs):
                return rva - va + rp if rva - va < rs else None
        return None

    def u32(self, rva):
        o = self.off(rva)
        return struct.unpack_from('<I', self.b, o)[0] if o is not None else 0

    def cstr(self, rva):
        o = self.off(rva)
        return self.b[o:self.b.index(b'\0', o)].decode('latin1')

    def section(self, name):
        for n, _, vs, rp, rs in self.sections:
            if n == name:
                return self.b[rp:rp + min(vs, rs)]
        return b''

    def exports(self):
        """[(name, rva, forwarder or None)]"""
        rva, size = self.dirs[0]
        if not rva:
            return []
        o = self.off(rva)
        _, _, _, _, _, nf, nn, af, an, ao = struct.unpack_from('<IIIIIIIIII', self.b, o)
        out = []
        for i in range(nn):
            name = self.cstr(self.u32(an + 4 * i))
            index = struct.unpack_from('<H', self.b, self.off(ao + 2 * i))[0]
            f = self.u32(af + 4 * index)
            out.append((name, f, self.cstr(f) if rva <= f < rva + size else None))
        return out

    def imports(self):
        """{dll: [names]}"""
        out = {}
        rva = self.dirs[1][0]
        while rva and self.u32(rva + 12):
            dll = self.cstr(self.u32(rva + 12)).lower()
            t = self.u32(rva) or self.u32(rva + 16)
            step, flag = (8, 1 << 63) if self.pe64 else (4, 1 << 31)
            while True:
                o = self.off(t)
                v = struct.unpack_from('<Q' if self.pe64 else '<I', self.b, o)[0]
                if not v:
                    break
                out.setdefault(dll, []).append('#%d' % (v & 0xffff) if v & flag else self.cstr((v & 0x7fffffff) + 2))
                t += step
            rva += 20
        return out

    def pdb(self):
        """(name, guid + age as the symbol server spells it) or None"""
        rva, size = self.dirs[6]
        for i in range(size // 28):
            o = self.off(rva) + 28 * i
            kind, length, _, raw = struct.unpack_from('<IIII', self.b, o + 12)
            if kind == 2 and self.b[raw:raw + 4] == b'RSDS':
                a, b, c = struct.unpack_from('<IHH', self.b, raw + 4)
                d = self.b[raw + 12:raw + 20].hex().upper()
                age = struct.unpack_from('<I', self.b, raw + 20)[0]
                name = self.b[raw + 24:self.b.index(b'\0', raw + 24)].decode('latin1')
                return name, '%08X%04X%04X%s%X' % (a, b, c, d, age)
        return None

    def syscalls(self):
        """{name: number} of the exported ARM64 stubs (svc #n)"""
        out = {}
        for name, rva, fwd in self.exports():
            if fwd is None and self.machine == 0xaa64:
                insn = self.u32(rva)
                if insn & 0xFFE0001F == 0xD4000001:
                    out[name] = insn >> 5 & 0xffff
        return out


if __name__ == '__main__':  # a .def file for an import library
    import os
    import sys
    print('LIBRARY', os.path.basename(sys.argv[1]))
    print('EXPORTS')
    for name, _, _ in PE(sys.argv[1]).exports():
        print('   ', name)
