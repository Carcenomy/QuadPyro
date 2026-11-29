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

def corner_positions(pts, idx):
    """positions in a polygon's point list of its distinct corners (a repeated point dropped)"""
    def same(a, b): return mag(sub(pts[idx[a]], pts[idx[b]])) < 0.03	# Parallax's near-copies sit ~0.016 apart
    out = []
    for k in range(len(idx)):
        if out and same(out[-1], k): continue
        out.append(k)
    while len(out) > 1 and same(out[-1], out[0]): out.pop()
    return out

def closed_rings(pts, polys):
    """[(axis, [faces])]: closed rings of textured quads, each sharing an edge with the next, the two
    shared edges of a face opposite and parallel (the ring's axis direction), one turn angle all round
    (no face split in two). Any length: short barrels count (the shared edges give the axis)."""
    plist = [(p['kind'], p['idx']) for p in polys]
    def ekey(P, k): return frozenset((ps.key(P[k]), ps.key(P[(k + 1) % 4])))
    quads, qpos = {}, {}
    for pi, (kind, idx) in enumerate(plist):
        if kind != 't' or any(i not in pts for i in idx): continue
        pos = corner_positions(pts, idx)	# Parallax sometimes repeats a corner (a 5-point quad)
        if len(pos) != 4: continue
        P = [pts[idx[k]] for k in pos]
        if min(mag(sub(P[(k + 1) % 4], P[k])) for k in range(4)) < 1e-6: continue
        quads[pi], qpos[pi] = P, pos
    owners = collections.defaultdict(list)
    for pi, P in quads.items():
        for k in range(4): owners[ekey(P, k)].append(pi)
    nodes = {}	# (pi, a): face pi with opposite edges a, a+2 both shared, parallel
    for pi, P in quads.items():
        for a in (0, 1):
            b = a + 2
            ea, eb = sub(P[a + 1], P[a]), sub(P[(b + 1) % 4], P[b])
            if abs(dot(unit(ea), unit(eb))) < 0.98: continue
            Ea, Eb = ekey(P, a), ekey(P, b)
            if len(owners[Ea]) != 2 or len(owners[Eb]) != 2: continue
            nodes[(pi, a)] = dict(pi=pi, axis=unit(ea), edges=(Ea, Eb), long_pair=a, pos=qpos[pi])
    nb = collections.defaultdict(set)
    by_edge = collections.defaultdict(list)
    for n, q in nodes.items():
        for E in q['edges']: by_edge[E].append(n)
    for ns in by_edge.values():
        for x in ns:
            for y in ns:
                if x[0] != y[0] and abs(dot(nodes[x]['axis'], nodes[y]['axis'])) > 0.98: nb[x].add(y)
    out, seen, used = [], set(), set()
    for j in sorted(nodes):
        if j in seen or not nb[j]: continue
        comp, st = [], [j]
        while st:
            x = st.pop()
            if x in seen: continue
            seen.add(x); comp.append(x); st.extend(nb[x])
        if len(comp) < 3 or len(comp) > 12 or not all(len(nb[x]) == 2 for x in comp): continue
        if len(set(x[0] for x in comp)) != len(comp) or any(x[0] in used for x in comp): continue
        def normal(x):
            P = quads[x[0]]
            return unit(cross(sub(P[1], P[0]), sub(P[2], P[0])))
        turns = [math.degrees(math.acos(max(-1, min(1, dot(normal(a), normal(b)))))) for a in comp for b in nb[a]]
        if max(turns) - min(turns) > 12 or min(turns) < 5: continue	# one angle, no face split in two
        ax = nodes[comp[0]]['axis']
        axis = unit(tuple(sum(c) for c in zip(*[scl(nodes[x]['axis'], 1 if dot(nodes[x]['axis'], ax) > 0 else -1) for x in comp])))
        used |= set(x[0] for x in comp)
        out.append((axis, [nodes[x] for x in comp]))
    return out

def ring_frame(pts, polys, axis, faces):
    verts = {ps.key(pts[i]): pts[i] for f in faces for i in polys[f['pi']]['idx']}
    cen = scl(tuple(sum(c) for c in zip(*verts.values())), 1.0 / len(verts))
    def foot(p): return add(cen, scl(axis, dot(sub(p, cen), axis)))	# nearest point on the axis
    def radial(p): return sub(p, foot(p))
    def onto(p, r):	# p moved out along its radial direction to distance r from the axis
        f = foot(p); d = sub(p, f)
        return add(f, scl(unit(d), r)) if mag(d) > 1e-9 else p
    return cen, foot, radial, onto

def round_ring(pts, polys, axis, faces):
    """records for one ring's faces: {poly offset: [patch]}, a patch = (corners, grid points 1 3 4 5 7, corner normals or None)"""
    cen, foot, radial, onto = ring_frame(pts, polys, axis, faces)
    recs = {}
    for f in faces:
        poly = polys[f['pi']]
        C = [pts[poly['idx'][k]] for k in f['pos']]
        R = [mag(radial(c)) for c in C]
        def mid(a, b): return scl(add(C[a], C[b]), 0.5)
        # grid: M3 = (c0,c1), M5 = (c3,c2), M1 = (c0,c3), M7 = (c1,c2), M4 centre
        long_01 = f['long_pair'] in (0, 2)	# shared edges 0-1 and 2-3: the arc runs across 0-3 and 1-2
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
        recs[poly['off']] = [(tuple(f['pos']), [M[1], M[3], M[4], M[5], M[7]], N)]
    return recs

def disc_patches(C, foot, radial, onto):
    """a flat convex n-gon (3..6 corners, polygon order) drawn with its edges bowed onto the circle round
    the ring's axis (each edge's midpoint at its corners' mean distance from the axis, as the ring's own
    end edges are, so the seams agree): one patch for 3 or 4 corners, two for 5 or 6 (split along the
    straight diagonal 0-3). [(corner indices, grid points 1 3 4 5 7, None)]"""
    n = len(C)
    R = [mag(radial(c)) for c in C]
    def bow(i, j): return onto(scl(add(C[i], C[j]), 0.5), (R[i] + R[j]) / 2)
    def straight(i, j): return scl(add(C[i], C[j]), 0.5)
    def patch(c, e):	# corners c (4 indices); e: edge points for c0-c1, c1-c2, c3-c2, c0-c3
        P = [C[i] for i in c]
        M1, M3, M5, M7 = e[3], e[0], e[2], e[1]
        M4 = sub(scl(add(add(M1, M3), add(M5, M7)), 0.5), scl(add(add(P[0], P[1]), add(P[2], P[3])), 0.25))
        return (tuple(c), [M1, M3, M4, M5, M7], None)
    if n == 3: return [patch((0, 1, 2, 2), [bow(0, 1), bow(1, 2), C[2], bow(2, 0)])]
    if n == 4: return [patch((0, 1, 2, 3), [bow(0, 1), bow(1, 2), bow(2, 3), bow(3, 0)])]
    if n == 5: return [patch((0, 1, 2, 3), [bow(0, 1), bow(1, 2), bow(2, 3), straight(0, 3)]),
                       patch((3, 4, 0, 0), [bow(3, 4), bow(4, 0), C[0], straight(3, 0)])]
    if n == 6: return [patch((0, 1, 2, 3), [bow(0, 1), bow(1, 2), bow(2, 3), straight(0, 3)]),
                       patch((3, 4, 5, 0), [bow(3, 4), bow(4, 5), bow(5, 0), straight(3, 0)])]
    return None

def ring_ends(pts, polys, axis, faces, ring_pis):
    """the ring's end caps (polygons on an end's corners) and muzzles (smaller polygons facing along the
    axis, centred on it, at an end), each as disc patches: {poly offset: [patch]}"""
    cen, foot, radial, onto = ring_frame(pts, polys, axis, faces)
    ends = [set(), set()]
    span = [dot(sub(pts[i], cen), axis) for f in faces for i in polys[f['pi']]['idx']]
    lo, hi = min(span), max(span)
    for f in faces:
        for i in polys[f['pi']]['idx']:
            t = dot(sub(pts[i], cen), axis)
            ends[0 if t < (lo + hi) / 2 else 1].add(ps.key(pts[i]))
    rmax = max(mag(radial(pts[i])) for f in faces for i in polys[f['pi']]['idx'])
    recs = {}
    for pi, poly in enumerate(polys):
        if pi in ring_pis or any(i not in pts for i in poly['idx']): continue
        pos = corner_positions(pts, poly['idx'])
        if not 3 <= len(pos) <= 6: continue
        C = [pts[poly['idx'][k]] for k in pos]
        keys = set(ps.key(c) for c in C)
        cap = any(keys <= e for e in ends) and len(keys) == len(C)
        muzzle = False
        if not cap:
            nrm = unit(cross(sub(C[1], C[0]), sub(C[2], C[0])))
            cc = scl(tuple(sum(x) for x in zip(*C)), 1.0 / len(C))
            t = dot(sub(cc, cen), axis)
            near_end = min(abs(t - lo), abs(t - hi)) < 0.08 * (hi - lo) + 0.02
            muzzle = abs(dot(nrm, axis)) > 0.97 and mag(radial(cc)) < 0.25 * rmax and near_end and all(mag(radial(c)) < rmax for c in C)
        if not (cap or muzzle): continue
        P = disc_patches(C, foot, radial, onto)
        if P: recs[poly['off']] = [(tuple(pos[c] for c in cs), M, N) for cs, M, N in P]
    return recs

def closed_cones(pts, polys, skip):
    """[(apex, [poly indices in fan order])]: closed fans of triangles round one apex (missile noses,
    spikes), each sharing its two apex edges with its neighbours, one turn angle all round"""
    tris = {}
    for pi, p in enumerate(polys):
        if pi in skip or len(p['idx']) != 3 or any(i not in pts for i in p['idx']): continue
        tris[pi] = [pts[i] for i in p['idx']]
    by_vert = collections.defaultdict(list)
    for pi, P in tris.items():
        for v in P: by_vert[ps.key(v)].append(pi)
    out, used = [], set()
    for vk, fan in by_vert.items():
        fan = [pi for pi in fan if pi not in used]
        if not 3 <= len(fan) <= 12: continue
        # neighbours: triangles sharing an edge from the apex
        def others(pi): return [ps.key(v) for v in tris[pi] if ps.key(v) != vk]
        nbr = collections.defaultdict(list)
        for pi in fan:
            for o in others(pi): nbr[o].append(pi)
        if not all(len(x) == 2 for x in nbr.values()) or len(nbr) != len(fan): continue
        # walk the fan in order
        order, cur, prev_edge = [fan[0]], fan[0], others(fan[0])[0]
        while len(order) < len(fan):
            e = [o for o in others(cur) if o != prev_edge][0]
            nxt = [x for x in nbr[e] if x != cur][0]
            if nxt in order: break
            order.append(nxt); cur, prev_edge = nxt, e
        if len(order) != len(fan): continue
        def normal(pi):
            P = tris[pi]
            return unit(cross(sub(P[1], P[0]), sub(P[2], P[0])))
        turns = [math.degrees(math.acos(max(-1, min(1, dot(normal(order[k]), normal(order[(k + 1) % len(order)])))))) for k in range(len(order))]
        if max(turns) - min(turns) > 12 or min(turns) < 5: continue
        apex = [v for v in tris[fan[0]] if ps.key(v) == vk][0]
        used |= set(order)
        out.append((apex, order))
    return out

def round_cone(pts, polys, apex, order):
    """a fan's triangles as patches with the base edge bowed onto the circle round the axis (apex to the
    base corners' centre) and normals of the cone at each corner: {poly offset: [patch]}"""
    base = {}
    for pi in order:
        for i in polys[pi]['idx']:
            if ps.key(pts[i]) != ps.key(apex): base[ps.key(pts[i])] = pts[i]
    bc = scl(tuple(sum(c) for c in zip(*base.values())), 1.0 / len(base))
    axis = unit(sub(apex, bc))	# base -> apex
    h = dot(sub(apex, bc), axis)
    def foot(p): return add(bc, scl(axis, dot(sub(p, bc), axis)))
    def radial(p): return sub(p, foot(p))
    def onto(p, r):
        f = foot(p); d = sub(p, f)
        return add(f, scl(unit(d), r)) if mag(d) > 1e-9 else p
    def cone_n(p):	# outward cone normal at a base direction p
        r = mag(radial(p))
        return unit(add(scl(unit(radial(p)), h), scl(axis, r))) if r > 1e-9 else axis
    recs = {}
    for pi in order:
        poly = polys[pi]
        C = [pts[i] for i in poly['idx']]
        ka = [k for k in range(3) if ps.key(C[k]) == ps.key(apex)][0]
        b1, b2 = (ka + 1) % 3, (ka + 2) % 3	# polygon order: apex, b1, b2
        R1, R2 = mag(radial(C[b1])), mag(radial(C[b2]))
        m = onto(scl(add(C[b1], C[b2]), 0.5), (R1 + R2) / 2)
        A = C[ka]
        # patch corners c0 = b1, c1 = b2, c2 = c3 = apex: M3 the bowed base, M1 / M7 the straight sides
        M3, M1, M7, M5 = m, scl(add(C[b1], A), 0.5), scl(add(C[b2], A), 0.5), A
        M4 = onto(scl(add(m, A), 0.5), (R1 + R2) / 4)
        N = [cone_n(C[b1]), cone_n(C[b2]), cone_n(m), cone_n(m)]
        n0 = unit(cross(sub(C[1], C[0]), sub(C[2], C[0])))
        if dot(n0, N[2]) < 0: N = [scl(n, -1) for n in N]
        recs[poly['off']] = [((b1, b2, ka, ka), [M1, M3, M4, M5, M7], N)]
    return recs

def fixv(v): return struct.pack('<3i', *[int(round(x * 65536.0)) for x in v])

def main():
    pig = sys.argv[1] if len(sys.argv) > 1 else r'C:\Users\Claude\Code\refs\descent-data\DESCENT.PIG'
    cfg = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'descent_sow.txt')
    out = sys.argv[3] if len(sys.argv) > 3 else 'DESCENT.SOW'
    models, robot_models, ship = ps.tables(open(pig, 'rb').read())
    want = {}	# model -> set of submodels, or None for all
    for line in open(cfg, encoding='utf-8'):
        w = line.split('#')[0].split()
        if not w: continue
        if w[0] == 'round':
            for a in w[1:]:
                m, _, subs = a.partition(':')
                for mi in (range(len(models)) if m == '*' else [int(m)]):
                    if subs: want[mi] = (want.get(mi) or set()) | set(int(x) for x in subs.split(','))
                    else: want[mi] = None
        else: raise SystemExit('descent_sow.txt: unknown command %r' % w[0])
    blob = [b'SOW2', struct.pack('<I', len(models))]
    total = 0
    for mi, mo in enumerate(models):
        recs = {}
        if mi in want:
            nring = ncap = ncone = 0
            for k in range(mo['n_models']):
                if want[mi] is not None and k not in want[mi]: continue
                pts, polys = {}, []
                walk(mo['data'], mo['ptrs'][k], pts, polys)
                rings = closed_rings(pts, polys)
                ring_pis = set(f['pi'] for _, faces in rings for f in faces)
                for axis, faces in rings:
                    recs.update(round_ring(pts, polys, axis, faces)); nring += 1
                    for off, P in ring_ends(pts, polys, axis, faces, ring_pis).items():
                        if off not in recs: recs[off] = P; ncap += 1
                for apex, order in closed_cones(pts, polys, ring_pis):
                    recs.update(round_cone(pts, polys, apex, order)); ncone += 1
            print('model %d: %d rings, %d ends (caps and muzzles), %d cones, %d records' % (mi, nring, ncap, ncone, len(recs)))
        blob.append(struct.pack('<II', mo['size'], len(recs)))
        for off in sorted(recs):
            P = recs[off]
            blob.append(struct.pack('<IHH', off, 1 | (2 if P[0][2] else 0), len(P)))
            for corners, M, N in P:
                blob.append(struct.pack('<4B', *corners) + b''.join(fixv(v) for v in M) + b''.join(fixv(n) for n in (N or [(0, 0, 0)] * 4)))
        total += len(recs)
    open(out, 'wb').write(b''.join(blob))
    print('%s: %d models, %d records' % (out, len(models), total))

if __name__ == '__main__':
    main()
