# QuadPyro probe: podstat.py. Usage: python -I podstat.py path	oDESCENT.(PIG|HOG) [args]. Formats: docs/formats.md
import struct, sys, collections
d = open(sys.argv[1], 'rb').read()
# same walk as pigwalk.py, to the polygon models
p = 4 + 4 + 800*2 + 800*26 + 500 + 4 + 70*82 + 4 + 60*130 + 4 + 30*66 + 4 + 30*486 + 4 + 600*8 + 4 + 30*115 + 4 + 29*16
npm = struct.unpack_from('<i', d, p)[0]; p += 4; hdr = p; p += npm*734
models = []
for k in range(npm):
    n_sub, size = struct.unpack_from('<ii', d, hdr + k*734); models.append(d[p:p+size]); p += size
def walk(m, o, st, seen):
    if o in seen: return
    seen.add(o)
    while True:
        op = struct.unpack_from('<H', m, o)[0]
        if op == 0: return
        n = struct.unpack_from('<H', m, o+2)[0]
        if op == 1: o += 4 + n*12
        elif op == 7: o += 8 + n*12
        elif op in (2, 3):
            st[('flat' if op == 2 else 'tmap', n)] += 1
            o += 30 + ((n & ~1) + 1)*2 + (n*12 if op == 3 else 0)
        elif op == 4:
            f, b = struct.unpack_from('<HH', m, o+28); walk(m, o+f, st, seen); walk(m, o+b, st, seen); o += 32; return
        elif op == 5: st[('rod', 1)] += 1; o += 36
        elif op == 6: walk(m, o + struct.unpack_from('<H', m, o+16)[0], st, seen); o += 20
        elif op == 8: o += 4
        else: st[('BAD', op)] += 1; return
tot = collections.Counter()
names = {41: "exit", 42: "exit destroyed", 43: "player ship"}
for k in range(npm):
    st = collections.Counter(); walk(models[k], 0, st, set()); tot += st
    if k in names: print(k, names[k], dict(sorted(st.items())))
by_n = collections.Counter()
for (kind, n), c in tot.items():
    if kind in ('flat','tmap'): by_n[n] += c
print("all", npm, "models, faces by vertex count:", dict(sorted(by_n.items())))
