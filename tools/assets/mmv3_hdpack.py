#!/usr/bin/env python3
"""mmv3_hdpack.py - make an HD texture pack for Micro Machines V3 (PS1, PAL) from your own disc. Python 3, standard library only.

  mmv3_hdpack.py <disc.cue | disc.bin | MMV3 dir> --out <pack dir> [--ai [<Real-ESRGAN dir>]] [--jobs N]

The launcher runs it for you: Mods page, "HD Textures (from your disc)". This is the command line version.

Every texture is made 4 times larger. The pack goes into the game's texture pack folder (mods/texture-packs/SLES-00016).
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
import sys, os, re, struct, zlib, argparse, hashlib, multiprocessing, platform, shutil, subprocess, tempfile, threading, time, zipfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mmv3_gfx as g, mmv3_iso as iso
PAD = 8          # border repeated around a picture for the AI stage, cut off afterwards
MODEL = 'realesr-animevideov3'
VERSION = 3      # raise it when the pictures change: the launcher then makes the pack again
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

def make_plain(a):
    """stage 1 alone, x4: palette indices, or colours for a 16 bit picture"""
    job, out = a; w, h, px = unpack(job); pal = job['pals'][0] if job['pals'] else None
    near = nearness((lambda v: v) if pal is None else (lambda v: pal[v]))
    px = scale2x(scale2x(px, w, h, near), w * 2, h * 2, near)
    # opaque index pixels everywhere: the live palette decides what is transparent (colour 0x0000)
    tab = {v: (g.c16(v) if pal is None else bytes((v, 0, 0, 255))) for v in set(px)}
    g.png(os.path.join(out, '%08x-%s.png' % (job['crc'], '00000000' if pal is None else 'index')), w * 4, h * 4, b''.join([tab[v] for v in px]))

def pal_crc(p): return zlib.crc32(struct.pack('<%dH' % len(p), *p)) if p else 0

def fill(col, w, h):
    """give transparent texels the colour of the nearest opaque one, so that the model does not draw a dark outline"""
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

def ai_after(a):
    """put the average colours back, cut the border off and put a sharp transparency back"""
    job, pal, dst, out = a; name = '%08x-%08x.png' % (job['crc'], pal_crc(pal)); p = os.path.join(dst, name)
    if not os.path.exists(p): return 0
    w, h, px = unpack(job); W, H, c, b = read_png(p); s = (w + 2 * PAD) * 4
    if (W, H) != (s, (h + 2 * PAD) * 4): raise ValueError('unexpected size: ' + name)
    rgba = bytearray(b'\xff' * (w * h * 64)); o = PAD * 4; b = [bytearray(b[k::c]) for k in range(3)]
    look = [g.c16(v) for v in fill([v if pal is None else pal[v] for v in px], w, h)]
    keep_colour(b, W, o * W + o, w * 4, h * 4, means([bytes([v[k] for v in look]) for k in range(3)], w, 0, w, h, 16))
    for y in range(h * 4):
        s = (y + o) * W + o; q = y * w * 16
        for k in range(3): rgba[q + k:q + w * 16:4] = b[k][s:s + w * 4]
    solid = [(v if pal is None else pal[v]) != 0 for v in px]
    if not all(solid):
        eq = lambda m, n: m == n
        for i, v in enumerate(scale2x(scale2x(solid, w, h, eq), w * 2, h * 2, eq)):
            if not v: rgba[i * 4:i * 4 + 4] = b'\0\0\0\0'
    g.png(os.path.join(out, name), w * 4, h * 4, bytes(rgba)); return 1

def read_disc(path, tmp):
    """copy the .DAT files of the disc image into tmp and return its MMV3 folder"""
    if path.lower().endswith('.cue'):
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
            if not name.endswith('.DAT') or 'MMV3' not in parts or '..' in parts: continue
            p = os.path.join(tmp, *parts); os.makedirs(os.path.dirname(p), exist_ok=True); n = (size + 2047) // 2048
            raw = iso.rd(f, lba, n); open(p, 'wb').write(b''.join(raw[i * 2352 + 24:i * 2352 + 2072] for i in range(n))[:size])
            found = os.path.join(tmp, *parts[:parts.index('MMV3') + 1])
    if not found: sys.exit('no MMV3 folder on this disc: is it Micro Machines V3 (Europe)?')
    return found

def collect(mmv3):
    jobs = {}
    for fam, f, ei, i, lab, tb in g.iter_sources(mmv3):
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
        self.launcher, self.t0, self.last, self.stop = launcher, time.time(), 0, False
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
    def __call__(self, part, text, first=False):
        if self.stop: raise KeyboardInterrupt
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
    def run(self, cmd, state, **kw):
        """run a program, calling state() while it works; it never outlives us"""
        with tempfile.TemporaryFile() as err:
            p = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=err,
                                 creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0), **kw)
            try:
                while p.poll() is None: state(); time.sleep(.2)
            finally:
                if p.poll() is None: p.kill(); p.wait()
            err.seek(0); return p.returncode, err.read().decode(errors='replace')[-600:]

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

def build(a, say, tmp, pool):
    """make the pictures in tmp/new; returns (number of passes, why pass 2 is missing or None, worth another try)"""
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
    src, dst, hd = (os.path.join(tmp, d) for d in ('src', 'dst', 'hd'))
    for d in (src, dst, hd): os.makedirs(d)
    pairs = [(j, q) for j in jobs for q in (j['pals'] or [None])]
    n = sum(say.pool(pool.imap_unordered(ai_before, [(j, q, src) for j, q in pairs]), len(pairs), end, .45, 'Preparing pass 2'))
    done = lambda: len(os.listdir(dst)); say(.45, 'Pass 2: AI', True)
    code, err = say.run([exe, '-i', os.path.abspath(src), '-o', os.path.abspath(dst), '-n', MODEL, '-s', '2', '-f', 'png'],
                        lambda: say(.45 + .4 * done() / n, 'Pass 2: AI: %d of %d' % (done(), n)), cwd=os.path.dirname(exe))
    if code or done() != n: return 1, 'Real-ESRGAN failed (%d of %d pictures); it needs a graphics card with Vulkan or Metal. %s' % (done(), n, err.strip()), False
    say.pool(pool.imap_unordered(ai_after, [(j, q, dst, hd) for j, q in pairs]), len(pairs), .85, .99, 'Finishing')
    for f in os.listdir(hd): os.replace(os.path.join(hd, f), os.path.join(new, f))
    return 2, None, False

def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('source'); p.add_argument('--out', required=True); p.add_argument('--ai', nargs='?', const='download')
    p.add_argument('--ai-cache', help='where the downloaded Real-ESRGAN is kept (default: <pack dir>/tools)')
    p.add_argument('--launcher', action='store_true', help=argparse.SUPPRESS)
    p.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2)); a = p.parse_args(); a.keep_if_no_ai = a.launcher
    out = os.path.join(a.out, IMAGES); say = Report(a.launcher)
    if os.path.isdir(out) and os.listdir(out) and not is_ours(a.out): sys.exit(out + ' holds a pack that this tool did not make: choose another folder, or move it away')
    os.makedirs(a.out, exist_ok=True)
    for d in os.listdir(a.out):                       # left by a run that was cut short
        if d.startswith('mmv3-hd-'): shutil.rmtree(os.path.join(a.out, d), ignore_errors=True)
    with tempfile.TemporaryDirectory(prefix='mmv3-hd-', dir=a.out) as tmp, multiprocessing.Pool(a.jobs) as pool:
        passes, why, again = build(a, say, tmp, pool)
        if why and not a.launcher: print('pass 2 left out:', why, file=sys.stderr)
        if passes:
            say(.99, 'Installing the pack', True); new = os.path.join(tmp, 'new')
            if os.path.isdir(out): os.rename(out, os.path.join(tmp, 'old'))
            os.rename(new, out)
            with open(os.path.join(a.out, 'Hashes.ini'), 'w') as f:
                f.write('; Micro Machines V3 HD textures, made by mmv3_hdpack.py from your own disc\n; version=%d passes=%d%s\n' % (VERSION, passes, ' ai=failed' if why and not again else ''))
    n = len(os.listdir(out)); text = '%d HD pictures, %s' % (n, 'pass 1 and pass 2 (AI)' if passes == 2 else 'pass 1 only')
    if why: text += '. Pass 2 left out: ' + ' '.join(why.split())[:120]
    with open(os.path.join(a.out, 'status.txt'), 'w') as f: f.write(text + '\n')
    say(1, text, True)

if __name__ == '__main__':
    try: main()
    except KeyboardInterrupt: sys.exit('stopped')
