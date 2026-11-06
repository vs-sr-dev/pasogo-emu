"""Tile PNGs (RGB8 or gray8, as pasogo-cli and tools/vram.py write them) side by side."""
import sys, struct, zlib

def readpng(p):
    d = open(p, 'rb').read(); pos = 8; idat = b''
    while pos < len(d):
        n = struct.unpack('>I', d[pos:pos + 4])[0]; t = d[pos + 4:pos + 8]; c = d[pos + 8:pos + 8 + n]
        if t == b'IHDR': w, h, depth, ctype = struct.unpack('>IIBB', c[:10])
        if t == b'IDAT': idat += c
        pos += 12 + n
    bpp = 3 if ctype == 2 else 1
    raw = zlib.decompress(idat); stride = w * bpp + 1; rows = []
    prev = bytearray(w * bpp)
    for y in range(h):
        f = raw[y * stride]; line = bytearray(raw[y * stride + 1:(y + 1) * stride])
        for i in range(len(line)):
            a = line[i - bpp] if i >= bpp else 0; b = prev[i]; c = prev[i - bpp] if i >= bpp else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        rows.append(bytes(line) if bpp == 3 else bytes(v for g in line for v in (g, g, g)))
    return w, h, rows

imgs = [readpng(p) for p in sys.argv[2:]]
h = max(i[1] for i in imgs)
rows = []
for y in range(h):
    r = b''
    for w, ih, rr in imgs:
        r += (rr[y] if y < ih else b'\x80' * 3 * w) + b'\x40' * 12
    rows.append(r)
w = len(rows[0]) // 3
raw = b''.join(b'\0' + r for r in rows)
def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
open(sys.argv[1], 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
