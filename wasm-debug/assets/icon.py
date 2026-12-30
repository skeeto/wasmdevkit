# Draw wasm-debug.ico, wasm-debug.icns and wasm-debug.svg: WebAssembly's
# square with its notch, and a breakpoint with the arrow of the current line.
# On a Mac it's a tile in the shape of the others there. Only Python's library.
#
#   $ python -I icon.py wasm-debug.ico wasm-debug.icns wasm-debug.svg
#
# This is free and unencumbered software released into the public domain.
import struct, sys, zlib

SIZES = 16, 20, 24, 32, 40, 48, 64, 256
SS    = 8                       # samples per pixel and axis

MACSIZES = (b'icp4', 16), (b'icp5', 32), (b'ic11', 32), (b'ic12', 64), \
           (b'ic07', 128), (b'ic13', 256), (b'ic08', 256), (b'ic14', 512), \
           (b'ic09', 512), (b'ic10', 1024)

PURPLE = 0x65, 0x4f, 0xf0
DARK   = 0x3c, 0x2b, 0xa8
RED    = 0xe5, 0x1a, 0x2b
YELLOW = 0xff, 0xd8, 0x33

def sample(x, y):               # in a square of side 1; the color or None
    r = 0.06                    # the square's corners
    cx, cy = min(max(x, r), 1-r), min(max(y, r), 1-r)
    if (x-cx)**2 + (y-cy)**2 > r*r: return None
    if (x-0.5)**2 + y*y < 0.13**2: return None
    dx, dy = x-0.5, y-0.58
    if -0.17 < dx < 0.04 and abs(dy) < 0.055: return YELLOW
    if 0.04 <= dx < 0.19 and abs(dy) < (0.19-dx)*0.93: return YELLOW
    if dx*dx + dy*dy < 0.29**2: return RED
    return PURPLE

SVG = '''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">
<path fill="#%02x%02x%02x" d="M6 0H37A13 13 0 0 0 63 0H94A6 6 0 0 1 100 6V94\
A6 6 0 0 1 94 100H6A6 6 0 0 1 0 94V6A6 6 0 0 1 6 0Z"/>
<circle fill="#%02x%02x%02x" cx="50" cy="58" r="29"/>
<path fill="#%02x%02x%02x" d="M33 52.5H54V44.05L69 58 54 71.95V63.5H33Z"/>
</svg>
''' % (PURPLE + RED + YELLOW)  # the same as sample()

def mactile(x, y):
    x, y = (x*1024-100)/824, (y*1024-100)/824
    r = 0.225
    cx, cy = min(max(x, r), 1-r), min(max(y, r), 1-r)
    if (x-cx)**2 + (y-cy)**2 > r*r: return None
    if (x-0.5)**2 + y*y < 0.13**2: return DARK
    return sample(min(max(x, 0.1), 0.9), min(max(y, 0.1), 0.9)) or PURPLE

def draw(n, sample=sample, SS=SS):      # rows of RGBA bytes, top first
    rows = []
    for j in range(n):
        row = bytearray()
        for i in range(n):
            c = [sample((i+(u+.5)/SS)/n, (j+(v+.5)/SS)/n)
                 for v in range(SS) for u in range(SS)]
            c = [p for p in c if p]
            k = len(c)
            row += bytes(sum(p[q] for p in c)//k if k else 0 for q in range(3))
            row.append(k*255//(SS*SS))
        rows.append(row)
    return rows

def png(rows):
    n = len(rows)
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + \
               struct.pack('>I', zlib.crc32(kind + data))
    return b'\x89PNG\r\n\x1a\n' + \
        chunk(b'IHDR', struct.pack('>2I5B', n, n, 8, 6, 0, 0, 0)) + \
        chunk(b'IDAT', zlib.compress(b''.join(b'\0' + r for r in rows), 9)) + \
        chunk(b'IEND', b'')

def dib(rows):
    n = len(rows)
    pix = b''.join(bytes(b for i in range(n) for b in
                         (r[4*i+2], r[4*i+1], r[4*i], r[4*i+3]))
                   for r in reversed(rows))
    mask = bytes((n+31)//32*4*n)
    return struct.pack('<3I2H6I', 40, n, 2*n, 1, 32, 0, 0, 0, 0, 0, 0) + pix + mask

images = [(png if n == 256 else dib)(draw(n)) for n in SIZES]
out = struct.pack('<3H', 0, 1, len(images))
off = 6 + 16*len(images)
for n, data in zip(SIZES, images):
    out += struct.pack('<4B2H2I', n & 255, n & 255, 0, 0, 1, 32, len(data), off)
    off += len(data)
with open(sys.argv[1], 'wb') as f:
    f.write(out + b''.join(images))

images = {n: png(draw(n, mactile, 4 if n > 256 else SS)) for _, n in MACSIZES}
out = b''.join(kind + struct.pack('>I', 8+len(images[n])) + images[n]
               for kind, n in MACSIZES)
with open(sys.argv[2], 'wb') as f:
    f.write(b'icns' + struct.pack('>I', 8+len(out)) + out)
with open(sys.argv[3], 'w') as f:
    f.write(SVG)
if len(sys.argv) > 4:
    with open(sys.argv[4], 'wb') as f:
        f.write(png(draw(256)))
