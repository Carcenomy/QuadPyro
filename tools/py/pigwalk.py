# QuadPyro probe: pigwalk.py. Usage: python -I pigwalk.py path	oDESCENT.(PIG|HOG) [args]. Formats: docs/formats.md
import struct, sys
d = open(sys.argv[1], 'rb').read()
p = 0
def i32():
    global p; v = struct.unpack_from('<i', d, p)[0]; p += 4; return v
def skip(n):
    global p; p += n
start = i32()
print("Pigdata_start", start)
ntex = i32(); tex = struct.unpack_from('<800H', d, p); skip(800*2); skip(800*26)
skip(250); skip(250)
print("NumTextures", ntex)
nv = i32(); skip(70*82); ne = i32(); skip(60*130); nw = i32(); skip(30*66)
nr = i32(); skip(30*486); nj = i32(); skip(600*8); nwp = i32(); skip(30*115); npu = i32(); skip(29*16)
npm = i32(); pm_hdr = p; skip(npm*734)
print("vclips", nv, "effects", ne, "wallanims", nw, "robots", nr, "joints", nj, "weapons", nwp, "powerups", npu, "polymodels", npm)
sizes = []
for k in range(npm):
    n_models, data_size = struct.unpack_from('<ii', d, pm_hdr + k*734)
    sizes.append((n_models, data_size))
for n_models, ds in sizes: skip(ds)
skip(80*2); skip(85*4); skip(85*4); skip(210*2); skip(210*2)
ship_model = struct.unpack_from('<i', d, p)[0]; skip(132)
ncp = i32(); skip(4*2); skip(250); skip(250); not_ = i32(); skip(100); skip(100); skip(100*4)
fmb = i32(); ng = i32(); skip(4*12); skip(4*12)
exitm = i32(); dexitm = i32()
print("player ship model", ship_model, "cockpits", ncp, "objtypes", not_, "reactor guns", ng)
print("exit model", exitm, "destroyed exit", dexitm, "->", sizes[exitm] if 0 <= exitm < npm else None)
print("end of tables", p, "+ xlat 3600 =", p + 3600, "| Pigdata_start", start, "MATCH" if p + 3600 == start else "MISMATCH")
q = start; nb, ns = struct.unpack_from('<ii', d, q)
print("bitmaps", nb, "sounds", ns)
