#!/usr/bin/env python3
"""selftest_hdpack.py: run mmv3_hdpack.py on a made-up texture (no game data) and check the pack it writes. Used by the kit tests.
With --ai it also downloads Real-ESRGAN and runs pass 2; a computer without a usable graphics card must fall back to pass 1."""
import contextlib, io, multiprocessing.pool, os, random, re, shutil, struct, subprocess, sys, tempfile, time, zlib
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, here); sys.dont_write_bytecode = True
import mmv3_hdpack as tool, mmv3_gfx as g
cpp = os.path.join(here, '..', '..', 'mods', 'plugins', 'mmv3_hd_textures.cpp')                      # the launcher's copy of the version
if os.path.isfile(cpp):
    v = int(re.search(r'kToolVersion = (\d+)', open(cpp, encoding='utf-8').read()).group(1))
    assert v == tool.VERSION, 'kToolVersion (%d) and VERSION (%d) differ: the launcher would make the pack at every start' % (v, tool.VERSION)
planes = [bytearray([v]) * (128 * 128) for v in (107, 96, 80)]                                       # a flat colour that the model moved
tool.keep_colour(planes, 128, 0, 128, 128, tool.means([bytes([100]) * 1024] * 3, 32, 0, 32, 32, 16))
assert all(set(p) == {100} for p in planes), 'keep_colour does not give the average colour back'

# A graphics card that returns noise or stripes for a part of a picture: the picture must be refused, a good one kept.
rnd = random.Random(1); pad = 2 * tool.PAD; sw = sh = 32 + 2 * pad                                    # 16 x 16 texels, doubled, with the border
small = bytes(v for y in range(sh) for x in range(sw) for v in (60 + x * 2, 90 + y, 200 - x))
good = [bytearray(small[(y // 2 * sw + x // 2) * 3 + k] for y in range(sh * 2) for x in range(sw * 2)) for k in range(3)]
def spoil(value, rows=24):
    bad = [bytearray(p) for p in good]
    for y in range(2 * pad, 2 * pad + rows):
        for x in range(2 * pad, 2 * (sw - pad)):
            for k in range(3): bad[k][y * sw * 2 + x] = value(bad[k][y * sw * 2 + x], y)
    return bad
look = lambda planes: tool.damaged(planes, sw * 2, (sw, sh, 3, small))
assert not look(good), 'a good picture is refused'
assert look(spoil(lambda v, y: rnd.randrange(256), 32)), 'noise is not seen'                          # on a middle grey, noise needs a whole 8 x 8 square
assert look(spoil(lambda v, y: 255 - 85 * (y % 4))), 'stripes are not seen'
lines = [bytearray(p) for p in good]                                                                 # a small square full of thin lines is not damage
for y in range(2 * pad, 2 * pad + 16):
    for x in range(2 * pad, 2 * pad + 16):
        for k in range(3): lines[k][y * sw * 2 + x] = min(255, good[k][y * sw * 2 + x] + 64)
assert not look(lines), 'a good picture with thin lines is refused'

# The rounded outline may grow over an empty texel, but not beside a see-through colour (bit 15), where the game would draw a solid dark dot.
def grown(colour, n=12):
    col = [colour if (x - 5.5) ** 2 + (y - 5.5) ** 2 < 20 else 0 for y in range(n) for x in range(n)]; big = tool.outline(col, n, n)
    return sum(v and not col[i // (n * 4) // 4 * n + i % (n * 4) // 4] for i, v in enumerate(big)), sum(big)
assert grown(0x1234)[0], 'the outline of a solid drawing is not rounded'
assert grown(0x9234)[0] == 0 and grown(0x9234)[1], 'the outline of a see-through drawing grows'
assert tool.outline([0x9234] * 16, 4, 4) is None, 'a full picture needs no outline'

# A drawing that was smoothed on a plain background: the tool must find that colour, and must not invent one for a drawing with a clean edge.
def disc(edge, n=16, inside=lambda x, y: (28, 26, 20)):
    col = [0] * (n * n)
    for y in range(n):
        for x in range(n):
            r = ((x - 7.5) ** 2 + (y - 7.5) ** 2) ** .5; c = inside(x, y)
            if r < 6.5: c = tuple(round(p + (q - p) * edge(x, y)) for p, q in zip(c, (4, 2, 12))) if r > 5.4 else c; col[y * n + x] = c[0] | c[1] << 5 | c[2] << 10
    return col
back = tool.backdrop(disc(lambda x, y: (x * 5 + y * 3) % 4 / 4 + .25), 16, 16)
assert back == 4 | 2 << 5 | 12 << 10, 'the background of a smoothed drawing is not found: %r' % back
assert tool.backdrop(disc(lambda x, y: 0), 16, 16) is None, 'a drawing with a clean edge has no background'
assert tool.fill(disc(lambda x, y: 1), 16, 16)[0] == back and 0 not in tool.fill(disc(lambda x, y: 0), 16, 16), 'the empty part is not filled'

# A card that stops, or returns noise: it must not get the other pictures, the next one must do them, and the player's choice is respected.
# The program that stands in for Real-ESRGAN says what the real one said on a GeForce RTX 5090, with noise and exit code 0.
FAKE = r"""import os, sys, time
sys.path.insert(0, HERE); import mmv3_hdpack as tool
a = sys.argv; card = int(a[a.index('-g') + 1]) if '-g' in a else 0; src, dst = a[a.index('-i') + 1], a[a.index('-o') + 1]; names = sorted(os.listdir(src))
for k, n in enumerate(NAMES): sys.stderr.write('[%d %s]  queueC=2[8]  queueG=0[16]  queueT=1[2]\n[%d %s]  bugsbn1=0  bugbilz=0\n' % (k, n, k, n))
sys.stderr.flush(); how = HOW[card]; open(LOG, 'a').write('%d:%d ' % (card, len(names))) if names else 0
for i, name in enumerate(names):
    if how == 'late' and name != 'test.png' or how == 'stops':
        if i == 0: sys.stderr.write('vkWaitForFences failed -4\nvkQueueSubmit failed -4\n'); sys.stderr.flush(); time.sleep(3)
        how = 'noise'
    w, h, c, b = tool.read_png(os.path.join(src, name)); big = b''.join(b[(y // 2 * w + x // 2) * c:(y // 2 * w + x // 2) * c + 3] + b'\xff' for y in range(h * 2) for x in range(w * 2))
    tool.g.png(os.path.join(dst, name), w * 2, h * 2, os.urandom(len(big)) if how == 'noise' else big)
"""
class Quiet(tool.Report):
    def __call__(self, *a): pass
def test_cards():
    rtx, intel = 'NVIDIA GeForce RTX 5090', 'Intel(R) UHD Graphics 770'; pal = tuple([0] + [0x8000 | k * 2114 for k in range(1, 16)]); pairs = []
    for k in range(3):
        d = bytes((x * 7 + y * 3 + k) & 255 for y in range(16) for x in range(8)); pairs.append((dict(crc=zlib.crc32(d), mode=0, img=dict(w=4, h=16, data=d), pals=[pal]), pal))
    for names, how, gpu, used, asked in (((rtx, intel), ('good', 'good'), None, rtx, '0:1 0:3'), ((intel, rtx), ('good', 'good'), None, rtx, '1:1 1:3'),
            ((rtx, intel), ('stops', 'good'), None, intel, '0:1 1:1 1:3'), ((rtx, intel), ('noise', 'good'), None, intel, '0:1 1:1 1:3'),
            ((rtx, intel), ('late', 'good'), None, intel, '0:1 0:3 1:1 1:3'), ((rtx, intel), ('stops', 'noise'), None, None, '0:1 1:1'),
            ((rtx, rtx), ('stops', 'good'), None, None, '0:1'), ((rtx, intel), ('good', 'stops'), 1, None, '1:1'), ((rtx, intel), ('stops', 'good'), 1, intel, '1:1 1:3')):
        with multiprocessing.pool.ThreadPool(2) as pool, tempfile.TemporaryDirectory() as t:
            fake, log = os.path.join(t, 'fake.py'), os.path.join(t, 'log')
            with open(fake, 'w', encoding='utf-8') as f: f.write(FAKE.replace('HERE', repr(here)).replace('NAMES', repr(names)).replace('HOW', repr(how)).replace('LOG', repr(log)))
            say = Quiet(False); real = say.run; say.run = lambda cmd, *a, **kw: real([sys.executable, '-B', fake] + cmd[1:], *a, **kw)
            with contextlib.redirect_stderr(io.StringIO()): n, bad, hd, why, note = tool.pass_2(os.path.join(t, 'ai'), pairs, say, t, pool, 0, 0, 0, gpu)
            case = names, how, gpu; assert open(log).read().split() == asked.split(), ('pictures sent', open(log).read(), case)
            assert say.card == used and (why is None) == (used is not None) and bad == 0, (say.card, why, case)
            assert used is None or len(os.listdir(hd)) == 3, ('pictures', case)
            assert bool(note) == (len({x[0] for x in asked.split()}) > 1 and used is not None), (note, case)
test_cards()

def test_launcher(source, out, expected):
    # The launcher keeps stdin open until the user cancels. communicate() would
    # close it immediately, hiding a Windows hang when the pool starts.
    # Pin the interpreter to this process even if PATH contains another Python.
    with tempfile.TemporaryFile() as progress, subprocess.Popen(
        ['python3', '-I', '-B', os.path.join(here, 'mmv3_hdpack.py'), source,
         '--out', out, '--jobs', '2', '--launcher'],
        executable=sys.executable, stdin=subprocess.PIPE, stdout=progress,
    ) as proc:
        try:
            proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            proc.stdin.close()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
            raise AssertionError('HD pack generation stalled with launcher stdin open') from None
        assert proc.returncode == 0, 'launcher pack generation failed'
        progress.seek(0)
        lines = progress.read().splitlines()
        assert lines and lines[-1].startswith(b'@1.000 '), 'missing launcher completion'
    actual = os.path.join(out, 'mmv3-texture-replacements', os.path.basename(expected))
    with open(actual, 'rb') as result, open(expected, 'rb') as reference:
        assert result.read() == reference.read(), 'launcher and command-line textures differ'

with tempfile.TemporaryDirectory() as t:
    for d in ('MICRO', 'FRONTEND'): os.makedirs(os.path.join(t, 'MMV3', d))
    img = bytes((x * 7 + y * 3) & 255 for y in range(16) for x in range(8))                       # 16 x 16, 4 bits per pixel
    pal = struct.pack('<16H', *[0] + [0x8000 | k * 2114 for k in range(1, 16)])
    tim = struct.pack('<II', 0x10, 8) + struct.pack('<IHHHH', 44, 0, 480, 16, 1) + pal + struct.pack('<IHHHH', 12 + len(img), 640, 0, 4, 16) + img
    open(os.path.join(t, 'MMV3', 'FRONTEND', 'TEST.DAT'), 'wb').write(tim)
    whole = bytes(255 - v if v != 0 else 1 for v in img); step = bytearray(whole); step[40:43] = b'\x12\x34\x56'                   # an animation: a whole picture, then two changes
    body = b''; where = []; last = bytearray(step); last[3] = 0x77
    for kind, d in ((0, whole), (2, b'\xff\x25\x12\x34\x56'), (1, b''), (2, b'\xff\x00\x77')):
        where.append(16 + len(body)); body += struct.pack('<II', kind, len(d)) + d + bytes(-len(d) % 4)
    moving = struct.pack('<IHHI8x4H', 44 + len(body), 3, 4, 0, 640, 0, 4, 16) + struct.pack('<4I', *where) + body
    assert g.animation(moving + bytes(8), 0) == (640, 0, 4, 16, [whole, bytes(step), bytes(step), bytes(last)]), 'the animation is not read back'
    open(os.path.join(t, 'MMV3', 'FRONTEND', 'FRONTEND.ENG'), 'wb').write(tim + moving + bytes(64))
    out = os.path.join(t, 'pack'); ai = sys.argv[1:] + (['--ai-cache', os.path.join(t, 'ai')] if '--ai' in sys.argv else [])        # beside the pack, as the launcher does
    subprocess.run([sys.executable, os.path.join(here, 'mmv3_hdpack.py'), os.path.join(t, 'MMV3'), '--out', out, '--jobs', '2'] + ai, check=True)
    p = os.path.join(out, 'mmv3-texture-replacements', '%08x-index.png' % zlib.crc32(img)); b = open(p, 'rb').read()
    assert struct.unpack('>II', b[16:24]) == (64, 64), 'the picture is not 4 times larger'
    assert os.path.isfile(os.path.join(out, 'Hashes.ini')), 'Hashes.ini is missing'
    for d in (whole, step, last): assert os.path.isfile(os.path.join(os.path.dirname(p), '%08x-index.png' % zlib.crc32(d))), 'a picture of the animation is missing'
    status = open(os.path.join(out, 'status.txt')).read().strip(); print(status)
    if '--ai' in sys.argv: assert 'pass 2 (AI)' in status or 'Real-ESRGAN failed' in status, 'Real-ESRGAN was not downloaded'
    else: test_launcher(os.path.join(t, 'MMV3'), os.path.join(t, 'launcher-pack'), p)
    if tool.info(out)[1] < 2:                          # no usable card here: with the AI on, such a pack is made again, because another card may do it
        if ai:
            again = os.path.join(t, 'again'); shutil.copytree(out, again); ini = os.path.join(again, 'Hashes.ini'); text = open(ini).read()
            open(ini, 'w').write(text.replace('version=%d' % tool.VERSION, 'version=6').replace(' gpu=auto', '')); before = os.stat(os.path.join(again, 'mmv3-texture-replacements', os.path.basename(p))).st_ino
            subprocess.run([sys.executable, os.path.join(here, 'mmv3_hdpack.py'), os.path.join(t, 'MMV3'), '--out', again, '--jobs', '2'] + ai, check=True, stdout=subprocess.DEVNULL)
            assert tool.info(again)[0] == tool.VERSION and os.stat(os.path.join(again, 'mmv3-texture-replacements', os.path.basename(p))).st_ino != before, 'a pack left at pass 1 by a failed card was not tried again'
        ai = []
    # Up to 0.11.1 the launcher's pack was in the player's own folder. An unchanged one moves; one with an added or changed picture, or
    # that this tool did not make, stays as it is and a new pack is made.
    def old_pack(name, version=3):
        d = os.path.join(t, name); shutil.copytree(out, d); os.makedirs(os.path.join(d, 'replacements')); ini = os.path.join(d, 'Hashes.ini')
        text = open(ini).read(); open(ini, 'w').write(text.replace('version=%d' % tool.VERSION, 'version=%d' % version))
        for x in (whole, step, last):                                                                # the animations are new in version 8
            for f in [f for f in os.listdir(os.path.join(d, 'mmv3-texture-replacements')) if f.startswith('%08x-' % zlib.crc32(x))]:
                os.remove(os.path.join(d, 'mmv3-texture-replacements', f))
        os.utime(ini); return d
    def move(old, new):
        subprocess.run([sys.executable, os.path.join(here, 'mmv3_hdpack.py'), os.path.join(t, 'MMV3'), '--out', os.path.join(t, new), '--jobs', '2', '--moved-from', old] + ai, check=True, stdout=subprocess.DEVNULL)
        made = os.path.join(t, new, 'mmv3-texture-replacements'); assert sorted(os.listdir(made)) == sorted(os.listdir(os.path.dirname(p))), 'the moved pack is not complete'
        assert tool.info(os.path.join(t, new))[0] == tool.VERSION; return os.stat(os.path.join(made, os.path.basename(p))).st_ino
    name = os.path.basename(p); pic = lambda d, n=name: os.path.join(d, 'mmv3-texture-replacements', n)
    same = old_pack('same'); inode = os.stat(pic(same)).st_ino
    assert move(same, 'new-1') == inode, 'the pack was made again instead of moved'
    assert os.listdir(same) == ['replacements'], 'the old pack is still there: %r' % os.listdir(same)
    older = old_pack('older', 2); assert move(older, 'new-2') and os.listdir(older) == ['replacements'], 'an older pack of this tool stays behind'
    changed = old_pack('changed'); open(pic(changed), 'ab').write(b'mine'); os.utime(pic(changed), (time.time() + 60,) * 2)
    added = old_pack('added'); open(pic(added, '12345678-index.png'), 'w').close()
    other = old_pack('other'); open(pic(other, 'mine.png'), 'w').close()
    theirs = old_pack('theirs'); open(os.path.join(theirs, 'Hashes.ini'), 'w').close()
    for k, d in enumerate((changed, added, other, theirs)):
        before = {f: open(pic(d, f), 'rb').read() for f in os.listdir(pic(d, ''))}; move(d, 'stay-%d' % k)
        assert before == {f: open(pic(d, f), 'rb').read() for f in os.listdir(pic(d, ''))} and os.path.isfile(os.path.join(d, 'Hashes.ini')), 'the pack of the player was touched: ' + d
    move(changed, 'changed'); kept = [f for f in os.listdir(changed) if f.startswith('your-pictures-')]                                  # made again in the same folder
    assert len(kept) == 1 and open(os.path.join(changed, kept[0], name), 'rb').read().endswith(b'mine'), "the player's pictures were not kept aside"
print('mmv3_hdpack self test: OK')
