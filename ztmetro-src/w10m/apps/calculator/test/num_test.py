#!/usr/bin/env python3
"""num_test.py: compares num.hpp with Python's decimal (60 digits) on fixed and random numbers."""
import os, random, subprocess, sys, tempfile
from decimal import Decimal as D, getcontext
getcontext().prec = 70; getcontext().Emax = 999999; getcontext().Emin = -999999
here = os.path.dirname(os.path.abspath(__file__)); exe = os.path.join(tempfile.mkdtemp(), 'num_test')
SDK = '/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk'  # the newer one of the command line tools is not for this clang
subprocess.run(['clang++', '-isysroot', SDK, '-std=c++20', '-O1', '-fsanitize=undefined', '-fsanitize-trap=undefined', '-Wall', '-o', exe, os.path.join(here, 'num_test.cpp')], check=True)
PI = D('3.14159265358979323846264338327950288419716939937510582097494459230781640628620899862803')
def series(x, start):
    s = t = D(1) if start == 0 else x; i = start
    while t and abs(t) > D(10) ** -80: t = -t * x * x / ((i + 1) * (i + 2)); i += 2; s += t
    return s
def sin(x): x = x % (2 * PI); return series(x, 1)
def cos(x): x = x % (2 * PI); return series(x, 0)
def atan(x):
    f = 1
    while abs(x) > D('0.05'): x = x / (1 + (1 + x * x).sqrt()); f *= 2
    s = t = x; i = 1
    while t and abs(t) > D(10) ** -80: t = -t * x * x; i += 2; s += t / i
    return s * f
def asin(x): return PI / 2 * int(x) if abs(x) == 1 else atan(x / (1 - x * x).sqrt())
def fact(x):
    r = D(1)
    for i in range(2, int(x) + 1): r *= i
    return r
want = {'add': lambda a, b: a + b, 'sub': lambda a, b: a - b, 'mul': lambda a, b: a * b, 'div': lambda a, b: a / b, 'mod': lambda a, b: a % b,
        'sqrt': lambda a: a.sqrt(), 'exp': lambda a: a.exp(), 'ln': lambda a: a.ln(), 'log': lambda a: a.log10(), 'pow': lambda a, b: a ** b,
        'root': lambda a, b: a ** (1 / b) if a > 0 else -((-a) ** (1 / b)), 'fact': fact, 'sin': sin, 'cos': cos, 'sind': lambda a: sin(a % 360 * PI / 180), 'cosd': lambda a: cos(a % 360 * PI / 180),
        'atan': atan, 'asin': asin, 'acos': lambda a: PI / 2 - asin(a)}
R = random.Random(5)
def num(lo=-12, hi=12, digits=20, sign=True):
    s = str(R.randint(1, 10 ** R.randint(1, digits))); return ('-' if sign and R.random() < .4 else '') + s + 'e' + str(R.randint(lo, hi))
cases = []
for _ in range(1500):
    for op in ('add', 'sub', 'mul', 'div'): cases.append((op, num(), num()))
    cases.append(('mod', num(-3, 3, 12), num(-3, 3, 9)))
for _ in range(300):
    cases += [('sqrt', num(sign=False)), ('exp', num(-22, -17)), ('ln', num(sign=False)), ('log', num(sign=False)), ('sin', num(-20, -12)), ('cos', num(-20, -12)),
              ('sind', num(-6, 1, 7)), ('cosd', num(-6, 1, 7)), ('atan', num(-25, 5)), ('pow', num(-6, 0, 6, False), num(-6, -2, 6)), ('pow', num(-2, 1, 3), str(R.randint(-60, 60))),
              ('root', num(0, 3, 9, False), str(R.randint(2, 9)))]
    v = str(R.uniform(-1, 1)); cases += [('asin', v), ('acos', v)]
cases += [('fact', str(i)) for i in (0, 1, 5, 20, 27, 69, 170, 1000, 3248)]
exact = [('add', '0.1', '0.2', '0.3'), ('sub', '0.3', '0.1', '0.2'), ('mul', '1.1', '1.1', '1.21'), ('div', '1', '3', '0.' + '3' * 36), ('div', '6', '3', '2'), ('div', '1', '0', 'error'), ('sqrt', '2.25', '', '1.5'),
         ('sqrt', '1e-10', '', '0.00001'), ('sqrt', '-1', '', 'error'), ('sind', '30', '', '0.5'), ('sind', '180', '', '0'), ('cosd', '90', '', '0'), ('cosd', '60', '', '0.5'), ('sind', '-90', '', '-1'), ('sind', '750', '', '0.5'),
         ('sin', '3.14159265358979323846264338327950288419716939937510582', '', '0'), ('log', '1000', '', '3'), ('log', '0.001', '', '-3'), ('root', '27', '3', '3'), ('root', '-27', '3', '-3'), ('root', '-4', '2', 'error'), ('root', '0.001', '3', '0.1'),
         ('pow', '2', '0.5', None), ('pow', '2', '-2', '0.25'), ('pow', '-2', '3', '-8'), ('pow', '-8', '0.5', 'error'), ('pow', '0', '0', '1'), ('pow', '4', '0.5', None), ('pow', '10', '9999', '1e+9999'), ('mod', '-7', '3', '-1'), ('mod', '7.5', '2', '1.5'), ('mod', '5', '0', 'error'),
         ('fact', '3.5', '', 'error'), ('fact', '-1', '', 'error'), ('show16', '12345678901234567890', '', '1.234567890123457e+19'), ('show16', '0.1', '', '0.1'), ('show16', '1234567890123456', '', '1234567890123456'), ('show16', '9999999999999999.6', '', '1e+16'),
         ('show32', '1e31', '', '1' + '0' * 31), ('show32', '1e32', '', '1e+32'), ('show16', '0.000000000000001', '', '0.000000000000001'), ('show16', '1e-20', '', '1e-20'), ('show32', '0.0246801768077106718487524061868109323958426', '', '0.02468017680771067184875240618681'), ('show16', '1.23456789012345678e-9', '', '1.234567890123457e-9'), ('show16', '-0.5', '', '-0.5'), ('show16', '0.30000000000000000000000001', '', '0.3'),
         ('exp', '0', '', '1'), ('ln', '1', '', '0'), ('ln', '0', '', 'error'), ('exp', '100000', '', 'error'), ('exp', '-100000', '', None), ('sub', '1e40', '1e40', '0'), ('add', '1e60', '1', '1e+60'), ('mul', '99999999999999999999', '99999999999999999999', None)]
given = '\n'.join(' '.join(c) for c in cases) + '\n' + '\n'.join(' '.join(x for x in c[:3] if x) for c in exact) + '\n'
out = subprocess.run([exe], input=given, capture_output=True, text=True); lines = out.stdout.split('\n')[:-1]
if out.returncode or len(lines) != len(cases) + len(exact): sys.exit('num_test ended with %d, %d of %d lines\n%s' % (out.returncode, len(lines), len(cases) + len(exact), out.stderr[-1500:]))
bad = 0; worst = {}
for c, got in zip(cases, lines):
    w = want[c[0]](*map(D, c[1:]))
    if got == 'error': err = None
    else:
        g = D(got); err = abs(g - w) / abs(w) if w else abs(g)
        if err > D('1e-30') and c[0] in ('sin', 'cos', 'acos', 'ln', 'sub', 'add', 'mod') and abs(g - w) < D('1e-34'): err = D(0)   # near a zero the absolute error counts
    if got == '0' and abs(w) < (D('1e-17000') if c[0] == 'pow' else D('1e-60')): err = D(0)   # below the smallest number; or the comparison's own rounding
    if err is None or err > D('5.01e-36'):
        bad += 1
        if bad < 15: print('WRONG', *c, 'gives', got, 'and not', +w)
    else: worst[c[0]] = max(worst.get(c[0], D(0)), err)
for c, got in zip(exact, lines[len(cases):]):
    if c[3] is not None and (got != c[3] if c[0].startswith('show') or 'error' in (got, c[3]) else D(got) != D(c[3])): bad += 1; print('WRONG', *c[:3], 'gives', got, 'and not', c[3])
    elif c[3] is None: print('look:', *c[:3], '=', got)
print(len(lines), 'cases,', bad, 'wrong; largest relative error', {k: '%.0e' % v for k, v in sorted(worst.items())})
sys.exit(bad > 0)
