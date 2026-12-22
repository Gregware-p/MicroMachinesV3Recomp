#!/usr/bin/env python3
"""mmv3_ramcheck.py - compare a RAM dump of a running MMV3 race with what mmv3_model.py computes from the track DAT.
Python 3, standard library only. Input: a 2 MB main-RAM dump (raw bytes from 0x80000000) made by the user.

  mmv3_ramcheck.py DUMP.bin [--mmv3 DIR] [--dat THEME/NAME] [--json OUT]

RAM layout (verified on a BREAKY1 race, ENG build):
  gptr   *(u32*)0x800BA404 = G ;  world = *(u32*)0x800BAAEC
  LAYER struct (0xC4 bytes, allocated with a 12-byte pool header, so consecutive layers are 0xD0 apart):
    +0x00 s16 x,y,z,0 position      +0x08 s16 rx,ry,rz,0 rotation (4096 = turn)
    +0x20 four lattice corner points (s16 x,y; 8 bytes apart): the layer's local rectangle. x spans ROWS, y spans COLS:
          rows*cell_w-1 by cols*cell_h-1 when the layer's third flag word a8 == 0 (every cell is a quad), (rows-1)*cell_w-1 by (cols-1)*cell_h-1 when a8 == 1 (cells are lattice points)
    +0x38 3x3 s16 matrix = Rz*Ry*Rx of the rotation (4096 = 1.0), +0x58 its transpose, +0x6C s16 x,y,z = position
    +0x78 u32 rows  +0x7C u32 cols  +0x80 u32 cell_w  +0x84 u32 cell_h   +0x98 u32 pointer to the cells
    +0xBC u16 layer id (201...)
  CELL (20 bytes): +0 u16 tile_id, +2 s16 height, rest runtime.
  PROP instance: +0 s16 x,y,z (layer-local), +8 u32 type (= TMD slot), +0x1C pointer to the layer struct it belongs to; rz at -4.
The tool finds layers by their signature, finds the props through the +0x1C layer pointer, prints JSON and diffs
layers (name order, pos, rot, rows, cols, sizes, ids, matrix, every cell's tile id and height) and props
(position, type) against the DAT.
"""
import sys, os, struct, json, glob
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mmv3_dat

def load_model():
    src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mmv3_model.py')).read().replace('\nmain()\n', '\n')
    ns = {'__name__': 'mmv3_model_lib', '__file__': os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mmv3_model.py')}
    exec(compile(src, 'mmv3_model.py', 'exec'), ns); return ns

def ram_u32(b, a): return struct.unpack_from('<I', b, a & 0x1FFFFF)[0]
def in_ram(a): return 0x80000000 <= a < 0x80200000

def find_layers(b):
    out = []
    for o in range(0x10000, len(b) - 0xC4, 4):
        rows, cols, cw, ch = struct.unpack_from('<4I', b, o + 0x78)
        if not (1 <= rows <= 300 and 1 <= cols <= 300 and 16 <= cw <= 4096 and 16 <= ch <= 4096): continue
        cp = struct.unpack_from('<I', b, o + 0x98)[0]; lid = struct.unpack_from('<H', b, o + 0xBC)[0]
        if not in_ram(cp) or not (150 <= lid <= 400): continue
        x1, y1 = struct.unpack_from('<2h', b, o + 0x20); x2, y2 = struct.unpack_from('<2h', b, o + 0x28)
        if x1 not in (rows * cw - 1, (rows - 1) * cw - 1) or y2 not in (cols * ch - 1, (cols - 1) * ch - 1): continue
        pos = struct.unpack_from('<3h', b, o); rot = struct.unpack_from('<3h', b, o + 8)
        M = struct.unpack_from('<9h', b, o + 0x38)
        cells = [struct.unpack_from('<Hh', b, (cp & 0x1FFFFF) + 20 * i) for i in range(rows * cols)]
        out.append(dict(addr=0x80000000 + o, id=lid, pos=pos, rot=rot, rows=rows, cols=cols, cell_w=cw, cell_h=ch, matrix=M, cells=cells,
                        extent=(x1, y2), cells_ptr=cp))
    out.sort(key=lambda L: L['id']); return out

def find_props(b, layers):
    addrs = {L['addr']: i for i, L in enumerate(layers)}; props = []
    for o in range(0x10000, len(b) - 0x20, 4):
        lp = struct.unpack_from('<I', b, o + 0x1C)[0]
        if lp in addrs:
            typ = struct.unpack_from('<I', b, o + 8)[0]
            if typ < 100:
                pos = struct.unpack_from('<3h', b, o); rz = struct.unpack_from('<h', b, o - 4)[0]
                props.append(dict(addr=0x80000000 + o, layer=addrs[lp], pos=pos, type=typ, rz=rz))
    return props

def identify(ns, mmv3, layers):
    best = None
    for f in sorted(glob.glob(os.path.join(mmv3, 'MICRO', '*', '*[0-9].DAT'))):
        try: tr = ns['parse_trailer'](mmv3_dat.entries(f)[1])
        except Exception: continue
        L = tr['layers']
        if not L or not layers: continue
        score = sum(1 for a, c in zip(L, layers) if (a['rows'], a['cols'], a['cell_w'], a['cell_h'], a['pos']) == (c['rows'], c['cols'], c['cell_w'], c['cell_h'], tuple(c['pos'])))
        score += sum(1 for a, c in zip(L, layers) if [t for t, h in a['cells']] == [t for t, h in c['cells']])
        if best is None or score > best[0]: best = (score, f, tr)
    return best

def main():
    a = sys.argv[1:]
    if not a: sys.exit(__doc__)
    b = open(a[0], 'rb').read(); mm = a[a.index('--mmv3') + 1] if '--mmv3' in a else 'disc/MMV3'
    ns = load_model(); layers = find_layers(b); props = find_props(b, layers)
    rep = dict(G=hex(ram_u32(b, 0x800BA404)), world=hex(ram_u32(b, 0x800BAAEC)), layers=len(layers), props=len(props))
    if '--dat' in a:
        th, nm = a[a.index('--dat') + 1].split('/'); f = os.path.join(mm, 'MICRO', th, nm + '.DAT'); tr = ns['parse_trailer'](mmv3_dat.entries(f)[1]); score = None
    else:
        score, f, tr = identify(ns, mm, layers)
    rep['dat'] = os.path.relpath(f); rep['id_score'] = score; diffs = []
    for i, (L, R) in enumerate(zip(tr['layers'], layers)):
        d = {}
        for k in ('rows', 'cols', 'cell_w', 'cell_h'):
            if L[k] != R[k]: d[k] = (L[k], R[k])
        if tuple(L['pos']) != tuple(R['pos']): d['pos'] = (L['pos'], R['pos'])
        if tuple(L['rot']) != tuple(R['rot']): d['rot'] = (L['rot'], R['rot'])
        if L['id'] != R['id']: d['id'] = (L['id'], R['id'])
        Mm = ns['rot_matrix'](*L['rot']); mine = [round(Mm[r][c] * 4096) for r in range(3) for c in range(3)]
        if max(abs(x - y) for x, y in zip(mine, R['matrix'])) > 8: d['matrix'] = (mine, R['matrix'])
        n = sum(1 for x, y in zip(L['cells'], R['cells']) if tuple(x) != tuple(y))
        if n: d['cells_differ'] = n
        k = 1 if L['a'][2] == 1 else 0
        ext = ((L['rows'] - k) * L['cell_w'] - 1, (L['cols'] - k) * L['cell_h'] - 1)
        if ext != R['extent']: d['extent'] = (ext, R['extent'])
        if d: diffs.append((i, L['name'], d))
    rep['layer_diffs'] = diffs
    dat_props = [(i, tuple(p['pos']), p['type'], p['rot'][2]) for i, L in enumerate(tr['layers']) for p in L['props']]
    ram_props = sorted((p['layer'], tuple(p['pos']), p['type'], p['rz']) for p in props)
    missing = [p for p in dat_props if p not in ram_props]
    rep['props_dat'] = len(dat_props); rep['props_ram'] = len(ram_props); rep['props_in_dat_not_in_ram'] = missing
    rep['props_in_ram_not_in_dat'] = [p for p in ram_props if p not in dat_props]
    out = dict(report=rep, ram_layers=[{k: v for k, v in L.items() if k != 'cells'} for L in layers], ram_props=props)
    if '--json' in a: json.dump(out, open(a[a.index('--json') + 1], 'w'), indent=1, default=list)
    print(json.dumps(rep, indent=1, default=list))
main()
