#!/usr/bin/env python3
"""Reads the API set schema (version 6) and lists what a program loads.

apiset.py SCHEMA.DLL                 every contract and its host
apiset.py SCHEMA.DLL DIR IMAGE...    the import closure of the images; DIR holds the DLLs"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE  # noqa: E402


class Schema:
    def __init__(self, path):
        b = PE(path).section('.apiset')
        self.version, _, self.flags, count, entries, _, self.hash_factor = struct.unpack_from('<IIIIIII', b, 0)
        self.sets = {}
        text = lambda o, n: b[o:o + n].decode('utf-16le')
        for i in range(count):
            _, no, nl, hl, vo, vc = struct.unpack_from('<IIIIII', b, entries + 24 * i)
            hosts = []
            for k in range(vc):
                _, io, il, ho, hn = struct.unpack_from('<IIIII', b, vo + 20 * k)
                hosts.append((text(io, il), text(ho, hn)))
            self.sets[text(no, hl).lower()] = (text(no, nl), hosts)

    def resolve(self, dll):
        """The host of a contract, '' when it has none, None when dll is not a contract."""
        name = dll.lower().rsplit('.', 1)[0]
        if not name.startswith(('api-', 'ext-')):
            return None
        hit = self.sets.get(name.rsplit('-', 1)[0])
        if hit is None or not hit[1]:
            return ''
        return hit[1][0][1] if hit[1][0][0] == '' or len(hit[1]) == 1 else hit[1][-1][1]


if __name__ == '__main__':
    s = Schema(sys.argv[1])
    if len(sys.argv) == 2:
        print('version %d, %d sets' % (s.version, len(s.sets)))
        for k, (name, hosts) in sorted(s.sets.items()):
            print('%-60s %s' % (name, ', '.join(h or '-' if not i else '%s for %s' % (h, i) for i, h in hosts)))
        sys.exit()
    where = {}
    for root in sys.argv[2].split(':'):
        for f in os.listdir(root):
            where.setdefault(f.lower(), os.path.join(root, f))
    todo, seen = [(p, 'command line') for p in sys.argv[3:]], {}
    while todo:
        path, why = todo.pop()
        key = os.path.basename(path).lower()
        if key in seen:
            continue
        seen[key] = path
        for dll in PE(path).imports():
            host = s.resolve(dll)
            if host == '':
                print('no host: %s (for %s)' % (dll, key), file=sys.stderr)
                continue
            name = (host or dll).lower()
            if name in where:
                todo.append((where[name], key))
            elif name not in seen:
                seen[name] = None
                print('missing: %s (for %s)' % (name, key), file=sys.stderr)
    for k in sorted(seen):
        if seen[k]:
            print(seen[k])
