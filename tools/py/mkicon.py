"""res/quadpyro.ico: QuadPyro's icon, drawn here (no artwork copied). Black left, amber right, the title
card's grid sphere (qptitle.c), QUADPYRO on a white strip. 32x32 and 16x16, each 8-bit and 4-bit
(Win95 picks by display depth).  python -I tools/py/mkicon.py [out.ico] [preview.png-prefix]"""
import math, random, struct, sys, os

SS = 8

def lerp(a, b, t): return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))

# the title card's sphere (src/d1/qptitle.c): a cube's faces pushed onto the sphere, 4 grid lines a
# face edge glowing green-cyan on dark teal; the same light and half vectors, colours and highlight
FC = [((1,0,0),(0,0,-1),(0,-1,0)), ((-1,0,0),(0,0,1),(0,-1,0)), ((0,1,0),(1,0,0),(0,0,1)),
      ((0,-1,0),(1,0,0),(0,0,-1)), ((0,0,1),(1,0,0),(0,-1,0)), ((0,0,-1),(-1,0,0),(0,-1,0))]
def unit(v): m = math.sqrt(sum(c * c for c in v)); return tuple(c / m for c in v)
def dot(a, b): return sum(a[i] * b[i] for i in range(3))
LV = unit((-0.45, 0.55, -0.70))
HV = unit((LV[0], LV[1], LV[2] - 1.0))
def rot():
    ay, ax = math.radians(35), math.radians(-25)
    Ry = ((math.cos(ay), 0, math.sin(ay)), (0, 1, 0), (-math.sin(ay), 0, math.cos(ay)))
    Rx = ((1, 0, 0), (0, math.cos(ax), -math.sin(ax)), (0, math.sin(ax), math.cos(ax)))
    return tuple(tuple(sum(Rx[i][k] * Ry[k][j] for k in range(3)) for j in range(3)) for i in range(3))
ROT = rot()
def sphere_col(n, linew, freq):
    """n: view-space normal (x right, y up, -z towards the eye)"""
    m = tuple(sum(ROT[k][q] * n[k] for k in range(3)) for q in range(3))	# model = R^T view
    f = max(range(6), key=lambda i: dot(m, FC[i][0]))
    c0, ea, eb = FC[f]
    t = dot(m, c0)
    a, b = dot(m, ea) / t, dot(m, eb) / t
    ga, gb = abs(a * freq - math.floor(a * freq + 0.5)), abs(b * freq - math.floor(b * freq + 0.5))	# the card: freq 4
    line = ga < linew or gb < linew
    d = max(0.0, dot(n, LV)); h = dot(n, HV)
    s = h ** 28 if h > 0.75 else 0.0
    base = (0.30, 0.95, 0.75) if line else (0.04, 0.36, 0.34)
    return tuple(min(1.0, base[q] * (0.18 + 0.82 * d) + 0.7 * s) * 255 for q in range(3))

FONT = {'Q': ['###', '#.#', '#.#', '##.', '.##'], 'U': ['#.#', '#.#', '#.#', '#.#', '###'],
        'A': ['###', '#.#', '###', '#.#', '#.#'], 'D': ['##.', '#.#', '#.#', '#.#', '##.'],
        'P': ['###', '#.#', '###', '#..', '#..'], 'Y': ['#.#', '#.#', '###', '.#.', '.#.'],
        'R': ['###', '#.#', '##.', '#.#', '#.#'], 'O': ['###', '#.#', '#.#', '#.#', '###']}

def render(size):
    noise = random.Random(3)
    amb = [[noise.random() for _ in range(64)] for _ in range(64)]
    art_h = size if size == 16 else 25	# the 16x16 has no lettering (too small to read)
    cx, cy = size / 2.0, art_h / 2.0
    R = art_h / 2.0 - (1.2 if size == 16 else 2.0)
    img = []
    for y in range(size):
        row = []
        for x in range(size):
            acc = [0, 0, 0]
            for sy in range(SS):
                for sx in range(SS):
                    px, py = x + (sx + 0.5) / SS, y + (sy + 0.5) / SS
                    if py >= art_h:
                        c = (255, 255, 255)
                    else:
                        if px < cx: c = (0, 0, 0)
                        else:
                            n = amb[int(py * 64 / size)][int(px * 64 / size)]
                            c = lerp((250, 142, 28), (255, 204, 40), n)	# D1X's amber
                        u, v = (px - cx) / R, (py - cy) / R
                        r2 = u * u + v * v
                        if r2 <= 1:
                            c = sphere_col((u, -v, -math.sqrt(1 - r2)), 0.09 if size == 32 else 0.07, 2 if size == 32 else 1)
                        elif r2 <= (1 + 1.0 / R) ** 2:
                            c = lerp(c, (0, 0, 0), 0.7)	# a dark rim so the orb stands off the amber
                    for i in range(3): acc[i] += c[i]
            row.append(tuple(int(a / (SS * SS) + 0.5) for a in acc))
        img.append(row)
    if size == 32:
        for y in range(25, 27): img[y] = [(0, 0, 0)] * 32 if y == 25 else img[y]
        x0 = 1
        for ch in 'QUADPYRO':
            for gy, line in enumerate(FONT[ch]):
                for gx, b in enumerate(line):
                    if b == '#': img[27 + gy][x0 + gx] = (0, 0, 0)
            x0 += 4
    return img

VGA16 = [(0,0,0),(128,0,0),(0,128,0),(128,128,0),(0,0,128),(128,0,128),(0,128,128),(192,192,192),
         (128,128,128),(255,0,0),(0,255,0),(255,255,0),(0,0,255),(255,0,255),(0,255,255),(255,255,255)]

def nearest(pal, c): return min(range(len(pal)), key=lambda i: sum((pal[i][k] - c[k]) ** 2 for k in range(3)))

def palette256(imgs):
    cols = {}
    for img in imgs:
        for row in img:
            for c in row:
                q = tuple((v >> 3) << 3 for v in c)
                cols[q] = cols.get(q, 0) + 1
    pal = sorted(cols, key=lambda c: -cols[c])[:256]
    return pal + [(0, 0, 0)] * (256 - len(pal))

BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
def dib(img, pal, bits):
    h, w = len(img), len(img[0])
    if bits == 4:	# 16 colours: ordered dither, or the shading is lost
        idx = [[nearest(pal, tuple(max(0, min(255, c[k] + (BAYER[y % 4][x % 4] / 16.0 - 0.47) * 55)) for k in range(3)))
                for x, c in enumerate(row)] for y, row in enumerate(img)]
        if h == 32:	# the lettering strip stays clean
            for y in range(25, 32): idx[y] = [nearest(pal, c) for c in img[y]]
    else:
        idx = [[nearest(pal, c) for c in row] for row in img]
    stride = ((w * bits + 31) // 32) * 4
    xor = b''
    for y in range(h - 1, -1, -1):
        r = bytearray(stride)
        for x in range(w):
            if bits == 8: r[x] = idx[y][x]
            else: r[x // 2] |= idx[y][x] << (4 if x % 2 == 0 else 0)
        xor += bytes(r)
    mstride = ((w + 31) // 32) * 4
    andm = bytes(mstride * h)	# fully opaque
    hdr = struct.pack('<IiiHHIIiiII', 40, w, h * 2, 1, bits, 0, len(xor) + len(andm), 0, 0, len(pal), 0)
    return hdr + b''.join(struct.pack('<BBBB', c[2], c[1], c[0], 0) for c in pal) + xor + andm, idx

def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', '..', 'res', 'quadpyro.ico')
    imgs = {32: render(32), 16: render(16)}
    p256 = palette256(imgs.values())
    entries = []
    for size in (32, 16):
        for bits, pal in ((8, p256), (4, VGA16)):
            data, _ = dib(imgs[size], pal, bits)
            entries.append((size, bits, len(pal), data))
    ico = struct.pack('<HHH', 0, 1, len(entries))
    off = 6 + 16 * len(entries)
    body = b''
    for size, bits, nc, data in entries:
        ico += struct.pack('<BBBBHHII', size, size, 0 if nc >= 256 else nc, 0, 1, bits, len(data), off + len(body))
        body += data
    open(out, 'wb').write(ico + body)
    print('%s: %d images' % (out, len(entries)))
    if len(sys.argv) > 2:	# previews (PPM; scaled up)
        for size in (32, 16):
            for bits, pal in ((8, p256), (4, VGA16)):
                _, idx = dib(imgs[size], pal, bits)
                k = 256 // size
                with open('%s_%d_%d.ppm' % (sys.argv[2], size, bits), 'wb') as f:
                    f.write(b'P6 256 256 255\n')
                    for y in range(256):
                        f.write(bytes(v for x in range(256) for v in pal[idx[y // k][x // k]]))
main()
