"""Scan Descent 1's polygon models (DESCENT.PIG) for prism-like parts: rings of long quads sharing
long parallel edges around an axis (gun barrels, engine pods), the candidates for rounding on the NV1.

    python -I tools/py/podscan.py path/to/DESCENT.PIG

Table layout as src/data.c (bm_read_all order); model opcodes as Parallax's 3D/INTERP.ASM.
Read-only; prints a table per model and a summary."""
import struct, sys, math, collections

MAX_TEXTURES, VCLIP_MAXNUM, MAX_SUBMODELS, MAX_POLYGON_MODELS = 800, 70, 10, 85
SZ = dict(TMAP_INFO=26, VCLIP=82, ECLIP=130, WCLIP=66, ROBOT_INFO=486, JOINTPOS=8, WEAPON_INFO=115,
          POWERUP_INFO=16, POLYMODEL=734, PLAYER_SHIP=132)
MAX_OBJ_BITMAPS = 210

def i32(d, o): return struct.unpack_from('<i', d, o)[0]
def u16(d, o): return struct.unpack_from('<H', d, o)[0]
def s16(d, o): return struct.unpack_from('<h', d, o)[0]
def vec(d, o): return tuple(x / 65536.0 for x in struct.unpack_from('<3i', d, o))

def tables(d):
    p = 4
    p += 4 + MAX_TEXTURES * 2 + MAX_TEXTURES * SZ['TMAP_INFO'] + 500 + 4 + VCLIP_MAXNUM * SZ['VCLIP']
    p += 4 + 60 * SZ['ECLIP'] + 4 + 30 * SZ['WCLIP']
    n_robots = i32(d, p)
    robot_models = [i32(d, p + 4 + i * SZ['ROBOT_INFO']) for i in range(n_robots)]	# robot_info.model_num first
    p += 4 + 30 * SZ['ROBOT_INFO'] + 4 + 600 * SZ['JOINTPOS'] + 4 + 30 * SZ['WEAPON_INFO'] + 4 + 29 * SZ['POWERUP_INFO']
    n = i32(d, p); p += 4
    models = []
    for i in range(n):
        m = p + i * SZ['POLYMODEL']
        models.append(dict(n_models=i32(d, m), size=i32(d, m + 4),
                           ptrs=[i32(d, m + 12 + k * 4) for k in range(MAX_SUBMODELS)]))
    p += n * SZ['POLYMODEL']
    for mo in models:
        mo['data'] = d[p:p + mo['size']]; p += mo['size']
    p += 160 + MAX_POLYGON_MODELS * 8 + MAX_OBJ_BITMAPS * 4
    ship = i32(d, p)
    return models, robot_models, ship

def walk(data, o, pts, polys, depth=0):
    """one submodel: points by index, polygons as (kind, [point indices]); subcalls not followed"""
    while depth < 32:
        op, cnt = u16(data, o), u16(data, o + 2)
        if op == 0: return
        if op in (1, 7):
            base, start = (o + 4, 0) if op == 1 else (o + 8, u16(data, o + 4))
            for i in range(cnt): pts[start + i] = vec(data, base + i * 12)
            o = base + cnt * 12
        elif op in (2, 3):
            idx = [u16(data, o + 30 + i * 2) for i in range(cnt)]
            polys.append(('t' if op == 3 else 'f', idx))
            o += 30 + ((cnt & ~1) + 1) * 2 + (cnt * 12 if op == 3 else 0)
        elif op == 4:
            walk(data, o + u16(data, o + 28), pts, polys, depth + 1)
            walk(data, o + u16(data, o + 30), pts, polys, depth + 1)
            o += 32
        elif op == 5: o += 36
        elif op == 6: o += 20
        elif op == 8: o += 4
        else: raise ValueError('opcode %d at %d' % (op, o))

def sub(a, b): return tuple(x - y for x, y in zip(a, b))
def dot(a, b): return sum(x * y for x, y in zip(a, b))
def mag(a): return math.sqrt(dot(a, a))
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def unit(a):
    m = mag(a); return tuple(x / m for x in a) if m > 1e-9 else a
def key(p): return tuple(round(x * 64) for x in p)	# positions to 1/64 unit: duplicated points still match

def rings(pts, polys):
    """long quads: the two opposite edges that are parallel and at least 1.5x the other pair"""
    longq = []	# (poly index, axis unit, edges ((ka,kb),(kc,kd)), length, width)
    for pi, (kind, idx) in enumerate(polys):
        if len(idx) != 4 or any(i not in pts for i in idx): continue
        P = [pts[i] for i in idx]
        e = [sub(P[(k + 1) % 4], P[k]) for k in range(4)]
        for a, b, c, dd in ((0, 2, 1, 3), (1, 3, 0, 2)):	# edges a, b opposite (long), c, dd the others
            la, lb, lc, ld = mag(e[a]), mag(e[b]), mag(e[c]), mag(e[dd])
            if min(la, lb) < 1e-6 or min(lc, ld) < 1e-6: continue
            if abs(dot(unit(e[a]), unit(e[b]))) < 0.98: continue
            if min(la, lb) < 1.5 * max(lc, ld): continue
            E1 = frozenset((key(P[a]), key(P[(a + 1) % 4])))
            E2 = frozenset((key(P[b]), key(P[(b + 1) % 4])))
            longq.append((pi, unit(e[a]), (E1, E2), (la + lb) / 2, (lc + ld) / 2))
            break
    by_edge = collections.defaultdict(list)
    for j, q in enumerate(longq):
        for E in q[2]: by_edge[E].append(j)
    nb = collections.defaultdict(set)
    for E, js in by_edge.items():
        for a in js:
            for b in js:
                if a != b and abs(dot(longq[a][1], longq[b][1])) > 0.98: nb[a].add(b)
    seen, out = set(), []
    for j in range(len(longq)):
        if j in seen or not nb[j]: continue
        comp, st = [], [j]
        while st:
            x = st.pop()
            if x in seen: continue
            seen.add(x); comp.append(x); st.extend(nb[x])
        closed = all(len(nb[x]) == 2 for x in comp) and len(comp) >= 3
        normals = {}
        for x in comp:
            idx = polys[longq[x][0]][1]; P = [pts[i] for i in idx]
            normals[x] = unit(cross(sub(P[1], P[0]), sub(P[2], P[0])))
        turns = sorted(set(round(math.degrees(math.acos(max(-1, min(1, dot(normals[a], normals[b])))))) for a in comp for b in nb[a]))
        out.append(dict(n=len(comp), closed=closed, length=sum(longq[x][3] for x in comp) / len(comp),
                        width=sum(longq[x][4] for x in comp) / len(comp), turns=turns,
                        kinds=''.join(sorted(set(polys[longq[x][0]][0] for x in comp)))))
    return out

def main(path):
    d = open(path, 'rb').read()
    models, robot_models, ship = tables(d)
    who = collections.defaultdict(list)
    for r, m in enumerate(robot_models): who[m].append('robot %d' % r)
    who[ship].append('player ship')
    tot_polys = tot_ring_faces = 0
    for mi, mo in enumerate(models):
        polys_all, found = 0, []
        for k in range(mo['n_models']):
            pts, polys = {}, []
            try: walk(mo['data'], mo['ptrs'][k], pts, polys)
            except (ValueError, struct.error) as e:
                print('model %d submodel %d: %s' % (mi, k, e)); continue
            polys_all += len(polys)
            for r in rings(pts, polys): r['sub'] = k; found.append(r)
        tot_polys += polys_all
        ring_faces = sum(r['n'] for r in found)
        tot_ring_faces += ring_faces
        print('model %2d %-28s %2d submodels %4d polys, %d rings (%d faces)' % (
            mi, ', '.join(who.get(mi, [])) or '-', mo['n_models'], polys_all, len(found), ring_faces))
        for r in found:
            print('    sub %d: %d faces %s, length %.2f width %.2f, turns %s deg, %s' % (
                r['sub'], r['n'], 'closed' if r['closed'] else 'open', r['length'], r['width'], r['turns'],
                {'t': 'textured', 'f': 'flat', 'ft': 'mixed'}.get(r['kinds'], r['kinds'])))
    print('total: %d models, %d polygons, %d in rings' % (len(models), tot_polys, tot_ring_faces))

if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else r'C:\Users\Claude\Code\refs\descent-data\DESCENT.PIG')
