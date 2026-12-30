#!/usr/bin/env python3
"""Texts for the events in a kernel log that was written with POCKETNT_ETW.

etwnames.py LOG IMAGE...   prints the log's "[etw]" lines with the text that the message table of one of these images has
                           for the event's number. Events of TraceLogging bring their names themselves.
The providers of an image: etwnames.py - IMAGE..."""
import re
import struct
import sys
import uuid


class Resources:
    def __init__(self, path):
        d = self.d = open(path, 'rb').read()
        pe = struct.unpack_from('<I', d, 0x3C)[0]
        count, opt = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
        self.sections = [struct.unpack_from('<8sIIII', d, pe + 24 + opt + 40 * i) for i in range(count)]
        self.base = next((s[4] for s in self.sections if s[0].startswith(b'.rsrc')), None)

    def entries(self, at):
        named, ids = struct.unpack_from('<HH', self.d, self.base + at + 12)
        return [struct.unpack_from('<II', self.d, self.base + at + 16 + 8 * k) for k in range(named + ids)]

    def data(self, kind):
        """What there is of one type of resource, as offsets into the file."""
        for t, down in self.entries(0) if self.base else []:
            if t != kind:
                continue
            for _, names in self.entries(down & 0x7FFFFFFF):
                for _, leaf in self.entries(names & 0x7FFFFFFF):
                    rva = struct.unpack_from('<I', self.d, self.base + leaf)[0]
                    yield next(rva - va + raw for _, vs, va, rs, raw in self.sections if va <= rva < va + max(vs, rs))

    def messages(self):
        d = self.d
        for table in self.data(11):
            for k in range(struct.unpack_from('<I', d, table)[0]):
                low, high, at = struct.unpack_from('<III', d, table + 4 + 12 * k)
                at += table
                for number in range(low, high + 1):
                    size, wide = struct.unpack_from('<HH', d, at)
                    yield number, d[at + 4:at + size].decode('utf-16-le' if wide else 'latin1').rstrip('\0\r\n')
                    at += size

    def providers(self):
        at = self.d.find(b'CRIM')
        if at < 0:
            return []
        count = struct.unpack_from('<I', self.d, at + 12)[0]
        return [uuid.UUID(bytes_le=self.d[at + 16 + 20 * k:at + 32 + 20 * k]) for k in range(min(count, 64))]

    def logging_providers(self):
        """Those of TraceLogging: {u8 4, GUID, u16 size from here, name}."""
        for m in re.finditer(rb'(?s)\x04(.{16})(..)([\x20-\x7e]{4,80})\0', self.d):
            size = struct.unpack('<H', m[2])[0]
            if len(m[3]) + 3 <= size < len(m[3]) + 64 and b'.' in m[3]:
                yield f'{uuid.UUID(bytes_le=m[1])} {m[3].decode()}'


images = [Resources(p) for p in sys.argv[2:]]
if sys.argv[1] == '-':
    for path, image in zip(sys.argv[2:], images):
        print(path, *image.providers(), *image.logging_providers(), sep='\n    ')
    sys.exit()
texts = {(str(p)[:8], n & 0xFFFF): t for i in images for p in i.providers() for n, t in i.messages() if n >> 28 == 0xB}
for line in open(sys.argv[1], errors='replace'):
    m = re.search(r'\[etw\] (\S+) event (\d+) .*?\((.*)\)$', line)
    if not m:
        continue
    fields = m[3].split(', ')
    text = texts.get((m[1], int(m[2])))
    if text:
        text = re.sub(r'%(\d+)(!\w+!)?', lambda f: fields[int(f[1]) - 1] if int(f[1]) <= len(fields) else f[0], text)
    print(line.split('[etw]')[0] + (text or line.split('[etw]')[1].strip()))
