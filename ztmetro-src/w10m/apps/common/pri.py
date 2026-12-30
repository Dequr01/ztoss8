"""pri.py: writes a resources.pri with the names that Windows shows outside the app (list, tiles, settings) in several languages,
and the pictures' paths. The layout was read from the small files of the image; `pri.py FILE` shows such a file.
The checksum of the schema is left zero: see apps/common/README.md."""
import struct, sys

pad = lambda b: b + bytes(-len(b) % 8)
wide = lambda s: (s + '\0').encode('utf-16le')


def section(name, body):
    body = pad(body); size = len(body) + 40  # head 32, tail 8
    return name, struct.pack('<16sIHHII', name, 0, 0, 0, size, 0) + body + struct.pack('<II', 0xdef5fade, size)


def names(tree):
    """The tree of names: ([(name, parent, is scope, index)], [the children's range of each scope])."""
    nodes, scopes, items, level = [('', 0, True, 0)], [None], 0, [(0, tree)]
    while level:
        below = []
        for at, d in level:
            kids = sorted(d.items(), key=lambda k: k[0].upper())
            scopes[nodes[at][3]] = (at, len(kids), len(nodes))
            for name, v in kids:
                if isinstance(v, dict): nodes.append((name, at, True, len(scopes))); scopes.append(None); below.append((len(nodes)-1, v))
                else: nodes.append((name, at, False, items)); items += 1
        level = below
    return nodes, scopes, items


def write(package, languages, strings, files):
    """strings: {name: [text in each language]}, the first language is the one for all others; files: paths in the package."""
    tree = {'Resources': {n: t for n, t in strings.items()}}
    for f in files:
        d = tree.setdefault('Files', {})
        for part in f.split('\\')[:-1]: d = d.setdefault(part, {})
        d[f.split('\\')[-1]] = f
    # Decisions: 0 nothing, 1 always the same, 2 by language.
    n = len(languages); text, distinct = b'\0\0', [struct.pack('<HHHHI', 0, 0, 0, 1, 0)]
    for l in languages: distinct.append(struct.pack('<HHHHI', 2, 0, 0, 10, len(text)//2)); text += wide(l.upper())
    table = [0]+list(range(1, n+1))  # numbers of the qualifiers and of the sets are the same here
    decision = struct.pack('<6H', n+1, n+1, n+1, 3, len(table), len(text)//2) + struct.pack('<6H', 0, 0, 0, 1, 1, n)
    decision += struct.pack('<HH', 0, 0) + b''.join(struct.pack('<HH', i+1, 1) for i in range(n))
    decision += struct.pack('<4H', 0, 0, 0, 0) + b''.join(struct.pack('<4H', i+1, 700, 0 if i else 1000, 0) for i in range(n))
    decision += b''.join(distinct) + struct.pack('<%dH' % len(table), *table) + text

    nodes, scopes, count = names(tree); chars, where, full, value = b'\0', [], [], {}
    for name, parent, scope, index in nodes:
        where.append(len(chars) if name else 0); chars += name.encode('ascii')+b'\0' if name else b''
        full.append(len(name)+(full[parent]+1 if parent else 0) if full else 0)
    chars += bytes(-len(chars) % 4); body = b''
    for i, (name, parent, scope, index) in enumerate(nodes):
        body += struct.pack('<HHHBBHH', parent, full[i], ord(name[0].upper()) if name else 0, len(name), (0x30 if name else 0x10) if scope else 0x20, where[i], index)
    for at, kids, first in scopes: body += struct.pack('<4H', at, kids, first if kids else 0, 0)
    body += struct.pack('<%dH' % count, *[i for i, x in enumerate(nodes) if not x[2]]) + chars
    unique = 'ms-appx://%s/' % package
    schema = struct.pack('<4H', 1, len(unique)+1, len(package)+1, 0) + b'[def_hnamesx]  \0' + struct.pack('<HHIIII', 1, 0, 0, 0, len(scopes), count) + wide(unique) + wide(package)
    schema += struct.pack('<HHH', 0, max(full)+1, 0) + struct.pack('<6I', len(nodes), len(scopes), count, 0, len(pad(bytes(28)+body)), len(chars)) + body

    # The values, in the order of the items' numbers.
    values = []
    def collect(d, level):
        while level:
            below = []
            for x in level:
                for name, v in sorted(x.items(), key=lambda k: k[0].upper()):
                    if isinstance(v, dict): below.append(v)
                    else: values.append(v)
            level = below
    collect(None, [tree]); entries, data, infos, cands = [], b'', [], []
    for v in values:
        infos.append(struct.pack('<HH', 2 if isinstance(v, list) else 1, len(cands)))
        for t in v if isinstance(v, list) else [v]:
            b = wide(t) if isinstance(v, list) else t.encode('ascii')+b'\0'; cands.append(struct.pack('<BBHHH', 1, 0 if isinstance(v, list) else 5, 0, len(entries), 4))
            entries.append(struct.pack('<HH', len(data), len(b))); data += b+bytes(-len(b) % 4)
    items = struct.pack('<IHHI', 0, len(entries), 0, len(data)) + b''.join(entries) + data
    kinds = b''.join(struct.pack('<II', 4, k) for k in range(7))
    resources = struct.pack('<8HIIII', 0, 0, 2, 0, 0, 7, 1, 1, count, len(cands), 0, 0) + kinds + struct.pack('<4H', 0, 0, count, 0) + b''.join(infos) + b''.join(cands)
    about = struct.pack('<10H', 1, 0xffff, 0, 1, 1, 1, 3, 0, 1, 0) + struct.pack('<4H', 2, 0, 3, 4)

    parts = [section(b'[mrm_decn_info]\0', decision), section(b'[mrm_pridescex]\0', about), section(b'[mrm_hschemaex] ', schema), section(b'[mrm_res_map2_]\0', resources), section(b'[mrm_dataitem] \0', items)]
    toc, at = b'', 0
    for name, b in parts: toc += struct.pack('<16sHHIII', name, 0, 0, 0, at, len(b)); at += len(b)
    size = 32+len(toc)+at+16
    return struct.pack('<8sHHIIIHHI', b'mrm_pri2', 0, 1, size, 32, 32+len(toc), len(parts), 0xffff, 0) + toc + b''.join(b for _, b in parts) + struct.pack('<II8s', 0xdefffade, size, b'mrm_pri2')


def show(b):
    u16 = lambda o, n=1: struct.unpack_from('<%dH' % n, b, o); u32 = lambda o, n=1: struct.unpack_from('<%dI' % n, b, o)
    print('size', len(b), 'said', u32(12)[0]); start = u32(20)[0]
    for i in range(u16(24)[0]):
        o = 32+32*i; name = b[o:o+16].rstrip(b'\0 ').decode(); at, size = u32(o+24, 2); p = start+at+32; end = start+at+size-8
        print(name, 'at', hex(start+at), 'size', size, 'tail', hex(u32(end)[0]), u32(end+4)[0])
        if name == '[mrm_decn_info]':
            nd, nq, ns, nc, nt, nw = u16(p, 6); q = p+12
            for what, k, n in (('decisions', 2, nc), ('sets', 2, ns), ('qualifiers', 4, nq), ('distinct', 6, nd)): print('  ', what, [u16(q+2*k*j, k) for j in range(n)]); q += 2*k*n
            print('   table', u16(q, nt), 'text', b[q+2*nt:q+2*nt+2*nw].decode('utf-16le').split('\0'))
        if name == '[mrm_hschemaex]':
            _, a, c, _ = u16(p, 4); print('  ', b[p+8:p+24], 'version', u16(p+24, 2), u32(p+28), 'checksum %08x' % u32(p+32)[0], 'scopes, items', u32(p+36, 2)); q = p+44
            print('  ', b[q:q+2*a].decode('utf-16le'), b[q+2*a:q+2*a+2*c].decode('utf-16le')); q += 2*(a+c); print('   head', u16(q, 3), u32(q+6, 6)); n, s, it, uw, _, asc = u32(q+6, 6); q += 30
            t = q+12*n+8*s+2*it; t2 = t+2*uw
            for j in range(n):
                par, fl, first, ln, fg, off, idx = struct.unpack_from('<HHHBBHH', b, q+12*j); off |= (fg & 15) << 16
                print('    ', j, 'parent', par, 'full', fl, 'flags', hex(fg), 'index', idx, b[t2+off:t2+off+ln].decode() if fg & 0x20 or not ln else b[t+2*off:t+2*off+2*ln].decode('utf-16le'))
            print('   scopes', [u16(q+12*n+8*j, 4) for j in range(s)], 'items', u16(q+12*n+8*s, it))
        if name == '[mrm_pridescex]': print('  ', u16(p, (end-p)//2))
        if name == '[mrm_res_map2_]':
            h = u16(p, 8); k = u32(p+16, 4); print('  ', h, k); q = p+32+h[3]+h[0]; print('   kinds', [u32(q+8*j, 2) for j in range(h[5])]); q += 8*h[5]
            print('   groups', [u16(q+4*j, 2) for j in range(h[6])], [u16(q+4*h[6]+4*j, 2) for j in range(h[7])]); q += 4*(h[6]+h[7]); print('   infos', [u16(q+4*j, 2) for j in range(k[0])]); q += 4*k[0]
            print('   candidates', [struct.unpack_from('<BBHHH', b, q+8*j) for j in range(k[1])])
        if name == '[mrm_dataitem]':
            _, ns, nb, ln = struct.unpack_from('<IHHI', b, p); q = p+12; t = q+4*ns+8*nb
            for j in range(ns): o, l = u16(q+4*j, 2); print('    ', j, o, l, b[t+o:t+o+l])


if __name__ == '__main__': show(open(sys.argv[1], 'rb').read())
