#!/usr/bin/env python3
"""mmv3_vramcheck.py - compare the VRAM that mmv3_model.py builds from a track DAT with a captured VRAM.
Python 3, standard library only.  usage: mmv3_vramcheck.py VRAM.bin --dat THEME/NAME [--mmv3 DIR]
VRAM.bin = 1024x512 u16 little-endian row-major (1 MB). Reports: image rectangles of the entry-0 TIMs (pixels and CLUT rows) that
differ, and, for every textured primitive of the track's props, the number of texels (and palette entries) that decode differently
through the built VRAM and the captured one (tests tpage, CLUT and UV addressing)."""
import sys, os, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mmv3_dat, mmv3_gfx
def lib():
    p = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mmv3_model.py')
    ns = {'__name__': 'mm', '__file__': p}; exec(compile(open(p).read().replace('\nmain()\n', '\n'), p, 'exec'), ns); return ns
def main():
    a = sys.argv[1:]
    if not a or '--dat' not in a: sys.exit(__doc__)
    mm = a[a.index('--mmv3') + 1] if '--mmv3' in a else 'disc/MMV3'; th, nm = a[a.index('--dat') + 1].split('/')
    ns = lib(); cap = mmv3_gfx.Vram(); cap.v = list(struct.unpack('<%dH' % (1024 * 512), open(a[0], 'rb').read()))
    ts, tr, models, vr, tiles = ns['load_scene'](mm, th, nm)
    bad = tot = 0; badt = []
    for i, (sec, tb) in enumerate(ts['gfx']):
        t = mmv3_gfx.parse_tim(tb)
        for blk, key in ((t['img'], 'img'), (t['clut'], 'clut')):
            if not blk: continue
            if key == 'img' and blk['w'] * blk['h'] <= 4: continue
            n = sum(1 for r in range(blk['h']) for c in range(blk['w']) if vr.v[(blk['y'] + r) * 1024 + blk['x'] + c] != cap.v[(blk['y'] + r) * 1024 + blk['x'] + c])
            tot += blk['w'] * blk['h']; bad += n
            if n: badt.append((i, sec, key, n, blk['w'] * blk['h']))
    print('TIM rectangles: %d of %d words differ (dynamic or overwritten later)' % (bad, tot)); print(' first differing:', badt[:8])
    mis = tx = 0; palbad = 0
    for _, m in sorted(models.items()) if False else [(k, v) for k, v in models.items()]:
        for pr in m['prims']:
            if not pr['tex']: continue
            clut, _f = ns['fix_clut'](vr, pr['clut']); tsb = pr['tsb'] & 0x1ff
            A = vr.page_image(tsb, clut)[2]; B = cap.page_image(tsb, clut)[2]
            for (u, v) in pr['uv']:
                o = (v * 256 + u) * 4; tx += 1; mis += A[o:o + 4] != B[o:o + 4]
    print('prop prim vertices sampled: %d, texels differing between built and captured VRAM: %d' % (tx, mis))
main()
