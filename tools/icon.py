"""The icons of the extensions, in the system's extension shape with a picture on it, after Sound Support's (MacOS9-Audio).
mkext.py takes them from here. For a look: icon.py preview.png """
import struct, sys, zlib

# Mac OS 8-bit system palette: 6x6x6 cube (0 = white) then a gray ramp at 245..254.
GRAYS = {0xEE: 245, 0xDD: 246, 0xBB: 247, 0xAA: 248, 0x88: 249, 0x77: 250, 0x55: 251, 0x44: 252}
def index(rgb):
    r, g, b = rgb
    if r == g == b:
        if r == 255: return 0
        if r == 0: return 255
        if r in GRAYS: return GRAYS[r]
    return (5 - r // 51) * 36 + (5 - g // 51) * 6 + (5 - b // 51)

K, W = (0,) * 3, (255,) * 3
G4, G5, G7, G8, GA, GB, GD, GE = [(v,) * 3 for v in (0x44, 0x55, 0x77, 0x88, 0xAA, 0xBB, 0xDD, 0xEE)]
class Icon:
    def __init__(self, n):
        self.n, self.p = n, [[None] * n for _ in range(n)]
    def put(self, pts, colour):
        for x, y in pts:
            if 0 <= x < self.n and 0 <= y < self.n: self.p[y][x] = colour
    def shape(self, pts, fill, line, light=None, dark=None):
        """A filled outline with a lit upper left and a shaded lower right."""
        pts = set(pts)
        edge = {(x, y) for x, y in pts if any(q not in pts for q in ((x+1, y), (x-1, y), (x, y+1), (x, y-1)))}
        self.put(pts, fill)
        for x, y in pts - edge:
            if light and ((x-1, y) in edge or (x, y-1) in edge): self.put([(x, y)], light)
            if dark and ((x+1, y) in edge or (x, y+1) in edge): self.put([(x, y)], dark)
        self.put(edge, line)

def rect(x0, y0, x1, y1):
    return {(x, y) for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)}
def disc(cx, cy, r):
    return {(x, y) for x, y in rect(int(cx - r) - 1, int(cy - r) - 1, int(cx + r) + 1, int(cy + r) + 1)
            if (x - cx) ** 2 + (y - cy) ** 2 <= r * r}
def chamfer(x0, y0, x1, y1):
    return rect(x0, y0, x1, y1) - {(x0, y0), (x1, y0), (x0, y1), (x1, y1)}
def shift(pts, dx, dy):
    return {(x + dx, y + dy) for x, y in pts}

def grey(v):
    return (v,) * 3

def zzz(g, big):
    """Z z z, growing upwards to the right."""
    BLUE, PALE = (0x33, 0x33, 0x99), (0x99, 0x99, 0xCC)
    for x, y, n, thick in (((6, 23, 5, 1), (10, 14, 7, 1), (16, 3, 9, 2)) if big else ((4, 10, 4, 1), (7, 3, 5, 1))):
        pts = rect(x, y, x + n - 1, y + thick - 1) | rect(x, y + n - thick, x + n - 1, y + n - 1)
        for i in range(n):
            pts |= {(x + n - 1 - i, y + i)} | ({(x + n - 2 - i, y + i)} if thick > 1 and i < n - 1 else set())
        if big: g.put({q for q in shift(pts, 1, 1) if q not in pts}, PALE)
        g.put(pts, BLUE)

def monitor(g, big):
    """A flat screen on its foot."""
    BLUE, LIGHT = (0x33, 0x66, 0xCC), (0x99, 0xCC, 0xFF)
    if big:
        g.put(shift(chamfer(7, 7, 24, 20), 1, 1) | shift(rect(11, 23, 20, 24), 1, 1), GA)
        g.shape(chamfer(7, 7, 24, 20), GB, K, W)
        g.shape(rect(9, 9, 22, 17), BLUE, K)
        g.put({(x, y) for x, y in rect(10, 10, 16, 14) if x + y <= 24}, LIGHT)
        g.shape(rect(14, 20, 17, 23), GB, K)
        g.shape(chamfer(11, 22, 20, 24), GB, K, W)
    else:
        g.shape(chamfer(3, 3, 12, 10), GB, K)
        g.put(rect(5, 5, 10, 8), BLUE)
        g.put([(5, 5), (6, 5), (5, 6)], LIGHT)
        g.put(rect(7, 11, 8, 11) | rect(5, 12, 10, 12), K)

def extension(picture, n):
    """The system's extension icon: a square, a dovetail cut out on the left, its tab on the right."""
    g = Icon(n)
    if n == 32:
        body = rect(0, 0, 28, 31)
        socket = rect(0, 12, 2, 21) | {(2, 11), (2, 22), (3, 11), (3, 22)} | rect(3, 12, 3, 21)
        tab = rect(29, 12, 31, 21) | {(30, 11), (31, 11), (30, 22), (31, 22)}
        g.shape((body - socket) | tab, GD, K, W, GA)
        picture(g, True)
    else:
        body = rect(0, 0, 13, 15)
        socket = rect(0, 6, 1, 9) | {(1, 5), (1, 10)}
        tab = rect(14, 6, 15, 9) | {(15, 5), (15, 10)}
        g.shape((body - socket) | tab, GD, K, W)
        picture(g, False)
    return g.p

def bits(img, test):
    out = bytearray()
    for row in img:
        v = 0
        for px in row: v = v << 1 | (1 if test(px) else 0)
        out += v.to_bytes(len(row) // 8, "big")
    return bytes(out)

def resources(picture):
    """(type, data) of the four icon resources"""
    for size, mono, colour in ((32, b"ICN#", b"icl8"), (16, b"ics#", b"ics8")):
        img = extension(picture, size)
        dark = lambda p: p is not None and sum(p) < 420
        yield mono, bits(img, dark) + bits(img, lambda p: p is not None)
        yield colour, bytes(index(p) if p else 0 for row in img for p in row)

def png(path, pixels, w, h):
    raw = b"".join(b"\0" + bytes(c for x in range(w) for c in pixels[y][x]) for y in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))

if __name__ == "__main__":                      # nine times the size, and the black and white ones
    Wd, Ht, k = 124, 74, 9
    canvas = [[(0xDD,) * 3] * Wd for _ in range(Ht)]
    for number, picture in enumerate((zzz, monitor)):
        for n, ox in ((32, 2), (16, 40)):
            for y, row in enumerate(extension(picture, n)):
                for x, p in enumerate(row):
                    if p:
                        canvas[2 + 36 * number + y][ox + x] = p
                        canvas[2 + 36 * number + y][ox + 60 + x if n == 32 else ox + 60 + x] = K if sum(p) < 420 else W
    png(sys.argv[1], [[canvas[y // k][x // k] for x in range(Wd * k)] for y in range(Ht * k)], Wd * k, Ht * k)
