#!/usr/bin/env python3
"""Which information classes and device control codes do a build's programs ask for?

classes.py DIR [SERVICE...]   scans the ARM64 images in DIR for calls of the services with a constant class
and prints: service, class, how many calls, in which images. Classes that are computed count as '?'."""
import array
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE  # noqa: E402

# Which argument is the class.
ARG = {'NtQuerySystemInformation': 0, 'NtQuerySystemInformationEx': 0, 'NtSetSystemInformation': 0, 'NtPowerInformation': 0,
       'NtTraceControl': 0, 'NtQueryLicenseValue': None, 'NtApphelpCacheControl': 0,
       'NtQueryInformationProcess': 1, 'NtSetInformationProcess': 1, 'NtQueryInformationThread': 1, 'NtSetInformationThread': 1,
       'NtQueryInformationToken': 1, 'NtSetInformationToken': 1, 'NtQueryInformationJobObject': 1, 'NtSetInformationJobObject': 1,
       'NtQueryKey': 1, 'NtSetInformationKey': 1, 'NtQuerySection': 1, 'NtQueryObject': 1, 'NtSetInformationObject': 1,
       'NtAlpcSetInformation': 1, 'NtAlpcQueryInformation': 1, 'NtAlpcQueryInformationMessage': 2, 'NtQueryEvent': 1,
       'NtQueryTimer': 1, 'NtSetTimerEx': 1, 'NtQueryVirtualMemory': 2, 'NtSetInformationVirtualMemory': 1,
       'NtQueryInformationFile': 4, 'NtSetInformationFile': 4, 'NtQueryVolumeInformationFile': 4, 'NtQueryDirectoryFile': None,
       'NtSetInformationWorkerFactory': 1, 'NtQueryWnfStateNameInformation': 1, 'NtManagePartition': 2,
       'NtQuerySecurityAttributesToken': None, 'NtSystemDebugControl': 0, 'NtUmsThreadYield': None,
       'DeviceIoControl': 1, 'NtDeviceIoControlFile': 5, 'NtFsControlFile': 5}


def bitmask(w):
    """The value of a logical immediate (ORR Rd, ZR, #imm is how small constants are often made)."""
    n, immr, imms = w >> 22 & 1, w >> 16 & 63, w >> 10 & 63
    bits = (n << 6 | (~imms & 63)).bit_length() - 1
    if bits < 1:
        return None
    size = 1 << bits
    s, r = imms & (size - 1), immr & (size - 1)
    v = (1 << (s + 1)) - 1
    v = (v >> r | v << (size - r)) & ((1 << size) - 1)
    while size < 64:
        v |= v << size
        size *= 2
    return v if w >> 31 else v & 0xffffffff


def constant(code, i, reg):
    """What reg holds at instruction i, looking back over straight code."""
    high = 0  # what a movk after it adds
    for k in range(i - 1, max(i - 60, -1), -1):
        w = code[k]
        if w & 31 == reg:
            if w & 0x7F800000 == 0x72800000:  # movk
                high |= (w >> 5 & 0xffff) << (16 * (w >> 21 & 3))
                continue
            if w & 0xFF000000 == 0x18000000:  # ldr from the pool behind the function
                at = k + ((w >> 5 & 0x7ffff) ^ 0x40000) - 0x40000
                return code[at] if 0 <= at < len(code) else None
            if w & 0x7F800000 == 0x52800000:  # movz
                return high | (w >> 5 & 0xffff) << (16 * (w >> 21 & 3))
            if w & 0x7F800000 == 0x12800000:  # movn
                return ~((w >> 5 & 0xffff) << (16 * (w >> 21 & 3))) & 0xffffffff
            if w & 0x7F8003E0 == 0x320003E0:
                return bitmask(w)
            if w & 0x7FE0FFE0 == 0x2A0003E0:  # mov from a register
                src = w >> 16 & 31
                return 0 if src == 31 else constant(code, k, src)
            if w & 0x3B000000 != 0x39000000 and w & 0x7C000000 != 0x14000000 and w >> 24 & 0x7F not in (0x34, 0x35, 0x36, 0x37, 0x54):
                if w & 0x3E000000 != 0x28000000:  # stores have the register as a source
                    return None
        if w & 0xFFFFFC1F == 0xD63F0000 or w & 0xFC000000 == 0x94000000:  # a call in between
            if reg < 18:
                return None
    return None


def scan(path):
    pe = PE(path)
    if pe.machine != 0xaa64:
        return
    iat, stubs = {}, {}
    name = os.path.basename(path).lower()
    if name == 'ntdll.dll':
        for n, rva, fwd in pe.exports():
            real = 'Nt' + n[2:] if n[:2] == 'Zw' else n
            if real in ARG:
                stubs[rva] = real
    else:
        rva = pe.dirs[1][0]
        while rva and pe.u32(rva + 12):
            t, a = pe.u32(rva), pe.u32(rva + 16)
            while pe.u32(t):
                if not pe.u32(t + 4) >> 31:
                    n = pe.cstr(pe.u32(t) + 2)
                    n = 'Nt' + n[2:] if n[:2] == 'Zw' else n
                    if n in ARG:
                        iat[a] = n
                t, a = t + 8, a + 8
            rva += 20
        if not iat:
            return
    for sec, va, vs, rp, rs in pe.sections:
        if sec not in ('.text', 'RT', 'PAGE', 'fothk') and not sec.startswith('.text'):
            continue
        code = array.array('I', pe.b[rp:rp + (min(vs, rs) & ~3)])
        sites = []
        if stubs:
            for i, w in enumerate(code):
                if w & 0xFC000000 != 0x94000000:
                    continue
                off = w & 0x3ffffff
                off -= (off >> 25) << 26
                n = stubs.get(va + 4 * (i + off))
                if n:
                    sites.append((i, n))
        low = {a & 0xfff for a in iat}
        add = [i for i, w in enumerate(code) if w & 0xFFC00000 == 0x91000000 and (w >> 10 & 0xfff) in low] if iat else []
        for i in add:
            w = code[i]
            rn, rd, imm = w >> 5 & 31, w & 31, w >> 10 & 0xfff
            page = None
            for k in range(i - 1, max(i - 400, -1), -1):
                x = code[k]
                if x & 0x9F00001F == 0x90000000 | rn:
                    d = (x >> 5 & 0x7ffff) << 2 | x >> 29 & 3
                    page = ((va + 4 * k) & ~0xfff) + ((d - (d >> 20 << 21)) << 12)
                    break
            n = page is not None and iat.get(page + imm)
            if not n:
                continue
            fn = None
            for k in range(i + 1, min(i + 60, len(code))):
                x = code[k]
                if x & 0xFFFFFFE0 & ~0x3E0 == 0xC8DFFC00 and x >> 5 & 31 == rd:  # ldar
                    fn = x & 31
                elif x & 0xFFFFFFE0 & ~0x3E0 == 0xF9400000 and x >> 5 & 31 == rd:  # ldr
                    fn = x & 31
                elif fn is not None and (x & 0xFFFFFC1F == 0xD63F0000 or x & 0xFFFFFC1F == 0xD61F0000) and x >> 5 & 31 == fn:
                    sites.append((k, n))
                    break
        for i, n in sites:
            yield n, (constant(code, i, ARG[n]) if ARG[n] is not None else None)


if __name__ == '__main__':
    want, found = set(sys.argv[2:]), collections.defaultdict(collections.Counter)
    for d, _, files in os.walk(sys.argv[1]):
        for f in sorted(files):
            if f.lower().endswith(('.dll', '.exe')):
                path = os.path.join(d, f)
                try:
                    for n, v in scan(path):
                        if not want or n in want:
                            found[n, '?' if v is None else v][f.lower()] += 1
                except Exception as e:  # not an image
                    print('%s: %s' % (f, e), file=sys.stderr)
    for (n, v), where in sorted(found.items(), key=lambda x: (x[0][0], 1 << 40 if x[0][1] == '?' else x[0][1])):
        print('%-32s %-10s %4d  %s' % (n, v if v == '?' or v < 1000 else hex(v), sum(where.values()),
                                       ' '.join('%s' % k for k, _ in where.most_common(12)) + (' +%d' % (len(where) - 12) if len(where) > 12 else '')))
