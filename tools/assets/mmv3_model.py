#!/usr/bin/env python3
"""mmv3_model.py - Micro Machines V3 (PS1) 3D models -> textured OBJ + MTL (+ PNG texture pages).
Python 3, standard library only. Reads the user's own extracted disc; contains no game data.

  export vehicles <MMV3 dir> --out DIR [--only N]   32 vehicles of MICRO/VEHICLES.DAT
  export tracks   <MMV3 dir> --out DIR [--only NAME] scenery/prop models (entry 1) of every track DAT
  preview vehicle <MMV3 dir> N --out PNG            top + side + front orthographic, textured
  preview track   <MMV3 dir> THEME/FILE --out PNG   contact sheet of the track's models (front view)

Models are standard Sony TMD (id 0x41, flags 0, relative pointers, 1 object each). Vertices are s16 x,y,z,pad.
Polygon packets (code 1): header {u8 olen, ilen, flag, mode}; mode bit2 TME (textured), bit3 QUAD, bit4 IIP (gouraud),
  flag bit0 = unlit (no normals), bit1 two-sided.
  Body (ilen*4 bytes): [textured: u0 v0 clut16 | u1 v1 tsb16 | u2 v2 pad | (u3 v3 pad)] [colour words r g b mode: none when
  textured, 1 (flat) or n (gouraud) when untextured] [index block at the END of the packet: lit+gouraud = (normal,vertex) x n
  interleaved; lit flat = normal, v0..vn-1; unlit = v0..vn-1; padded to 4 bytes].
  Packets of other codes (lines, sprites) are skipped and counted.

TRACK LAYOUT (entry 1 of a track DAT after the slot stream; layout from the game code, consumed exactly on all 48 DATs):
  stage A: {u32 size, u32 0, payload}* , size 0     per-model-type attribute records (not decoded)
  cstring objs_def, cstring tims_def ; s16 cam_a, cam_b ; u8 flag ; u16 nlayers
  LAYER: u16 id ; cstring name ; s16[4] pos ; s16[4] rot (4096 = turn) ; u16 rows, cols, cell_w, cell_h ;
         rows*cols * {u16 tile_id, s16 height} ; u16 a4,a6,a8,ac ; u8 b6 ; u16 b8 ;
         if a4 == 1: rows*cols * 8 bytes (two pattern indices, rotation index: collision/surface data, not drawn) ;
         u16 nprops ; nprops * 22 bytes {s16[4] rot, s16[4] pos, u16 type (= TMD slot), u8 a8, u8 a9, u16 a0} ;
         u16 nmarks ; nmarks * {u16 a, u16 b, s16 x, y, z, pad}
  then S4/S5/S6/S7 tables (surface/collision data, not parsed here).
  Surface = lattice of quads: rows*cols when the layer flag word a8 (4th u16 pair: a4,a6,a8,ac -> a[2]) is 0, (rows-1)*(cols-1) when a8 is 1
  [verified: RAM layer rectangles]; quad (r,c) uses tile_id of cell (r,c), corner heights from cells
  (r,c) (r,c+1) (r+1,c+1) (r+1,c); layer-local x = ROW*cell_w, y = COL*cell_h, z = height (negative = up)  [verified: props of BREAKY/LAB/POOL/GARDEN1 fit the lattice only this way; BREAKY1 wall layers run along x for 50 rows].
  tile_id = ordinal of the TIM in entry 0 (a 64x64 4-bit image with its own CLUT). Layers are drawn in file order,
  each transformed by its pos/rot (R = Rz*Ry*Rx). Props: TMD slot `type` rotated about Z by +rz (matrix Rz(rz) = [[c,-s],[s,c]], read back from the RAM instances) and moved to pos.
Texture pages: every (tsb, clut) pair used becomes one 256x256 PNG decoded from a VRAM image that holds the model's TIMs
  at their own x,y (vehicles: the car's own TIMs; tracks: the entry-0 TIMs in order). Dummy 4x1-word images are not loaded.
  Vehicles are exported once per paint variant (skin0..7 = the 8 palette-only TIMs written over the base CLUT at VRAM (0,0)).
  If a CLUT row a primitive names is still empty in VRAM, the nearest non-empty palette in the same column is used
  (report: 'fallback_clut'). Textured primitives get white vertex colour, untextured ones their packet colour.
OBJ: unrolled (one vertex per face corner) with "v x y z r g b" vertex colours. Quads are split into two triangles.
  Axes: the TMD stores X = width, Y = length (cars) and -Z = up (props stand along -Z). The OBJ is written Y-up,
  right-handed: (x, y, z)_tmd -> (x, -z, y). The previews use the raw TMD axes (top view = X/Y, rear = X/Z, side = Y/Z).
"""
import sys, os, struct, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mmv3_dat, mmv3_gfx

def parse_tmd(d):
    """-> dict(verts=[(x,y,z)], prims=[dict(obj, idx[3|4], quad, tex, uv, clut, tsb, cols)], skipped=int)"""
    if d[:4] != b'\x41\0\0\0': raise ValueError('not a TMD')
    nobj = struct.unpack_from('<I', d, 8)[0]; base = 12; verts = []; prims = []; skipped = 0
    for i in range(nobj):
        vt, nvt, nt, nn, pt, np_, sc = struct.unpack_from('<IIIIIIi', d, 12 + 28 * i)
        v0 = len(verts)
        verts += [struct.unpack_from('<hhh', d, vt + base + k * 8) for k in range(nvt)]
        p = pt + base
        for k in range(np_):
            olen, ilen, flag, mode = d[p], d[p + 1], d[p + 2], d[p + 3]; sz = ilen * 4; body = d[p + 4:p + 4 + sz]; p += 4 + sz
            if mode >> 5 != 1: skipped += 1; continue
            quad = bool(mode & 8); tex = bool(mode & 4); grad = bool(mode & 16); lit = not (flag & 1); n = 4 if quad else 3
            nu = 2 * n if (lit and grad) else (1 + n if lit else n)
            io = sz - ((nu * 2 + 3) // 4) * 4
            u = struct.unpack_from('<%dH' % nu, body, io)
            idx = u[1::2][:n] if (lit and grad) else (u[1:1 + n] if lit else u[:n])
            pr = dict(obj=i, abe=bool(mode & 2), idx=[v0 + x for x in idx], quad=quad, tex=tex, uv=None, clut=0, tsb=0, cols=None)
            off = 0
            if tex:
                pr['uv'] = [(body[4 * j], body[4 * j + 1]) for j in range(n)]
                pr['clut'] = struct.unpack_from('<H', body, 2)[0]; pr['tsb'] = struct.unpack_from('<H', body, 6)[0]; off = 4 * n
            rem = io - off
            if rem >= 4:
                cw = [tuple(body[off + 4 * j:off + 4 * j + 3]) for j in range(rem // 4)]
                pr['cols'] = cw
            prims.append(pr)
    return dict(verts=verts, prims=prims, skipped=skipped)

def make_vram(tims):
    vr = mmv3_gfx.Vram()
    for tb in tims:
        t = mmv3_gfx.parse_tim(tb)
        if not t: continue
        im = t['img']
        if im and im['w'] * im['h'] <= 4 and t['clut']: t = dict(t, img=None)   # dummy image of palette-only TIMs
        vr.load_tim(t)
    return vr

def fix_clut(vr, clut):
    """returns (clut, fallback?) - nearest non-empty 16/256 palette in the same column"""
    cx = (clut & 63) * 16; cy = clut >> 6
    if any(vr.v[cy * 1024 + cx + i] for i in range(16)): return clut, False
    for dy in range(1, 64):
        for y in (cy - dy, cy + dy):
            if 0 <= y < 512 and any(vr.v[y * 1024 + cx + i] for i in range(16)): return (y << 6) | (cx // 16), True
    return clut, False

def export_models(models, vr, out, name):
    """models: list of (label, tmd dict). writes name.obj, name.mtl, tex/*.png; returns stats"""
    os.makedirs(os.path.join(out, 'tex'), exist_ok=True)
    mats = {}; L = []; VT = []; F = []; nv = 0; nvt = 0; fb = 0; npr = 0; trans = set()
    out_l = []
    for label, m in models:
        out_l.append('g %s' % label); cur = None
        V = m['verts']
        for pr in m['prims']:
            npr += 1
            if pr['tex']:
                clut, f = fix_clut(vr, pr['clut']); fb += f
                key = (pr['tsb'] & 0x1ff, clut); mn = 'p%02x_c%04x' % key + ('_t%d' % ((pr['tsb'] >> 5) & 3) if pr['abe'] else '')
                if key + (pr['abe'],) not in mats: mats[key + (pr['abe'],)] = mn
            else: mn = 'vcol_t' if pr['abe'] else 'vcol'; trans.add(mn) if pr['abe'] else None
            if mn != cur: out_l.append('usemtl ' + mn); cur = mn
            n = len(pr['idx']); order = [0, 1, 2] if n == 3 else [0, 1, 2, 3]
            cols = pr['cols']
            def col(j):
                if pr['tex'] or not cols: return (255, 255, 255)
                return cols[j] if len(cols) == n else cols[0]
            tri = [[0, 1, 2]] if n == 3 else [[0, 1, 2], [2, 1, 3]]
            for t in tri:
                ids = []
                for j in t:
                    x, y, z = V[pr['idx'][j]]; r, g, b = col(j)
                    L.append('v %d %d %d %.3f %.3f %.3f' % (x, -z, y, r / 255, g / 255, b / 255)); nv += 1
                    if pr['tex']:
                        u, v = pr['uv'][j]; VT.append('vt %.5f %.5f' % ((u + .5) / 256, 1 - (v + .5) / 256)); nvt += 1
                    ids.append((nv, nvt if pr['tex'] else 0))
                out_l.append('f ' + ' '.join('%d/%s' % (a, b or '') if b else '%d' % a for a, b in ids))
    # vertices/vts must precede faces: write in two passes
    with open(os.path.join(out, name + '.obj'), 'w') as f:
        f.write('mtllib %s.mtl\n' % name); f.write('\n'.join(L) + '\n'); f.write('\n'.join(VT) + '\n'); f.write('\n'.join(out_l) + '\n')
    with open(os.path.join(out, name + '.mtl'), 'w') as f:
        f.write('newmtl vcol\nKd 1 1 1\n\n')
        if trans: f.write('newmtl vcol_t\nKd 1 1 1\nd 0.5\n# PS1 semi-transparent (ABE), blend mode set by the game\n\n')
        for (tsb, clut, abe), mn in mats.items():
            w, h, rgba = vr.page_image(tsb, clut)
            png_n = 'p%02x_c%04x' % (tsb, clut); mmv3_gfx.png(os.path.join(out, 'tex', png_n + '.png'), w, h, rgba)
            f.write('newmtl %s\nKd 1 1 1\nmap_Kd tex/%s.png\nmap_d tex/%s.png\n' % (mn, png_n, png_n))
            if abe: f.write('# PS1 semi-transparent primitive, abr=%d (0: 0.5B+0.5F, 1: B+F, 2: B-F, 3: B+0.25F)\n' % ((tsb >> 5) & 3))
            f.write('\n')
    return dict(prims=npr, pages=len(mats), fallback_clut=fb, skipped=sum(m['skipped'] for _, m in models))

# ---------------------------------------------------------------- software preview
def raster(tris, size, vr, pagecache, bg=(40, 40, 48, 255)):
    """tris: list of (depth, [(sx,sy)...3], [uv...]|None, tsb, clut, [(r,g,b)..3]) already projected"""
    buf = bytearray(bytes(bg) * (size * size))
    for depth, P, UV, tsb, clut, C in sorted(tris, key=lambda t: t[0]):
        (x0, y0), (x1, y1), (x2, y2) = P
        den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
        if abs(den) < 1e-9: continue
        tex = None
        if UV:
            k = (tsb & 0x1ff, clut)
            if k not in pagecache: pagecache[k] = vr.page_image(*k)[2]
            tex = pagecache[k]
        for py in range(max(0, int(min(y0, y1, y2))), min(size, int(max(y0, y1, y2)) + 2)):
            for px in range(max(0, int(min(x0, x1, x2))), min(size, int(max(x0, x1, x2)) + 2)):
                a = ((y1 - y2) * (px + .5 - x2) + (x2 - x1) * (py + .5 - y2)) / den
                b = ((y2 - y0) * (px + .5 - x2) + (x0 - x2) * (py + .5 - y2)) / den
                c = 1 - a - b
                if a < -.02 or b < -.02 or c < -.02: continue
                if tex:
                    u = int(a * UV[0][0] + b * UV[1][0] + c * UV[2][0]) & 255; v = int(a * UV[0][1] + b * UV[1][1] + c * UV[2][1]) & 255
                    o = (v * 256 + u) * 4
                    if tex[o + 3] == 0: continue
                    col = tex[o:o + 4]
                else: col = bytes((int(sum(C[i][0] * w for i, w in enumerate((a, b, c)))), int(sum(C[i][1] * w for i, w in enumerate((a, b, c)))), int(sum(C[i][2] * w for i, w in enumerate((a, b, c)))), 255))
                o = (py * size + px) * 4; buf[o:o + 4] = col
    return buf

def project(models, axes, size, margin=8, offset=(0, 0), box=None):
    """axes = (sx, sy, sd): picks coordinates for screen x, screen y (sign in tuple as +-1+index), depth"""
    pts = [v for _, m in models for v in m['verts']]
    def g(v, a): return v[abs(a) - 1] * (1 if a > 0 else -1)
    xs = [g(v, axes[0]) for v in pts]; ys = [g(v, axes[1]) for v in pts]
    mn_x, mx_x, mn_y, mx_y = min(xs), max(xs), min(ys), max(ys)
    s = (size - 2 * margin) / max(mx_x - mn_x, mx_y - mn_y, 1)
    return lambda v: ((g(v, axes[0]) - mn_x) * s + margin, (g(v, axes[1]) - mn_y) * s + margin, g(v, axes[2]))

def tris_of(models, proj):
    out = []
    for _, m in models:
        V = m['verts']
        for pr in m['prims']:
            n = len(pr['idx']); tri = [[0, 1, 2]] if n == 3 else [[0, 1, 2], [2, 1, 3]]
            for t in tri:
                pp = [proj(V[pr['idx'][j]]) for j in t]
                cols = pr['cols']; C = [(255, 255, 255)] * 3
                if not pr['tex'] and cols: C = [cols[j] if len(cols) == n else cols[0] for j in t]
                clut = fix_clut(m['_vr'], pr['clut'])[0] if pr['tex'] else 0
                out.append((sum(p[2] for p in pp) / 3, [(p[0], p[1]) for p in pp], [pr['uv'][j] for j in t] if pr['tex'] else None, pr['tsb'], clut, C))
    return out

def variant_palettes(v):
    """the 8 palette-only TIMs (paint variants, VRAM x384 y128-135) -> list of 16-colour palettes in file order"""
    out = []
    for tb in v['tims']:
        t = mmv3_gfx.parse_tim(tb)
        if t and t['clut'] and t['img'] and t['img']['w'] * t['img']['h'] <= 4: out.append(mmv3_gfx.palettes(t)[0])
    return out

def apply_variant(vr, ms, pal):
    """write the paint variant `pal` over the base palette at VRAM (0,0) (verified visually: the 8 variants recolour the car) and into every 16-colour CLUT row the models name but VRAM leaves empty"""
    rows = set()
    for _, m in ms:
        for pr in m['prims']:
            if pr['tex'] and ((pr['tsb'] >> 7) & 3) == 0:
                cx = (pr['clut'] & 63) * 16; cy = pr['clut'] >> 6
                if not any(vr.v[cy * 1024 + cx + i] for i in range(16)): rows.add((cx, cy))
    rows.add((0, 0))                                         # the paint variant replaces the base palette at VRAM (0,0)
    for cx, cy in rows: vr.v[cy * 1024 + cx:cy * 1024 + cx + 16] = list(pal)

def load_vehicle(mmv3, i, variant=None):
    p = os.path.join(mmv3, 'MICRO', 'VEHICLES.DAT'); v = mmv3_dat.vehicle(p, i); vr = make_vram(v['tims'])
    ms = []
    for k, t in enumerate(v['tmds']):
        m = parse_tmd(t); m['_vr'] = vr; ms.append(('part%d' % k, m))
    pals = variant_palettes(v)
    if variant is not None and variant < len(pals): apply_variant(vr, ms, pals[variant])
    return ms, vr

def load_track(mmv3, theme, f):
    p = os.path.join(mmv3, 'MICRO', theme, f + '.DAT'); ts = mmv3_dat.track_streams(p)
    vr = make_vram([tb for _, tb in ts['gfx']]); ms = []
    for k, t in enumerate(ts['slots']):
        if t is None: continue
        m = parse_tmd(t); m['_vr'] = vr; ms.append(('slot%03d' % k, m))
    return ms, vr


# ---------------------------------------------------------------- track trailer + scene
def parse_trailer(e1):
    """Entry-1 trailer of a track DAT (after the TMD slot stream) -> dict. Layout (verified: consumes all 48 DATs; see Track layout at the top)."""
    u = lambda q: struct.unpack_from('<I', e1, q)[0]
    p = 0
    for _ in range(2):                       # slot stream, then stage-A records, each ended by a size-0 word
        while True:
            sz = u(p)
            if sz == 0: p += 4; break
            p += 8 + sz
    def cs():
        nonlocal p
        q = e1.index(b'\0', p); r = e1[p:q].decode('latin1'); p = q + 1; return r
    def rd(f):
        nonlocal p
        v = struct.unpack_from(f, e1, p); p += struct.calcsize(f); return v
    R = dict(defs=(cs(), cs()), cam=rd('<hh'), flag=rd('<B')[0]); n = rd('<H')[0]; R['layers'] = []
    for i in range(n):
        L = dict(id=rd('<H')[0], name=cs(), pos=rd('<4h')[:3], rot=rd('<4h')[:3])
        rows, cols, cw, ch = rd('<4H'); L.update(rows=rows, cols=cols, cell_w=cw, cell_h=ch)
        L['cells'] = [rd('<Hh') for _ in range(rows * cols)]          # (tile_id, height)
        a = rd('<4H'); L['a'] = a; L['b6'] = rd('<B')[0]; L['b8'] = rd('<H')[0]
        L['extra'] = []
        if a[0] == 1: L['extra'] = [e1[p + 8 * k:p + 8 * k + 8] for k in range(rows * cols)]; p += 8 * rows * cols
        L['props'] = []
        for k in range(rd('<H')[0]):
            rot = rd('<4h')[:3]; pos = rd('<4h')[:3]; t, a8, a9, a0 = rd('<HBBH'); L['props'].append(dict(rot=rot, pos=pos, type=t, a8=a8, a9=a9, a0=a0))
        L['marks'] = [rd('<HH4h') for _ in range(rd('<H')[0])]
        R['layers'].append(L)
    R['rest_offset'] = p
    return R

import math
def rot_matrix(rx, ry, rz):
    """PS1 RotMatrix order: R = Rz * Ry * Rx, angles in 1/4096 turn"""
    a, b, c = [v * 2 * math.pi / 4096 for v in (rx, ry, rz)]
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    Rx = ((1, 0, 0), (0, ca, -sa), (0, sa, ca)); Ry = ((cb, 0, sb), (0, 1, 0), (-sb, 0, cb)); Rz = ((cc, -sc, 0), (sc, cc, 0), (0, 0, 1))
    mul = lambda A, B: tuple(tuple(sum(A[i][k] * B[k][j] for k in range(3)) for j in range(3)) for i in range(3))
    return mul(Rz, mul(Ry, Rx))

def apply(M, v, t=(0, 0, 0)):
    return tuple(M[i][0] * v[0] + M[i][1] * v[1] + M[i][2] * v[2] + t[i] for i in range(3))

OPT = dict(swap=True, flipu=False, flipv=False, tilerot=0, propsign=1)

def tile_images(ts):
    """tile_id (= TIM ordinal in entry 0) -> (64, 64, rgba) rendered with the TIM's own CLUT"""
    out = {}
    for i, (sec, tb) in enumerate(ts['gfx']):
        t = mmv3_gfx.parse_tim(tb)
        if not t or not t['img']: continue
        pals = mmv3_gfx.palettes(t)
        r = mmv3_gfx.render(t, pals[0] if pals else [v * 0x421 for v in range(256)])
        if r: out[i] = r
    return out

def scene_tris(track, models_by_slot, vr, opt=OPT):
    """-> (tris, tiles). tris: dicts {group, depth, P[3](x,y,z world), uv, tex, col}. tex = ('tile', id) | ('page', tsb, clut) | None.
    Layer cells become two triangles per quad; props are the slot TMDs rotated about Z by propsign*rz and moved to pos."""
    tris = []; tiles = set()
    for li, L in enumerate(track['layers']):
        M = rot_matrix(*L['rot']); rows, cols = L['rows'], L['cols']
        def pt(r, c):
            tid, h = L['cells'][min(r, rows - 1) * cols + min(c, cols - 1)]   # heights clamp at the lattice edge
            a, b = (c * L['cell_w'], r * L['cell_h'])
            if opt['swap']: a, b = (r * L['cell_w'], c * L['cell_h'])
            return apply(M, (a, b, h), L['pos'])
        zs = [pt(r, c)[2] for r in range(0, rows, max(1, rows // 4)) for c in range(0, cols, max(1, cols // 4))]
        grp = -sum(zs) / len(zs) + li * 1e-3          # painter's order for a top view: lower sheets (larger z) first
        k = 1 if L['a'][2] == 1 else 0       # a8 == 1: cells are lattice points ((rows-1)x(cols-1) quads); a8 == 0: every cell is a quad
        for r in range(rows - k):
            for c in range(cols - k):
                tid = L['cells'][r * cols + c][0]; tiles.add(tid)
                P = [pt(r, c), pt(r, c + 1), pt(r + 1, c + 1), pt(r + 1, c)]
                uv = [(0, 0), (0, 63), (63, 63), (63, 0)]   # u runs along x (= row index), v along y (= col index); verified on the 2x2 milk-puddle decal
                uv = uv[opt['tilerot']:] + uv[:opt['tilerot']]
                if opt['flipu']: uv = [(63 - u, v) for u, v in uv]
                if opt['flipv']: uv = [(u, 63 - v) for u, v in uv]
                for t in ((0, 1, 2), (0, 2, 3)):
                    tris.append(dict(layer=li, group=grp, depth=0, P=[P[i] for i in t], uv=[uv[i] for i in t], tex=('tile', tid), col=None))
        for pr in L['props']:
            m = models_by_slot.get(pr['type'])
            if not m: continue
            Mr = rot_matrix(0, 0, pr['rot'][2] * opt['propsign'])
            V = [apply(Mr, v, pr['pos']) for v in m['verts']]
            for q in m['prims']:
                n = len(q['idx']); tl = [(0, 1, 2)] if n == 3 else [(0, 1, 2), (2, 1, 3)]
                for t in tl:
                    P = [V[q['idx'][j]] for j in t]
                    cols_ = None
                    if not q['tex'] and q['cols']: cols_ = [q['cols'][j] if len(q['cols']) == n else q['cols'][0] for j in t]
                    tris.append(dict(abe=q['abe'], group=1e9, depth=-sum(p[2] for p in P) / 3, P=P, uv=[q['uv'][j] for j in t] if q['tex'] else None,
                                     tex=('page', q['tsb'] & 0x1ff, fix_clut(vr, q['clut'])[0]) if q['tex'] else None, col=cols_))
    return tris, tiles

def render_top(tris, tiles, vr, size=1100):
    """orthographic top view (screen x = world x, screen y = world y), painter's order; returns RGBA bytes"""
    base = [t for t in tris if t.get('layer') == 0]   # frame = the first layer of the file (the track surface)
    xs = [p[0] for t in base for p in t['P']]; ys = [p[1] for t in base for p in t['P']]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys); s = (size - 16) / max(x1 - x0, y1 - y0, 1)
    buf = bytearray(bytes((40, 40, 48, 255)) * (size * size)); cache = {}
    for t in sorted(tris, key=lambda t: (t['group'], t['depth'])):
        (ax, ay), (bx, by), (cx, cy) = [((p[0] - x0) * s + 8, (p[1] - y0) * s + 8) for p in t['P']]
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-9: continue
        tx = None
        if t['tex']:
            k = t['tex']
            if k not in cache:
                cache[k] = tiles.get(k[1]) if k[0] == 'tile' else vr.page_image(k[1], k[2])
            tx = cache[k]
            if tx is None: continue
        uv = t['uv']
        for py in range(max(0, int(min(ay, by, cy))), min(size, int(max(ay, by, cy)) + 2)):
            for px in range(max(0, int(min(ax, bx, cx))), min(size, int(max(ax, bx, cx)) + 2)):
                a = ((by - cy) * (px + .5 - cx) + (cx - bx) * (py + .5 - cy)) / den
                b = ((cy - ay) * (px + .5 - cx) + (ax - cx) * (py + .5 - cy)) / den; c = 1 - a - b
                if a < -.02 or b < -.02 or c < -.02: continue
                if tx:
                    w, h, data = tx
                    u = int(a * uv[0][0] + b * uv[1][0] + c * uv[2][0]); v = int(a * uv[0][1] + b * uv[1][1] + c * uv[2][1])
                    u = min(max(u, 0), 63) if t['tex'][0] == 'tile' else u & 255; v = min(max(v, 0), 63) if t['tex'][0] == 'tile' else v & 255
                    u = u * w // (64 if t['tex'][0] == 'tile' else 256); v = v * h // (64 if t['tex'][0] == 'tile' else 256)
                    o = (v * w + u) * 4
                    if data[o + 3] == 0: continue
                    col = data[o:o + 4]
                else:
                    C = t['col'] or [(200, 200, 200)] * 3
                    col = bytes((int(a * C[0][0] + b * C[1][0] + c * C[2][0]), int(a * C[0][1] + b * C[1][1] + c * C[2][1]), int(a * C[0][2] + b * C[1][2] + c * C[2][2]), 255))
                o = (py * size + px) * 4
                if t.get('abe'): col = bytes((buf[o + j] + col[j]) // 2 for j in range(3)) + b'\xff'
                buf[o:o + 4] = col
    return bytes(buf)

def load_scene(mmv3, theme, f):
    p = os.path.join(mmv3, 'MICRO', theme, f + '.DAT'); ts = mmv3_dat.track_streams(p)
    tr = parse_trailer(mmv3_dat.entries(p)[1]); vr = make_vram([tb for _, tb in ts['gfx']])
    models = {k: parse_tmd(t) for k, t in enumerate(ts['slots']) if t}
    return ts, tr, models, vr, tile_images(ts)

def export_scene(mmv3, theme, f, out, opt=OPT):
    ts, tr, models, vr, tiles = load_scene(mmv3, theme, f)
    tris, used = scene_tris(tr, models, vr, opt)
    d = os.path.join(out, 'tracks', f); os.makedirs(os.path.join(d, 'tex'), exist_ok=True)
    ids = sorted(i for i in used if i in tiles); pos = {t: k for k, t in enumerate(ids)}; AW = 16; AH = (len(ids) + AW - 1) // AW or 1
    atlas = bytearray(AW * 64 * AH * 64 * 4)
    for t, k in pos.items():
        w, h, data = tiles[t]
        for y in range(64):
            for x in range(64):
                o = (y * h // 64 * w + x * w // 64) * 4; q = (((k // AW) * 64 + y) * AW * 64 + (k % AW) * 64 + x) * 4; atlas[q:q + 4] = data[o:o + 4]
    mmv3_gfx.png(os.path.join(d, 'tex', 'tiles_atlas.png'), AW * 64, AH * 64, bytes(atlas))
    V = []; VT = []; F = []; pages = set(); cur = None; trans = set()
    for t in sorted(tris, key=lambda t: t['group']):
        tx = t['tex']
        if tx and tx[0] == 'tile':
            if tx[1] not in pos: continue
            mat = 'tiles'; k = pos[tx[1]]; ox = (k % AW) * 64; oy = (k // AW) * 64
            uvs = [((ox + u + .5) / (AW * 64), 1 - (oy + v + .5) / (AH * 64)) for u, v in t['uv']]
        elif tx:
            mat = 'p%02x_c%04x' % (tx[1], tx[2]) + ('_t%d' % ((tx[1] >> 5) & 3) if t.get('abe') else ''); pages.add((tx[1], tx[2], bool(t.get('abe')))); uvs = [((u + .5) / 256, 1 - (v + .5) / 256) for u, v in t['uv']]
        else: mat = 'vcol_t' if t.get('abe') else 'vcol'; uvs = None; trans.add(mat) if t.get('abe') else None
        if mat != cur: F.append('usemtl ' + mat); cur = mat
        ids3 = []
        for j, (x, y, z) in enumerate(t['P']):
            r, g, b = (t['col'][j] if t['col'] else (255, 255, 255))
            V.append('v %.1f %.1f %.1f %.3f %.3f %.3f' % (x, -z, y, r / 255, g / 255, b / 255))
            if uvs: VT.append('vt %.5f %.5f' % uvs[j])
            ids3.append('%d/%d' % (len(V), len(VT)) if uvs else '%d' % len(V))
        F.append('f ' + ' '.join(ids3))
    with open(os.path.join(d, 'scene.obj'), 'w') as fo:
        fo.write('mtllib scene.mtl\n' + '\n'.join(V) + '\n' + '\n'.join(VT) + '\n' + '\n'.join(F) + '\n')
    with open(os.path.join(d, 'scene.mtl'), 'w') as fm:
        fm.write('newmtl vcol\nKd 1 1 1\n\nnewmtl tiles\nKd 1 1 1\nmap_Kd tex/tiles_atlas.png\nmap_d tex/tiles_atlas.png\n\n')
        if trans: fm.write('newmtl vcol_t\nKd 1 1 1\nd 0.5\n# PS1 semi-transparent (ABE)\n\n')
        for tsb, clut, abe in sorted(pages):
            png_n = 'p%02x_c%04x' % (tsb, clut); mn = png_n + ('_t%d' % ((tsb >> 5) & 3) if abe else '')
            w, h, rgba = vr.page_image(tsb, clut); mmv3_gfx.png(os.path.join(d, 'tex', png_n + '.png'), w, h, rgba)
            fm.write('newmtl %s\nKd 1 1 1\nmap_Kd tex/%s.png\nmap_d tex/%s.png\n' % (mn, png_n, png_n))
            if abe: fm.write('# PS1 semi-transparent primitive, abr=%d (0: 0.5B+0.5F, 1: B+F, 2: B-F, 3: B+0.25F)\n' % ((tsb >> 5) & 3))
            fm.write('\n')
    return dict(layers=len(tr['layers']), tiles=len(ids), tris=len(tris), props=sum(len(L['props']) for L in tr['layers']))

def main():
    a = sys.argv[1:]
    if len(a) < 3: sys.exit(__doc__)
    o = a[a.index('--out') + 1]; only = a[a.index('--only') + 1] if '--only' in a else None
    if a[0] == 'export' and a[1] == 'vehicles':
        mm = a[2]; rep = {}
        for i in range(32):
            if only is not None and int(only) != i: continue
            for k in range(8):
                ms, vr = load_vehicle(mm, i, k); d = os.path.join(o, 'vehicles', 'veh%02d' % i, 'skin%d' % k)
                os.makedirs(d, exist_ok=True); rep['veh%02d_skin%d' % (i, k)] = export_models(ms, vr, d, 'veh%02d_skin%d' % (i, k))
            print(i, rep['veh%02d_skin0' % i])
        json.dump(rep, open(os.path.join(o, 'vehicles', 'report.json'), 'w'), indent=1)
    elif a[0] == 'export' and a[1] == 'tracks':
        mm = a[2]; rep = {}; micro = os.path.join(mm, 'MICRO')
        for theme in sorted(os.listdir(micro)):
            if not os.path.isdir(os.path.join(micro, theme)): continue
            for f in sorted(x[:-4] for x in os.listdir(os.path.join(micro, theme)) if x.endswith('.DAT')):
                if only and only != f: continue
                ms, vr = load_track(mm, theme, f); d = os.path.join(o, 'tracks', f)
                os.makedirs(d, exist_ok=True); rep[f] = export_models(ms, vr, d, f); print(f, rep[f])
        json.dump(rep, open(os.path.join(o, 'tracks', 'report.json'), 'w'), indent=1)
    elif a[0] == 'preview' and a[1] == 'vehicle':
        ms, vr = load_vehicle(a[2], int(a[3]), int(a[a.index('--skin') + 1]) if '--skin' in a else 0); S = 360; cache = {}
        views = [(1, 2, -3), (1, 3, 2), (2, 3, 1)]   # x/y, x/z, y/z (placeholder axes; see inventory.md)
        W = S * 3; img = bytearray(bytes((40, 40, 48, 255)) * (W * S))
        for vi, ax in enumerate(views):
            proj = project(ms, ax, S); buf = raster(tris_of(ms, proj), S, vr, cache)
            for y in range(S): img[(y * W + vi * S) * 4:(y * W + vi * S + S) * 4] = buf[y * S * 4:(y + 1) * S * 4]
        mmv3_gfx.png(o, W, S, bytes(img))
    elif a[0] == 'preview' and a[1] == 'track':
        theme, f = a[3].split('/'); ms, vr = load_track(a[2], theme, f); cols = 6; S = 200; cache = {}
        rows = (len(ms) + cols - 1) // cols; W = cols * S; H = rows * S; img = bytearray(bytes((40, 40, 48, 255)) * (W * H))
        for k, one in enumerate(ms):
            proj = project([one], (1, -3, 2), S); buf = raster(tris_of([one], proj), S, vr, cache)
            ox = (k % cols) * S; oy = (k // cols) * S
            for y in range(S): img[((oy + y) * W + ox) * 4:((oy + y) * W + ox + S) * 4] = buf[y * S * 4:(y + 1) * S * 4]
        mmv3_gfx.png(o, W, H, bytes(img))
    elif a[0] == 'preview' and a[1] == 'scene':
        theme, f = a[3].split('/'); opt = dict(OPT)
        for k in ('flipu', 'flipv'): opt[k] = ('--' + k) in a
        if '--noswap' in a: opt['swap'] = False
        if '--tilerot' in a: opt['tilerot'] = int(a[a.index('--tilerot') + 1])
        if '--propsign' in a: opt['propsign'] = int(a[a.index('--propsign') + 1])
        ts, tr, models, vr, tiles = load_scene(a[2], theme, f); tris, _ = scene_tris(tr, models, vr, opt)
        S = int(a[a.index('--size') + 1]) if '--size' in a else 1100
        mmv3_gfx.png(o, S, S, render_top(tris, tiles, vr, S))
    elif a[0] == 'export' and a[1] == 'scenes':
        rep = {}; micro = os.path.join(a[2], 'MICRO')
        for theme in sorted(os.listdir(micro)):
            if os.path.isdir(os.path.join(micro, theme)):
                for f in sorted(x[:-4] for x in os.listdir(os.path.join(micro, theme)) if x.endswith('.DAT')):
                    if only and only != f: continue
                    rep[f] = export_scene(a[2], theme, f, o); print(f, rep[f])
    elif a[0] == 'modes':
        import collections
        h = collections.Counter(); micro = os.path.join(a[1], 'MICRO')
        def walk(tmd, src):
            nobj = struct.unpack_from('<I', tmd, 8)[0]
            for i in range(nobj):
                vt, nvt, nt, nn, pt, np_, sc = struct.unpack_from('<IIIIIIi', tmd, 12 + 28 * i); p = pt + 12
                for k in range(np_):
                    olen, ilen, flag, mode = tmd[p:p + 4]; h[(src, '0x%02x' % mode, 'flag=0x%02x' % flag, 'ilen=%d' % ilen)] += 1; p += 4 + ilen * 4
        for i in range(32):
            for t in mmv3_dat.vehicle(os.path.join(micro, 'VEHICLES.DAT'), i)['tmds']: walk(t, 'vehicle')
        for theme in sorted(os.listdir(micro)):
            if os.path.isdir(os.path.join(micro, theme)):
                for f in sorted(os.listdir(os.path.join(micro, theme))):
                    if f.endswith('.DAT'):
                        for t in mmv3_dat.track_streams(os.path.join(micro, theme, f))['tmds']: walk(t, 'track')
        for k, n in sorted(h.items()): print(n, *k)
    else: sys.exit(__doc__)
main()
