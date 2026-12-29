#!/usr/bin/env python3
"""selftest_races.py <kit folder> [compiler]: build made-up race programs the way the setup builds the real ones.

No disc and no game code: two programs of 700 KB are invented at the address of the race programs, code first and
data behind it. The kit's own tools turn them into C, and the kit's compiler compiles every file. This shows on each
system that the tools start, share the work between processes, leave data alone and cut the large files.
"""
import base64, glob, json, os, random, shutil, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

BASE, FUNCTIONS, DATA = 0x80019000, 1400, 96 * 1024


def program(seed):
    """Functions with loads, stores, branches and calls, then data. Returns bytes, function starts, starts in data."""
    r = random.Random(seed)
    lengths = [r.randrange(40, 200) for _ in range(FUNCTIONS)]
    starts, at = [], BASE
    for n in lengths:
        starts.append(at)
        at += 4 * (n + 8)
    words = []
    for n, start in zip(lengths, starts):
        body = [0x27BDFFE0, 0xAFBF001C]                                  # addiu sp, -32; sw ra, 28(sp)
        while len(body) < n + 2:
            k, a, b, c = r.randrange(10), r.randrange(8, 16), r.randrange(8, 16), r.randrange(8, 16)
            if k < 4: body.append(a << 21 | b << 16 | c << 11 | r.choice((0x21, 0x23, 0x24, 0x25, 0x2B)))
            elif k < 6: body.append(0x24000000 | a << 21 | b << 16 | r.randrange(0x7FFF))
            elif k < 7: body.append(0x8FA00000 | a << 16 | 4 * r.randrange(4))          # lw a, x(sp)
            elif k < 8: body.append(0xAFA00000 | a << 16 | 4 * r.randrange(4))          # sw a, x(sp)
            elif k < 9 and len(body) < n - 8: body += [0x14000000 | a << 21 | b << 16 | r.randrange(2, 6), 0]
            elif len(body) < n - 2: body += [0x0C000000 | (r.choice(starts) & 0x0FFFFFFF) >> 2, 0]
        body += [0x8FBF001C, 0x27BD0020, 0x03E00008, 0]                  # lw ra; addiu sp, 32; jr ra; nop
        words += body + [0] * (n + 8 - len(body))
    code = BASE + 4 * len(words)
    words += [r.getrandbits(32) for _ in range(DATA // 4)]
    data = b''.join(w.to_bytes(4, 'little') for w in words)
    return data, starts, [code + 4 * r.randrange(DATA // 8) for _ in range(40)]


def main():
    kit = Path(sys.argv[1]).resolve()
    compiler = sys.argv[2] if len(sys.argv) > 2 else shutil.which('cc') or shutil.which('gcc') or 'clang'
    exe = '.exe' if os.name == 'nt' else ''
    work = Path(tempfile.mkdtemp(prefix='races-'))
    records = []
    for seed in (1, 2):
        data, starts, wrong = program(seed)
        pcs = [f'0x{pc:08X}' for pc in sorted(set(starts + wrong))]
        records.append({'schema': 'psxrecomp overlay capture v2', 'load_addr': f'0x{BASE:08X}', 'size': len(data),
                        'bytes_b64': base64.b64encode(data).decode(), 'guard_bytes': 0, 'executed_pcs': [],
                        'dispatch_entry_pcs': pcs, 'static_dispatch_entry_pcs': pcs,
                        'function_entry_pcs': [f'0x{pc:08X}' for pc in starts], 'seeds': [f'0x{pc:08X}' for pc in starts],
                        'static_alias_ranges': [],
                        'producer_ranges': [{'start': f'0x{BASE:08x}', 'end': f'0x{BASE + len(data):08x}'}]})
    (work / 'inputs.json').write_text(json.dumps(records), encoding='utf-8')
    out, tool = work / 'static', kit / 'psxrecomp'
    print(f'two made-up programs of {len(data) >> 10} KB, {FUNCTIONS} functions each', flush=True)
    t = time.time()
    done = subprocess.run([sys.executable, str(tool / 'tools/compile_overlays.py'), '--static', '--captures', str(work / 'inputs.json'),
                           '--game-toml', str(kit / 'game.toml'), '--project-root', str(kit),
                           '--recompiler', str(tool / 'recompiler/build' / f'psxrecomp-game{exe}'),
                           '--runtime-include', str(tool / 'runtime/include'), '--out-dir', str(out), '--gcc', compiler,
                           '--jobs', '4', '--cps'], capture_output=True, text=True, errors='replace')
    log = done.stdout + done.stderr
    files = sorted(glob.glob(str(out / 'overlays_static*.c')))
    print(f'generation: exit {done.returncode} in {time.time() - t:.0f} s, {len(files)} files, largest '
          f'{max((os.path.getsize(f) for f in files), default=0) >> 20} MB', flush=True)
    refused = [line for line in log.splitlines() if 'data in their image' in line]
    print('\n'.join(refused))
    if done.returncode or len(files) < 4 or not refused:
        sys.exit('FAILED\n' + log[-3000:])
    # overlays_static.c is the table that finds the right function: data, never cut.
    if max(os.path.getsize(f) for f in files if not f.endswith('overlays_static.c')) > 12 << 20:
        sys.exit('FAILED: a file was not cut')
    t = time.time()

    def build(path):
        return path, subprocess.run([compiler, '-O3', '-w', '-DPSX_CPS=1', '-I', str(tool / 'runtime/include'), '-c', path, '-o',
                                     path[:-2] + '.o'], capture_output=True, text=True, errors='replace')
    with ThreadPoolExecutor(2) as pool:
        for path, result in pool.map(build, files):
            if result.returncode:
                sys.exit(f'FAILED: {os.path.basename(path)}\n{result.stderr[:3000]}')
    print(f'compiled with {os.path.basename(compiler)} in {time.time() - t:.0f} s')
    shutil.rmtree(work, ignore_errors=True)
    print('race programs: PASS')


if __name__ == '__main__':
    main()
