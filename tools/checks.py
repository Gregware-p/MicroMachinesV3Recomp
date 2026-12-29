#!/usr/bin/env python3
# shared from BenGlut/DragonBallFinalBoutRecomp, v2. Copy it as it is; ask for changes there.
"""checks.py [folder]: quick checks of a game repository, without a build and without game data. Also run on GitHub (checks.yml).

pins          framework_pins.txt names the commits of the psxrecomp and recomp-ui submodules
version       VERSION is x.y.z, not older than the newest tag, and CHANGELOG.md (when there is one) speaks of it
placeholders  no @WORD@ left in a text; the templates in packaging/ are filled when a kit is made
links         relative links, anchors and pictures of every Markdown page exist
files         no disc image, memory card or BIOS, and no file above 5 MB
"""
import os, re, subprocess, sys

ROOT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
MAX = 5_000_000
GAME = {'.bin', '.cue', '.iso', '.img', '.chd', '.ecm', '.pbp', '.mcd', '.mcr', '.mds', '.mdf', '.sub', '.ccd'}
ENGINE = {'@TITLE@', '@BUILD@', '@GENERATED@', '@ENGINE@'}       # psxrecomp fills these in title.toml
errors = []

def git(*a): return subprocess.run(['git', '-C', ROOT, *a], capture_output=True, text=True, encoding='utf-8', check=True).stdout
def err(check, text): errors.append(check); print(f'{check}: {text}')
def read(p):
    with open(os.path.join(ROOT, p), encoding='utf-8') as f: return f.read()

tracked = [p for p in git('ls-files', '-z').split('\0') if p and os.path.isfile(os.path.join(ROOT, p))]
folders = {os.path.dirname(p) for p in tracked}; folders |= {f[:i] for f in folders for i, c in enumerate(f) if c == '/'}
submodules = {l.split('\t')[1]: l.split()[1] for l in git('ls-files', '-s').splitlines() if l.startswith('160000')}

def pins():
    named = dict(re.findall(r'^([\w-]+)=([^\n]*)$', read('framework_pins.txt'), re.M))
    for name in ('psxrecomp', 'recomp-ui'):
        m = re.match(r'([0-9a-f]{7,40}) \(([0-9a-f]{40})\)', named.get(name, ''))
        if not m: err('pins', f'framework_pins.txt has no line "{name}=<short> (<40 digits>)"')
        elif name not in submodules: err('pins', f'{name} is not a submodule')
        elif m[2] != submodules[name] or not m[2].startswith(m[1]): err('pins', f'{name} is at {submodules[name]}, framework_pins.txt says {m[1]} ({m[2]})')

def version():
    v = read('VERSION').strip()
    if not re.fullmatch(r'\d+\.\d+\.\d+', v): return err('version', f'VERSION is "{v}", not x.y.z')
    number = lambda s: tuple(map(int, s.split('.')))
    tags = [t[1:] for t in git('tag', '-l', 'v*').split() if re.fullmatch(r'v\d+\.\d+\.\d+', t)]
    if tags and number(v) < max(map(number, tags)): err('version', f'VERSION is {v}, older than the tag v{max(tags, key=number)}')
    if 'CHANGELOG.md' in tracked and not re.search(rf'^##.*\b{re.escape(v)}\b', read('CHANGELOG.md'), re.M): err('version', f'CHANGELOG.md has no title for {v}')

def placeholders():
    for p in tracked:
        if p.startswith('packaging/') or not p.endswith(('.md', '.txt', '.toml')) or p.endswith('CMakeLists.txt'): continue
        for n, line in enumerate(read(p).split('\n'), 1):
            for w in re.findall(r'(?<![\w`])@[A-Z][A-Z0-9_]*@', line):
                if p != 'title.toml' or w not in ENGINE: err('placeholders', f'{p}:{n} {w}')

def prose(text):                                        # the page without its code, line numbers kept
    text = re.sub(r'^( *)(```+|~~~+).*?^ *\2', lambda m: '\n' * m[0].count('\n'), text, flags=re.M | re.S)
    return re.sub(r'`[^`\n]*`', lambda m: 'x' * len(m[0]), text)

def anchors(text):                                      # the way GitHub names titles
    seen, out = {}, set(re.findall(r'(?:id|name)="([^"]+)"', text))
    for t in re.findall(r'^#{1,6} +(.+?)(?: +#+)? *$', re.sub(r'^( *)(```+|~~~+).*?^ *\2', '', text, flags=re.M | re.S), re.M):
        t = re.sub(r'!?\[([^\]]*)\]\([^)]*\)|<[^>]+>', lambda m: m[1] or '', t)
        s = re.sub(r'[^\w\- ]', '', t.strip().lower()).replace(' ', '-'); n = seen.get(s, 0); seen[s] = n + 1
        out.add(f'{s}-{n}' if n else s)
    return out

def links():
    for p in (p for p in tracked if p.endswith('.md')):
        text = prose(read(p))
        for m in re.finditer(r'\]\(\s*<?([^)\s>]+)|(?:href|src|srcset)="([^"]+)"|^\[[^\]]+\]: +(\S+)', text, re.M):
            url = m[1] or m[2] or m[3]; where = f'{p}:{text.count(chr(10), 0, m.start()) + 1}'
            if re.match(r'[a-z][a-z0-9+.-]*:|//', url, re.I): continue
            path, _, anchor = url.partition('#'); path = path.split('?')[0].replace('%20', ' ')
            full = os.path.normpath(path.lstrip('/') if path.startswith('/') else os.path.join(os.path.dirname(p), path)).replace('\\', '/') if path else p
            if full.startswith('..'): continue                    # ../../releases: a page of GitHub, not a file
            if any(full == s or full.startswith(s + '/') for s in submodules): continue
            if full not in tracked and full not in folders and full != '.': err('links', f'{where} {url} does not exist')
            elif anchor and full.endswith('.md') and anchor.lower() not in anchors(read(full)): err('links', f'{where} {url}: no such title')

def files():
    for p in tracked:
        size = os.path.getsize(os.path.join(ROOT, p))
        if size > MAX: err('files', f'{p} is {size / 1e6:.1f} MB, more than {MAX / 1e6:.0f}')
        if os.path.splitext(p)[1].lower() in GAME or re.search(r'(^|/)scph\d+', p, re.I): err('files', f'{p} looks like game data')

for check in (pins, version, placeholders, links, files):
    before = len(errors)
    try: check()
    except FileNotFoundError as e: err(check.__name__, f'{os.path.relpath(e.filename, ROOT)} is missing')
    if len(errors) == before: print(f'{check.__name__}: OK')
sys.exit(1 if errors else 0)
