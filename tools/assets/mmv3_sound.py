#!/usr/bin/env python3
"""mmv3_sound.py - export the sound and music of Micro Machines V3 (PAL PS1) to WAV / MIDI.

Python 3, standard library only. No game data inside: every input is read from the user's own
disc dump (see mmv3_iso.py). Subcommands:

  xa    <file.raw2352|dir> --out DIR [--jobs N]   XA-ADPCM (music, ambience, speech) and STR audio -> WAV
  vab   <VH|SND|bin> [--vb BODY] --out DIR [--bank NAME] [--rate HZ]   one VAB -> one WAV per sample
  scan  <file|dir> [--extract DIR]                list every 'pBAV' (VAB) and 'pQES' (SEQ) in files
  all   <disc dir> --out DIR [--jobs N]            run everything, write catalog.json

Formats handled
---------------
Raw sectors (".raw2352"): 2352-byte CD sectors, sync(12) header(4) subheader(8) data. Subheader bytes
at +16: file, channel, submode, coding. Submode bit 0x04 = audio, 0x02 = video, 0x80 = EOF,
0x20 = form 2. Coding byte: bit0 = stereo, bits2-3 rate (0 = 37800 Hz, 1 = 18900 Hz), bits4-5 bits per
sample (0 = 4-bit ADPCM), bit6 emphasis. Audio payload = 18 sound groups of 128 bytes at +24.
Group = 16 header bytes (unit n parameter at byte 4+n: low nibble range, high nibble filter) + 28 words
of 4 bytes (unit n = nibble n of each word, low nibble first). Stereo: even units left, odd units
right. Filter taps (K0,K1)/64 = (0,0) (60,0) (115,-52) (98,-55) (122,-60). The ADPCM predictor state is
kept per (file, channel). A channel is cut into clips at every EOF-flagged sector.
Output name: <path-without-ext, '/' -> '_'>_ch<N>.wav (+ _<k> when a channel holds several clips).
Sectors whose submode has no audio bit (padding, video) are skipped, so STR video files give only
their audio track.

VAB (PsyQ): 32-byte header 'pBAV' {u32 version, u32 id, u32 total size, u16 reserved, u16 programs,
u16 tones, u16 vags, u8 mvol, u8 pan, u8 attr1, u8 attr2, u32 reserved}; then 128 program records of
16 bytes {u8 tones, mvol, prior, mode, mpan, reserved, u16 attr, 8 reserved}; then programs x 16 tone
records of 32 bytes {prior, mode, vol, pan, center, shift(fine), min, max, vibW, vibT, porW, porT,
pbmin, pbmax, 2 reserved, u16 adsr1, u16 adsr2, i16 program, i16 vag (1-based), 4x i16 reserved};
then 256 x u16 VAG sizes in units of 8 bytes (entry 0 unused, VAG k = entry k, stored back to back in
the VB body). Header size = 0x820 + programs*512 + 512. VB body = SPU-ADPCM, 16-byte blocks: byte0 =
range (low nibble) | filter (high nibble), byte1 = flags (1 = end, 2 = repeat, 4 = loop start),
14 bytes = 28 nibbles, low first. Same filter taps as XA. VH/VB pairs: header in the VH, body in the VB.
Embedded VAB: header immediately followed by the body, total size in the header (VEHICLES.DAT, the
EXEs). VEHICLES.DAT engine VAGs have their ADPCM blocks at +4 (mod 16); detected per VAG. '.SND' = VAB header (at +4, after a u32 header length), then sequences, each u32 length +
'pQES' SEQ data.
SEQ ('pQES': u32 version, u16 resolution, u24 tempo us/quarter, u8 num, u8 den, then MIDI events with
running status) is converted to a type-0 Standard MIDI File.

Sample rate: a VB carries no rate. Default 44100 Hz (SPU native; pitch 0x1000 at the tone's center
note) and the catalog records center/shift so a player can retune. Change with --rate.
Loop: flag 4 gives the loop start sample, flag 2 on the last block means repeat; a WAV 'smpl' chunk
is written and the catalog gets loop / loop_start.
"""
import argparse, array, json, os, re, struct, sys
from multiprocessing import Pool

SECTOR = 2352
XA_K = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))
VAG_K = XA_K


# ---------------------------------------------------------------- ADPCM
def decode_xa_unit(nibs, hd, st):
    """nibs: 28 raw nibbles; st = [old, older]; returns list of 28 samples."""
    rng = hd & 15
    if rng > 12:
        rng = 9
    f0, f1 = XA_K[min(hd >> 4, 4)]
    o1, o2 = st
    out = []
    ap = out.append
    for n in nibs:
        if n >= 8:
            n -= 16
        s = ((n << 12) >> rng) + ((o1 * f0 + o2 * f1 + 32) >> 6)
        if s > 32767:
            s = 32767
        elif s < -32768:
            s = -32768
        o2 = o1
        o1 = s
        ap(s)
    st[0] = o1
    st[1] = o2
    return out


def decode_xa_sector(data, stereo, stL, stR, outL, outR):
    """data: 2304 bytes of 18 groups. Appends samples to outL (and outR when stereo)."""
    for g in range(18):
        b = g * 128
        for u in range(8):
            hd = data[b + 4 + u]
            s = data[b + 16 + (u >> 1):b + 128:4]
            nibs = [x >> 4 for x in s] if u & 1 else [x & 15 for x in s]
            if stereo and u & 1:
                outR.extend(decode_xa_unit(nibs, hd, stR))
            else:
                outL.extend(decode_xa_unit(nibs, hd, stL))


def decode_spu(data, start=0, end=None):
    """SPU ADPCM -> (samples list, loop_start sample or None, looping bool)."""
    end = len(data) if end is None else end
    old = [0, 0]
    out = []
    loop_start = None
    looping = False
    p = start
    while p + 16 <= end:
        hd = data[p]
        fl = data[p + 1]
        if fl & 4 and loop_start is None:
            loop_start = len(out)
        rng = hd & 15
        if rng > 12:
            rng = 9
        f0, f1 = VAG_K[min((hd >> 4) & 7, 4)]
        o1, o2 = old
        for i in range(14):
            byte = data[p + 2 + i]
            for n in (byte & 15, byte >> 4):
                if n >= 8:
                    n -= 16
                s = ((n << 12) >> rng) + ((o1 * f0 + o2 * f1 + 32) >> 6)
                s = 32767 if s > 32767 else (-32768 if s < -32768 else s)
                o2 = o1
                o1 = s
                out.append(s)
        old = [o1, o2]
        p += 16
        if fl & 1:
            looping = bool(fl & 2)
            break
    return out, loop_start, looping


# ---------------------------------------------------------------- WAV
def write_wav(path, samples, rate, channels=1, loop_start=None, loop=False):
    """samples: array('h') interleaved. Writes a 16-bit PCM WAV (+ smpl chunk when looping)."""
    os.makedirs(os.path.dirname(path) or '.', exist_ok=True)
    if sys.byteorder == 'big':
        samples = array.array('h', samples)
        samples.byteswap()
    frames = samples.tobytes()
    fmt = struct.pack('<HHIIHH', 1, channels, rate, rate * channels * 2, channels * 2, 16)
    body = b'fmt ' + struct.pack('<I', 16) + fmt + b'data' + struct.pack('<I', len(frames)) + frames
    if loop and loop_start is not None:
        nframes = len(frames) // (2 * channels)
        sm = struct.pack('<IIIIIIIII', 0, 0, int(1e9 / rate), 60, 0, 0, 0, 1, 0)
        sm += struct.pack('<IIIIII', 0, 0, loop_start, nframes - 1, 0, 0)
        body += b'smpl' + struct.pack('<I', len(sm)) + sm
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 4 + len(body)) + b'WAVE' + body)


def stats(samples, rate, channels):
    n = len(samples)
    if not n:
        return {'duration_s': 0, 'peak': 0, 'rms': 0, 'clipped': 0, 'flag': 'empty'}
    peak = max(max(samples), -min(samples))
    clipped = sum(1 for x in samples if x >= 32767 or x <= -32768) if peak >= 32767 else 0
    sub = samples[::max(1, n // 20000)]
    rms = (sum(x * x for x in sub) / len(sub)) ** 0.5
    flag = 'ok'
    if peak < 64:
        flag = 'silent'
    elif clipped > n * 0.001:
        flag = 'clipping'
    return {'duration_s': round(n / channels / rate, 3), 'peak': peak, 'rms': round(rms, 1),
            'clipped': clipped, 'flag': flag}


# ---------------------------------------------------------------- XA
def coding_info(c):
    return {'stereo': bool(c & 1), 'rate': 18900 if (c >> 2) & 3 else 37800, 'bits': 8 if (c >> 4) & 3 else 4}


def xa_clips(path):
    """Scan a raw2352 file -> list of clips {file, channel, coding, sectors:[idx]}; split at EOF."""
    nsec = os.path.getsize(path) // SECTOR
    open_clips = {}
    clips = []
    with open(path, 'rb') as f:
        for i in range(nsec):
            f.seek(i * SECTOR + 16)
            fl, ch, sm, co = f.read(4)
            if not (sm & 4) or sm & 2:
                continue
            key = (fl, ch, co)
            c = open_clips.get(key)
            if c is None:
                c = {'file': fl, 'channel': ch, 'coding': co, 'sectors': []}
                open_clips[key] = c
                clips.append(c)
            c['sectors'].append(i)
            if sm & 0x80:
                del open_clips[key]
    return clips


def _xa_job(args):
    path, clip, outpath, bank = args
    ci = coding_info(clip['coding'])
    if ci['bits'] != 4:
        return {'error': '8-bit ADPCM not supported', 'out': outpath}
    stereo = ci['stereo']
    L, R = array.array('h'), array.array('h')
    stL, stR = [0, 0], [0, 0]
    with open(path, 'rb') as f:
        for i in clip['sectors']:
            f.seek(i * SECTOR + 24)
            decode_xa_sector(f.read(2304), stereo, stL, stR, L, R)
    if stereo:
        inter = array.array('h', bytes(len(L) * 4))
        inter[0::2] = L
        inter[1::2] = R
    else:
        inter = L
    ch = 2 if stereo else 1
    write_wav(outpath, inter, ci['rate'], ch)
    st = stats(inter, ci['rate'], ch)
    st.update({'kind': 'xa', 'source': bank, 'file_no': clip['file'], 'channel': clip['channel'],
               'rate': ci['rate'], 'stereo': stereo, 'sectors': len(clip['sectors']),
               'first_sector': clip['sectors'][0], 'out': outpath})
    return st


def xa_plan(path, outdir, root):
    rel = os.path.relpath(path, root) if root else os.path.basename(path)
    if rel.endswith('.raw2352'):
        rel = rel[:-len('.raw2352')]
    base = os.path.splitext(rel)[0].replace(os.sep, '_')
    per = {}
    for c in xa_clips(path):
        per.setdefault((c['file'], c['channel']), []).append(c)
    jobs = []
    for (fl, ch), cl in sorted(per.items()):
        for k, c in enumerate(cl):
            nm = f'{base}_ch{ch}' + (f'_f{fl}' if fl not in (0, 1) else '') + (f'_{k}' if len(cl) > 1 else '')
            jobs.append((path, c, os.path.join(outdir, nm + '.wav'), rel))
    return jobs


def run_jobs(jobs, nproc):
    jobs.sort(key=lambda j: -len(j[1]['sectors']))
    res = []
    it = Pool(nproc).imap_unordered(_xa_job, jobs) if nproc > 1 else map(_xa_job, jobs)
    for r in it:
        res.append(r)
        print(f"{os.path.basename(r['out'])}: {r.get('duration_s')}s {r.get('flag', r.get('error'))}", flush=True)
    res.sort(key=lambda r: r['out'])
    return res


def raw_files(root):
    out = []
    for r, _, fs in os.walk(root):
        out += [os.path.join(r, n) for n in sorted(fs) if n.endswith('.raw2352')]
    return sorted(out)


def cmd_xa(a):
    if os.path.isdir(a.input):
        paths, root = raw_files(a.input), a.input
    else:
        paths, root = [a.input], None
    jobs = []
    for p in paths:
        jobs += xa_plan(p, a.out, root)
    return run_jobs(jobs, a.jobs)


# ---------------------------------------------------------------- VAB
def find_vabs(data):
    return [m.start() for m in re.finditer(b'pBAV', data)]


def parse_vab(data, o=0):
    """Parse a VAB header at offset o -> dict with programs/tones/vag sizes/header_size/total."""
    magic, ver, vid, fsize, _r, ps, ts, vs, mvol, pan, a1, a2 = struct.unpack_from('<4sIIIHHHHBBBB', data, o)
    if magic != b'pBAV' or ps > 128 or vs > 255:
        raise ValueError('not a VAB')
    tones = []
    base = o + 32 + 2048
    for p in range(ps):
        for t in range(16):
            r = struct.unpack_from('<16B4H4h', data, base + (p * 16 + t) * 32)
            vag = r[19]
            if vag <= 0:
                continue
            tones.append({'program': p, 'tone': t, 'prior': r[0], 'mode': r[1], 'vol': r[2], 'pan': r[3],
                          'center': r[4], 'shift': r[5], 'min': r[6], 'max': r[7],
                          'adsr1': r[16], 'adsr2': r[17], 'vag': vag})
    sizes = struct.unpack_from('<256H', data, o + 0x820 + ps * 512)
    return {'version': ver, 'id': vid, 'total_size': fsize, 'programs': ps, 'tones_n': ts, 'vags': vs,
            'header_size': 0x820 + ps * 512 + 512, 'tones': tones, 'vag_sizes': [s * 8 for s in sizes]}


def _valid_score(body, o, n):
    """Fraction of 16-byte blocks that look like SPU-ADPCM (filter<=4, range<=12, flags<8)."""
    blocks = [body[p:p + 2] for p in range(o, min(o + n, o + 1024) - 15, 16)]
    if not blocks:
        return 0.0
    return sum(1 for b in blocks if (b[0] >> 4) <= 4 and (b[0] & 15) <= 12 and b[1] < 8) / len(blocks)


def best_align(body, o, n):
    """VEHICLES.DAT engine VAGs carry blocks at +4 (mod 16) instead of +0: detect it per VAG."""
    s0 = _valid_score(body, o, n)
    if s0 >= 0.9:
        return 0
    best = max((0, 4, 8, 12), key=lambda a: _valid_score(body, o + a, n - a))
    return best if _valid_score(body, o + best, n - best) >= 0.95 else 0


def export_vab(vab, body, outdir, bank, rate=44100, source=''):
    """Write one WAV per VAG (named after its first program/tone). Returns catalog entries."""
    entries = []
    offs, pos = {}, 0
    for k in range(1, vab['vags'] + 1):
        offs[k] = (pos, vab['vag_sizes'][k])
        pos += vab['vag_sizes'][k]
    users = {}
    for t in vab['tones']:
        users.setdefault(t['vag'], []).append(t)
    for k in range(1, vab['vags'] + 1):
        o, n = offs[k]
        if n == 0 or o + n > len(body):
            entries.append({'bank': bank, 'vag': k, 'error': 'out of range', 'source': source, 'out': None})
            continue
        us = users.get(k) or []
        t0 = us[0] if us else None
        nm = f"{bank}_{t0['program']:02d}_{t0['tone']:02d}" if t0 else f'{bank}_unused_vag{k:03d}'
        al = best_align(body, o, n)
        samples, ls, looping = decode_spu(body, o + al, o + n)
        arr = array.array('h', samples)
        write_wav(os.path.join(outdir, nm + '.wav'), arr, rate, 1, ls, looping)
        e = {'kind': 'vab', 'source': source, 'bank': bank, 'program': t0['program'] if t0 else None,
             'tone': t0['tone'] if t0 else None, 'vag': k, 'rate': rate, 'rate_assumed': True,
             'loop': looping, 'loop_start': ls if looping else None,
             'also_used_by': [[u['program'], u['tone']] for u in us[1:]],
             'center': t0['center'] if t0 else None, 'shift': t0['shift'] if t0 else None,
             'adsr': [t0['adsr1'], t0['adsr2']] if t0 else None, 'bytes': n, 'align': al, 'out': nm + '.wav'}
        e.update(stats(arr, rate, 1))
        entries.append(e)
    return entries


def vab_from_file(path, vb=None):
    """Return (vab, body, data, offset) for a VH(+VB), SND(+VB) or a blob with an embedded VAB."""
    data = open(path, 'rb').read()
    offs = find_vabs(data)
    if not offs:
        raise ValueError('no pBAV in ' + path)
    o = offs[0]
    vab = parse_vab(data, o)
    body = open(vb, 'rb').read() if vb else data[o + vab['header_size']:o + vab['total_size']]
    return vab, body, data, o


def cmd_vab(a):
    bank = a.bank or os.path.splitext(os.path.basename(a.input))[0]
    vb = a.vb
    if not vb:
        cand = os.path.splitext(a.input)[0] + '.VB'
        vb = cand if os.path.exists(cand) else None
    vab, body, _d, _o = vab_from_file(a.input, vb)
    ent = export_vab(vab, body, a.out, bank, a.rate, os.path.basename(a.input))
    print(f'{bank}: {len(ent)} samples -> {a.out}')
    return ent


# ---------------------------------------------------------------- SEQ -> MIDI
def seq_to_midi(seq):
    """seq: bytes starting with 'pQES'. -> Standard MIDI File (type 0) bytes."""
    res = struct.unpack_from('>H', seq, 8)[0]
    tempo = int.from_bytes(seq[10:13], 'big')
    ev = seq[15:]
    q, rs = 0, 0                      # cut at the first end-of-track meta (data is padded after it)
    try:
        while q < len(ev):
            while ev[q] & 0x80:
                q += 1
            q += 1
            b = ev[q]
            if b == 0xff:
                if ev[q + 1] == 0x2f:
                    ev = ev[:q + 3]
                    break
                q += 3 + ev[q + 2]
            else:
                if b & 0x80:
                    rs = b
                    q += 1
                q += 1 if (rs & 0xf0) in (0xc0, 0xd0) else 2
    except IndexError:
        pass
    trk = (b'\x00\xff\x51\x03' + tempo.to_bytes(3, 'big') + b'\x00\xff\x58\x04' +
           bytes([seq[13], seq[14], 24, 8]) + ev)
    if not trk.endswith(b'\xff\x2f\x00'):
        trk += b'\x00\xff\x2f\x00'
    return b'MThd' + struct.pack('>IHHH', 6, 0, 1, res) + b'MTrk' + struct.pack('>I', len(trk)) + trk


def snd_sequences(data, vab_off, vab):
    """Sequences after the VAB header in a .SND: u32 len + pQES, repeated."""
    out, p = [], vab_off + vab['header_size']
    while p + 8 <= len(data):
        ln = struct.unpack_from('<I', data, p)[0]
        if data[p + 4:p + 8] != b'pQES' or ln == 0 or p + 4 + ln > len(data):
            break
        out.append(data[p + 4:p + 4 + ln])
        p += 4 + ln
    return out


# ---------------------------------------------------------------- scan / all
def cmd_scan(a):
    paths = []
    if os.path.isdir(a.input):
        for r, _, fs in os.walk(a.input):
            paths += [os.path.join(r, n) for n in sorted(fs) if not n.endswith('.raw2352')]
    else:
        paths = [a.input]
    for p in sorted(paths):
        d = open(p, 'rb').read()
        for o in find_vabs(d):
            try:
                v = parse_vab(d, o)
            except Exception as e:
                print(p, o, 'bad VAB', e)
                continue
            body = d[o + v['header_size']:o + v['total_size']]
            ok = len(body) == sum(v['vag_sizes'])
            print(f"{p} @0x{o:x}: VAB programs={v['programs']} tones={v['tones_n']} vags={v['vags']} "
                  f"total={v['total_size']} body={'ok' if ok else 'external/short'}")
            if a.extract and ok:
                export_vab(v, body, a.extract, f'{os.path.basename(p)}_{o:x}', 44100, os.path.basename(p))
        for m in re.finditer(b'pQES', d):
            print(f'{p} @0x{m.start():x}: SEQ')


def cmd_all(a):
    root, out = a.input, a.out
    cat = []
    for r, _, fs in os.walk(root):
        for n in sorted(fs):
            b, ext = os.path.splitext(n)
            p = os.path.join(r, n)
            rel = os.path.relpath(p, root)
            if ext.upper() in ('.VH', '.SND'):
                vb = os.path.join(r, b + '.VB')
                vab, body, d, o = vab_from_file(p, vb if os.path.exists(vb) else None)
                sub = 'sfx_banks'
                for x in export_vab(vab, body, os.path.join(out, sub), b, a.rate, rel):
                    x['out'] = f"{sub}/{x['out']}" if x.get('out') else None
                    cat.append(x)
                if ext.upper() == '.SND':
                    for k, s in enumerate(snd_sequences(d, o, vab)):
                        mp = os.path.join(out, 'midi', f'{b}_seq{k}.mid')
                        os.makedirs(os.path.dirname(mp), exist_ok=True)
                        open(mp, 'wb').write(seq_to_midi(s))
                        cat.append({'kind': 'seq', 'source': rel, 'bank': b, 'index': k,
                                    'out': f'midi/{b}_seq{k}.mid', 'bytes': len(s)})
            elif n.endswith('.raw2352') or ext.upper() == '.VB' or n.endswith('.TXT'):
                continue
            else:
                d = open(p, 'rb').read()
                for k, o in enumerate(find_vabs(d)):
                    try:
                        v = parse_vab(d, o)
                    except Exception:
                        continue
                    body = d[o + v['header_size']:o + v['total_size']]
                    if len(body) != sum(v['vag_sizes']):
                        continue
                    sub = 'engine' if 'VEHICLES' in n else 'embedded'
                    for x in export_vab(v, body, os.path.join(out, sub), f'{b}_vab{k:02d}', a.rate, f'{rel}@0x{o:x}'):
                        x['out'] = f"{sub}/{x['out']}" if x.get('out') else None
                        cat.append(x)
                    if ext.upper() in ('.ENG', '.EXE'):
                        pass
    json.dump(cat, open(os.path.join(out, 'catalog_vab.json'), 'w'), indent=1)
    print(len(cat), 'vab/seq entries', flush=True)
    jobs = []
    for p in raw_files(root):
        jobs += xa_plan(p, os.path.join(out, 'xa'), root)
    res = run_jobs(jobs, a.jobs)
    for x in res:
        x['out'] = os.path.relpath(x['out'], out)
    cat += res
    json.dump(cat, open(os.path.join(out, 'catalog.json'), 'w'), indent=1)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sp = ap.add_subparsers(dest='cmd', required=True)
    x = sp.add_parser('xa'); x.add_argument('input'); x.add_argument('--out', required=True)
    x.add_argument('--jobs', type=int, default=os.cpu_count() or 1)
    v = sp.add_parser('vab'); v.add_argument('input'); v.add_argument('--vb'); v.add_argument('--out', required=True)
    v.add_argument('--bank'); v.add_argument('--rate', type=int, default=44100)
    s = sp.add_parser('scan'); s.add_argument('input'); s.add_argument('--extract')
    al = sp.add_parser('all'); al.add_argument('input'); al.add_argument('--out', required=True)
    al.add_argument('--jobs', type=int, default=os.cpu_count() or 1); al.add_argument('--rate', type=int, default=44100)
    a = ap.parse_args()
    {'xa': cmd_xa, 'vab': cmd_vab, 'scan': cmd_scan, 'all': cmd_all}[a.cmd](a)


if __name__ == '__main__':
    main()
