#!/usr/bin/env python3
"""Prints structure layouts from a PDB with types (needs llvm-pdbutil).

layout.py PDB NAME...        members with offsets, nested structures expanded one level with -r
layout.py -r PDB NAME..."""
import os
import re
import subprocess
import sys

TOOL = os.environ.get('LLVM_PDBUTIL') or '/opt/homebrew/opt/llvm@22/bin/llvm-pdbutil'


class Types:
    def __init__(self, pdb):
        text = subprocess.run([TOOL, 'dump', '--types', pdb], capture_output=True, text=True, check=True).stdout
        self.rec, self.by_name, cur = {}, {}, None
        for line in text.splitlines():
            m = re.match(r'\s+(0x[0-9A-F]+) \| (LF_\w+) \[size = \d+\](?: `(.*)`)?', line)
            if m:
                cur = self.rec[int(m[1], 16)] = {'kind': m[2], 'name': m[3], 'lines': []}
            elif cur is not None:
                cur['lines'].append(line.strip())
        for i, r in self.rec.items():
            r['text'] = ' '.join(r['lines'])
            if r['kind'] in ('LF_STRUCTURE', 'LF_UNION', 'LF_CLASS', 'LF_ENUM') and 'forward ref' not in r['text']:
                self.by_name[r['name']] = i

    def field_list(self, r):
        m = re.search(r'field list: (0x[0-9A-F]+)', r['text'])
        return self.rec[int(m[1], 16)] if m else None

    def size(self, r):
        m = re.search(r'sizeof (\d+)', r['text'])
        return int(m[1]) if m else 0

    def describe(self, t):
        m = re.match(r'(0x[0-9A-F]+)(?: \((.*)\))?', t)
        if m[2]:
            return m[2]
        r = self.rec.get(int(m[1], 16))
        if not r:
            return m[1]
        k, text = r['kind'], r['text']
        if k == 'LF_POINTER':
            return self.describe(re.search(r'referent = (0x[0-9A-F]+(?: \([^)]*\))?)', text)[1]) + '*'
        if k == 'LF_MODIFIER':
            return self.describe(re.search(r'referent = (0x[0-9A-F]+(?: \([^)]*\))?)', text)[1])
        if k == 'LF_ARRAY':
            return self.describe(re.search(r'element type: (0x[0-9A-F]+(?: \([^)]*\))?)', text)[1]) + '[%s bytes]' % re.search(r'size: (\d+)', text)[1]
        if k == 'LF_BITFIELD':
            return 'bits %s+%s' % re.search(r'bit offset = (\d+), # bits = (\d+)', text).groups()
        return r['name'] or k

    def members(self, name):
        """[(offset, name, type)]"""
        out, fl = [], self.field_list(self.rec[self.by_name[name]])
        while fl:
            for l in fl['lines']:
                m = re.search(r'LF_MEMBER \[name = `(.*?)`, Type = (0x[0-9A-F]+(?: \([^)]*\))?), offset = (\d+)', l)
                if m:
                    out.append((int(m[3]), m[1], self.describe(m[2])))
                m = re.search(r'LF_ENUMERATE \[(\S+) = (-?\d+)\]', l)
                if m:
                    out.append((int(m[2]), m[1], ''))
            m = re.search(r'LF_INDEX.*?(0x[0-9A-F]+)', fl['text'])
            fl = self.rec[int(m[1], 16)] if m else None
        return out


if __name__ == '__main__':
    args = sys.argv[1:]
    deep = '-r' in args
    args = [a for a in args if a != '-r']
    types = Types(args[0])
    for name in args[1:]:
        if name not in types.by_name:
            print('%s: not there' % name)
            continue
        print('%s, %#x bytes' % (name, types.size(types.rec[types.by_name[name]])))
        for off, member, kind in types.members(name):
            print('  %#6x %-36s %s' % (off, member, kind))
            inner = kind.rstrip('*')
            if deep and inner == kind and inner in types.by_name and types.rec[types.by_name[inner]]['kind'] != 'LF_ENUM':
                for o2, m2, k2 in types.members(inner):
                    print('  %#6x     .%-32s %s' % (off + o2, m2, k2))
