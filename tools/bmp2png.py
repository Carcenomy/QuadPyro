"""Convert an uncompressed 24- or 32-bit BMP (nvd_write_bmp's output) to PNG, standard library only.
  python -I tools\\bmp2png.py IN.bmp OUT.png
"""
import struct, sys, zlib


def main(src, dst):
    b = open(src, 'rb').read()
    off, = struct.unpack_from('<I', b, 10)
    w, h, planes, bpp, comp = struct.unpack_from('<iiHHI', b, 18)
    if comp not in (0, 3) or bpp not in (24, 32):
        raise SystemExit('unsupported BMP: %d bpp, compression %d' % (bpp, comp))
    flip = h > 0
    h = abs(h)
    step = bpp // 8
    stride = (w * step + 3) & ~3
    rows = []
    for y in range(h):
        sy = h - 1 - y if flip else y
        r = b[off + sy * stride: off + sy * stride + w * step]
        out = bytearray(w * 3)
        out[0::3] = r[2::step]
        out[1::3] = r[1::step]
        out[2::3] = r[0::step]
        rows.append(b'\x00' + bytes(out))
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(b''.join(rows), 9)) + chunk(b'IEND', b'')
    open(dst, 'wb').write(png)


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
