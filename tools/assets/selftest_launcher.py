"""selftest_launcher.py: run mmv3_hdpack.py the way the launcher does (stdin held open) on 600 made-up textures: a whole pack, then a cancel.
No game data. Used by the kit tests."""
import os, struct, subprocess, sys, tempfile, time
here = os.path.dirname(os.path.abspath(__file__))
def tim(k):
    img = bytes((x * 7 + y * 3 + k * 5 + (x * y * k >> 3)) & 255 for y in range(64) for x in range(32))
    pal = struct.pack('<16H', *[0] + [0x8000 | (n * 2114 + k) & 0x7fff for n in range(1, 16)])
    return struct.pack('<II', 0x10, 8) + struct.pack('<IHHHH', 44, 0, 480, 16, 1) + pal + struct.pack('<IHHHH', 12 + len(img), 640, 0, 16, 64) + img
def start(src, out):
    return subprocess.Popen([sys.executable, '-I', '-B', os.path.join(here, 'mmv3_hdpack.py'), src, '--out', out, '--launcher'], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
with tempfile.TemporaryDirectory() as t:
    src = os.path.join(t, 'MMV3')
    for d in ('MICRO', 'FRONTEND'): os.makedirs(os.path.join(src, d))
    for k in range(600): open(os.path.join(src, 'FRONTEND', 'T%03d.DAT' % k), 'wb').write(tim(k))
    out = os.path.join(t, 'pack'); t0 = time.time(); p = start(src, out)
    for line in p.stdout:
        last = line
    rc = p.wait(60); n = len(os.listdir(os.path.join(out, 'mmv3-texture-replacements'))); print('whole run: rc %d, %d pictures, %.1f s, last %r' % (rc, n, time.time() - t0, last)); assert rc == 0 and n > 1
    out2 = os.path.join(t, 'pack2'); p = start(src, out2)
    for line in p.stdout:
        if b'Pass 1' in line: break
    t0 = time.time(); p.stdin.close(); rc = p.wait(20); left = os.path.isdir(out2) and os.listdir(out2)
    print('cancel: rc %d after %.1f s, left behind: %r' % (rc, time.time() - t0, left)); assert rc != 0 and not left
print('launcher check: OK')
