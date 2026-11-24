# QuadPyro probe: txb.py. Usage: python -I txb.py path	oDESCENT.(PIG|HOG) [args]. Formats: docs/formats.md
import struct, sys
d = open(sys.argv[1], 'rb').read(); p = 3; files = {}
while p < len(d):
    n = d[p:p+13].split(b'\0')[0].decode('latin1').lower(); s = struct.unpack_from('<i', d, p+13)[0]; files[n] = d[p+17:p+17+s]; p += 17 + s
rol = lambda c: ((c << 1) | (c >> 7)) & 0xff
for name in sys.argv[2:]:
    out = bytes(rol(rol(c) ^ 0xD3) if c != 10 else 10 for c in files[name])
    print("==", name); print(out.decode('latin1'))
for b in ('lev01ter.bbm', 'moon01.bbm', 'earth.bbm'):
    x = files[b]; form = x[8:12]; w, h = struct.unpack_from('>HH', x, 20); print(b, form, f"{w}x{h}", len(x), "bytes")
