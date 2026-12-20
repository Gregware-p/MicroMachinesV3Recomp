#!/usr/bin/env python3
"""mmv3_dat.py - Micro Machines V3 (PS1, PAL) data containers. Python 3, standard library only.
Reads files from the user's own disc; contains no game data.

  info   <dat...>                   entries (size, start sector, payload kind)
  unpack <dat> --out DIR            NN.bin per entry + dat.json (table, file size)
  repack DIR --out FILE             rebuild; byte-identical when nothing changed
  check  <dat...>                   unpack + repack in memory and compare

LAYOUT 1 - sector table DAT (MICRO/*.DAT, MICRO/<THEME>/<THEME>n.DAT)  [verified on all 52 files]
  sector = 2048 bytes. Sector 0: table of {u32 size_bytes, u32 start_sector}, ended by {0,0}, rest zero.
  Entry i = bytes [start*2048, start*2048+size). start[0]=1; start[i+1]=start[i]+ceil(size[i]/2048);
  The padding up to the next sector is NOT always zero (leftover build data), so unpack keeps it in
  NN.pad files (only when non-zero) and tail.pad; the file may carry extra sectors at the end
  (VEHICLES.DAT: 2 zero sectors).

LAYOUT 2 - chunk list (entries of VEHICLES.DAT, PRERACE.DAT, PRESENT.DAT, RESULTS.DAT)  [verified]
  repeat { u32 len; len bytes } until the entry ends exactly. Chunk magic: 10000000 = TIM,
  41000000 = TMD, 'pBAV' = VAB header, other = raw (VAB body).
  VEHICLES entry = 11 TIM (texture, texture, texture, 8 CLUT-only palettes), 2 TMD (small part, body),
  VAB, VB, VAB, VB.

LAYOUT 3 - record stream (track DAT entry 0 and entry 1)  [verified on 48 track DATs]
  repeat { u32 len; u32 type; payload[len] }.
  entry 0 (graphics): type 1 = section name tag ("#tiles", "#font", ... NUL padded, junk after NUL),
          type 0 = TIM belonging to the last tag. Ends exactly at the entry end.
  entry 1 (geometry): type 0 = TMD, type 0xFFFFFFFF = EMPTY SLOT (4-byte payload). Record number = slot = model id. The stream ends at the
          first record of any other type; the rest is the TRAILER blob (layout/collision, undecoded).

LAYOUT 4 - FRONTEND/*.DAT: not a table; scanned for TIMs (see mmv3_gfx.py).
"""
import sys, os, struct, json

SECTOR = 2048

def read_table(b):
    ents = []
    for i in range(0, SECTOR, 8):
        sz, st = struct.unpack_from('<II', b, i)
        if sz == 0 and st == 0:
            break
        ents.append((sz, st))
    return ents

def check_table(b):
    """returns (entries, errors)"""
    e = read_table(b); errs = []; nxt = 1
    for i, (sz, st) in enumerate(e):
        if st != nxt: errs.append('entry %d start %d expected %d' % (i, st, nxt))
        nxt = st + (sz + SECTOR - 1) // SECTOR
    if nxt * SECTOR > len(b): errs.append('table end %d beyond file %d' % (nxt * SECTOR, len(b)))
    return e, errs

def entries(path_or_bytes):
    b = path_or_bytes if isinstance(path_or_bytes, bytes) else open(path_or_bytes, 'rb').read()
    return [b[st * SECTOR:st * SECTOR + sz] for sz, st in read_table(b)]

def build(ents, pads=None, tail=b''):
    out = bytearray(SECTOR); nxt = 1
    for i, d in enumerate(ents):
        struct.pack_into('<II', out, i * 8, len(d), nxt)
        pad = (pads[i] if pads and pads[i] else b'').ljust((-len(d)) % SECTOR, b'\0')
        out += d + pad; nxt += (len(d) + SECTOR - 1) // SECTOR
    return bytes(out) + tail

def split(b):
    """-> (entries, pads, tail) such that build(*split(b)) == b"""
    e, errs = check_table(b)
    if errs: raise ValueError(errs)
    ents = []; pads = []; end = SECTOR
    for i, (sz, st) in enumerate(e):
        ents.append(b[st * SECTOR:st * SECTOR + sz])
        nxt = e[i + 1][1] * SECTOR if i + 1 < len(e) else st * SECTOR + (sz + SECTOR - 1) // SECTOR * SECTOR
        pads.append(b[st * SECTOR + sz:nxt]); end = nxt
    return ents, pads, b[end:]

def magic(d):
    m = d[:4]
    return 'TIM' if m == b'\x10\0\0\0' else 'TMD' if m == b'\x41\0\0\0' else 'VAB' if m == b'pBAV' else 'raw'

def chunk_list(e):
    """-> (list of (offset, length, kind), exact) for layout 2"""
    p = 0; out = []
    while p + 4 <= len(e):
        n = struct.unpack_from('<I', e, p)[0]
        if n == 0 or p + 4 + n > len(e): return out, False
        out.append((p + 4, n, magic(e[p + 4:p + 8]))); p += 4 + n
    return out, p == len(e)

def records(e, types=None):
    """layout 3 -> (list of (offset, len, type), end_offset). Stops at the first bad/other-type record."""
    p = 0; out = []
    while p + 8 <= len(e):
        n, t = struct.unpack_from('<II', e, p)
        if p + 8 + n > len(e) or (types is not None and t not in types): break
        out.append((p + 8, n, t)); p += 8 + n
    return out, p

def track_streams(path):
    """-> dict(gfx=[(section, tim_bytes)], tmds=[bytes], trailer=bytes)"""
    ents = entries(path)
    recs, _ = records(ents[0], (0, 1)); sec = ''; gfx = []
    for o, n, t in recs:
        pl = ents[0][o:o + n]
        if t == 1: sec = pl.split(b'\0')[0].decode('latin1').lstrip('#')
        elif pl[:4] == b'\x10\0\0\0': gfx.append((sec, pl))
    e1 = ents[1]; p = 0; slots = []; sections = []
    while p + 4 <= len(e1):
        n = struct.unpack_from('<I', e1, p)[0]
        if n == 0: p += 4; break
        t = struct.unpack_from('<I', e1, p + 4)[0]; pl = e1[p + 8:p + 8 + n]
        if t == 0: slots.append(pl)
        elif t == 0xffffffff: slots.append(None)
        else: sections.append((len(slots), t, pl))      # kind 1 = animation/link list; does NOT take a slot number
        p += 8 + n
    return dict(gfx=gfx, slots=slots, tmds=[x for x in slots if x], sections=sections, trailer=e1[p:])

def vehicle(path, idx):
    """-> dict(tims=[bytes], tmds=[bytes], vabs=[bytes], raws=[bytes])"""
    e = entries(path)[idx]; ch, _ = chunk_list(e)
    r = dict(tims=[], tmds=[], vabs=[], raws=[])
    for o, n, k in ch:
        r[{'TIM': 'tims', 'TMD': 'tmds', 'VAB': 'vabs', 'raw': 'raws'}[k]].append(e[o:o + n])
    return r

def cmd_info(paths):
    for p in paths:
        b = open(p, 'rb').read(); e, errs = check_table(b)
        print('%s: %d bytes, %d entries %s' % (p, len(b), len(e), 'OK' if not errs else errs))
        for i, (sz, st) in enumerate(e):
            d = b[st * SECTOR:st * SECTOR + sz]; ch, ok = chunk_list(d)
            k = ('chunks[%s]' % ' '.join('%s:%d' % (kk, n) for _, n, kk in ch[:12])) if ok and ch else magic(d)
            print('  %2d start %5d size %8d %s' % (i, st, sz, k))

def cmd_unpack(p, out):
    ents, pads, tail = split(open(p, 'rb').read())
    os.makedirs(out, exist_ok=True)
    for i, d in enumerate(ents):
        open(os.path.join(out, '%02d.bin' % i), 'wb').write(d)
        if any(pads[i]): open(os.path.join(out, '%02d.pad' % i), 'wb').write(pads[i])
    if tail: open(os.path.join(out, 'tail.pad'), 'wb').write(tail)
    json.dump(dict(source=os.path.basename(p), entries=len(ents)), open(os.path.join(out, 'dat.json'), 'w'), indent=1)

def rd(path):
    return open(path, 'rb').read() if os.path.exists(path) else b''

def repack_dir(d):
    n = json.load(open(os.path.join(d, 'dat.json')))['entries']
    return build([rd(os.path.join(d, '%02d.bin' % i)) for i in range(n)],
                 [rd(os.path.join(d, '%02d.pad' % i)) for i in range(n)], rd(os.path.join(d, 'tail.pad')))

def cmd_check(paths):
    bad = 0
    for p in paths:
        b = open(p, 'rb').read()
        try: ok = build(*split(b)) == b; why = ''
        except ValueError as x: ok = False; why = x
        bad += not ok; print('%s %s' % (p, 'OK' if ok else 'MISMATCH %s' % why))
    return bad

if __name__ == '__main__':
    a = sys.argv[1:]
    if not a: sys.exit(__doc__)
    if a[0] == 'info': cmd_info(a[1:])
    elif a[0] == 'unpack': cmd_unpack(a[1], a[a.index('--out') + 1])
    elif a[0] == 'repack': open(a[a.index('--out') + 1], 'wb').write(repack_dir(a[1]))
    elif a[0] == 'check': sys.exit(1 if cmd_check(a[1:]) else 0)
    else: sys.exit(__doc__)
