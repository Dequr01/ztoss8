"""winmd.py: C++ declarations of the Windows Runtime, read from the image's own Windows.WinMD. No Windows SDK.

What is declared is what a source text names: an interface, delegate, struct or enum by its short name (IButton), with
whatever it needs. Every name lies in its own namespace (Windows::UI::Xaml::Controls), and app.hpp opens the usual ones.

  * Interfaces are structs of pure virtual functions; their methods have the names of Microsoft's own headers
    (get_Content, put_Content, add_Click, CreateFileAsyncOverloadDefaultOptions).
  * A runtime class as an argument or result is a pointer to its default interface.
  * Delegates are IDelegate<IID, arguments...>, asynchronous operations carry the IID of their completion handler, so that
    on(), fn() and co_await in winrt.hpp need no IID from the caller.
  * piid<"IVector<Object>"> in a source gives the IID of a generic interface, its arguments by short name.

As a program: winmd.py WINMD NAME... prints what it knows about types, as a help while writing."""
import hashlib, re, struct, sys, uuid

PRIM = {2: ('b1', 'bool'), 3: ('c2', 'char16_t'), 4: ('i1', 'i8'), 5: ('u1', 'u8'), 6: ('i2', 'i16'), 7: ('u2', 'u16'),
        8: ('i4', 'i32'), 9: ('u4', 'u32'), 10: ('i8', 'i64'), 11: ('u8', 'u64'), 12: ('f4', 'float'), 13: ('f8', 'double'),
        14: ('string', 'HSTRING'), 0x1c: ('cinterface(IInspectable)', 'IInspectable*')}
# Generic interfaces that winrt.hpp declares by hand. For the asynchronous ones: their completion handler.
GENERIC = {'IVector', 'IVectorView', 'IIterable', 'IIterator', 'IMap', 'IMapView', 'IKeyValuePair', 'IReference', 'IObservableVector', 'IObservableMap'}
ASYNC = {'Windows.Foundation.IAsyncOperation`1': 'Windows.Foundation.AsyncOperationCompletedHandler`1',
         'Windows.Foundation.IAsyncOperationWithProgress`2': 'Windows.Foundation.AsyncOperationWithProgressCompletedHandler`2',
         'Windows.Foundation.IAsyncActionWithProgress`1': 'Windows.Foundation.AsyncActionWithProgressCompletedHandler`1'}
PINTERFACE = uuid.UUID('11f47ad5-7b73-42c0-abae-878b1e16adee')


class WinMD:
    def __init__(self, path):
        b = self.b = open(path, 'rb').read()
        pe = struct.unpack_from('<I', b, 60)[0]; nsec, ohs = struct.unpack_from('<H', b, pe+6)[0], struct.unpack_from('<H', b, pe+20)[0]
        opt = pe+24; dd = opt + (96 if struct.unpack_from('<H', b, opt)[0] == 0x10b else 112)
        secs = [struct.unpack_from('<IIII', b, opt+ohs+40*i+8) for i in range(nsec)]
        off = lambda rva: next(rva-va+ro for vs, va, rs, ro in secs if va <= rva < va+max(vs, rs))
        md = off(struct.unpack_from('<I', b, off(struct.unpack_from('<I', b, dd+14*8)[0])+8)[0])
        p = md+16+struct.unpack_from('<I', b, md+12)[0]; n = struct.unpack_from('<H', b, p+2)[0]; p += 4; heap = {}
        for _ in range(n):
            o = struct.unpack_from('<I', b, p)[0]; e = b.index(b'\0', p+8); heap[b[p+8:e].decode()] = md+o; p += 8+((e-p-8)//4+1)*4
        self.strings, self.blobs = heap['#Strings'], heap['#Blob']
        t = heap['#~']; hs = b[t+6]; valid = struct.unpack_from('<Q', b, t+8)[0]; p = t+24; rows = self.rows = [0]*64
        for i in range(64):
            if valid >> i & 1: rows[i] = struct.unpack_from('<I', b, p)[0]; p += 4
        S = 4 if hs & 1 else 2; G = 4 if hs & 2 else 2; B = 4 if hs & 4 else 2
        idx = lambda x: 4 if rows[x] >= 65536 else 2
        coded = lambda bits, *ts: 4 if max(rows[x] for x in ts) >= 1 << (16-bits) else 2
        T = coded(2, 2, 1, 0x1b)
        L = self.layout = {0: [2, S, G, G, G], 1: [coded(2, 0, 0x1a, 0x23, 1), S, S], 2: [4, S, S, T, idx(4), idx(6)], 3: [idx(4)], 4: [2, S, B],
            5: [idx(6)], 6: [4, 2, 2, S, B, idx(8)], 7: [idx(8)], 8: [2, 2, S], 9: [idx(2), T], 10: [coded(3, 2, 1, 0x1a, 6, 0x1b), S, B],
            11: [2, coded(2, 4, 8, 0x17), B],
            12: [coded(5, 6, 4, 1, 2, 8, 9, 0xa, 0, 0xe, 0x17, 0x14, 0x11, 0x1a, 0x1b, 0x20, 0x23, 0x26, 0x27, 0x28, 0x2a, 0x2c, 0x2b), coded(3, 6, 0xa), B],
            13: [coded(1, 4, 8), B], 14: [2, coded(2, 2, 6, 0x20), B], 15: [2, 4, idx(2)], 16: [4, idx(4)], 17: [B], 18: [idx(2), idx(0x14)], 19: [idx(0x14)],
            20: [2, S, T], 21: [idx(2), idx(0x17)], 22: [idx(0x17)], 23: [2, S, B], 24: [2, idx(6), coded(1, 0x14, 0x17)],
            25: [idx(2), coded(1, 6, 0xa), coded(1, 6, 0xa)], 26: [S], 27: [B]}
        self.at = {}
        for i in range(28):
            self.at[i] = p; p += rows[i]*sum(L[i])
        self.types, self.by_short = {}, {}
        for i in range(1, rows[2]+1):
            r = self.row(2, i); full = self.s(r[2])+'.'+self.s(r[1]); self.types[full] = i
            self.by_short.setdefault(short(full), []).append(full)
        self.attrs = {}
        for i in range(1, rows[12]+1):
            par, ty, val = self.row(12, i)
            if par & 31 in (0, 3, 5) and ty & 7 == 3:  # of a method, a type, an implemented interface; the constructor is a MemberRef
                m = self.row(10, ty >> 3)
                if m[0] & 7 == 1: self.attrs.setdefault((par & 31, par >> 5), []).append((self.tdr((m[0] >> 3) << 2 | 1), val))
        self.impls, self.consts = {}, {}
        for i in range(1, rows[9]+1): c, x = self.row(9, i); self.impls.setdefault(c, []).append((i, x))
        for i in range(1, rows[11]+1): t, par, val = self.row(11, i); self.consts[par] = val

    def row(self, tab, i):
        q = self.at[tab]+(i-1)*sum(self.layout[tab]); r = []
        for w in self.layout[tab]: r.append(int.from_bytes(self.b[q:q+w], 'little')); q += w
        return r
    def s(self, o): q = self.strings+o; return self.b[q:self.b.index(b'\0', q)].decode()
    def num(self, q):
        b, x = self.b, self.b[q]
        if x < 0x80: return x, q+1
        if x < 0xc0: return (x & 0x3f) << 8 | b[q+1], q+2
        return (x & 0x1f) << 24 | b[q+1] << 16 | b[q+2] << 8 | b[q+3], q+4
    def blob(self, o): n, q = self.num(self.blobs+o); return q
    def tdr(self, c):  # a TypeDefOrRef: TypeDef and TypeRef both have the name in column 1 and the namespace in 2
        if c & 3 > 1: return None
        r = self.row(1 if c & 1 else 2, c >> 2); return self.s(r[2])+'.'+self.s(r[1])
    def attr(self, kind, i, name): return next((v for c, v in self.attrs.get((kind, i), []) if c == 'Windows.Foundation.Metadata.'+name), None)
    def guid(self, name): q = self.blob(self.attr(3, self.types[name], 'GuidAttribute')); return uuid.UUID(bytes_le=self.b[q+2:q+18])
    def kind(self, name):
        r = self.row(2, self.types[name])
        if r[0] & 0x20: return 'interface'
        return {'System.Enum': 'enum', 'System.ValueType': 'struct', 'System.MulticastDelegate': 'delegate'}.get(self.tdr(r[3]) if r[3] else None, 'class')
    def range(self, tab, col, i, last): return self.row(tab, i)[col], (self.row(tab, i+1)[col] if i < self.rows[tab] else self.rows[last]+1)
    def implemented(self, name):
        for i, x in self.impls.get(self.types[name], []):
            yield (self.sig(self.blob(self.row(27, x >> 2)[0]))[0] if x & 3 == 2 else ('t', self.tdr(x))), self.attr(5, i, 'DefaultAttribute') is not None
    def default_of(self, name): return next((t for t, d in self.implemented(name) if d), None)
    def sig(self, q):
        e = self.b[q]; q += 1
        while e in (0x1f, 0x20): _, q = self.num(q); e = self.b[q]; q += 1
        if e == 0x10: ty, q = self.sig(q); return ('ref', ty), q
        if e == 0x1d: ty, q = self.sig(q); return ('array', ty), q
        if e in (0x11, 0x12): c, q = self.num(q); return ('t', self.tdr(c)), q
        if e == 0x13: k, q = self.num(q); return ('var', k), q
        if e == 0x15:
            c, q = self.num(q+1); n, q = self.num(q); a = []
            for _ in range(n): ty, q = self.sig(q); a.append(ty)
            return ('g', self.tdr(c), a), q
        return ('p', e), q
    def fields(self, name):
        a, e = self.range(2, 4, self.types[name], 4)
        return [(self.s(self.row(4, i)[1]), self.sig(self.blob(self.row(4, i)[2])+1)[0], self.consts.get(i << 2)) for i in range(a, e)]
    def enum_base(self, name): return PRIM[self.fields(name)[0][1][1]][1]
    def signature(self, ty):
        if ty[0] == 'p': return PRIM[ty[1]][0]
        if ty[0] == 'g': return 'pinterface({%s};%s)' % (self.guid(ty[1]), ';'.join(map(self.signature, ty[2])))
        name = ty[1]
        if name == 'System.Guid': return 'g16'
        k = self.kind(name)
        if k == 'interface': return '{%s}' % self.guid(name)
        if k == 'enum': return 'enum(%s;%s)' % (name, 'u4' if self.enum_base(name) == 'u32' else 'i4')
        if k == 'struct': return 'struct(%s;%s)' % (name, ';'.join(self.signature(f) for _, f, _ in self.fields(name)))
        if k == 'delegate': return 'delegate({%s})' % self.guid(name)
        return 'rc(%s;%s)' % (name, self.signature(self.default_of(name)))
    def piid(self, ty): return uuid.UUID(bytes=hashlib.sha1(PINTERFACE.bytes+self.signature(ty).encode()).digest()[:16], version=5)
    def methods(self, name):  # (name in Microsoft's headers, [(type, name, is a result)], result type or None)
        a, e = self.range(2, 5, self.types[name], 6)
        for i in range(a, e):
            r = self.row(6, i); m = self.s(r[3])
            if m == '.ctor': continue
            o = self.attr(0, i, 'OverloadAttribute')
            if o: n, q = self.num(self.blob(o)+2); m = self.b[q:q+n].decode()
            q = self.blob(r[4]); k, q = self.num(q+1); ret, q = self.sig(q); args = []
            first, last = r[5], (self.row(6, i+1)[5] if i < self.rows[6] else self.rows[8]+1)
            info = {x[1]: (x[0], self.s(x[2])) for x in (self.row(8, y) for y in range(first, last))}
            for j in range(k): ty, q = self.sig(q); f, pn = info.get(j+1, (1, 'a%d' % j)); args.append((ty, pn, bool(f & 2)))
            yield m, args, None if ret == ('p', 1) else ret
    def find(self, name):
        """The types with this short name, or the one with this full name."""
        return [name] if name in self.types else self.by_short.get(name, [])
    def parse(self, text):
        text = text.strip()
        if text in ('Object', 'String'): return ('p', 0x1c if text == 'Object' else 14)
        prim = {'Int32': 8, 'UInt32': 9, 'Double': 13, 'Single': 12, 'Boolean': 2, 'UInt64': 11, 'Int64': 10, 'UInt8': 5}
        if text in prim: return ('p', prim[text])
        m = re.match(r'([\w.]+)<(.*)>$', text)
        if not m:
            found = self.find(text)
            if len(found) != 1: raise SystemExit('winmd.py: %s: %s' % (text, 'which of '+', '.join(found) if found else 'no such type'))
            return ('t', found[0])
        args, depth, part = [], 0, ''
        for c in m.group(2):
            depth += (c == '<') - (c == '>')
            if c == ',' and not depth: args.append(part); part = ''
            else: part += c
        args.append(part)
        full = [f for n in (m.group(1),) for f in (self.find(n) if '.' not in n else [n+'`%d' % len(args)]) if f.endswith('`%d' % len(args))]
        if len(full) != 1: raise SystemExit('winmd.py: no single generic type for '+text)
        return ('g', full[0], [self.parse(a) for a in args])


def short(name): return re.sub(r'`\d+$', '', name).split('.')[-1]
def cpp(name): return '::'+re.sub(r'`\d+$', '', name).replace('.', '::')
def guid(g): h = g.hex; return '{0x%s, 0x%s, 0x%s, {%s}}' % (h[:8], h[8:12], h[12:16], ', '.join('0x'+h[i:i+2] for i in range(16, 32, 2)))


class Header:
    """Collects declarations in the order in which C++ wants them."""
    def __init__(self, md): self.md = md; self.out, self.done, self.forward, self.guids = [], set(), {}, {}
    def handler(self, ty):  # the name of a constant with the IID of a delegate
        g = self.md.guid(ty[1]) if ty[0] == 't' else self.md.piid(ty); n = 'iid_'+g.hex; self.guids[n] = guid(g); return n
    def ctype(self, ty, subst=()):
        if ty[0] == 'p': return PRIM[ty[1]][1]
        if ty[0] == 'var': return self.ctype(subst[ty[1]])
        if ty[0] == 'g':
            args = [self.ctype(a, subst) if a[0] == 'var' else self.ctype(a) for a in ty[2]]; n = short(ty[1])
            if ty[1] in ASYNC: return '%s<%s>*' % (n, ', '.join([self.handler(('g', ASYNC[ty[1]], ty[2]))]+args))
            if self.md.kind(ty[1]) == 'delegate': return self.delegate(ty)
            return '%s<%s>*' % (n, ', '.join(args)) if n in GENERIC else 'IInspectable*'
        name = ty[1]
        if name == 'System.Guid': return 'GUID'
        if name == 'Windows.Foundation.EventRegistrationToken': return 'EventRegistrationToken'
        if name == 'Windows.Foundation.HResult': return 'HRESULT'
        k = self.md.kind(name)
        if k in ('enum', 'struct'): self.need(name); return cpp(name)
        if k == 'delegate': return self.delegate(ty)
        if k == 'class':
            d = self.md.default_of(name)
            return self.ctype(d) if d else 'IInspectable*'
        ns, n = name.rsplit('.', 1); self.forward.setdefault(ns, set()).add(n); return cpp(name)+'*'
    def delegate(self, ty):
        invoke = next(args for m, args, _ in self.md.methods(ty[1]) if m == 'Invoke'); subst = ty[2] if ty[0] == 'g' else ()
        return 'IDelegate<%s>*' % ', '.join([self.handler(ty)]+[self.ctype(a, subst) for a, _, _ in invoke])
    def need(self, name):
        if name in self.done or name in ('Windows.Foundation.EventRegistrationToken', 'Windows.Foundation.HResult') or '`' in name: return
        self.done.add(name); md = self.md; k = md.kind(name); ns, n = name.rsplit('.', 1); ns = ns.replace('.', '::')
        if k == 'enum':
            f = md.fields(name); b = PRIM[f[0][1][1]][1]; q = lambda c: int.from_bytes(md.b[md.blob(c):md.blob(c)+4], 'little', signed=b == 'i32')
            self.out.append('namespace %s { enum class %s : %s { %s }; }' % (ns, n, b, ', '.join('%s = %d' % (a, q(c)) for a, _, c in f[1:])))
        elif k == 'struct':
            body = ' '.join('%s %s;' % (self.ctype(t), a) for a, t, _ in md.fields(name)); self.out.append('namespace %s { struct %s { %s }; }' % (ns, n, body))
        elif k == 'interface':
            lines = []
            for m, args, ret in md.methods(name):
                a = []
                for ty, pn, res in args:
                    pn += '_'
                    if ty[0] == 'array': a.append('u32 %sn, %s* %s' % (pn, self.ctype(ty[1]), pn))
                    elif ty[0] == 'ref' and ty[1][0] == 'array': a.append('u32* %sn, %s** %s' % (pn, self.ctype(ty[1][1]), pn))
                    elif ty[0] == 'ref' or res: a.append('%s* %s' % (self.ctype(ty[1] if ty[0] == 'ref' else ty), pn))
                    else: a.append('%s %s' % (self.ctype(ty), pn))
                if ret and ret[0] == 'array': a.append('u32* n, %s** result' % self.ctype(ret[1]))
                elif ret: a.append('%s* result' % self.ctype(ret))
                lines.append('    virtual HRESULT %s(%s) = 0;\n' % (m, ', '.join(a)))
            self.forward.setdefault(name.rsplit('.', 1)[0], set()).add(n)
            self.out.append('namespace %s { struct %s : IInspectable {\n    static constexpr GUID iid%s;\n%s}; }' % (ns, n, guid(md.guid(name)), ''.join(lines)))
        elif k == 'class': return
    def text(self, sources):
        words = set(re.findall(r'\b[A-Z]\w+\b', sources))
        for w in sorted(words):
            for full in self.md.find(w):
                if full.startswith('Windows.') and self.md.kind(full) in ('interface', 'enum', 'struct'): self.need(full)
        # What a named method takes and gives is wanted too: what it points to is asked for other interfaces.
        def reach(ty):
            if ty[0] == 'g': [reach(a) for a in ty[2]]
            elif ty[0] in ('ref', 'array'): reach(ty[1])
            elif ty[0] == 't' and ty[1] in self.md.types:
                k = self.md.kind(ty[1])
                if k == 'interface': self.need(ty[1])
                elif k == 'class' and self.md.default_of(ty[1]): reach(self.md.default_of(ty[1]))
        for i, m in sorted(set(re.findall(r'\b(I[A-Z]\w+)::(\w+)', sources))):
            for full in self.md.find(i):
                if self.md.kind(full) == 'interface' and '`' not in full:
                    for n, args, ret in self.md.methods(full):
                        if n == m: [reach(t) for t in [a[0] for a in args]+([ret] if ret else [])]
        special = []
        for t in sorted(set(re.findall(r'piid<"([^"]+)">', sources))):
            special.append('template <> inline constexpr GUID piid<"%s">%s;' % (t, guid(self.md.piid(self.md.parse(t)))))
        fwd = ['namespace %s { %s }' % (ns.replace('.', '::'), ' '.join('struct %s;' % n for n in sorted(ns_names))) for ns, ns_names in sorted(self.forward.items())]
        gs = ['inline constexpr GUID %s%s;' % x for x in sorted(self.guids.items())]
        return '\n'.join(["// Made by winmd.py from the image's Windows.WinMD. Do not edit.", '#pragma once'] + fwd + gs + self.out + special) + '\n'


if __name__ == '__main__':
    md = WinMD(sys.argv[1])
    for a in sys.argv[2:]:
        for full in md.find(a) or ['no '+a]:
            if full not in md.types: print(full); continue
            k = md.kind(full); print('%s %s' % (k, full)); h = Header(md)
            if k in ('interface', 'enum', 'struct'): h.need(full); print(h.out[-1])
            if k == 'class':
                for t, d in md.implemented(full): print('   ', '*' if d else ' ', short(t[1]) if t[0] == 't' else md.signature(t)[:60])
                for c, v in md.attrs.get((3, md.types[full]), []):
                    if c.endswith(('StaticAttribute', 'ActivatableAttribute', 'ComposableAttribute')):
                        q = md.blob(v)+2; n = md.b[q]; print('     ', c.split('.')[-1], md.b[q+1:q+1+n].decode() if md.b[q+n+1:q+n+2] and n > 8 else '')
