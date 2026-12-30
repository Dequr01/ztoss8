"""icon.py: draws an app's symbol, white on nothing, from a few shapes on a field of 100 x 100, and writes PNG files.
Shapes: ["box", x, y, w, h, radius], the same with "line", width for its outline; ["dot", x, y, r]; ["ring", x, y, r, width];
["line", x1, y1, x2, y2, width] with round ends; ["poly", [x, y, ...]]. "cut" before a shape takes it away instead."""
import math, struct, zlib


def distance(s, x, y):
    k = s[0]
    if k == 'box':
        _, bx, by, w, h, r = s[:6]; qx, qy = abs(x-bx-w/2)-w/2+r, abs(y-by-h/2)-h/2+r
        d = math.hypot(max(qx, 0), max(qy, 0))+min(max(qx, qy), 0)-r
        return abs(d)-s[7]/2 if len(s) > 6 else d
    if k == 'dot': return math.hypot(x-s[1], y-s[2])-s[3]
    if k == 'ring': return abs(math.hypot(x-s[1], y-s[2])-s[3])-s[4]/2
    if k == 'line':
        _, ax, ay, bx, by, w = s; dx, dy = bx-ax, by-ay; t = max(0, min(1, ((x-ax)*dx+(y-ay)*dy)/((dx*dx+dy*dy) or 1)))
        return math.hypot(x-ax-t*dx, y-ay-t*dy)-w/2
    if k == 'poly':
        p = s[1]; n = len(p)//2; d = 1e9; inside = False
        for i in range(n):
            ax, ay, bx, by = p[2*i], p[2*i+1], p[2*((i+1) % n)], p[2*((i+1) % n)+1]
            d = min(d, distance(['line', ax, ay, bx, by, 0], x, y))
            if (ay > y) != (by > y) and x < (bx-ax)*(y-ay)/(by-ay)+ax: inside = not inside
        return -d if inside else d
    raise SystemExit('icon.py: no shape '+k)


def png(shapes, width, height, size, back=None):
    """The field, size pixels wide, in the middle of a picture; on a ground of colour `back` or on nothing."""
    scale = size/100; ox, oy = (width-size)/2, (height-size)/2; rows = []
    parts = [(s[0] == 'cut', s[1] if s[0] == 'cut' else s) for s in shapes]
    for j in range(height):
        row = bytearray(1)
        for i in range(width):
            x, y = (i+.5-ox)/scale, (j+.5-oy)/scale; a = 0.0
            if -5 < x < 105 and -5 < y < 105:
                for cut, s in parts:
                    c = max(0.0, min(1.0, .5-distance(s, x, y)*scale)); a = a*(1-c) if cut else max(a, c)
            if back: row += bytes(round(255*a+c*(1-a)) for c in back)+b'\xff'
            else: row += b'\xff\xff\xff'+bytes((round(255*a),))
        rows.append(bytes(row))
    chunk = lambda t, d: struct.pack('>I', len(d))+t+d+struct.pack('>I', zlib.crc32(t+d))
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0))+chunk(b'IDAT', zlib.compress(b''.join(rows), 9))+chunk(b'IEND', b'')
