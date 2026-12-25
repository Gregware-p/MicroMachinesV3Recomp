#!/usr/bin/env python3
"""mmv3_iso.py - stdlib ISO9660 extractor for raw MODE2/2352 BINs (PS1).

usage: mmv3_iso.py <disc.bin> <outdir> [--list]
 * Files whose sectors are all Form1 are written as plain 2048-byte/sector data.
 * Files with any Form2 / real-time sector (XA audio, STR video) are written
   as raw 2352-byte sectors with the suffix ".raw2352" (the sector header keeps
   the XA file/channel numbers). Original file name -> name + ".raw2352".
 * Writes index.tsv: path, lba, size, kind(form1|raw2352), first sector submode.
Sector layout: 12 sync, 4 header (MSF, mode), 8 subheader (file,chan,submode,coding x2), 2048 data...
"""
import sys, os, struct
SS = 2352
def rd(f, lba, n=1):
    f.seek(lba * SS); return f.read(SS * n)
def data(f, lba):
    return rd(f, lba)[24:24 + 2048]
def parse_dir(f, lba, size, path, out):
    buf = b''.join(data(f, lba + i) for i in range((size + 2047) // 2048))
    p = 0
    while p < len(buf):
        l = buf[p]
        if l == 0:
            p = (p // 2048 + 1) * 2048; continue
        r = buf[p:p + l]
        elba = struct.unpack('<I', r[2:6])[0]; esz = struct.unpack('<I', r[10:14])[0]
        fl = r[25]; nl = r[32]; name = r[33:33 + nl]
        p += l
        if name in (b'\x00', b'\x01'): continue
        name = name.decode('latin1').split(';')[0]
        if fl & 2: parse_dir(f, elba, esz, path + name + '/', out)
        else: out.append((path + name, elba, esz))
def main():
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    f = open(a[0], 'rb'); root = data(f, 16)[156:190]
    out = []
    parse_dir(f, struct.unpack('<I', root[2:6])[0], struct.unpack('<I', root[10:14])[0], '', out)
    out.sort(key=lambda x: x[1])
    idx = []
    for path, lba, sz in out:
        ns = (sz + 2047) // 2048
        raw = rd(f, lba, ns)
        subs = [raw[i * SS + 18] for i in range(ns)]
        form2 = any(s & 0x20 for s in subs)
        kind = 'raw2352' if form2 else 'form1'
        if '--list' not in sys.argv:
            dest = os.path.join(a[1], path + ('.raw2352' if form2 else ''))
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with open(dest, 'wb') as o:
                if form2: o.write(raw)
                else:
                    o.write(b''.join(raw[i * SS + 24:i * SS + 24 + 2048] for i in range(ns))[:sz])
        idx.append((path, lba, sz, kind, subs[0] if subs else 0))
    if '--list' not in sys.argv:
        with open(os.path.join(a[1], 'index.tsv'), 'w') as o:
            for r in idx: o.write('\t'.join(map(str, r)) + '\n')
    print(len(idx), 'files')
if __name__ == "__main__": main()
