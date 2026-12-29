#!/usr/bin/env python3
"""mmv3_hdpack.py - make an HD texture pack for Micro Machines V3 (PS1, PAL) from your own disc. Python 3, standard library only.

  mmv3_hdpack.py <disc.cue | disc.bin | disc.chd | MMV3 dir> --out <pack dir> [--ai [<Real-ESRGAN dir>]] [--gpu N] [--jobs N]

The launcher runs it for you: Mods page, "HD Textures (from your disc)". This is the command line version.

Every texture is made 4 times larger. The pack goes into the game's texture pack folder (mods/texture-packs/<game id>-dualpass).
Keep it on your machine: it is made from the game's artwork. This tool contains no game data.

Pass 1 (always): Scale2x with a colour tolerance. It rounds the outlines and only moves existing colours.
Pass 2 (--ai):   pass 1 at x2, then the x2 model of Real-ESRGAN on that clean picture. Starting from the clean picture keeps
                 small letters and faint patterns that the model destroys when it is given the raw pixels.
                 <Real-ESRGAN dir> is the unzipped realesrgan-ncnn-vulkan download (it holds a "models" folder). Without a
                 folder the tool downloads it once from github.com (about 50 MB) and checks its SHA-256.

Files read by psxrecomp: Hashes.ini + mmv3-texture-replacements/TTTTTTTT-*.png, T = CRC-32 of the image data the game uploads.
  T-index.png   red = palette index: one picture follows every palette (paint jobs, fades, highlights). Pass 1 only.
  T-PPPPPPPP.png  colours, for one palette (P = CRC-32 of the palette, 00000000 for a 16 bit picture). It wins over T-index.
"""
import sys, os, re, itertools, struct, zlib, argparse, hashlib, multiprocessing, platform, shutil, subprocess, tempfile, threading, time, zipfile, pathlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mmv3_gfx as g, mmv3_iso as iso
PAD = 8          # border repeated around a picture for the AI stage, cut off afterwards
MODEL = 'realesr-animevideov3'
VERSION = 8      # raise it when the pictures change: the launcher then makes the pack again
IMAGES = 'mmv3-texture-replacements'
AI_URL = 'https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/'
AI_ZIP = {       # size, SHA-256
    'macos': (51817124, 'e0ad05580abfeb25f8d8fb55aaf7bedf552c375b5b4d9bd3c8d59764d2cc333a'),
    'ubuntu': (46931474, 'e5aa6eb131234b87c0c51f82b89390f5e3e642b7b70f2b9bbe95b6a285a40c96'),
    'windows': (45474481, 'abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d')}
class NoAI(Exception): pass         # pass 2 cannot run on this computer
class NoDownload(NoAI): pass        # ... for now: worth another try later

def scale2x(px, w, h, near):
    """px: row-major values; near(a, b) true when two values look the same"""
    out = [0] * (w * h * 4); W = w * 2
    for y in range(h):
        r = y * w; up = r - w if y else r; dn = r + w if y < h - 1 else r; o = y * 2 * W
        for x in range(w):
            e = px[r + x]; b = px[up + x]; k = px[dn + x]; d = px[r + x - 1] if x else e; f = px[r + x + 1] if x < w - 1 else e
            e0 = e1 = e2 = e3 = e
            if b != k and d != f and not near(b, k) and not near(d, f):
                if near(d, b): e0 = d
                if near(b, f): e1 = f
                if near(d, k): e2 = d
                if near(k, f): e3 = f
            i = o + x * 2; out[i] = e0; out[i + 1] = e1; out[i + W] = e2; out[i + W + 1] = e3
    return out

def nearness(colour, tol=3.0):
    """colour(value) -> 15 bit colour; 0 is transparent and only equal to itself"""
    memo = {}
    def lab(v): r, gg, b = v & 31, v >> 5 & 31, v >> 10 & 31; return 0.299 * r + 0.587 * gg + 0.114 * b, r - gg, b - gg
    def near(a, b):
        if a == b: return True
        k = (a, b) if a < b else (b, a); m = memo.get(k)
        if m is None:
            p, q = colour(a), colour(b)
            if (p == 0) != (q == 0): m = False
            else: p, q = lab(p), lab(q); m = abs(p[0] - q[0]) * 2 + (abs(p[1] - q[1]) + abs(p[2] - q[2])) / 2 <= tol
            memo[k] = m
        return m
    return near

def read_png(path):
    """8 bit RGB / RGBA, not interlaced -> (w, h, channels, bytes)"""
    d = open(path, 'rb').read(); p = 8; z = b''
    while p < len(d):
        n = struct.unpack_from('>I', d, p)[0]; t = d[p + 4:p + 8]
        if t == b'IHDR': w, h, bits, kind, _, _, lace = struct.unpack_from('>IIBBBBB', d, p + 8)
        elif t == b'IDAT': z += d[p + 8:p + 8 + n]
        p += 12 + n
    if bits != 8 or kind not in (2, 6) or lace: raise ValueError('unexpected PNG format: ' + path)
    c = 3 if kind == 2 else 4; s = w * c; raw = zlib.decompress(z); out = bytearray(); prev = bytearray(s)
    for y in range(h):
        f = raw[y * (s + 1)]; r = bytearray(raw[y * (s + 1) + 1:(y + 1) * (s + 1)])
        if f == 1:
            for i in range(c, s): r[i] = (r[i] + r[i - c]) & 255
        elif f == 2: r = bytearray([(a + b) & 255 for a, b in zip(r, prev)])
        elif f == 3:
            for i in range(s): r[i] = (r[i] + ((r[i - c] if i >= c else 0) + prev[i]) // 2) & 255
        elif f == 4:
            for i in range(s):
                a = r[i - c] if i >= c else 0; b = prev[i]; q = prev[i - c] if i >= c else 0
                pa = abs(b - q); pb = abs(a - q); pc = abs(a + b - 2 * q)
                r[i] = (r[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else q)) & 255
        out += r; prev = r
    return w, h, c, bytes(out)

def unpack(job): return g.pixels(dict(mode=job['mode'], clut=None, img=job['img']))

def outline(col, w, h):
    """one byte for each pixel at x4: 1 where the picture is drawn. The rounded outline may grow over an empty texel, but not beside a
    see-through colour (bit 15): the game reads that bit from the original texel, and an empty one would give a solid dark dot."""
    eq = lambda m, n: m == n; solid = [c != 0 for c in col]
    if all(solid): return None
    big = bytearray(scale2x(scale2x(solid, w, h, eq), w * 2, h * 2, eq))
    if any(c & 0x8000 for c in col):
        for i, c in enumerate(col):
            x, y = i % w, i // w
            if c or not any(col[r * w + q] & 0x8000 for r in range(max(y - 1, 0), min(y + 2, h)) for q in range(max(x - 1, 0), min(x + 2, w))): continue
            for r in range(y * 4, y * 4 + 4): big[r * w * 4 + x * 4:r * w * 4 + x * 4 + 4] = b'\0\0\0\0'
    return big

def make_plain(a):
    """stage 1 alone, x4: palette indices, or colours for a 16 bit picture"""
    job, out = a; w, h, px = unpack(job); pal = job['pals'][0] if job['pals'] else None
    near = nearness((lambda v: v) if pal is None else (lambda v: pal[v]))
    draw = outline(px, w, h) if pal is None else None        # with a palette the game reads bit 15 from the enlarged picture
    px = scale2x(scale2x(px, w, h, near), w * 2, h * 2, near)
    if draw: px = [v if d else 0 for v, d in zip(px, draw)]
    # opaque index pixels everywhere: the live palette decides what is transparent (colour 0x0000)
    tab = {v: (g.c16(v) if pal is None else bytes((v, 0, 0, 255))) for v in set(px)}
    g.png(os.path.join(out, '%08x-%s.png' % (job['crc'], '00000000' if pal is None else 'index')), w * 4, h * 4, b''.join([tab[v] for v in px]))

def pal_crc(p): return zlib.crc32(struct.pack('<%dH' % len(p), *p)) if p else 0

def backdrop(col, w, h):
    """The artists smoothed some drawings on a plain background and cut that background out: the texels at the edge are mixtures of the
    drawing and that colour. Returns the background (15 bit colour), or None when no single colour explains the edge."""
    if all(col) or len(set(col)) < 3: return None
    rgb = lambda c: (c & 31, c >> 5 & 31, c >> 10 & 31); far = lambda a, b: sum((p - q) ** 2 for p, q in zip(a, b)) ** .5
    edge = {(x, y) for y in range(h) for x in range(w) if col[y * w + x] and
            any(0 <= u < w and 0 <= v < h and not col[v * w + u] for u, v in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)))}
    pairs = []                                        # an edge texel, and the average of the drawing just inside it
    for x, y in sorted(edge):
        for r in (1, 2):
            near = [rgb(col[v * w + u]) for v in range(max(0, y - r), min(h, y + r + 1)) for u in range(max(0, x - r), min(w, x + r + 1))
                    if col[v * w + u] and (u, v) not in edge]
            if near: pairs.append((rgb(col[y * w + x]), [sum(c[k] for c in near) / len(near) for k in range(3)])); break
    n = len(pairs); gaps = [far(e, i) for e, i in pairs]; total = sum(gaps)
    if n < 12 or total < 1.5 * n or sum(d > 2 for d in gaps) < .55 * n: return None
    best = None
    for c in sorted({(0, 0, 0), (31, 31, 31)} | {e for e, _ in pairs}):
        left = 0                                      # what remains when each edge texel is moved to the nearest mixture of its inside and c
        for e, i in pairs:
            v = [q - p for p, q in zip(i, c)]; m = sum(a * a for a in v)
            t = min(max(sum((a - b) * q for a, b, q in zip(e, i, v)) / m, 0), 1) if m else 0
            left += far(e, [p + t * q for p, q in zip(i, v)])
        if best is None or left < best[0]: best = left, c
    if best[0] > .4 * total: return None
    return best[1][0] | best[1][1] << 5 | best[1][2] << 10 or 0x8000

def fill(col, w, h):
    """give transparent texels a colour, so that the model does not draw a dark or dashed outline: the background that the drawing was
    smoothed on, else the colour of the nearest opaque texel"""
    back = backdrop(col, w, h)
    if back: return [c or back for c in col]
    have = [c != 0 for c in col]; todo = [i for i, a in enumerate(have) if not a]
    for _ in range(2 * PAD):
        new = []; rest = []
        for i in todo:
            x, y = i % w, i // w
            for j, ok in ((i - 1, x > 0), (i + 1, x < w - 1), (i - w, y > 0), (i + w, y < h - 1)):
                if ok and have[j]: new.append((i, col[j])); break
            else: rest.append(i)
        for i, c in new: col[i] = c; have[i] = True
        todo = rest
        if not new: break
    return col

def ai_before(a):
    """stage 1 at x2 on the padded colour picture"""
    job, pal, src = a; w, h, px = unpack(job); col = px if pal is None else [pal[v] for v in px]
    if len(set(col)) < 2: return 0
    col = fill(list(col), w, h); W, H = w + 2 * PAD, h + 2 * PAD
    xs = [min(max(x, 0), w - 1) for x in range(-PAD, w + PAD)]
    big = [col[min(max(y, 0), h - 1) * w + x] for y in range(-PAD, h + PAD) for x in xs]
    big = scale2x(big, W, H, nearness(lambda v: v)); tab = {v: g.c16(v)[:3] + b'\xff' for v in set(big)}
    g.png(os.path.join(src, '%08x-%08x.png' % (job['crc'], pal_crc(pal))), W * 2, H * 2, b''.join([tab[v] for v in big])); return 1

def means(ch, stride, at, w, h, cell):
    """the average colour of every cell x cell square of a w x h picture, in three planes"""
    out = {}
    for y in range(0, h, cell):
        for x in range(0, w, cell):
            cw, n = min(cell, w - x), min(cell, h - y)
            out[x // cell, y // cell] = [sum(sum(p[at + r * stride + x:at + r * stride + x + cw]) for r in range(y, y + n)) / (cw * n) for p in ch]
    return out

SHIFT = [bytes([min(max(v + d, 0), 255) for v in range(256)]) for d in range(-64, 65)]
def keep_colour(b, stride, at, w, h, want):
    """the model moves flat colours by a few levels, which shows where two tiles meet: give every 16 x 16 texel square its average
    colour back. The correction changes smoothly from one square to the next (steps of 4 texels)."""
    off = {c: [p - q for p, q in zip(want[c], m)] for c, m in means(b, stride, at, w, h, 64).items()}
    for (cx, cy), o in off.items():
        for sy in range(4):
            for sx in range(4):
                x, y = cx * 64 + sx * 16, cy * 64 + sy * 16; cw, n = min(16, w - x), min(16, h - y)
                if cw <= 0 or n <= 0: continue
                fx, fy = (sx - 1.5) / 4, (sy - 1.5) / 4; dx, dy = (1 if fx > 0 else -1), (1 if fy > 0 else -1); fx, fy = abs(fx), abs(fy)
                p, q, r = off.get((cx + dx, cy), o), off.get((cx, cy + dy), o), off.get((cx + dx, cy + dy), o)
                for k in range(3):
                    d = round((o[k] * (1 - fx) + p[k] * fx) * (1 - fy) + (q[k] * (1 - fx) + r[k] * fx) * fy)
                    if not d: continue
                    t = SHIFT[min(max(d, -64), 64) + 64]; m = b[k]
                    for i in range(at + y * stride + x, at + (y + n) * stride + x, stride): m[i:i + cw] = m[i:i + cw].translate(t)

DAMAGED = {16: 55, 8: 70}     # largest average difference (8 bit levels) in a square of so many pixels of src: 8 x 8 and 4 x 4 texels
def damaged(b, W, src, pad=2 * PAD, see=None):
    """true when the model's picture does not look like the picture it was given. Some graphics cards return noise or stripes for a part
    of a picture and report no error. Every pixel is compared with the one it was made from, by squares. Measured on the finished
    pictures of two games: good ones stay under 49 in squares of 8 x 8 texels and under 65 in squares of 4 x 4, where a few thin lines
    weigh more; noise starts at 62 in the large ones. The small squares find a damaged patch that a large one hides in its average.
    see: the source pixels that count (the others are transparent)"""
    sw, sh, sc, sb = src; large = {}
    for y0 in range(pad, sh - pad, 8):
        for x0 in range(pad, sw - pad, 8):
            err = n = 0; full = xs = range(x0, min(x0 + 8, sw - pad))
            for y in range(y0, min(y0 + 8, sh - pad)):
                q = y * sw * sc; r = y * 2 * W
                if see: xs = [x for x in full if see[y * sw + x]]
                for k in range(3):
                    p = b[k]
                    for x in xs:
                        i = r + x * 2; v = sb[q + x * sc + k]; err += abs(p[i] - v) + abs(p[i + 1] - v) + abs(p[i + W] - v) + abs(p[i + W + 1] - v)
                n += len(xs)
            if n >= 16 and err > DAMAGED[8] * 12 * n: return True
            at = (x0 - pad) // 16, (y0 - pad) // 16; e, m = large.get(at, (0, 0)); large[at] = e + err, m + n
    return any(m >= 16 and e > DAMAGED[16] * 12 * m for e, m in large.values())

def ai_after(a):
    """put the average colours back, cut the border off and put a sharp transparency back. 1: done, 0: nothing to do, -1: damaged, left out"""
    job, pal, src, dst, out = a; name = '%08x-%08x.png' % (job['crc'], pal_crc(pal)); p = os.path.join(dst, name)
    if not os.path.exists(p): return 0
    w, h, px = unpack(job); W, H, c, b = read_png(p); s = (w + 2 * PAD) * 4
    if (W, H) != (s, (h + 2 * PAD) * 4): raise ValueError('unexpected size: ' + name)
    if damaged([b[k::c] for k in range(3)], W, read_png(os.path.join(src, name))): return -1
    rgba = bytearray(b'\xff' * (w * h * 64)); o = PAD * 4; b = [bytearray(b[k::c]) for k in range(3)]
    look = [g.c16(v) for v in fill([v if pal is None else pal[v] for v in px], w, h)]
    keep_colour(b, W, o * W + o, w * 4, h * 4, means([bytes([v[k] for v in look]) for k in range(3)], w, 0, w, h, 16))
    for y in range(h * 4):
        s = (y + o) * W + o; q = y * w * 16
        for k in range(3): rgba[q + k:q + w * 16:4] = b[k][s:s + w * 4]
    for i, v in enumerate(outline([v if pal is None else pal[v] for v in px], w, h) or b''):
        if not v: rgba[i * 4:i * 4 + 4] = b'\0\0\0\0'
    g.png(os.path.join(out, name), w * 4, h * 4, bytes(rgba)); return 1

def chd_data_track(path, tmp):
    """write the data track of a .chd into tmp as a raw .bin, with the reader of the engine (libchdr, built by the set-up)"""
    root = pathlib.Path(__file__).resolve().parents[2]
    sys.path.insert(0, str(root / 'psxrecomp' / 'tools'))
    try:
        import psx_chd
        lib = psx_chd.find_libchdr(root, root / 'psxrecomp')
        if lib is None: sys.exit('this .chd cannot be read by the HD tool in this folder: choose a .cue, or set up a new folder with the .chd')
        os.makedirs(tmp, exist_ok=True); out = os.path.join(tmp, 'data-track.bin')
        with psx_chd.ChdDisc(pathlib.Path(path), psx_chd.LibChdr(lib)) as chd, open(out, 'wb') as f:
            for chunk in chd.iter_track_chunks(chd.tracks[0]): f.write(chunk)
    except ImportError: sys.exit('the .chd reader is missing from this folder: choose a .cue')
    except psx_chd.ChdError as e: sys.exit('cannot read the .chd: %s' % e)
    return out

def read_disc(path, tmp):
    """copy the files that hold pictures from the disc image into tmp and return its MMV3 folder"""
    if path.lower().endswith('.chd'): path = chd_data_track(path, tmp)
    elif path.lower().endswith('.cue'):
        m = re.search(r'FILE\s+"([^"]+)"', open(path, encoding='utf-8', errors='replace').read())
        if not m: sys.exit('no FILE line in ' + path)
        path = os.path.join(os.path.dirname(os.path.abspath(path)), m.group(1))
    with open(path, 'rb') as f:
        root = iso.data(f, 16)
        if root[1:6] != b'CD001': sys.exit(path + ' is not a raw (2352 bytes per sector) disc image')
        root = root[156:190]; files = []
        iso.parse_dir(f, struct.unpack('<I', root[2:6])[0], struct.unpack('<I', root[10:14])[0], '', files)
        found = None
        for name, lba, size in files:
            parts = name.split('/')
            if 'MMV3' not in parts or '..' in parts: continue
            if not name.endswith('.DAT') and not g.PROGRAMS.fullmatch('/'.join(parts[parts.index('MMV3') + 1:])): continue
            p = os.path.join(tmp, *parts); os.makedirs(os.path.dirname(p), exist_ok=True); n = (size + 2047) // 2048
            raw = iso.rd(f, lba, n); open(p, 'wb').write(b''.join(raw[i * 2352 + 24:i * 2352 + 2072] for i in range(n))[:size])
            found = os.path.join(tmp, *parts[:parts.index('MMV3') + 1])
    if os.path.isfile(os.path.join(tmp, 'data-track.bin')): os.remove(os.path.join(tmp, 'data-track.bin'))
    if not found: sys.exit('no MMV3 folder on this disc: is it Micro Machines V3 (Europe or USA)?')
    return found

def collect(mmv3, version=VERSION):
    """the pictures of the disc, each with its palettes, as in that version of the pack: up to 6 only the .DAT files, 7 also the pictures in the
    game's programs, 8 also the animations of the menus"""
    jobs = {}
    for fam, f, ei, i, lab, tb in itertools.chain(g.iter_sources(mmv3), g.iter_programs(mmv3) if version > 6 else (), g.iter_animations(mmv3) if version > 7 else ()):
        t = g.parse_tim(tb)
        if not t or not t['img'] or t['mode'] > 2: continue
        n = {0: 16, 1: 256, 2: 0}[t['mode']]; crc = zlib.crc32(t['img']['data'])
        pals = [p for p in g.palettes(t) if len(p) == n] if n else []
        if n and not pals: continue
        im = t['img']; j = jobs.setdefault((crc, t['mode']), dict(crc=crc, mode=t['mode'], img=dict(w=im['w'], h=im['h'], data=im['data']), pals=[]))
        for p in pals:
            if p not in j['pals']: j['pals'].append(p)
    return sorted(jobs.values(), key=lambda j: -len(j['img']['data']))

class Report:
    """progress on the terminal, or one "@fraction text" line at a time for the launcher (--launcher), which closes our stdin to cancel"""
    def __init__(self, launcher):
        self.launcher, self.t0, self.last, self.stop, self.card = launcher, time.time(), 0, False, None
        if launcher:
            self.cancel_fd = 0
            if os.name == 'nt':
                # A pending read on the launcher's pipe can stall Windows workers at startup.
                # Keep the pipe for cancellation and let workers inherit NUL as stdin.
                self.cancel_fd = os.dup(0)
                with open(os.devnull, 'rb') as devnull:
                    os.dup2(devnull.fileno(), 0)
            threading.Thread(target=self.watch, daemon=True).start()
    def watch(self):
        while os.read(self.cancel_fd, 64): pass
        self.stop = True
    def check(self):
        if self.stop: raise KeyboardInterrupt
    def __call__(self, part, text, first=False):
        self.check()
        if self.launcher and (first or time.time() - self.last > .25):
            self.last = time.time(); print('@%.3f %s' % (part, text), flush=True)
        elif first: print('%4d s  %s' % (time.time() - self.t0, text), flush=True)
    def pool(self, it, n, a, b, text):
        """results of an imap, with progress from a to b"""
        self(a, text, True); out = []
        while True:
            try: out.append(it.next(timeout=.3))
            except StopIteration: return out
            except multiprocessing.TimeoutError: pass
            self(a + (b - a) * len(out) / max(n, 1), '%s: %d of %d' % (text, len(out), n))
    def run(self, cmd, state, stop=None, **kw):
        """run a program, calling state() while it works; it never outlives us, and ends at once when it prints the words stop"""
        p = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                             creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0), **kw)
        said = []
        def listen():
            for line in p.stderr:
                said.append(line)
                if stop and stop in line and p.poll() is None: p.kill()
        t = threading.Thread(target=listen, daemon=True); t.start()
        try:
            while p.poll() is None: state(); time.sleep(.2)
        finally:
            if p.poll() is None: p.kill(); p.wait()
        t.join(5); return p.returncode, b''.join(said).decode(errors='replace')

def find_ai(folder):
    exe = next((os.path.join(os.path.abspath(folder), n) for n in ('realesrgan-ncnn-vulkan', 'realesrgan-ncnn-vulkan.exe') if os.path.isfile(os.path.join(folder, n))), None)
    return exe if exe and all(os.path.isfile(os.path.join(folder, 'models', MODEL + '-x2' + e)) for e in ('.bin', '.param')) else None

def get_ai(cache, say):
    """Real-ESRGAN from its own release page, checked, kept in cache for the next time"""
    folder = os.path.join(cache, 'realesrgan-ncnn-vulkan-20220424'); exe = find_ai(folder)
    if exe: return exe
    kind = {'Darwin': 'macos', 'Linux': 'ubuntu', 'Windows': 'windows'}.get(platform.system())
    if kind not in AI_ZIP or (kind == 'ubuntu' and platform.machine() not in ('x86_64', 'AMD64')): raise NoAI('Real-ESRGAN has no download for this system')
    size, digest = AI_ZIP[kind]; url = AI_URL + 'realesrgan-ncnn-vulkan-20220424-%s.zip' % kind; os.makedirs(cache, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='download-', dir=cache) as tmp:
        z = os.path.join(tmp, 'ai.zip'); text = 'Downloading Real-ESRGAN (%d MB, once)' % round(size / 1e6)
        have = lambda: os.path.getsize(z) if os.path.exists(z) else 0
        say(0, text, True)
        if not shutil.which('curl'): raise NoDownload('curl is needed to download Real-ESRGAN')
        code, err = say.run(['curl', '-fsSL', '--retry', '2', '--connect-timeout', '20', '--speed-limit', '1000', '--speed-time', '30', '-o', z, url], lambda: say(.1 * have() / size, text))
        if code: raise NoDownload('Real-ESRGAN could not be downloaded: ' + err.strip())
        with open(z, 'rb') as f: ok = hashlib.sha256(f.read()).hexdigest() == digest
        if not ok: raise NoDownload('the Real-ESRGAN download is damaged')
        new = os.path.join(tmp, 'new'); os.makedirs(os.path.join(new, 'models'))
        with zipfile.ZipFile(z) as a:
            for n in a.namelist():
                b = os.path.basename(n)
                if b.startswith(MODEL + '-x2.'): to = os.path.join(new, 'models', b)
                elif b.startswith(('realesrgan-ncnn-vulkan', 'README', 'LICENSE')) or b.lower().endswith('.dll'): to = os.path.join(new, b)
                else: continue
                with open(to, 'wb') as f: f.write(a.read(n))
        exe = find_ai(new)
        if not exe: raise NoAI('unexpected content in the Real-ESRGAN download')
        os.chmod(exe, 0o755); shutil.rmtree(folder, ignore_errors=True); os.rename(new, folder)
    return find_ai(folder)

def is_ours(out):
    try:
        with open(os.path.join(out, 'Hashes.ini'), encoding='utf-8', errors='replace') as f: return 'made by mmv3_hdpack.py' in f.read(400)
    except OSError: return False

def info(out):
    """(version, passes) of a pack that this tool made, else (0, 0)"""
    try:
        with open(os.path.join(out, 'Hashes.ini'), encoding='utf-8', errors='replace') as f: t = f.read(400)
    except OSError: return 0, 0
    m = re.search(r'version=(\d+) passes=(\d)', t); return (int(m[1]), int(m[2])) if m and 'made by mmv3_hdpack.py' in t else (0, 0)

def untouched(folder):
    """true when the pack is as this tool left it: no other file and no picture newer than Hashes.ini, which is written last"""
    try:
        t = os.stat(os.path.join(folder, 'Hashes.ini')).st_mtime + 2
        return all(re.fullmatch(r'[0-9a-f]{8}-([0-9a-f]{8}|index)\.png', e.name) and e.stat().st_mtime <= t for e in os.scandir(os.path.join(folder, IMAGES)))
    except OSError: return False

def write_ini(folder, passes, failed=False, gpu=None, card=None):
    with open(os.path.join(folder, 'Hashes.ini'), 'w') as f:
        f.write('; Micro Machines V3 HD textures, made by mmv3_hdpack.py from your own disc\n; version=%d passes=%d%s gpu=%s\n' % (VERSION, passes, ' ai=failed' if failed else '', 'auto' if gpu is None else gpu))
        if card: f.write('; pass 2 on: %s\n' % card)

def check_old(a):
    """a finished pass 2 picture of version 3 to 7 -> (its name, 1 good, 2 good and its new outline is in fixed, 0 rightly absent, -1 damaged,
    -2 not as expected)"""
    job, pal, folder, fixed, version = a; name = '%08x-%08x.png' % (job['crc'], pal_crc(pal)); p = os.path.join(folder, name)
    w, h, px = unpack(job); col = px if pal is None else [pal[v] for v in px]
    if len(set(col)) < 2: return name, 0
    try: W, H, c, b = read_png(p)
    except (OSError, ValueError, zlib.error, struct.error): return name, -2
    if (W, H) != (w * 4, h * 4): return name, -2
    if version > 5: return name, 1                     # checked when it was made, against what the AI was given; its outline is right too
    big = scale2x(col, w, h, nearness(lambda v: v)); tab = {v: g.c16(v)[:3] for v in set(big)}
    if damaged([b[k::c] for k in range(3)], W, (w * 2, h * 2, 3, b''.join([tab[v] for v in big])), 0, big): return name, -1
    if c != 4: return name, 1
    rgba = bytearray(b)
    for i, v in enumerate(outline(col, w, h) or b''):
        if not v: rgba[i * 4:i * 4 + 4] = b'\0\0\0\0'
    if rgba == b: return name, 1
    g.png(os.path.join(fixed, name), W, H, bytes(rgba)); return name, 2

LOST = b'failed -4'          # what Real-ESRGAN prints when the graphics card stopped (VK_ERROR_DEVICE_LOST); it then returns noise and still ends with 0
SECOND = re.compile(r'Intel(?!.* Arc\(TM\) [AB]\d)|Radeon(\(TM\))?( Vega \d+| \d+M)? Graphics|llvmpipe|SwiftShader|Microsoft', re.I)     # chips that help a real card

def last(code, text): return next((v.strip()[-200:] for v in reversed(text.split('\n')) if v.strip()), 'it stopped with code %d and no message' % code)

def ask_ai(exe, card, src, dst, say, state):
    return say.run([exe, '-i', os.path.abspath(src), '-o', os.path.abspath(dst), '-n', MODEL, '-s', '2', '-f', 'png'] + (['-g', str(card)] if card is not None else []),
                   state, LOST, cwd=os.path.dirname(exe))

def cards(exe, say, tmp):
    """the graphics cards that Real-ESRGAN finds, [(number, name)], real cards first; [] when it names none. It is given nothing to do."""
    src, dst = (os.path.join(tmp, d) for d in ('none', 'none-out')); os.makedirs(src, exist_ok=True); os.makedirs(dst, exist_ok=True)
    text = ask_ai(exe, None, src, dst, say, lambda: None)[1]
    found = dict((int(n), name) for n, name in re.findall(r'^\[(\d+) (.+?)\]\s+queueC', text, re.M))
    return sorted(found.items(), key=lambda c: (bool(SECOND.search(c[1])), c[0]))

def try_card(exe, card, say, tmp):
    """one small made-up picture first: a card that fails can blank the player's screen, so it must not get thousands. -> None, or what is wrong"""
    src, dst = (os.path.join(tmp, 'try-%s' % d) for d in ('src', 'dst'))
    for d in (src, dst): shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    n = 288; b = bytearray()
    for y in range(n):
        for x in range(n):
            ring = ((x - 144) ** 2 + (y - 144) ** 2) // 1600
            b += bytes((230, 60, 40) if ring % 3 == 1 else (40 + x // 3, 170 - y // 4, 90) if ring % 3 else (30, 60, 100 + y // 3)) + b'\xff'
    g.png(os.path.join(src, 'test.png'), n, n, bytes(b)); out = os.path.join(dst, 'test.png')
    code, err = ask_ai(exe, card, src, dst, say, lambda: say.check())
    if LOST.decode() in err: return 'the graphics card stopped (Vulkan error -4)'
    if code or not os.path.exists(out): return 'Real-ESRGAN failed: ' + last(code, err)
    try: W, H, c, p = read_png(out)
    except (OSError, ValueError, zlib.error, struct.error): return 'the test picture cannot be read'
    return 'the test picture came back damaged' if (W, H) != (n * 2, n * 2) or damaged([p[k::c] for k in range(3)], W, (n, n, 4, bytes(b))) else None

def pass_2(exe, pairs, say, tmp, pool, p0, p1, p2, gpu=None):
    """the AI on these (texture, palette) pairs -> (pictures, damaged ones, the folder of the good ones, what failed or None, note about the card
    or None). gpu: the card the player chose; without it the first card, then once another one. say.card: the one that did the work"""
    src = os.path.join(tmp, 'src'); os.makedirs(src); what = []
    n = sum(say.pool(pool.imap_unordered(ai_before, [(j, q, src) for j, q in pairs]), len(pairs), p0, p1, 'Preparing pass 2'))
    say(p1, 'Pass 2: testing the graphics card', True); found = cards(exe, say, tmp)
    if gpu is not None: todo = [(gpu, dict(found).get(gpu, 'graphics card %d' % gpu))]
    else: todo = found[:1] + [c for c in found if c[1] != found[0][1]][:1] or [(None, 'the graphics card')]       # not a twin of the first: same driver, same fault
    for turn, (card, name) in enumerate(todo):
        if turn: say(p1, 'Pass 2: testing ' + name, True)
        bad = 0; dst, hd = (os.path.join(tmp, '%s-%d' % (d, turn)) for d in ('dst', 'hd')); os.makedirs(dst); os.makedirs(hd); why = try_card(exe, card, say, tmp)
        if not why:
            done = lambda: len(os.listdir(dst)); say(p1, 'Pass 2: AI', True)
            code, err = ask_ai(exe, card, src, dst, say, lambda: say(p1 + (p2 - p1) * done() / max(n, 1), 'Pass 2: AI: %d of %d' % (done(), n)))
            if LOST.decode() in err: why = 'the graphics card stopped (Vulkan error -4) after %d of %d pictures' % (done(), n)
            elif code or done() != n: why = 'Real-ESRGAN failed (%d of %d pictures): %s' % (done(), n, last(code, err))
            else:
                bad = say.pool(pool.imap_unordered(ai_after, [(j, q, src, dst, hd) for j, q in pairs]), len(pairs), p2, .99, 'Finishing').count(-1)
                if bad * 20 > max(n, 20): why = 'the graphics card returned damaged pictures (%d of %d)' % (bad, n)
        if not why: say.card = name; return n, bad, hd, None, '%s was used, because %s failed: %s' % (name, todo[0][1], what[0][1]) if turn else None
        what.append((name, why)); print('pass 2 on %s: %s' % (name, why), file=sys.stderr, flush=True)
    return n, 0, hd, '. '.join('%s: %s' % w for w in what) + '. Pass 2 needs a graphics card with Vulkan or Metal', None

def on_backdrop(a):
    job, pal = a; w, h, px = unpack(job); return backdrop(px if pal is None else [pal[v] for v in px], w, h) is not None

def upgrade(a, say, tmp, pool):
    """versions 5 and 6 make some pictures of versions 3 to 5 in another way (the outline round see-through colours; drawings smoothed on a
    plain background) and refuse damaged ones; version 7 adds the pictures of the game's programs, version 8 the animations of the menus: keep the pack
    that is there, check it, make those pictures, and move it to its new folder. Returns (passes, note, False), or None when the pack must be made again."""
    old = next((f for f in (a.out, a.moved_from) if f and info(f)[0] in (3, 4, 5, 6, 7) and untouched(f)), None)
    if not old or (old != a.out and os.path.exists(os.path.join(a.out, IMAGES))): return None
    version, passes = info(old)
    if a.ai and (passes < 2 or a.gpu is not None): return None                  # another graphics card may do pass 2 now
    say(.05, 'Reading the disc', True); images = os.path.join(old, IMAGES)
    mmv3 = a.source if os.path.isdir(a.source) else read_disc(a.source, os.path.join(tmp, 'check')); jobs = collect(mmv3, version); every = collect(mmv3)
    known = {(j['crc'], j['mode']) for j in jobs}; new = [j for j in every if (j['crc'], j['mode']) not in known]
    want = {'%08x-%s.png' % (j['crc'], 'index' if j['pals'] else '00000000') for j in jobs}; bad = []; n = 0; fixed = os.path.join(tmp, 'fixed'); os.makedirs(fixed)
    if passes == 2:
        pairs = [(j, q, images, fixed, version) for j in jobs for q in (j['pals'] or [None])]
        for name, ok in say.pool(pool.imap_unordered(check_old, pairs), len(pairs), .1, .4, 'Checking the pack'):
            if ok == -2: return None
            if ok: want.add(name); n += 1
            if ok < 0: bad.append(name)
    if want != set(os.listdir(images)) or bad and len(bad) * 20 > n: return None
    for j in new: make_plain((j, fixed))
    if a.ai and passes == 2:                          # without the AI, or when it fails, these pictures stay as they are, or use pass 1
        pairs = [(j, q) for j in jobs for q in (j['pals'] or [None])]; had = {(j['crc'], pal_crc(q)) for j, q in pairs}
        pairs = [p for p, b in zip(pairs, say.pool(pool.imap(on_backdrop, pairs), len(pairs), .4, .5, 'Looking for pictures to improve')) if b] if version < 6 else []
        pairs += [(j, q) for j in every for q in (j['pals'] or [None]) if (j['crc'], pal_crc(q)) not in had]
        try: exe = find_ai(a.ai) if a.ai != 'download' else get_ai(a.ai_cache or os.path.join(a.out, 'tools'), say)
        except NoAI: exe = None
        if exe and pairs:
            hd = pass_2(exe, pairs, say, tmp, pool, .5, .6, .9, a.gpu)
            if not hd[3]:
                for name in os.listdir(hd[2]):
                    if name in bad: bad.remove(name)
                    os.replace(os.path.join(hd[2], name), os.path.join(fixed, name))
    say(.97, 'Installing the pack', True); plain = {'%08x-00000000.png' % j['crc']: j for j in jobs if not j['pals']}
    if old != a.out: os.rename(images, os.path.join(a.out, IMAGES)); images = os.path.join(a.out, IMAGES)
    for name in bad:
        os.remove(os.path.join(images, name))
        if name in plain: make_plain((plain[name], images))
    for name in os.listdir(fixed): os.replace(os.path.join(fixed, name), os.path.join(images, name))
    if passes < 2:
        for j in plain.values(): make_plain((j, images))
    write_ini(a.out, passes, card=say.card)
    return passes, '%d of %d pictures were damaged by the graphics card and now use pass 1' % (len(bad), n) if bad else None, False

def build(a, say, tmp, pool):
    """make the pictures in tmp/new; returns (number of passes, why pass 2 is missing or not complete, or None, worth another try)"""
    new = os.path.join(tmp, 'new'); os.makedirs(new); exe = why = None; again = False
    if a.ai:
        try:
            exe = find_ai(a.ai) if a.ai != 'download' else get_ai(a.ai_cache or os.path.join(a.out, 'tools'), say)
            if not exe: sys.exit('no realesrgan-ncnn-vulkan with models/%s-x2.bin in %s' % (MODEL, a.ai))
        except NoAI as e: why = str(e); again = isinstance(e, NoDownload)
    if why and a.keep_if_no_ai and is_ours(a.out): return 0, why, again      # a pass 1 pack is already there
    end = .35 if exe else 1; say(.1, 'Reading the disc', True)
    mmv3 = a.source if os.path.isdir(a.source) else read_disc(a.source, os.path.join(tmp, 'disc'))
    jobs = collect(mmv3); n = len(jobs)
    if not n: sys.exit('no texture found in ' + mmv3)
    say.pool(pool.imap_unordered(make_plain, [(j, new) for j in jobs]), n, .1, end, 'Pass 1: clean-up')
    if not exe: return 1, why, again
    n, bad, hd, err, other = pass_2(exe, [(j, q) for j in jobs for q in (j['pals'] or [None])], say, tmp, pool, end, .45, .85, a.gpu)
    if err: return 1, err, False
    for f in os.listdir(hd): os.replace(os.path.join(hd, f), os.path.join(new, f))
    note = ['%d of %d pictures came back damaged from the graphics card and keep pass 1' % (bad, n)] if bad else []
    if other: note.insert(0, other)
    return 2, '. '.join(note) or None, False

def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('source'); p.add_argument('--out', required=True); p.add_argument('--ai', nargs='?', const='download')
    p.add_argument('--gpu', type=int, help='graphics card for pass 2: 0, 1, 2... (default: the first real one, then another one when that one fails)')
    p.add_argument('--ai-cache', help='where the downloaded Real-ESRGAN is kept (default: <pack dir>/tools)')
    p.add_argument('--launcher', action='store_true', help=argparse.SUPPRESS); p.add_argument('--moved-from', help=argparse.SUPPRESS)
    p.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2)); a = p.parse_args(); a.keep_if_no_ai = a.launcher
    out = os.path.join(a.out, IMAGES); say = Report(a.launcher)
    if os.path.isdir(out) and os.listdir(out) and not is_ours(a.out): sys.exit(out + ' holds a pack that this tool did not make: choose another folder, or move it away')
    os.makedirs(a.out, exist_ok=True)
    for d in os.listdir(a.out):                       # left by a run that was cut short
        if d.startswith('mmv3-hd-'): shutil.rmtree(os.path.join(a.out, d), ignore_errors=True)
    with tempfile.TemporaryDirectory(prefix='mmv3-hd-', dir=a.out) as tmp, multiprocessing.Pool(a.jobs) as pool:
        kept = upgrade(a, say, tmp, pool); passes, why, again = kept or build(a, say, tmp, pool)
        if why: why = ('Pass 2 left out: ' if passes < 2 else '') + ' '.join(why.split())
        if why and not a.launcher: print(why, file=sys.stderr)
        if passes and not kept:
            say(.99, 'Installing the pack', True); new = os.path.join(tmp, 'new')
            if os.path.isdir(out):                    # pictures that the player changed are kept aside
                os.rename(out, os.path.join(tmp, 'old') if untouched(a.out) else os.path.join(a.out, 'your-pictures-%d' % time.time()))
            os.rename(new, out); write_ini(a.out, passes, why and passes < 2 and not again, a.gpu, say.card)
    if a.moved_from and passes and os.path.realpath(a.moved_from) != os.path.realpath(a.out):    # up to 0.11.1 the pack was in the player's folder
        old = os.path.join(a.moved_from, IMAGES)      # removed only when it holds nothing that the new pack does not have
        if untouched(a.moved_from) and is_ours(a.moved_from) and set(os.listdir(old)) <= set(os.listdir(out)): shutil.rmtree(old, ignore_errors=True)
        if is_ours(a.moved_from) and not os.path.exists(old):
            for f in ('Hashes.ini', 'status.txt'):
                try: os.remove(os.path.join(a.moved_from, f))
                except OSError: pass
    n = len(os.listdir(out)); text = '%d HD pictures, %s' % (n, 'pass 1 and pass 2 (AI)' + (' on ' + say.card if say.card else '') if passes == 2 else 'pass 1 only')
    if why: text += '. ' + why[:240]
    with open(os.path.join(a.out, 'status.txt'), 'w') as f: f.write(text + '\n')
    say(1, text, True)

if __name__ == '__main__':
    try: main()
    except KeyboardInterrupt: sys.exit('stopped')
