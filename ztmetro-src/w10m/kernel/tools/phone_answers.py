# phone_answers.py WIN32KBASE.SYS WIN32KMIN.SYS > src/dcomp/answers.inc
#
# win32kbase.sys leaves to win32kmin.sys, the rest of win32k on a phone, what differs between editions of Windows. Much of
# that a phone does not have, and win32kmin.sys has functions there that only return a constant. This lists them, read
# from their instructions: ANSWER(name, value) for "return value", ANSWER(name, 0) for those that return nothing.
# Functions with any other instruction are not listed. Nor are the tests "Is...Supported" (src/dcomp/image.cpp).
import struct, sys


class PE:
    def __init__(self, path):
        self.d = d = open(path, 'rb').read()
        self.pe = pe = struct.unpack_from('<I', d, 0x3C)[0]
        n, o = struct.unpack_from('<H', d, pe + 6)[0], pe + 24 + struct.unpack_from('<H', d, pe + 20)[0]
        self.sections = [struct.unpack_from('<4I', d, o + 40 * i + 8) for i in range(n)]
        self.dirs = pe + 24 + 112

    def at(self, rva):
        return next(rva - v + p for size, v, raw, p in self.sections if v <= rva < v + max(size, raw))

    def text(self, rva):
        o = self.at(rva)
        return self.d[o:self.d.index(b'\0', o)].decode()

    def word(self, rva):
        return struct.unpack_from('<I', self.d, self.at(rva))[0]

    def imports(self):
        t = struct.unpack_from('<I', self.d, self.dirs + 8)[0]
        while self.word(t + 12):
            names, dll = self.word(t) or self.word(t + 16), self.text(self.word(t + 12))
            while (v := struct.unpack_from('<Q', self.d, self.at(names))[0]):
                if not v >> 63:
                    yield dll, self.text(v + 2)
                names += 8
            t += 20

    def exports(self):
        e = struct.unpack_from('<I', self.d, self.dirs)[0]
        count, functions, names, ordinals = struct.unpack_from('<4I', self.d, self.at(e) + 24)
        for i in range(count):
            o = struct.unpack_from('<H', self.d, self.at(ordinals) + 2 * i)[0]
            yield self.text(self.word(names + 4 * i)), self.word(functions + 4 * o)


def constant(pe, rva):
    RET = 0xD65F03C0
    a = pe.word(rva)
    if a == RET:
        return 0
    if pe.word(rva + 4) != RET:
        return None
    if a & 0x7FE0001F == 0x52800000:  # movz w0/x0, #n
        return a >> 5 & 0xFFFF
    if a & 0xFFE0001F == 0x12800000:  # movn w0, #n
        return ~(a >> 5 & 0xFFFF) & 0xFFFFFFFF
    if a & 0xFFE0001F == 0x12A00000:  # movn w0, #n, lsl 16
        return ~((a >> 5 & 0xFFFF) << 16) & 0xFFFFFFFF
    if a & 0xFFE0001F == 0x52A00000:  # movz w0, #n, lsl 16
        return (a >> 5 & 0xFFFF) << 16
    if a & 0xFF00001F == 0x18000000:  # ldr w0, a word nearby
        return pe.word(rva + (a >> 5 & 0x7FFFF) * 4)
    return None


base, phone = PE(sys.argv[1]), PE(sys.argv[2])
have = dict(phone.exports())
print('// Made by tools/phone_answers.py from win32kbase.sys and win32kmin.sys of 10.0.15254 (ARM64). Not to be edited.')
for dll, name in sorted(set(base.imports()), key=lambda x: x[1]):
    if not dll.startswith('ext-ms-win-moderncore-win32k-') or name.startswith('Is') and name.endswith('Supported') or name not in have:
        continue
    if (v := constant(phone, have[name])) is not None:
        print('ANSWER(%s, 0x%x)' % (name if name.isidentifier() else '"%s"' % name, v))
