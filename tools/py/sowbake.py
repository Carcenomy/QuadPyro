"""Bake DESCENT.SOW: QuadPyro's render-only changes to Descent 1's polygon models, from DESCENT.PIG and
descent_sow.txt (what to change). Gameplay never reads it: submodels, points, radii and gun points stay
Parallax's; only how polygons are drawn changes.

    python -I tools/py/sowbake.py [DESCENT.PIG] [tools/descent_sow.txt] [out DESCENT.SOW]

descent_sow.txt, one command per line (# comments):
    round M [M ...]     closed prism rings of these models drawn round (or `round *` for all models)

Rounding (closed rings of 3+ long quads, every neighbour at the same angle, no face split in two):
the ring's axis is its long edges' mean direction through the centroid of its vertices; each face
becomes a 9-point surface: corners and long-edge midpoints as Parallax's, short-edge midpoints and
the centre pushed out onto the circle at that point's distance from the axis (tapers kept), and each
corner gets the radial normal (smooth shading across the ring).

DESCENT.SOW (little-endian):
    "SOW1", u32 n_models; per model: u32 model_data_size (checked against the game's), u32 n_records;
    per record: u32 polygon offset in the model's data, u16 flags (1 = grid, 2 = corner normals),
    u16 0, 5 points (grid indices 1 3 4 5 7: col * 3 + row, col along v0->v1, row along v0->v3), 4
    corner normals; vectors are 3 x i32 fix (16.16), model space.
Derived from the game data: never committed (like the HOG and PIG)."""
import os, sys, struct, math, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import podscan as ps

def walk(data, o, pts, polys, depth=0):
    """as podscan.walk, with each polygon's offset in the model data"""
    while depth < 32:
        op, cnt = ps.u16(data, o), ps.u16(data, o + 2)
        if op == 0: return
        if op in (1, 7):
            base, start = (o + 4, 0) if op == 1 else (o + 8, ps.u16(data, o + 4))
            for i in range(cnt): pts[start + i] = ps.vec(data, base + i * 12)
            o = base + cnt * 12
        elif op in (2, 3):
            idx = [ps.u16(data, o + 30 + i * 2) for i in range(cnt)]
            polys.append(dict(off=o, kind='t' if op == 3 else 'f', idx=idx))
            o += 30 + ((cnt & ~1) + 1) * 2 + (cnt * 12 if op == 3 else 0)
        elif op == 4:
            walk(data, o + ps.u16(data, o + 28), pts, polys, depth + 1)
            walk(data, o + ps.u16(data, o + 30), pts, polys, depth + 1)
            o += 32
        elif op == 5: o += 36
        elif op == 6: o += 20
        elif op == 8: o += 4
        else: raise ValueError('opcode %d at %d' % (op, o))

sub, dot, mag, unit, cross = ps.sub, ps.dot, ps.mag, ps.unit, ps.cross
def add(a, b): return tuple(x + y for x, y in zip(a, b))
def scl(a, k): return tuple(x * k for x in a)

def closed_rings(pts, polys):
    """[(axis, [poly indices])] for closed rings with one turn angle and no coplanar neighbours"""
    plist = [(p['kind'], p['idx']) for p in polys]
    longq, out = [], []
    for pi, (kind, idx) in enumerate(plist):
        if kind != 't' or len(idx) != 4 or any(i not in pts for i in idx): continue
        P = [pts[i] for i in idx]
        e = [sub(P[(k + 1) % 4], P[k]) for k in range(4)]
        for a, b, c, d in ((0, 2, 1, 3), (1, 3, 0, 2)):
            la, lb, lc, ld = mag(e[a]), mag(e[b]), mag(e[c]), mag(e[d])
            if min(la, lb, lc, ld) < 1e-6 or abs(dot(unit(e[a]), unit(e[b]))) < 0.98 or min(la, lb) < 1.5 * max(lc, ld): continue
            E1 = frozenset((ps.key(P[a]), ps.key(P[(a + 1) % 4])))
            E2 = frozenset((ps.key(P[b]), ps.key(P[(b + 1) % 4])))
            longq.append(dict(pi=pi, axis=unit(e[a]), edges=(E1, E2), long_pair=a))
            break
    by_edge = collections.defaultdict(list)
    for j, q in enumerate(longq):
        for E in q['edges']: by_edge[E].append(j)
    nb = collections.defaultdict(set)
    for js in by_edge.values():
        for a in js:
            for b in js:
                if a != b and abs(dot(longq[a]['axis'], longq[b]['axis'])) > 0.98: nb[a].add(b)
    seen = set()
    for j in range(len(longq)):
        if j in seen or not nb[j]: continue
        comp, st = [], [j]
        while st:
            x = st.pop()
            if x in seen: continue
            seen.add(x); comp.append(x); st.extend(nb[x])
        if len(comp) < 3 or not all(len(nb[x]) == 2 for x in comp): continue
        def normal(x):
            P = [pts[i] for i in plist[longq[x]['pi']][1]]
            return unit(cross(sub(P[1], P[0]), sub(P[2], P[0])))
        turns = set(round(math.degrees(math.acos(max(-1, min(1, dot(normal(a), normal(b))))))) for a in comp for b in nb[a])
        if len(turns) != 1 or min(turns) < 5: continue	# one angle, no face split in two
        ax = longq[comp[0]]['axis']
        axis = unit(tuple(sum(c) for c in zip(*[scl(longq[x]['axis'], 1 if dot(longq[x]['axis'], ax) > 0 else -1) for x in comp])))
        out.append((axis, [longq[x] for x in comp]))
    return out

def round_ring(pts, polys, axis, faces):
    """records for one ring: {poly offset: (grid points 1 3 4 5 7, corner normals)}"""
    verts = {ps.key(pts[i]): pts[i] for f in faces for i in polys[f['pi']]['idx']}
    cen = scl(tuple(sum(c) for c in zip(*verts.values())), 1.0 / len(verts))
    def foot(p): return add(cen, scl(axis, dot(sub(p, cen), axis)))	# nearest point on the axis
    def radial(p): return sub(p, foot(p))
    def onto(p, r):	# p moved out along its radial direction to distance r from the axis
        f = foot(p); d = sub(p, f)
        return add(f, scl(unit(d), r)) if mag(d) > 1e-9 else p
    recs = {}
    for f in faces:
        poly = polys[f['pi']]
        C = [pts[i] for i in poly['idx']]
        R = [mag(radial(c)) for c in C]
        def mid(a, b): return scl(add(C[a], C[b]), 0.5)
        # grid: M3 = (c0,c1), M5 = (c3,c2), M1 = (c0,c3), M7 = (c1,c2), M4 centre
        long_01 = f['long_pair'] in (0, 2)	# long edges 0-1 and 2-3: the arc runs across 0-3 and 1-2
        M = {}
        if long_01:
            M[3], M[5] = mid(0, 1), mid(3, 2)
            M[1] = onto(mid(0, 3), (R[0] + R[3]) / 2); M[7] = onto(mid(1, 2), (R[1] + R[2]) / 2)
            M[4] = onto(scl(add(M[3], M[5]), 0.5), (R[0] + R[1] + R[2] + R[3]) / 4)
        else:
            M[1], M[7] = mid(0, 3), mid(1, 2)
            M[3] = onto(mid(0, 1), (R[0] + R[1]) / 2); M[5] = onto(mid(3, 2), (R[3] + R[2]) / 2)
            M[4] = onto(scl(add(M[1], M[7]), 0.5), (R[0] + R[1] + R[2] + R[3]) / 4)
        N = [unit(radial(c)) for c in C]
        # Parallax's polygon normal points out of the model: keep the radial normals on the same side
        n0 = unit(cross(sub(C[1], C[0]), sub(C[2], C[0])))
        if dot(n0, scl(add(add(N[0], N[1]), add(N[2], N[3])), 0.25)) < 0:
            N = [scl(n, -1) for n in N]
        recs[poly['off']] = ([M[1], M[3], M[4], M[5], M[7]], N)
    return recs

def fixv(v): return struct.pack('<3i', *[int(round(x * 65536.0)) for x in v])

def main():
    pig = sys.argv[1] if len(sys.argv) > 1 else r'C:\Users\Claude\Code\refs\descent-data\DESCENT.PIG'
    cfg = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'descent_sow.txt')
    out = sys.argv[3] if len(sys.argv) > 3 else 'DESCENT.SOW'
    models, robot_models, ship = ps.tables(open(pig, 'rb').read())
    want = set()
    for line in open(cfg, encoding='utf-8'):
        w = line.split('#')[0].split()
        if not w: continue
        if w[0] == 'round':
            for a in w[1:]:
                want |= set(range(len(models))) if a == '*' else {int(a)}
        else: raise SystemExit('descent_sow.txt: unknown command %r' % w[0])
    blob = [b'SOW1', struct.pack('<I', len(models))]
    total = 0
    for mi, mo in enumerate(models):
        recs = {}
        if mi in want:
            for k in range(mo['n_models']):
                pts, polys = {}, []
                walk(mo['data'], mo['ptrs'][k], pts, polys)
                for axis, faces in closed_rings(pts, polys):
                    recs.update(round_ring(pts, polys, axis, faces))
            print('model %d: %d faces rounded' % (mi, len(recs)))
        blob.append(struct.pack('<II', mo['size'], len(recs)))
        for off in sorted(recs):
            M, N = recs[off]
            blob.append(struct.pack('<IHH', off, 3, 0) + b''.join(fixv(v) for v in M) + b''.join(fixv(n) for n in N))
        total += len(recs)
    open(out, 'wb').write(b''.join(blob))
    print('%s: %d models, %d records' % (out, len(models), total))

if __name__ == '__main__':
    main()
