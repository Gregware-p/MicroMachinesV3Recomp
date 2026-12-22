#!/usr/bin/env python3
"""mmv3_fe.py - front-end / screen data of Micro Machines V3 (PS1): FRONTEND/*.DAT, MICRO/PRERACE|PRESENT|RESULTS|TROPHY.DAT.
Python 3, standard library only (uses mmv3_dat, mmv3_gfx, mmv3_model as libraries, not modified). No game data inside.

  export <MMV3 dir> --out DIR [--textures catalog.json]   every leaf of every file -> PNG (TIM) / OBJ+MTL (TMD), catalog.json, coverage
  sheet  <MMV3 dir> --out PNG                             contact sheet of all front-end images (own CLUT)
  tmdsheet <MMV3 dir> --out PNG                           front view (X/Z) of every TMD of those files, textured

Layout (verified, 11/11 files parse to the last byte, no unknown block):
  A file (FRONTEND/*.DAT) or an entry of a sector table (MICRO/*.DAT, see mmv3_dat.py) is a CHUNK LIST: repeated {u32 len; payload[len]}
  to the exact end. A payload of len 0 is an EMPTY SLOT (the slot index matters: the game addresses images by slot).
  A payload is either a leaf (magic 0x00000010 = Sony TIM, 0x00000041 = TMD) or a nested chunk list, to any depth.
  FRONTEND/*.DAT: top chunks 0-4 are shared by all 7 files (same offsets): 0..2 = 3 x 96 slots of small 4bpp TIMs / CLUT-only TIMs
  (the old '0x1FF4 header' is just the length of top chunk 0), 3 = 20 TIMs, 4 = 40 TIMs; chunk 5 differs per file: nested lists of TIMs and
  TMD models (SHARE 4 TMD, TOURN 3, PRECORDS 31 in [5][2][0..30], CHOOSE/CHSTATS/GROUP/NUMCARS: TIMs only).
  PRERACE: entries 9 (2 TMD) and 10 (1 TMD); RESULTS: entry 1 holds 4 TIM + 2 TMD; TROPHY: 6 TMD; PRESENT: TIMs only.
Texturing of a TMD: VRAM model = all TIMs of the file in order, then the TIMs of the same top-level chunk/entry on top (the game loads those last).
TIM images without CLUT (palette_missing in textures/catalog.json) are rendered with the nearest preceding CLUT-only TIM of the same list (flag palette_guess).
"""
import sys, os, struct, json, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mmv3_dat, mmv3_gfx, types

def _load_model():
    # mmv3_model.py calls main() at import time (and is owned by another worker), so run its source minus that call
    src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mmv3_model.py')).read().rstrip()
    if src.endswith('\nmain()'): src = src[:-len('main()')]
    m = types.ModuleType('mmv3_model'); m.__file__ = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mmv3_model.py')
    exec(compile(src, m.__file__, 'exec'), m.__dict__); return m
mmv3_model = _load_model()

FILES = ['FRONTEND/CHOOSE.DAT', 'FRONTEND/CHSTATS.DAT', 'FRONTEND/GROUP.DAT', 'FRONTEND/NUMCARS.DAT', 'FRONTEND/PRECORDS.DAT',
         'FRONTEND/SHARE.DAT', 'FRONTEND/TOURN.DAT', 'MICRO/PRERACE.DAT', 'MICRO/PRESENT.DAT', 'MICRO/RESULTS.DAT', 'MICRO/TROPHY.DAT']

def lst(d):
    q = 0; e = []
    if len(d) < 4: return None
    while q + 4 <= len(d):
        el = struct.unpack_from('<I', d, q)[0]
        if q + 4 + el > len(d): return None
        e.append((q + 4, el)); q += 4 + el
    return e if q == len(d) and e else None

def walk(d, base, path, out):
    if d[:4] == b'\x10\0\0\0': out.append(dict(path=path, off=base, kind='TIM', size=len(d), data=d)); return
    if d[:4] == b'\x41\0\0\0': out.append(dict(path=path, off=base, kind='TMD', size=len(d), data=d)); return
    if len(d) == 0: out.append(dict(path=path, off=base, kind='empty', size=0, data=d)); return
    e = lst(d)
    if e:
        for i, (o, l) in enumerate(e): walk(d[o:o + l], base + o, path + [i], out)
        return
    out.append(dict(path=path, off=base, kind='raw', size=len(d), data=d))

def leaves(mmv3, f):
    b = open(os.path.join(mmv3, f), 'rb').read(); out = []
    if f.startswith('MICRO'):
        tbl = mmv3_dat.read_table(b)
        for i, e in enumerate(mmv3_dat.entries(b)):
            n0 = len(out); walk(e, 0, [i], out)
            for x in out[n0:]: x['off'] += tbl[i][1] * mmv3_dat.SECTOR       # absolute file offset
    else: walk(b, 0, [], out)
    return b, out

def tim_hashes(t):
    """-> [(hash, pal)] as mmv3_gfx.cmd_textures computes them"""
    if not t['img']: return []
    im = t['img']; pals = mmv3_gfx.palettes(t); res = []
    variants = pals if (t['mode'] < 2 and pals) else [None]
    for pal in variants:
        pp = pal if pal is not None else []
        ph = hashlib.sha1(struct.pack('<B', t['mode']) + struct.pack('<HH', im['w'], im['h']) + im['data'] +
                          (struct.pack('<%dH' % len(pp), *pp) if pp else b'')).hexdigest()[:16]
        res.append((ph, pal))
    return res

def render_tim(t, guess):
    """-> list of (palette index, pal or None, (w,h,rgba), guessed?) for every palette of the TIM"""
    pals = mmv3_gfx.palettes(t); out = []
    if t['mode'] >= 2: r = mmv3_gfx.render(t, None); return [(0, None, r, False)] if r else []
    if pals:
        for i, p in enumerate(pals):
            r = mmv3_gfx.render(t, p)
            if r: out.append((i, p, r, False))
        return out
    pal = guess if guess else ([v * 0x421 for v in range(256)] if t['mode'] == 1 else [v * 2 * 0x421 for v in range(16)])
    r = mmv3_gfx.render(t, pal)
    return [(0, pal, r, bool(guess))] if r else []

def build_vram(tims_all, tims_local):
    vr = mmv3_gfx.Vram()
    for tb in tims_all + tims_local:
        t = mmv3_gfx.parse_tim(tb)
        if not t: continue
        im = t['img']
        if im and im['w'] * im['h'] <= 4 and t['clut']: t = dict(t, img=None)
        vr.load_tim(t)
    return vr

def cmd_export(mmv3, out, textures):
    known = {}
    if textures and os.path.exists(textures):
        for x in json.load(open(textures))['textures']: known[x['hash']] = x['png']
    os.makedirs(out, exist_ok=True); cat = []; summary = {}
    for f in FILES:
        b, lv = leaves(mmv3, f); name = os.path.basename(f)[:-4]
        tims_all = [x['data'] for x in lv if x['kind'] == 'TIM']
        guess = None; lastlist = None; cnt = dict(TIM=0, TMD=0, empty=0, raw=0); nbytes = dict(TIM=0, TMD=0, raw=0)
        newpng = 0; ref = 0; tmds = []
        for x in lv:
            cnt[x['kind']] += 1
            if x['kind'] != 'empty': nbytes[x['kind']] += x['size']
            rec = dict(source=f, path=x['path'], offset=x['off'], kind=x['kind'], size=x['size'])
            if x['kind'] == 'TIM':
                parent = tuple(x['path'][:-1])
                if parent != lastlist: guess = None; lastlist = parent
                t = mmv3_gfx.parse_tim(x['data'])
                if not t: rec['kind'] = 'TIM-invalid'; cat.append(rec); continue
                if t['clut'] and not t['img']:
                    pl = mmv3_gfx.palettes(t); guess = pl[0] if pl else guess
                    rec.update(sub='clut-only', clut=[t['clut']['x'], t['clut']['y']])
                    cat.append(rec); continue
                hs = tim_hashes(t); rends = render_tim(t, guess); im = t['img']
                rec.update(sub='image', mode=[4, 8, 15, 24][t['mode']], vram=[im['x'], im['y']], size_px=[im['w'] * [4, 2, 1, 1][t['mode']], im['h']],
                           clut=[t['clut']['x'], t['clut']['y']] if t['clut'] else None, palettes=[])
                for (pi, pal, r, gs), hp in zip(rends, hs + [(None, None)] * len(rends)):
                    h = hp[0]
                    if t['clut'] and h in known: rec['palettes'].append(dict(index=pi, hash=h, png='textures/' + known[h], existing=True)); ref += 1; continue
                    nm = '%s_%s_%s_p%d.png' % (name, 'p'.join(str(v) for v in x['path']), 'o%x' % x['off'], pi)
                    d = os.path.join(out, 'img', name); os.makedirs(d, exist_ok=True)
                    mmv3_gfx.png(os.path.join(d, nm), *r)
                    rec['palettes'].append(dict(index=pi, hash=h, png='img/%s/%s' % (name, nm), existing=False, palette_guess=gs)); newpng += 1
                cat.append(rec)
            elif x['kind'] == 'TMD': tmds.append((x, rec)); cat.append(rec)
            elif x['kind'] == 'raw': cat.append(rec)
            else: cat.append(rec)
        for x, rec in tmds:
            top = x['path'][:1] if f.startswith('FRONTEND') and x['path'][0] == 5 else x['path'][:1]
            local = [y['data'] for y in lv if y['kind'] == 'TIM' and y['path'][:1] == top]
            vr = build_vram(tims_all, local)
            try: m = mmv3_model.parse_tmd(x['data'])
            except Exception as e: rec['error'] = str(e); continue
            m['_vr'] = vr
            nm = '%s_%s' % (name, 'p'.join(str(v) for v in x['path']))
            d = os.path.join(out, 'models', name); os.makedirs(d, exist_ok=True)
            st = mmv3_model.export_models([('obj', m)], vr, d, nm)
            rec.update(obj='models/%s/%s.obj' % (name, nm), verts=len(m['verts']), prims=len(m['prims']), **{('export_' + k): v for k, v in st.items()})
        total = os.path.getsize(os.path.join(mmv3, f)); acc = nbytes['TIM'] + nbytes['TMD'] + nbytes['raw'] + 4 * len(lv)
        if f.startswith('MICRO'): pad = total - sum(nbytes.values())
        summary[f] = dict(file_bytes=total, leaves=cnt, bytes=nbytes, unknown_bytes=nbytes['raw'],
                          length_words_and_padding=total - sum(nbytes.values()), coverage_pct=round(100.0 * sum(nbytes.values()) / total, 2),
                          new_pngs=newpng, reused_existing=ref)
        print(f, summary[f])
    json.dump(dict(summary=summary, items=cat), open(os.path.join(out, 'catalog.json'), 'w'), indent=1)

def thumb(w, h, rgba, cell):
    s = max(1, min(cell // w, cell // h)) if (w < cell and h < cell) else 1
    if w * s > cell or h * s > cell: s = 1
    step = max(1, -(-max(w, h) // cell))   # subsample if bigger
    ow, oh = (w * s) // step, (h * s) // step; px = []
    for y in range(oh):
        sy = (y * step) // s
        for x in range(ow):
            sx = (x * step) // s; o = (sy * w + sx) * 4; px.append(rgba[o:o + 4])
    return ow, oh, px

def cmd_sheet(mmv3, out, textures):
    cell = 96; imgs = []; seen = set()
    for f in FILES:
        b, lv = leaves(mmv3, f); guess = None; lastlist = None
        for x in lv:
            if x['kind'] != 'TIM': continue
            parent = tuple(x['path'][:-1])
            if parent != lastlist: guess = None; lastlist = parent
            t = mmv3_gfx.parse_tim(x['data'])
            if not t: continue
            if t['clut'] and not t['img']:
                pl = mmv3_gfx.palettes(t); guess = pl[0] if pl else guess; continue
            for pi, pal, r, gs in render_tim(t, guess)[:1]:
                k = hashlib.sha1(r[2]).digest()
                if k in seen or r[0] * r[1] < 400: continue
                seen.add(k); imgs.append(thumb(*r, cell))
    cols = 24; rows = -(-len(imgs) // cols); W = cols * (cell + 2); H = rows * (cell + 2)
    buf = bytearray(W * H * 4)
    for i in range(W * H): buf[i * 4:i * 4 + 4] = (60, 60, 70, 255) if ((i % W) // 8 + (i // W) // 8) % 2 else (80, 80, 90, 255)
    for n, (w, h, px) in enumerate(imgs):
        ox = (n % cols) * (cell + 2); oy = (n // cols) * (cell + 2)
        for y in range(h):
            for x in range(w):
                p = px[y * w + x]
                if p[3]: o = ((oy + y) * W + ox + x) * 4; buf[o:o + 4] = p
    mmv3_gfx.png(out, W, H, bytes(buf)); print('sheet', out, len(imgs), 'images', W, H)

def cmd_tmdsheet(mmv3, out):
    cell = 192; cols = 10; items = []
    for f in FILES:
        b, lv = leaves(mmv3, f); tims_all = [x['data'] for x in lv if x['kind'] == 'TIM']
        for x in lv:
            if x['kind'] != 'TMD': continue
            local = [y['data'] for y in lv if y['kind'] == 'TIM' and y['path'][:1] == x['path'][:1]]
            vr = build_vram(tims_all, local); m = mmv3_model.parse_tmd(x['data']); m['_vr'] = vr
            ms = [('o', m)]; pr = mmv3_model.project(ms, (1, 3, 2), cell)
            items.append(mmv3_model.raster(mmv3_model.tris_of(ms, pr), cell, vr, {}))
    rows = -(-len(items) // cols); W = cols * cell; H = rows * cell; buf = bytearray(W * H * 4)
    for n, im in enumerate(items):
        ox = (n % cols) * cell; oy = (n // cols) * cell
        for y in range(cell): buf[((oy + y) * W + ox) * 4:((oy + y) * W + ox + cell) * 4] = im[y * cell * 4:(y + 1) * cell * 4]
    mmv3_gfx.png(out, W, H, bytes(buf)); print('tmdsheet', out, len(items), 'models')

def main():
    a = sys.argv[1:]
    if len(a) < 2: print(__doc__); return
    o = a[a.index('--out') + 1]; tx = a[a.index('--textures') + 1] if '--textures' in a else None
    if a[0] == 'export': cmd_export(a[1], o, tx)
    elif a[0] == 'tmdsheet': cmd_tmdsheet(a[1], o)
    elif a[0] == 'sheet': cmd_sheet(a[1], o, tx)
    else: print(__doc__)

if __name__ == '__main__': main()
