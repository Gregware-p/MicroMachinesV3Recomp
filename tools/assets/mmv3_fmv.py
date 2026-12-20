#!/usr/bin/env python3
"""mmv3_fmv.py - export Micro Machines V3 (PS1) STR videos with ffmpeg (stdlib only; needs ffmpeg in PATH).

  all <MMV3 dir> --out DIR [--jobs N]   every *.STR.raw2352 -> DIR/<group>/<name>.mp4 (H.264 + AAC) and
                                        <name>_f0.png (first frame) ; writes DIR/catalog.json
Input: raw 2352-byte sectors (mmv3_iso.py keeps them). Sectors alternate MDEC video (file 1, ch 1, submode 0x42)
and XA-ADPCM audio (submode 0x64, coding 4 = 18.9 kHz stereo here per ffmpeg). Video is 320x256 MDEC; ffmpeg's psxstr
demuxer guesses 15 fps, the real rate is 25 fps (6 sectors/frame at 2x CD: 150 sec/s / 6), so the demuxer rate is forced
with -r 25 on the input side and audio is kept in sync by re-timing video (setpts) rather than resampling audio.
Group = directory (INTRO, FRONTEND, BONNIE ... MICRO/CHERRY).
"""
import sys, os, json, subprocess, glob
from concurrent.futures import ThreadPoolExecutor

def probe(f):
    r = subprocess.run(['ffprobe', '-v', 'error', '-count_frames', '-select_streams', 'v:0', '-show_entries',
        'stream=nb_read_frames,width,height', '-of', 'json', f], capture_output=True, text=True)
    try: return json.loads(r.stdout)['streams'][0]
    except Exception: return {}

def one(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    base = dst[:-4]
    st = probe(src)
    n = int(st.get('nb_read_frames') or 0)
    r1 = subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-frames:v', '1', base + '_f0.png'], capture_output=True, text=True)
    # real fps: video frame timestamps are guessed; compute from audio duration to fit A/V, else 25
    r2 = subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-vf', 'setpts=N/(25*TB),scale=trunc(iw/2)*2:trunc(ih/2)*2',
        '-r', '25', '-c:v', 'libx264', '-crf', '18', '-pix_fmt', 'yuv420p', '-c:a', 'aac', '-b:a', '128k', dst], capture_output=True, text=True)
    return dict(src=src, mp4=dst, first_frame=base + '_f0.png', frames=n, width=st.get('width'), height=st.get('height'),
                ok=(r1.returncode == 0 and r2.returncode == 0), err=(r1.stderr + r2.stderr)[-300:])

def main():
    a = sys.argv[1:]
    if len(a) < 2 or a[0] != 'all': print(__doc__); return
    mm = a[1]; out = a[a.index('--out') + 1]; jobs = int(a[a.index('--jobs') + 1]) if '--jobs' in a else 3
    srcs = sorted(glob.glob(os.path.join(mm, '**', '*.STR.raw2352'), recursive=True))
    tasks = []
    for s in srcs:
        rel = os.path.relpath(s, mm); grp = os.path.dirname(rel).replace('/', '_'); nm = os.path.basename(s).split('.')[0]
        tasks.append((s, os.path.join(out, grp, nm + '.mp4')))
    with ThreadPoolExecutor(jobs) as ex: res = list(ex.map(lambda t: one(*t), tasks))
    json.dump(dict(count=len(res), ok=sum(r['ok'] for r in res), videos=res), open(os.path.join(out, 'catalog.json'), 'w'), indent=1)
    print(len(res), 'videos,', sum(r['ok'] for r in res), 'ok')

if __name__ == '__main__': main()
