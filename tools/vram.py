"""Render the PasoGo's display memory (B8000, 4 interleaved banks) from a RAM dump, two ways."""
import sys, struct, zlib

def png(path, w, h, rows):
    raw = b''.join(b'\0' + bytes(r) for r in rows)
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))

d = open(sys.argv[1], 'rb').read()
v = d[0xB8000:0xC0000]
line = lambda y: v[(y & 3) * 0x2000 + (y >> 2) * 80:(y & 3) * 0x2000 + (y >> 2) * 80 + 80]
out = sys.argv[2]
png(out + '_1bpp.png', 640, 240, [[255 - 255 * ((b >> (7 - k)) & 1) for b in line(y) for k in range(8)] for y in range(240)])
png(out + '_2bpp.png', 320, 240, [[255 - 85 * ((b >> (6 - 2 * k)) & 3) for b in line(y) for k in range(4)] for y in range(240)])
