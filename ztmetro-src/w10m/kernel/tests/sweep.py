"""The translator of ARM32 code against QEMU's processor (Unicorn), for tests/arm32/sweep.c.

  sweep.py make SEED FILE [SCALE]     sweep.bin: pieces of Thumb code, their registers, and what QEMU makes of them
  sweep.py compare FILE OUT [all]     what "sweep.exe OUT" wrote, against the same: the differences by kind of instruction

tests/run.sh has the file of seed 32 (arm32/sweep.bin.gz, by "make" and "gzip -9n"). For more, tests/sweep_mac runs the same
on the Mac without the kernel: build it with CMake, then "sweep_mac FILE OUT" in place of sweep.exe.

Needs Capstone 5 and Unicorn 2.1, on the development machine only. A piece is
  - one instruction. They are drawn at random from all encodings; of each kind (name, types, sorts of operands) there are a
    few, of those that compute with floating point more, each in several states;
  - the same in an IT block;
  - an IT block, or none, of up to four instructions, for what one leaves to the next;
  - one that branches. It ends where it lands, all around being illegal instructions.
A state is all registers, with NZCV and the FPSCR (rounding mode, flush to zero, default NaN, alternative half
precision, flags); Q and GE cannot be set from outside, as Windows takes them out of a context (wowarmhw.dll), so that there are pieces
that set them first. Many values in it are those at which implementations differ: NaNs of both kinds, denormals, the largest
and the smallest numbers.

Left out is what no program can do or what has no defined result: see `defined`, each with the reason. Where QEMU and the
Arm manual (ARM DDI 0487, 0406) differ, the manual counts.
"""
import collections
import os
import random
import re
import struct
import sys

import capstone
from capstone import arm
from unicorn import *
from unicorn.arm_const import *

DATA, DATA_SIZE = 0x30000000, 0x4000
STACK, STACK_SIZE = 0x30100000, 0x20000
TOP = STACK + 0x18800
LOW = TOP - 0x1000
CODE, SLOTS, SLOT = 0x31000000, 2048, 32
ALONE, ALONE_SIZE = 0x31100000, 0x20000
HEAD, STATE, CASE, RESULT = struct.Struct('<4I'), struct.Struct('<18I32Q'), struct.Struct('<3I2H12H'), struct.Struct('<6I18I32Q')
ILLEGAL, FAULT = 0xC000001D, 0xC0000005
M = 0xFFFFFFFF


def fresh(i): return ((i * 0x01000193) ^ 0x5A5A1234) & M
def illegal(i): return 0xDE10 + (i * 37 & M) % 0x60


def rotated(h, words):
    for w in words:
        h = ((h ^ w) * 0x9E3779B1) & M
        h = (h << 13 | h >> 19) & M
    return h


FRESH_DATA = struct.pack(f'<{DATA_SIZE // 4}I', *(fresh((DATA >> 2) + i) for i in range(DATA_SIZE // 4)))
FRESH_STACK = struct.pack(f'<{(TOP - LOW) // 4}I', *(fresh((LOW >> 2) + i) for i in range((TOP - LOW) // 4)))
FRESH_SUM = rotated(0, struct.unpack(f'<{DATA_SIZE // 4}I', FRESH_DATA))
def around(at, size): return struct.pack(f'<{size // 2}H', *(illegal((at >> 1) + i) for i in range(size // 2)))


R = [globals()[f'UC_ARM_REG_R{i}'] for i in range(13)] + [UC_ARM_REG_SP, UC_ARM_REG_LR]
D = [globals()[f'UC_ARM_REG_D{i}'] for i in range(32)]
md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB | capstone.CS_MODE_V8)
md.detail = True


def by_hand(code, state):
    """VQADD, VQSUB and VSHL (register) of one 64-bit element. Unicorn on an ARM64 host makes illegal code of them and dies.
    From the manual: (the number of the D register, its value, whether it is saturated), or None: another instruction."""
    first, second = code
    what = second & 0x0F50
    if first & 0xEFB0 != 0xEF30 or what not in (0x0010, 0x0210, 0x0400): return None
    unsigned, d = first >> 12 & 1, state[18:]
    n, m, to = d[second >> 3 & 16 | first & 15], d[second >> 1 & 16 | second & 15], first >> 2 & 16 | second >> 12
    low, high = (0, (1 << 64) - 1) if unsigned else (-1 << 63, (1 << 63) - 1)
    value = lambda v: v if unsigned or not v >> 63 else v - (1 << 64)
    if what == 0x0400:
        by = (n & 0xFF ^ 0x80) - 0x80
        return to, (value(m) << by if by >= 0 else value(m) >> -by) & (1 << 64) - 1, False
    v = value(n) + value(m) if what == 0x0010 else value(n) - value(m)
    kept = min(max(v, low), high)
    return to, kept & (1 << 64) - 1, kept != v


def from_fixed(code):
    """VCVT of a fixed-point number, which rounds to nearest whatever FPSCR says. This QEMU does not know that yet."""
    return any(a & 0xFFBE == 0xEEBA and b & 0x0E50 == 0x0A40 for a, b in zip(code, code[1:]))


def is_hint(code):
    """What does nothing in a program: all hints, also those that no version of the architecture has named yet, and CPS."""
    if len(code) == 1: return code[0] & 0xFF0F == 0xBF00 or code[0] & 0xFFE8 == 0xB660
    return len(code) == 2 and code[0] == 0xF3AF and code[1] & 0xF800 == 0x8000


def has_by_hand(code): return any(by_hand(code[i:i + 2], [0] * 50) for i in range(len(code) - 1))


def without_isb(code):
    """With a NOP for ISB. This QEMU forgets there that it is in an IT block; for one thread the two are the same."""
    code, i = list(code), 0
    while i < len(code):
        wide = code[i] >> 11 >= 0x1D
        if wide and code[i] == 0xF3BF and code[i + 1] & 0xFFF0 == 0x8F60: code[i:i + 2] = 0xF3AF, 0x8000
        i += 1 + wide
    return code


class Reference:
    """QEMU's processor. `run` gives a Result, or None if the piece leaves what the two have in common."""

    def __init__(self):
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_MAX)
        uc.mem_map(DATA, DATA_SIZE)
        uc.mem_map(STACK, STACK_SIZE)
        uc.mem_map(CODE, SLOTS * SLOT)
        uc.mem_map(ALONE, ALONE_SIZE)
        uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | 0xF << 20)
        uc.reg_write(UC_ARM_REG_FPEXC, 1 << 30)
        uc.reg_write(UC_ARM_REG_CPSR, 0x30)  # user mode, before anything else: it has a stack pointer of its own
        uc.mem_write(CODE, around(CODE, SLOTS * SLOT))
        uc.mem_write(ALONE, around(ALONE, ALONE_SIZE))
        uc.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, self.access)
        uc.hook_add(UC_HOOK_MEM_UNMAPPED, self.unmapped)

    def access(self, uc, kind, address, size, value, _):
        self.odd |= address % size != 0
        if STACK <= address < STACK + STACK_SIZE:
            self.lowest, self.highest = min(self.lowest, address), max(self.highest, address + size)
        elif address >= CODE and kind == UC_MEM_WRITE:
            self.into_code = True
        elif CODE <= address < ALONE:  # its neighbours are others there
            self.near = True
        return True

    def unmapped(self, uc, kind, address, size, value, _):
        self.fault = self.fault or (address, size, kind)
        return False

    def run(self, state, pc, code):
        if has_by_hand(code):
            if len(code) != 2: return None
            to, value, saturated = by_hand(code, state)
            got = list(self.run(state, pc, [0xF3AF, 0x8000]))  # nop
            got[24 + to], got[22] = value, got[22] | saturated << 27
            return tuple(got)
        if from_fixed(code) and state[16] >> 22 & 3:
            if len(code) > 3: return None
            got = self.run((*state[:16], state[16] & ~(3 << 22), *state[17:]), pc, code)
            return got and (*got[:22], got[22] | state[16] & 3 << 22, *got[23:])
        code = without_isb(code) if code[0] >> 8 == 0xBF else code
        nop = [0xBF00] if len(code) == 1 else [0xF3AF, 0x8000]
        if is_hint(code) and code != nop: return self.run(state, pc, nop)
        uc = self.uc
        raw = struct.pack(f'<{len(code)}H', *code)
        uc.mem_write(pc, raw)
        uc.ctl_flush_tb()
        uc.mem_write(LOW, FRESH_STACK)
        uc.mem_write(DATA, FRESH_DATA)
        self.lowest, self.highest, self.fault, self.into_code, self.odd, self.near = TOP, LOW, None, False, False, False
        for r, v in zip(R, state): uc.reg_write(r, v)
        uc.reg_write(UC_ARM_REG_CPSR, 0x10 | 0x20 | state[15])
        uc.reg_write(UC_ARM_REG_FPSCR, state[16])
        for r, v in zip(D, state[18:]): uc.reg_write(r, v)
        stopped = False
        try:
            uc.emu_start(pc | 1, pc + len(raw), count=len(code) + 1)
        except UcError:
            stopped = True
        end, cpsr = uc.reg_read(UC_ARM_REG_PC) & ~1, uc.reg_read(UC_ARM_REG_CPSR)
        regs = [uc.reg_read(r) for r in R]
        d = [uc.reg_read(r) for r in D]
        fpscr = uc.reg_read(UC_ARM_REG_FPSCR)
        now = bytes(uc.mem_read(DATA, DATA_SIZE))
        data = FRESH_SUM if now == FRESH_DATA else rotated(0, struct.unpack(f'<{DATA_SIZE // 4}I', now))
        uc.mem_write(pc, around(pc, len(raw)))
        if self.into_code:
            uc.mem_write(CODE, around(CODE, SLOTS * SLOT))
            uc.mem_write(ALONE, around(ALONE, ALONE_SIZE))
            return None
        if self.near: return None
        if self.odd and re.search(r'\b(lda|stl|ldrex|strex)', text(code)): return None  # is a fault then, which this QEMU does not make
        if not stopped and end != pc + len(raw): return None  # it goes round and round
        if not stopped and self.fault: return None  # Unicorn went on behind an access that failed
        status, address = ILLEGAL, 0
        if self.fault:
            address, size, kind = self.fault
            # Nothing is at these addresses in the test program either, and no access is half on a page that is there.
            if kind == UC_MEM_FETCH_UNMAPPED or not (address >= 0x80000000 and address + size <= M or DATA + DATA_SIZE <= address < DATA + 0x10000):
                return None
            status = FAULT
        elif not (pc <= end <= pc + len(raw) or ALONE <= end < ALONE + ALONE_SIZE - 32 and ALONE <= pc):
            return None
        sp = regs[13]
        if not cpsr & 0x20 or not LOW + 0x400 <= sp < TOP or self.lowest < min(sp, state[13]) or self.highest > TOP:
            return None
        if status == ILLEGAL and not pc <= end < pc + len(raw): cpsr &= ~0x0600FC00  # Unicorn leaves the IT state there after an access
        low = sp & ~3
        stack = rotated(0, struct.unpack(f'<{(TOP - low) // 4}I', uc.mem_read(low, TOP - low)))
        return (status, address, end, data, stack, 0, *regs, cpsr & 0xFE0FFC00, fpscr, 0, *d)


# ---- states ----

F64 = [0x0000000000000000, 0x8000000000000000, 0x3FF0000000000000, 0xBFF8000000000000, 0x7FF0000000000000, 0xFFF0000000000000, 0x7FF8000000000001,
       0x7FF0000000000001, 0xFFF4123456789ABC, 0x0000000000000001, 0x800FFFFFFFFFFFFF, 0x0010000000000000, 0x7FEFFFFFFFFFFFFF, 0x41DFFFFFFFE00000,
       0xC1E0000000200000, 0x41EFFFFFFFF00000, 0x3FE0000000000000, 0x4004000000000000, 0xC000000000000000, 0x3FEFFFFFFFFFFFFF, 0x36A0000000000000,
       0x380FFFFFF0000000, 0x47EFFFFFF0000000, 0x3FD5555555555555, 0x43E0000000000000, 0x4330000000000001]
F32 = [0x00000000, 0x80000000, 0x3F800000, 0xBFC00000, 0x7F800000, 0xFF800000, 0x7FC00001, 0x7F800001, 0xFFA12345, 0x00000001, 0x807FFFFF, 0x00800000,
       0x7F7FFFFF, 0x4EFFFFFF, 0xCF000001, 0x4F7FFFFF, 0x3F000000, 0x40200000, 0xC0000000, 0x3F7FFFFF, 0x33800000, 0x387FE000, 0x477FF000, 0x3EAAAAAB,
       0x4F000000, 0x4B000001, 0x5F000000, 0x20000000]
F16 = [0x0000, 0x8000, 0x3C00, 0xBE00, 0x7C00, 0xFC00, 0x7E01, 0x7C01, 0xFD23, 0x0001, 0x83FF, 0x0400, 0x7BFF, 0x3555, 0x4500, 0xC000]
INT = [0, 1, 2, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x80008000, 0x7FFF8000, 0x807F01FF, 0xFFFEFFFF, 0x00010001]


def make_state(rnd, number):
    def pointer():
        at = DATA + rnd.randrange(0x1400, 0x2C00)
        return at & ~7 if rnd.random() < .8 else at
    def core():
        x = rnd.random()
        return pointer() if x < .45 else rnd.randrange(0, 40) if x < .65 else rnd.choice(INT) if x < .85 else rnd.getrandbits(32)
    def vector():
        x = rnd.random()
        if x < .3: return rnd.choice(F64) if rnd.random() < .8 else struct.unpack('<Q', struct.pack('<d', rnd.uniform(-100, 100)))[0]
        if x < .65:
            one = lambda: rnd.choice(F32) if rnd.random() < .75 else struct.unpack('<I', struct.pack('<f', rnd.uniform(-1000, 1000)))[0]
            return one() | one() << 32
        if x < .75: return sum(rnd.choice(F16) << 16 * i for i in range(4))
        if x < .9: return sum(rnd.choice([0, 1, 0x7F, 0x80, 0xFF, 0x81, rnd.randrange(256)]) << 8 * i for i in range(8))
        return rnd.getrandbits(64)
    flags = rnd.getrandbits(4) << 28
    fpscr = rnd.getrandbits(4) << 28 | (rnd.random() < .3) << 27 | (rnd.random() < .2) << 26 | (rnd.random() < .25) << 25 | (rnd.random() < .25) << 24 \
        | (rnd.getrandbits(2) if rnd.random() < .6 else 0) << 22 | (rnd.choice([0x9F, 1, 0x10, 0x80]) if rnd.random() < .15 else 0)
    if number % 4 == 0: fpscr = 0
    sp = TOP - 0x800 + 4 * rnd.randrange(0, 8)
    lr = ALONE + 0x10000 + 2 * rnd.randrange(-900, 900) | 1
    r = [core() for _ in range(13)]
    r[rnd.randrange(13)] = ALONE + 0x10000 + 2 * rnd.randrange(-900, 900) | 1  # somewhere to jump to
    return (*r, sp, lr, flags, fpscr, 0, *(vector() for _ in range(32)))


# ---- instructions ----

SYSTEM = {  # what asks the system, stops, or depends on what is not in a state
    'svc', 'bkpt', 'udf', 'cps', 'cpsid', 'cpsie', 'msr', 'mrs', 'setend', 'hlt', 'hvc', 'smc', 'wfi', 'wfe', 'sev', 'sevl', 'dbg', 'dcps1', 'dcps2',
    'dcps3', 'mcr', 'mrc', 'mcr2', 'mrc2', 'mcrr', 'mrrc', 'mcrr2', 'mrrc2', 'cdp', 'cdp2', 'ldc', 'ldc2', 'stc', 'stc2', 'ldcl', 'stcl', 'ldc2l', 'stc2l',
    'tt', 'ttt', 'tta', 'ttat', 'sg', 'bxns', 'blxns', 'eret', 'rfeia', 'rfedb', 'srsia', 'srsdb', 'esb', 'yield', 'csdb', 'setpan',
    'ldrex', 'ldrexb', 'ldrexh', 'ldrexd', 'strex', 'strexb', 'strexh', 'strexd', 'ldaex', 'ldaexb', 'ldaexh', 'ldaexd', 'stlex', 'stlexb', 'stlexh', 'stlexd',
    'clrex', 'vscclrm', 'vlldm', 'vlstm'}
COPROCESSOR = ('mcr', 'mrc', 'mrrc', 'cdp', 'ldc', 'stc')
NO_PROGRAM = ('hvc', 'smc', 'dcps', 'srs', 'rfe', 'udf')
BRANCH = {'b', 'bl', 'blx', 'bx', 'bxj', 'cbz', 'cbnz', 'tbb', 'tbh'}
# What came after ARMv8.0. Windows of 2017 cannot tell a program that it is there.
LATER = ('vqrdmlah', 'vqrdmlsh', 'vcmla', 'vcadd', 'vjcvt', 'vsdot', 'vudot', 'vfmal', 'vfmsl', 'vusdot', 'vsudot', 'vmmla', 'vsmmla', 'vummla', 'vusmmla', 'vdot')
NEW = ('vmaxnm', 'vminnm', 'vsel', 'vrinta', 'vrintn', 'vrintp', 'vrintm', 'vcvta', 'vcvtn', 'vcvtp', 'vcvtm', 'crc32', 'aes', 'sha1', 'sha256')  # never in IT


def decode(code):
    raw = struct.pack(f'<{len(code)}H', *code)
    one = next(md.disasm(raw, CODE), None)
    if one is not None and one.mnemonic[0] == 'v' and code[0] >> 8 not in (0xEC, 0xED, 0xEE, 0xEF, 0xFC, 0xFD, 0xFE, 0xFF, 0xF9): return None  # Capstone's mistake
    return one if one is not None and one.size == len(raw) else None


def name_of(one): return one.mnemonic.split('.')[0]


def conditional(one): return one.cc not in (arm.ARM_CC_AL, arm.ARM_CC_INVALID)


def branches(one):
    return name_of(one) in BRANCH or arm.ARM_GRP_JUMP in one.groups or arm.ARM_REG_PC in one.regs_access()[1] or name_of(one).startswith('b') and conditional(one)


def kind_of(one, code):
    sorts = []
    for o in one.operands:
        if o.type == arm.ARM_OP_REG:
            n = one.reg_name(o.reg)
            sorts.append((n if n in ('sp', 'pc') else n[0] if n[0] in 'dqs' else 'r') + (str(o.shift.type) if o.shift.type else ''))
        elif o.type == arm.ARM_OP_MEM:
            base = one.reg_name(o.mem.base) if o.mem.base else ''
            sorts.append(f'm{base if base in ("sp", "pc") else ""}{"x" if o.mem.index else ""}{o.shift.type or ""}')
        else:
            sorts.append(str(o.type))
    if len(sorts) > 5: sorts = sorts[:3] + ['many']
    return one.mnemonic, len(code), one.writeback, one.update_flags, tuple(sorts)


TO_PC = {'ldr', 'pop', 'ldm', 'ldmdb', 'b', 'bl', 'blx', 'bx', 'bxj', 'cbz', 'cbnz', 'tbb', 'tbh', 'mov', 'add'}
PAIR = {'smull', 'umull', 'smlal', 'umlal', 'umaal', 'smlalbb', 'smlalbt', 'smlaltb', 'smlaltt', 'smlald', 'smlaldx', 'smlsld', 'smlsldx', 'ldrd', 'vmov'}
SP, PC = arm.ARM_REG_SP, arm.ARM_REG_PC


def allowed(one, code):
    """Whether the manual gives it a meaning. What it calls UNPREDICTABLE no compiler writes, and implementations differ."""
    name, wide = name_of(one), len(code) == 2
    if conditional(one) and name.startswith('b'): name = 'b'
    regs = [o.reg for o in one.operands if o.type == arm.ARM_OP_REG and one.reg_name(o.reg)[0] not in 'dq' and not re.fullmatch(r's\d+', one.reg_name(o.reg))]
    mem = next((o.mem for o in one.operands if o.type == arm.ARM_OP_MEM), None)
    read, written = one.regs_access()
    if name in LATER or '.f16' in one.mnemonic and not name.startswith('vcvt') or re.search(r'fpinst|mvfr|fpexc|fpsid', one.op_str): return False
    if re.match(r'v(ld|st)[1-4]$', name):  # not beyond d31
        d = [int(x) for x in re.findall(r'\bd(\d+)', one.op_str)]
        return d == sorted(d) and mem.base != PC
    if name == 'vcvt' and re.search(r'#0x8|#0xf{4}', one.op_str): return False  # fewer than no bits of a fraction
    if PC in written and name not in TO_PC or not mem and name.startswith('v') and (SP in regs or PC in regs): return False
    if name.startswith(('ldm', 'stm', 'push', 'pop')):
        base, some = (SP, regs) if name.startswith('p') else (regs[0], regs[1:])
        if base == PC or SP in some or PC in some and (name.startswith(('st', 'pu')) or arm.ARM_REG_LR in some) or wide and len(some) < 2: return False
        return not (base in some and one.writeback and (wide or name == 'stm' and base != some[0]))
    if name.startswith(('vldm', 'vstm', 'vpush', 'vpop', 'fldm', 'fstm')):
        return (one.op_str.split(',')[0].strip('!') != 'pc') and 0 < code[1] & 0xFF and (code[1] >> 8 & 1 == 0 or 1 < code[1] & 0xFF <= 32 and (code[0] >> 2 & 16 | code[1] >> 12) + (code[1] >> 1 & 0x7F) <= 32)
    if mem:
        if mem.index in (SP, PC) or one.writeback and (mem.base == PC or mem.base in regs): return False
        if name in ('ldrd', 'strd') and (SP in regs or PC in regs or name == 'ldrd' and regs[0] == regs[1]): return False
        if name in ('tbb', 'tbh'): return mem.base != SP
        if name in ('ldr', 'str'): return PC not in regs or name == 'ldr'
        return SP not in regs and PC not in regs
    if name in ('b', 'bl', 'blx', 'bx', 'bxj', 'cbz', 'cbnz'): return PC not in regs and not (name == 'bxj' and SP in regs)
    if not wide:
        if name == 'cmp' and code[0] >> 8 == 0x45: return PC not in regs and (code[0] & 0x80 or code[0] & 0x40)
        return not (name == 'add' and regs.count(PC) > 1)
    if len(regs) == 2 and one.operands[-1].type == arm.ARM_OP_IMM and name in ('add', 'sub', 'adds', 'subs', 'addw', 'subw'):  # from SP, or ADR
        if regs[1] == PC: return name in ('addw', 'subw') and regs[0] not in (SP, PC)
        return PC not in regs and (regs[0] != SP or regs[1] == SP)
    if PC in regs and name != 'adr': return False
    if SP in regs and not (name in ('add', 'sub', 'adds', 'subs', 'addw', 'subw') and regs[-1] != SP and (regs[0] != SP or regs[1] == SP) or name in ('cmp', 'cmn') and regs[-1] != SP): return False
    if name in PAIR and len(regs) > 1 and regs[0] == regs[1]: return False
    if name in ('rbit', 'rev', 'rev16', 'revsh', 'clz'): return code[0] & 15 == code[1] & 15
    if name in ('bfi', 'bfc'): return code[1] & 31 >= (code[1] >> 10 & 28 | code[1] >> 6 & 3)
    if name in ('ubfx', 'sbfx'): return (code[1] & 31) + (code[1] >> 10 & 28 | code[1] >> 6 & 3) <= 31
    if name in ('vswp', 'vtrn', 'vzip', 'vuzp'): return one.operands[0].reg != one.operands[1].reg
    return True


def in_it(one, code): return not name_of(one).startswith(NEW + ('cb',)) and not (code[0] < 0x40 or code[0] & 0xEF00 == 0xEF00 and code[0] >> 12 == 15)


def floating(one): return '.f' in one.mnemonic


HIGH = [0xEF, 0xFF, 0xEF, 0xFF, 0xEE, 0xEE, 0xFE, 0xF9, 0xEC, 0xED, 0xEA, 0xEB, 0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF8, 0xFA, 0xFA, 0xFB, 0xE8, 0xE9]


def encodings():
    """Every T32 encoding of the manual, from t32.txt: [(pattern, [(shift, bits that must not be there)], name)]"""
    out = []
    for line in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 't32.txt')):
        if line.startswith('#'): continue
        what, name = line.rstrip('\n').split(' # ')
        pattern, *no = what.split()
        out.append((pattern, [(int(at), bits) for at, bits in (n.split(':') for n in no)], name))
    return out


def one_of(rnd, pattern, no):
    """A code of this encoding. Fields of all ones and of all zeros come more often: some have to be so, which the table does not say."""
    while True:
        bits = list(pattern)
        for i in range(0, len(bits), 4):
            x = rnd.random()
            for k in range(i, i + 4):
                if bits[k] == 'x': bits[k] = '1' if x < .3 else '0' if x < .55 else rnd.choice('01')
        word, n = int(''.join(bits), 2), len(bits)
        if n == 16 and word >= 0xE800 or n == 32 and word >> 27 not in (0x1D, 0x1E, 0x1F): continue
        if not any(all(a in ('x', b) for a, b in zip(bad, format(word >> at & (1 << len(bad)) - 1, f'0{len(bad)}b'))) for at, bad in no):
            return [word] if n == 16 else [word >> 16, word & 0xFFFF]


def instructions(rnd, tries, most):
    """At random, of each kind at most so many: [(code, decoded)]."""
    kinds, found = collections.Counter(), [[low] for low in range(0xE800) if rnd.random() < .35]
    for _ in range(tries):
        first, second = rnd.choice(HIGH) << 8 | rnd.getrandbits(8), rnd.getrandbits(16)
        if first >> 11 == 0x1E and second >> 15 and rnd.random() < .5:  # near branches: far ones are of no use here
            sign = rnd.getrandbits(1)
            if second >> 12 & 1: first, second = 0xF000 | sign << 10 | (0x3FF if sign else 0), second & 0xD7FF | 0x2800
            else: first, second = first & 0xFBC0 | (0x3F if sign else 0) | sign << 10, second & 0xD7FF | (0x2800 if sign else 0)
        found.append([first, second])
    for _ in range(tries // 20):  # two registers, among them AES and SHA: a small part of all encodings, with many kinds
        found.append([0xFFB0 | rnd.getrandbits(1) << 6 | rnd.getrandbits(4), rnd.getrandbits(16) & 0xF7EF])
        found.append([rnd.choice([0xEF00, 0xFF00]) | rnd.getrandbits(1) << 6 | rnd.getrandbits(2) << 4 | rnd.randrange(0, 16, 2), rnd.randrange(0, 16, 2) << 12 | 0x0C40 | rnd.randrange(0, 16, 2) | rnd.choice([0, 0x80, 0x20, 0xA0])])
    rnd.shuffle(found)
    out = []
    for code in found:
        one = decode(code)
        if one is None or name_of(one) in SYSTEM or name_of(one).startswith(('it', 'cps', 'srs', 'rfe', 'hint', 'vmsr')) or not allowed(one, code): continue
        kind = kind_of(one, code)
        if kinds[kind] < most * (4 if name_of(one).startswith(('aes', 'sha')) else 1):
            kinds[kind] += 1
            out.append((code, one))
    # And from each encoding of the manual, so that none is left to chance.
    known, missed = {tuple(code) for code, _ in out}, []
    for pattern, no, name in encodings():
        if 'UNALLOC' in name or 'FEAT_' in name: continue
        got, last = 0, None
        for _ in range(400):
            code = one_of(rnd, pattern, no)
            one = decode(code)
            if one is None: continue
            last = one
            if name_of(one) in SYSTEM or name_of(one).startswith(('it', 'cps', 'srs', 'rfe', 'hint', 'vmsr')) or not allowed(one, code): continue
            if tuple(code) not in known:
                known.add(tuple(code))
                out.append((code, one))
            got += 1
            if got >= 3 * most // 5: break
        if not got: missed.append(name + (f' ({last.mnemonic})' if last else ' (not known to Capstone)'))
    return out, kinds, missed


def conditions(rnd, count):
    """An IT instruction for `count` instructions."""
    cond = rnd.randrange(14)
    bits = 0
    for i in range(1, count): bits |= (cond & 1 if rnd.random() < .5 else (cond & 1) ^ 1) << 4 - i
    return 0xBF00 | cond << 4 | bits | 1 << 4 - count


# What was wrong here once and is seldom met by chance: the code, and the registers that it takes (s and d by their numbers).
ONCE_WRONG = [
    ([0xEFA9, 0xE1E0], {'d14': 0x4399D44F3F000000, 'd25': 0x7F800000C418131A, 'd0': 0xFF80000044114DC7}),  # vmla.f32 d14, d25, d0[1]
    ([0xEFEC, 0x796A], {'d12': 0xFF7F80818100D77F, 'd10': 0x7F80000020000000}),                          # vmul.f32 d23, d12, d10[1]
    ([0xEEFF, 0x1A46], {'d1': 0x36A0000036A00000}), ([0xEEBE, 0xEA44], {'d14': 0x3FEFFFFF3FEFFFFF}),      # vcvt.u16.f32 s3, s3, #4; .s16 s28, s28, #8
    ([0xEEFF, 0x1A48], {'d1': 0xBF000000BF000000}), ([0xEEBE, 0xEA48], {'d14': 0xC7000080C7000080}),      # the same, #0: -0.5 and -32768.5 still fit
    ([0xEEBE, 0xEA48], {'d14': 0xC7000100C7000100}), ([0xEEFF, 0x1A48], {'d1': 0x477FFF80477FFF80}),      # -32769 does not; 65535.5 does
    ([0xFFBB, 0x0501], {'d1': 0x3F80000040000000}), ([0xFFBB, 0x0581], {'d1': 0x3F80000040000000}),      # vrecpe.f32 d0, d1; vrsqrte.f32
    ([0x6808, 0x2001], {'r1': 0x90000000}),                                                                # ldr r0, [r1]; movs r0, #1
    ([0xFA80, 0xF251], {'r0': 0xFF0000FF, 'r1': 0x020000FF}),                                              # uqadd8 r2, r0, r1
    ([0xBF77, 0xF3BF, 0x8F6E, 0xEF00, 0x07E0, 0xF369, 0x585B, 0xED9D, 0x0B3B], {}),                      # itett vc; isb; vabd; bfi; vldr
]


def make(seed, path, scale):
    rnd = random.Random(seed)
    states = [make_state(rnd, i) for i in range(160)]
    ref = Reference()
    normal, alone = [], []
    counts, refused = collections.Counter(), collections.Counter()

    def attempt(code, is_alone, tries=12, state=None):
        """In a state in which it is defined. Few that fault: there is little to see."""
        for _ in range(tries):
            s = rnd.randrange(len(states)) if state is None else state
            pc = ALONE + 0x10000 + 2 * rnd.randrange(0, 16) if is_alone else CODE + len(normal) % SLOTS * SLOT + (len(normal) & 1) * 2
            got = ref.run(states[s], pc, code)
            if got is None or not defined(code, got, pc) or got[0] == FAULT and rnd.random() < .9: continue
            if got[0] == ILLEGAL and pc <= got[2] < pc + 2 * len(code) and not is_alone:
                refused[text(code).split()[0]] += 1
                return False
            (alone if is_alone else normal).append((s, got, pc, code))
            counts['fault' if got[0] == FAULT else 'good'] += 1
            return True
        return False

    pool, kinds, missed = instructions(rnd, 260000 * scale, 5 * scale)
    singles = []
    for code, one in pool:
        near = branches(one) or any(o.type == arm.ARM_OP_MEM and o.mem.base == arm.ARM_REG_PC for o in one.operands)
        good = attempt(code, near)
        if floating(one) and good:
            for _ in range(5): attempt(code, near)
        if good and not near: singles.append((code, one))
        if in_it(one, code) and rnd.random() < .5 and not conditional(one):
            attempt([conditions(rnd, 1), *code], near)
    ones = len(normal) + len(alone)
    # The result is overwritten at once, but the flags in FPSCR stay.
    done = collections.Counter()
    for code, one in singles:
        to = re.match(r'([sdq])(\d+)$', one.reg_name(one.operands[0].reg)) if one.operands and one.operands[0].type == arm.ARM_OP_REG else None
        if not to or not one.mnemonic.startswith('v') or done[one.mnemonic] >= 2 * scale: continue
        n = int(to[2]) * 2 if to[1] == 'q' else int(to[2]) // (2 if to[1] == 's' else 1)
        for _ in range(4): done[one.mnemonic] += attempt([*code, 0xEF80 | n >> 4 << 6, (n & 15) << 12 | (to[1] == 'q') << 6 | 0x10], False, 4)  # vmov.i32 there, #0
    for _ in range(4000 * scale):
        some = [rnd.choice(singles) for _ in range(rnd.randrange(2, 5))]
        code = [h for c, _ in some for h in c]
        if rnd.random() < .5:
            if not all(in_it(o, c) for c, o in some): continue
            code = [conditions(rnd, len(some)), *code]
        attempt(code, False, 4)
    # Division by 0 and of the smallest number by -1: from registers that hold these by chance, and from constants.
    for s in range(len(states)):
        for first, sort in ((0xFB90, 'sdiv'), (0xFBB0, 'udiv')):
            for a in range(13):
                for b in range(13):
                    x, y = states[s][a], states[s][b]
                    if y == 0 or y == M or x == 0x80000000 and rnd.random() < .1:
                        if rnd.random() < .15: attempt([first | a, 0xF0F0 | rnd.randrange(13) << 8 | b], False, state=s)
    for first in (0xFB91, 0xFBB1):  # the smallest number, from a constant, by 0, 1, 2 and -1
        for by in ([0xF04F, 0x0200], [0xF04F, 0x0201], [0xF04F, 0x0202], [0xF06F, 0x0200]): attempt([0xF04F, 0x4100, *by, first, 0xF3F2], False)
    # What a state cannot say: APSR with Q and GE, and FPSCR, each written and read again.
    for _ in range(60 * scale):
        n, d = rnd.randrange(13), rnd.randrange(12)
        attempt([0xF380 | n, 0x8000 | rnd.choice([4, 8, 12]) << 8, 0xF3EF, 0x8000 | d << 8, 0xF000 | d, 0x4078 | d << 8] if rnd.random() < .6 else  # and rd, rd, #0xF8000000
                [0xEEE1, 0x0A10 | n << 12, 0xEEF1, 0x0A10 | d << 12], False)
    # Exclusive access, alone on the address: ldrex or ldaex, then strex or stlex, then another strex, which fails.
    for _ in range(60 * scale):
        size, late = rnd.choice([(0x40, 0), (0x50, 0), (0x70, 0), (None, 0)]), rnd.choice([0, 0x80])
        at = DATA + 0x1000 + 8 * rnd.randrange(64)
        base = [0xF240 | at >> 1 & 0x400 | at >> 12 & 15, at << 4 & 0x7000 | 0x800 | at & 0xFF, 0xF2C3, 0x0800]  # movw r8, movt r8
        if size[0] is None: load, store = [0xE858, 0x1F00], [0xE848, 0x2300]  # the word forms with an offset of 0
        elif size[0] == 0x70: load, store = [0xE8D8, 0x1570 | late], [0xE8C8, 0x4670 | late | 3]
        else: load, store = [0xE8D8, 0x1F0F | size[0] | late], [0xE8C8, 0x2F00 | size[0] | late | 3]
        attempt(base + load + ([0xF3BF, 0x8F2F] if rnd.random() < .2 else []) + store + (store if rnd.random() < .5 else []), False)  # clrex between
    # GE and Q: one instruction leaves them, the next uses them or leaves them alone.
    parallel = [c for c, o in singles if re.match(r'[su](add8|sub8|add16|sub16|asx|sax)$', o.mnemonic)]
    rest = [c for c, o in singles if re.match(r'q|s?sat|ssat|usat|sml|smu|smm|sel', o.mnemonic)]
    for _ in range(600 * scale):
        sel = [0xFAA0 | rnd.randrange(13), 0xF080 | rnd.randrange(13) << 8 | rnd.randrange(13)]
        some = [rnd.choice(rnd.choice([parallel, rest])), rnd.choice(parallel), sel, rnd.choice(rest)][rnd.randrange(3):]
        attempt([h for c in some for h in c], False, 4)
    for code in [[0xBF00 | i << 4] for i in range(16)] + [[0xB660 | i] for i in range(1, 24) if i & 8 == 0 and i & 7] + [[0xF3AF, 0x8000 | i] for i in range(256)]: attempt(code, False)
    calm = [i for i, s in enumerate(states) if not s[15] and not s[16]] or [0]  # no flags, all of FPSCR 0
    for code, registers in ONCE_WRONG:
        s = list(states[calm[0]])
        s[15] = s[16] = 0
        for name, value in registers.items(): s[int(name[1:]) + (18 if name[0] == 'd' else 0)] = value
        states.append(tuple(s))
        assert attempt(code, False, 200, len(states) - 1), text(code)
    # What is no instruction, or not one for a program, must be refused, and nothing worse.
    wrong, free = 0, [e for e in encodings() if len(e[0]) == 32 and ('UNALLOC' in e[2] or e[2].lower().startswith(NO_PROGRAM))]
    for i in range(12000 * scale):
        first, second = one_of(rnd, *free[i % len(free)][:2]) if i % 3 else (rnd.choice(HIGH) << 8 | rnd.getrandbits(8), rnd.getrandbits(16))
        one = decode([first, second])
        if one is not None and not name_of(one).startswith(NO_PROGRAM) and (not name_of(one).startswith(COPROCESSOR) or second >> 8 & 15 in (10, 11, 14, 15)): continue
        s, pc = rnd.randrange(160), CODE + len(normal) % SLOTS * SLOT
        got = ref.run(states[s], pc, [first, second])
        if got and got[0] == ILLEGAL and got[2] == pc and wrong < 1500 * scale:
            wrong += 1
            normal.append((s, got, pc, [first, second]))
    cases = normal + alone
    with open(path, 'wb') as f:
        f.write(HEAD.pack(0x33505753, len(states), len(cases), 0))
        for s in states: f.write(STATE.pack(*s))
        for s, got, pc, code in cases:
            f.write(CASE.pack(s, checksum(got), pc, len(code), ALONE <= pc, *code, *[0] * (12 - len(code))))
    print(f'{len(cases)} pieces: {ones} of one instruction, {len(alone)} that branch or read beside themselves, {wrong} of no instruction; {len(kinds)} kinds;', dict(counts))
    print('QEMU refuses:', dict(refused))
    print('Encodings of the manual that are left out:', '; '.join(missed))


def checksum(result): return rotated(0, struct.unpack(f'<{RESULT.size // 4}I', RESULT.pack(*result)))


def defined(code, got, pc):
    """After a fault the manual leaves open what is in the registers that VLD1 to VLD4 were to load."""
    at = (got[2] - pc) // 2
    return got[0] != FAULT or not 0 <= at < len(code) - 1 or not re.match(r'vld\d', text(code[at:at + 2]))


NAMES = ['status', 'address', 'pc', 'data', 'stack', 'zero'] + [f'r{i}' for i in range(13)] + ['sp', 'lr', 'cpsr', 'fpscr', 'none'] + [f'd{i}' for i in range(32)]


def text(code):
    raw = struct.pack(f'<{len(code)}H', *code)
    return '; '.join(f'{i.mnemonic} {i.op_str}'.strip() for i in md.disasm(raw, CODE))


def read(path):
    raw = open(path, 'rb').read()
    _, n, count, _ = HEAD.unpack_from(raw)
    states = [STATE.unpack_from(raw, HEAD.size + i * STATE.size) for i in range(n)]
    at = HEAD.size + n * STATE.size
    return states, [CASE.unpack_from(raw, at + i * CASE.size) for i in range(count)]


def compare(path, out, everything):
    states, cases = read(path)
    raw = open(out, 'rb').read()
    ref = Reference()
    kinds, seen = collections.defaultdict(list), collections.Counter()
    for i, (s, want, pc, count, _, *code) in enumerate(cases):
        code = code[:count]
        have = RESULT.unpack_from(raw, i * RESULT.size)
        it = code[0] >> 8 == 0xBF and code[0] & 15
        body = decode(code[1:] if it else code)
        name = 'nothing' if body is None and count == 2 else 'several' if body is None else body.mnemonic + (' in it' if it else '')
        seen[name] += 1
        if not have[0]:
            print(f'number {i} and what follows did not run: {" ".join(f"{h:04x}" for h in code)}  {text(code)}  [{s}]', [f'{x:x}' for x in states[s][:18]])
            break
        if checksum(have) == want: continue
        got = ref.run(states[s], pc, code)
        if got is None:
            print('the reference differs from itself:', i, code, text(code), s)
            continue
        other = [k for k in range(len(NAMES)) if have[k] != got[k]]
        what = 'illegal here' if have[0] == ILLEGAL and pc <= have[2] < pc + 2 * count else 'other ' + ' '.join(sorted({NAMES[k][0] if NAMES[k][1:].isdigit() else NAMES[k] for k in other}))
        kinds[name, what].append((code, s, [f'{NAMES[k]}: {have[k]:x}, QEMU {got[k]:x}' for k in other]))
    for (name, what), found in sorted(kinds.items(), key=lambda c: (c[0][0] in ('several', 'nothing'), c[0][1], c[0][0])):
        for code, s, other in found if everything else found[:1]:
            print(f'{what:20} {name:18} {len(found):4} of {seen[name]:4}  {" ".join(f"{h:04x}" for h in code)}  {text(code)}  [{s}]  {"; ".join(other[:4])}')
    print(f'{len(cases)} pieces, {sum(map(len, kinds.values()))} with another result, {len(kinds)} kinds')


if __name__ == '__main__':
    if sys.argv[1] == 'make': make(int(sys.argv[2]), sys.argv[3], int(sys.argv[4]) if len(sys.argv) > 4 else 1)
    else: compare(sys.argv[2], sys.argv[3], len(sys.argv) > 4)
