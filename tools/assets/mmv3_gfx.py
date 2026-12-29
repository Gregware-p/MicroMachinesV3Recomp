#!/usr/bin/env python3
"""mmv3_gfx.py - textures of Micro Machines V3 (PS1): TIM parsing, VRAM model, deduplicated PNG export.
Python 3, standard library only. Reads the user's own extracted disc (tools/mmv3_iso.py); contains no game data.

  textures <MMV3 dir> --out DIR    every TIM of every DAT (+ FRONTEND/*.DAT by TIM scan) -> PNG per
                                   (pixels, palette) pair, deduplicated by hash; writes catalog.json
  tim <file.tim|-> [--out PNG]     one TIM to PNG(s)

Sony TIM: u32 0x10, u32 flags (bits0-1 mode: 0=4bpp 1=8bpp 2=15bpp 3=24bpp, bit3 = has CLUT),
  [CLUT block: u32 len, u16 x, u16 y, u16 w, u16 h, colours], image block: u32 len, u16 x, u16 y, u16 wwords, u16 h, data.
  A CLUT is cut into palettes of 16 (4bpp) or 256 (8bpp) colours; every palette is exported separately
  and only when it differs. Colour 0x0000 is transparent. CLUT-only TIMs (no image) are exported as palette strips.
VRAM model: 1024x512 halfwords; load_tim() puts the CLUT and image at their own x,y (what the game does).
  texture page word (tsb): bits0-3 x*64, bit4 y*256, bits5-6 blend, bits7-8 depth (0=4bpp 1=8bpp 2=15bpp).
  clut word: x = (clut & 63)*16, y = clut >> 6.  page_image() decodes a 256x256 page for one (tsb, clut).
Families in the catalog: track_tiles, track_textures, sprites, font, hud, car_skins, car_palettes,
  frontend (FRONTEND/*.DAT), screens (PRERACE/PRESENT/RESULTS/TROPHY), palettes, other.
"""
import sys, os, re, struct, zlib, json, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mmv3_dat

def png(path, w, h, rgba):
    raw = b''.join(b'\0' + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))
    def ck(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + ck(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                           ck(b'IDAT', zlib.compress(raw, 6)) + ck(b'IEND', b''))

def c16(v):
    if v == 0: return b'\0\0\0\0'
    r = (v & 31) << 3; g = ((v >> 5) & 31) << 3; b = ((v >> 10) & 31) << 3
    return bytes((r | r >> 5, g | g >> 5, b | b >> 5, 255))

def parse_tim(d):
    if d[:4] != b'\x10\0\0\0' or len(d) < 8: return None
    flag = struct.unpack_from('<I', d, 4)[0]; mode = flag & 3; p = 8; t = dict(mode=mode, clut=None, img=None)
    try:
        if flag & 8:
            n, x, y, w, h = struct.unpack_from('<IHHHH', d, p)
            if n < 12 or n > len(d) - p or w * h * 2 + 12 > n: return None
            t['clut'] = dict(x=x, y=y, w=w, h=h, data=d[p + 12:p + 12 + w * h * 2]); p += n
        if p + 12 <= len(d):
            n, x, y, w, h = struct.unpack_from('<IHHHH', d, p)
            if n < 12 or (n > len(d) - p + 4 and w * h * 2 + 12 > len(d) - p + 4): return None
            need = w * 2 * h
            # the block length field is unreliable (83 TIMs say 32 rows but carry all 64): read w*h*2 bytes as the game does
            data = d[p + 12:p + 12 + need]
            t['img'] = dict(x=x, y=y, w=w, h=h, data=data.ljust(need, b'\0')[:need], short=len(data) < need, blk_short=n - 12 < need)
    except struct.error:
        return None
    return t if (t['clut'] or t['img']) else None

def palettes(t):
    """list of palettes (list of u16) for a TIM, split by depth; [] when none"""
    c = t['clut']
    if not c: return []
    cols = struct.unpack('<%dH' % (len(c['data']) // 2), c['data'])
    n = 16 if t['mode'] == 0 else 256
    return [cols[i:i + n] for i in range(0, len(cols) - n + 1, n)] or [cols]

def pixels(t):
    """(width in pixels, height, list of colour indices or u16 values)"""
    im = t['img']; w = im['w']; h = im['h']; d = im['data']
    if t['mode'] == 0:
        px = [v for b in d for v in (b & 15, b >> 4)]; w *= 4
    elif t['mode'] == 1: px = list(d); w *= 2
    elif t['mode'] == 2: px = list(struct.unpack('<%dH' % (len(d) // 2), d))
    else: px = None
    return w, h, px

def render(t, pal):
    w, h, px = pixels(t)
    if px is None: return None
    if t['mode'] == 2: return w, h, b''.join(c16(v) for v in px)
    tab = [c16(pal[i]) if i < len(pal) else b'\0\0\0\0' for i in range(256)]
    return w, h, b''.join(tab[v] for v in px)

class Vram:
    def __init__(self): self.v = [0] * (1024 * 512)
    def put(self, x, y, w, h, data):
        vals = struct.unpack('<%dH' % (len(data) // 2), data[:w * h * 2])
        for r in range(h):
            if y + r < 512 and x + w <= 1024:
                o = (y + r) * 1024 + x; self.v[o:o + w] = vals[r * w:(r + 1) * w]
    def load_tim(self, t):
        c = t['clut']
        if c: self.put(c['x'], c['y'], c['w'], c['h'], c['data'])
        i = t['img']
        if i: self.put(i['x'], i['y'], i['w'], i['h'], i['data'])
    def page_image(self, tsb, clut, size=256):
        """RGBA bytes of the 256x256 texture page tsb decoded through clut (w,h,rgba)"""
        px0 = (tsb & 15) * 64; py0 = ((tsb >> 4) & 1) * 256; depth = (tsb >> 7) & 3
        cx = (clut & 63) * 16; cy = clut >> 6; v = self.v; out = []
        if depth == 0: pal = [c16(v[cy * 1024 + cx + i]) for i in range(16)]
        elif depth == 1: pal = [c16(v[cy * 1024 + cx + i]) for i in range(256)]
        for y in range(size):
            row = (py0 + y) * 1024 + px0
            for x in range(size):
                if depth == 0: out.append(pal[(v[row + (x >> 2)] >> ((x & 3) * 4)) & 15])
                elif depth == 1: out.append(pal[(v[row + (x >> 1)] >> ((x & 1) * 8)) & 255])
                else: out.append(c16(v[row + x]))
        return size, size, b''.join(out)

SECTION_FAMILY = {'tiles': 'track_tiles', 'pondtile': 'track_tiles', 'empty': 'track_tiles',
    'textures': 'track_textures', 'glowing_textures': 'track_textures', 'pondtex': 'track_textures',
    'germs': 'track_textures', 'culture': 'track_textures', 'scr 320 256': 'other', 'palettes': 'palettes',
    'shadow_clut': 'palettes', 'font': 'font', 'numbers': 'hud', 'icons': 'hud', 'message_sprites': 'hud',
    'weapons': 'hud'}
for _s in ('sprites', 'wake', 'explosion', 'places', 'bubbles', 'tail', 'carbits', 'magnet', 'minimiser', 'poolball'):
    SECTION_FAMILY[_s] = 'sprites'

def scan_tims(b):
    """TIMs found by scanning for the magic at any byte offset (FRONTEND DATs): [(offset, tim, tim_bytes)]"""
    out = []; i = b.find(b'\x10\0\0\0')
    while i >= 0 and i < len(b) - 12:
        t = parse_tim(b[i:]) if (b[i + 4] in (2, 3, 8, 9) and b[i + 5:i + 8] == b'\0\0\0') else None
        if t:
            size = 8 + (struct.unpack_from('<I', b, i + 8)[0] if t['clut'] else 0)
            if t['img']: size += struct.unpack_from('<I', b, i + size)[0]
            if t['img'] and t['img'].get('blk_short') and not t['img']['short']:
                size = (8 + (struct.unpack_from('<I', b, i + 8)[0] if t['clut'] else 0)) + 12 + t['img']['w'] * 2 * t['img']['h']
            out.append((i, t, b[i:i + size])); i = b.find(b'\x10\0\0\0', i + size)
        else: i = b.find(b'\x10\0\0\0', i + 1)
    return out

def iter_sources(mmv3):
    """yield (family, rel_file, entry, index, label, tim_bytes) for every TIM on the disc"""
    micro = os.path.join(mmv3, 'MICRO')
    for theme in sorted(os.listdir(micro)):
        td = os.path.join(micro, theme)
        if not os.path.isdir(td): continue
        for f in sorted(os.listdir(td)):
            if f.endswith('.DAT'):
                ts = mmv3_dat.track_streams(os.path.join(td, f))
                for i, (sec, tb) in enumerate(ts['gfx']):
                    yield SECTION_FAMILY.get(sec, 'other'), 'MICRO/%s/%s' % (theme, f), 0, i, sec, tb
    for f in ('VEHICLES', 'PRERACE', 'PRESENT', 'RESULTS', 'TROPHY'):
        p = os.path.join(micro, f + '.DAT')
        if not os.path.exists(p): continue
        for ei, e in enumerate(mmv3_dat.entries(p)):
            ch, ok = mmv3_dat.chunk_list(e)
            tims = [e[o:o + n] for o, n, k in ch if k == 'TIM'] if ok else \
                   ([e] if mmv3_dat.magic(e) == 'TIM' else [x[2] for x in scan_tims(e)])
            for i, tb in enumerate(tims):
                fam = 'car_skins' if f == 'VEHICLES' else 'screens'
                t = parse_tim(tb)
                if f == 'VEHICLES' and t and not t['img']: fam = 'car_palettes'
                yield fam, 'MICRO/%s.DAT' % f, ei, i, '', tb
    fe = os.path.join(mmv3, 'FRONTEND')
    for f in sorted(os.listdir(fe)):
        if f.endswith('.DAT'):
            for i, (o, t, tb) in enumerate(scan_tims(open(os.path.join(fe, f), 'rb').read())):
                yield 'frontend', 'FRONTEND/' + f, 0, i, 'off%d' % o, tb

PROGRAMS = re.compile(r'BOOT\.EXE|INTRO/INTRO\.EXE|FRONTEND/FRONTEND\.(ENG|FRA|GER|ITA|SPA)')

def iter_programs(mmv3):
    """the same for the pictures inside the game's programs: the language screen, the intro and the menus of each language"""
    for d in ('', 'FRONTEND', 'INTRO'):
        folder = os.path.join(mmv3, d)
        for f in sorted(os.listdir(folder)) if os.path.isdir(folder) else ():
            rel = d + '/' + f if d else f
            if not PROGRAMS.fullmatch(rel): continue
            with open(os.path.join(folder, f), 'rb') as h: b = h.read()
            for i, (o, t, tb) in enumerate(scan_tims(b)): yield 'programs', rel, 0, i, 'off%d' % o, tb

def changed(before, d):
    """a picture stored as changes to the one before: FF n = keep n + 3 bytes, any other byte = the new value; None when it does not fit"""
    o = bytearray(before); p = i = 0
    while i < len(d):
        c = d[i]; i += 1
        if c == 255 and i < len(d): p += d[i] + 3; i += 1
        elif p >= len(o): return None
        else: o[p] = c; p += 1
    return bytes(o)

def animation(b, o):
    """the animation at offset o of a menu program: (x, y, w, h, [pictures]), or None when there is none.
    u32 size, u16 pictures, u16 ticks, u32 0, 8 unknown bytes, then u16 x, y, w (in 16 bit units), h of the place in video memory; then the offsets
    of the blocks, counted from here: one for each picture, one that leads back to the start, and those of a second movement in some. An offset
    can come back. Block: u32 kind (0 whole picture, 1 the one before again, 2 changes to it), u32 length, data."""
    if o + 32 > len(b): return None
    size, n, ticks, zero, x, y, w, h = struct.unpack_from('<IHHI8x4H', b, o); at = o + 28; first = struct.unpack_from('<I', b, at)[0]
    if zero or not (0 < n < 64 and 0 < w <= 64 and 0 < h <= 256 and x < 1024 and y < 512 and 32 < size <= len(b) - o): return None
    if first & 3 or not 4 * (n + 1) <= first <= 400 or first > size: return None
    out = []
    for k in struct.unpack_from('<%dI' % (first // 4), b, at):
        if k + 8 > size: return None
        kind, length = struct.unpack_from('<II', b, at + k); d = b[at + k + 8:at + k + 8 + length]
        if at + k + 8 + length > o + size + 4: return None
        if kind == 0 and length == w * 2 * h: out.append(d)
        elif kind == 1 and out: out.append(out[-1])
        elif kind == 2 and out: out.append(changed(out[-1], d))
        else: return None
        if out[-1] is None: return None
    return x, y, w, h, out

def iter_animations(mmv3):
    """yield like iter_programs for the moving figures of the menus. Each uses the palettes of the normal picture that has the same place and size."""
    folder = os.path.join(mmv3, 'FRONTEND')
    for f in sorted(os.listdir(folder)) if os.path.isdir(folder) else ():
        if not PROGRAMS.fullmatch('FRONTEND/' + f): continue
        with open(os.path.join(folder, f), 'rb') as h: b = h.read()
        place = {}
        for o, t, tb in scan_tims(b):
            if t['mode'] == 0 and t['clut'] and t['img']: place.setdefault(tuple(t['img'][k] for k in 'xywh'), tb[:8 + struct.unpack_from('<I', tb, 8)[0]])
        n = 0
        for o in range(0, len(b) - 32, 4):
            if b[o + 8:o + 12] != b'\0\0\0\0' or b[o + 5] or not b[o + 4]: continue
            a = animation(b, o)
            if not a or a[:4] not in place: continue
            for d in a[4]:
                yield 'programs', 'FRONTEND/' + f, 1, n, 'off%d' % o, place[a[:4]] + struct.pack('<IHHHH', 12 + len(d), *a[:4]) + d; n += 1

def cmd_textures(mmv3, out):
    cat = {}; fam_count = {}
    os.makedirs(out, exist_ok=True)
    for fam, f, ei, i, lab, tb in iter_sources(mmv3):
        t = parse_tim(tb)
        if not t: continue
        pals = palettes(t); src = dict(file=f, entry=ei, index=i, section=lab)
        if t['img']:
            im = t['img']; px = im['data']
            variants = pals if (t['mode'] < 2 and pals) else [None]
            seen = set()
            for pi, pal in enumerate(variants):
                if t['mode'] < 2 and not pals: pal = [(v * 2) | ((v * 2) << 5) | ((v * 2) << 10) if False else 0 for v in range(256)]
                ph = hashlib.sha1(struct.pack('<B', t['mode']) + struct.pack('<HH', im['w'], im['h']) + px +
                                  (struct.pack('<%dH' % len(pal), *pal) if pal else b'')).hexdigest()[:16]
                if ph in seen: continue
                seen.add(ph)
                if ph not in cat:
                    r = render(t, pal) if pal is not None else None
                    if t['mode'] < 2 and not pals:
                        pal = [(min(31, v) * 0x421) for v in range(256)] if t['mode'] == 1 else [v * 2 * 0x421 for v in range(16)]
                        r = render(t, pal)
                    if not r: continue
                    d = os.path.join(out, fam); os.makedirs(d, exist_ok=True)
                    name = '%s.png' % ph; png(os.path.join(d, name), *r)
                    c = t['clut']
                    cat[ph] = dict(hash=ph, family=fam, png='%s/%s' % (fam, name), width=r[0], height=r[1], mode=[4, 8, 15, 24][t['mode']],
                                   vram=[im['x'], im['y']], clut=[c['x'], c['y'], pi] if c else None,
                                   palette_missing=not pals and t['mode'] < 2, truncated=im['short'], block_length_wrong=im.get('blk_short', False), sources=[])
                    fam_count[fam] = fam_count.get(fam, 0) + 1
                if src not in cat[ph]['sources']: cat[ph]['sources'].append(src)
        elif pals:
            data = t['clut']['data']
            ph = hashlib.sha1(b'clut' + data).hexdigest()[:16]
            if ph not in cat:
                c = t['clut']; w = c['w']; h = c['h']
                px = b''.join(c16(v) for v in struct.unpack('<%dH' % (w * h), data))
                d = os.path.join(out, fam); os.makedirs(d, exist_ok=True); png(os.path.join(d, ph + '.png'), w, h, px)
                cat[ph] = dict(hash=ph, family=fam, png='%s/%s.png' % (fam, ph), width=w, height=h, mode='clut-only',
                               vram=None, clut=[c['x'], c['y'], 0], sources=[])
                fam_count[fam] = fam_count.get(fam, 0) + 1
            if src not in cat[ph]['sources']: cat[ph]['sources'].append(src)
    json.dump(dict(unique=len(cat), per_family=fam_count, textures=list(cat.values())), open(os.path.join(out, 'catalog.json'), 'w'), indent=1)
    print('unique textures', len(cat), fam_count)

if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) >= 3 and a[0] == 'textures': cmd_textures(a[1], a[a.index('--out') + 1])
    elif a and a[0] == 'tim':
        d = sys.stdin.buffer.read() if a[1] == '-' else open(a[1], 'rb').read(); t = parse_tim(d)
        out = a[a.index('--out') + 1] if '--out' in a else 'tim.png'
        for i, pal in enumerate(palettes(t) or [None]):
            r = render(t, pal or [v * 0x421 for v in range(256)])
            png(out.replace('.png', '_%d.png' % i), *r)
    else: sys.exit(__doc__)
