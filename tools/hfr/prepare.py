"""Prepare title-local sources for MMV3. Runs at configure time, never in game."""

import argparse
import hashlib
import json
import re
from pathlib import Path
from typing import NamedTuple

HERE = Path(__file__).resolve().parent
GAME = HERE.parents[1]
HFR = GAME / "mods/plugins/hfr"
PACKAGE = "mmv3.high-frame-rate/1.0.0"
# The two European pressings of SLES-00016: with and without the error codes of
# their Form 2 sectors. The game data is the same, so the same bytes are replaced.
DISCS = (
    "40e5f3abe69e3fff1685fd2e3589843a1072829add0390a8ae90371706438887",
    "b165c844493a4ef10e491e24dfe195324e46c68b6b60d793e372476450e519cd",
)


def write(path, data):
    if isinstance(data, str):
        data = data.encode("utf-8")
    if path.is_symlink() or (path.is_file() and path.stat().st_nlink > 1):
        raise ValueError(f"Refusing to overwrite a linked output: {path}")
    if path.is_file() and path.read_bytes() == data:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def digest(data):
    return hashlib.sha256(data).hexdigest()


class PalLayout(NamedTuple):
    """Layout of one localized PAL executable."""

    # Byte offsets in disc_user, excluding sector headers.
    restaurant: int
    threshold: int
    late: int
    # GP offset, then RAM addresses without the KSEG0 segment.
    catch: int
    pc: int
    vsync: int
    counter: int
    finish: int


# fmt: off
LAYOUTS = {
    "ENG": PalLayout(159543697, 159030844, 159216148, 0x06D8, 0x4EC54, 0x8BF1C, 0x778C, 0x20200),
    "FRA": PalLayout(161344085, 160831212, 161016516, 0x06E0, 0x4ED04, 0x8BFE0, 0x7850, 0x202B0),
    "GER": PalLayout(163144173, 162631316, 162816620, 0x06CC, 0x4ECAC, 0x8BF78, 0x77E8, 0x20258),
    "SPA": PalLayout(164944865, 164431920, 164617224, 0x06C8, 0x4EE48, 0x8C16C, 0x79DC, 0x203F4),
    "ITA": PalLayout(166745297, 166232128, 166417432, 0x06CC, 0x4EE58, 0x8C25C, 0x7ACC, 0x20404),
}
# fmt: on


def _race(lang):
    """Emit guarded replacements relative to the language-specific race loop."""
    layout = LAYOUTS[lang]
    threshold, late, catch = layout.threshold, layout.late, layout.catch
    pc, vsync, counter, finish = layout.pc, layout.vsync, layout.counter, layout.finish
    last = catch - 0x34
    query = 0x0C000000 | (vsync >> 2)

    # One step per PAL tick for up to eight vehicles. Keep controller reads intact.
    yield threshold, [0x28420005], [0x28420009]

    # Repurpose the overwritten late-frame block for the two calls. Mark the
    # race in the free header word at +0x10 (MICRO base 0x80013a40).
    yield late - 0x2A0, [query], [0x0C000000 | (pc >> 2)]
    yield (
        late + 0x14C,
        [0x0C000000 | (finish >> 2), 0],
        [0x0C000000 | ((pc + 12) >> 2), 0x3C088001],
    )
    # fmt: off
    yield late, [
        0x8F820000 | catch, 0, 0x1040001B, 0x24420001, 0x3C02800C,
    ], [
        0x3C088001, 0x08000000 | (vsync >> 2), 0xAD083A50,
        0x08000000 | (finish >> 2), 0xAD003A50,
    ]

    # v0 holds VBlank. On the first draw s2 has no previous sample. Wait for a
    # tick if needed, catch up only for unsigned deltas greater than one.
    yield late - 0x20, [
        0x8F820000 | (catch - 0x10), 0, 0x14540026, 0,
        0x8F820000 | last, 0, 0x10520019,
    ], [
        0x1260001F, 0, 0x1052001D, 0x00521023,
        0x0282102B, 0x1000003D, 0xAF820000 | catch,
    ]

    # Wait on the RAM counter after the original VSync(-1) sample. Keep the
    # load delay slot and final VSync call.
    yield late + 0xC8, [
        query, 0x2404FFFF, 0xAF820000 | last, query, 0x2404FFFF,
        0x8F830000 | last, 0, 0x1043FFFB, 0,
    ], [
        0x8F820000 | last, 0x3C08800A, 0, 0x8D030000 | counter, 0,
        0x1062FFFD, 0, 0, 0,
    ]
    # fmt: on


def _words(words):
    return b"".join(w.to_bytes(4, "little") for w in words)


def _segments(lang):
    yield LAYOUTS[lang].restaurant, bytes([2]) * 4, bytes([1]) * 4
    for offset, before, after in _race(lang):
        yield offset, _words(before), _words(after)


def prepare_package(folder, suffix=".bin"):
    """Generate just the replacement instructions. No player disc is read."""
    text = (HERE / "package.toml").read_text(encoding="utf-8")
    target = 'game_id = "SLES-00016"'
    if text.count(target) != 1 or "disc_sha256" in text:
        raise ValueError("Expected one unbound PAL target in package.toml")
    text = text.replace(
        target, "\n\n[[target]]\n".join(f'{target}\ndisc_sha256 = "{disc}"' for disc in DISCS)
    )
    for lang in LAYOUTS:
        for i, (offset, before, after) in enumerate(_segments(lang)):
            if len(before) != len(after):
                raise ValueError(f"PAL overlay changes size in {lang} at {offset}")
            filename = f"{lang}-{offset}{suffix}"
            write(folder / filename, after)
            # The restaurant table is common. Only the full modes change
            # the active-car limit and the wait loop.
            for mode in ("all", "smooth") if i else (None,):
                text += f'''
[[overlay]]
feature = "high-frame-rate"
target = "disc_user"
offset = {offset}
file = "{filename}"
expected_sha256 = "{digest(before)}"
sha256 = "{digest(after)}"
'''
                if mode:
                    text += f'when = {{ mode = "{mode}" }}\n'
    write(folder / "manifest.toml", text)


def apply_edits(original, edits, filename):
    """Apply exact, ordered context replacements to a build copy.

    Only the old and new blocks of each unified diff hunk are used. Never
    approximate a match or modify a checkout when a framework pin changes.
    """
    chunks = []
    pos = 0
    header = f"--- a/{filename}\n+++ b/{filename}\n"
    if not edits.startswith(header):
        raise ValueError(f"Invalid integration header for {filename}")
    hunks = re.split(r"^@@ -", edits[len(header) :], flags=re.MULTILINE)
    if hunks[0] or len(hunks) == 1:
        raise ValueError(f"Missing integration edits for {filename}")
    for hunk in hunks[1:]:
        location, _, body = hunk.partition("\n")
        counts = re.fullmatch(r"\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@", location)
        if not counts:
            raise ValueError(f"Invalid integration hunk for {filename}")
        lines = body.splitlines(keepends=True)
        if any(line != "\n" and line[0] not in " +-" for line in lines):
            raise ValueError(f"Invalid context in {filename}")
        old = "".join(line[1:] or "\n" for line in lines if line[0] != "+")
        new = "".join(line[1:] or "\n" for line in lines if line[0] != "-")
        if (len(old.splitlines()), len(new.splitlines())) != (
            int(counts[1] or 1),
            int(counts[2] or 1),
        ):
            raise ValueError(f"Incomplete integration hunk for {filename}")
        start = original.find(old, pos)
        if not old or start < 0 or original.find(old, start + 1) >= 0:
            raise ValueError(
                f"Review {filename} against the framework pin near {old[:100]!r}"
            )
        chunks.extend((original[pos:start], new))
        pos = start + len(old)
    chunks.append(original[pos:])
    return "".join(chunks)


def embed_shaders():
    """Use one mode table on the CPU and GPU, after the #version directive."""
    modes = (HFR / "modes.inc").read_text(encoding="utf-8")
    for path in sorted((HFR / "shaders").iterdir()):
        if path.suffix not in {".frag", ".vert"}:
            continue
        code = path.read_text(encoding="utf-8")
        if path.stem in ("layers", "menus"):
            head, body = code.split("\n", 1)
            code = head + "\n" + modes + "\n" + body
        yield f"static const char *const {path.stem} = {json.dumps(code)};\n"


def prepare(runtime, build):
    runtime = runtime.resolve()
    build = build.resolve()
    # In particular, a build at runtime.parent would target the original
    # runtime/src files. Check the actual output path before writing anything.
    output = (build / "src").resolve()
    if (
        build == GAME
        or build.is_relative_to(GAME / "mods")
        or build.is_relative_to(runtime)
        or output == runtime
        or output != build / "src"
    ):
        raise ValueError("High Frame Rate needs a separate binary directory")
    generated = {}
    for filename in (
        "main.cpp",
        "gte.cpp",
        "mod_runtime.cpp",
        "gpu_gl_renderer.c",
        "gpu_render.c",
        "render_thread.c",
        "interrupts.c",
    ):
        source = (runtime / filename).read_text(encoding="utf-8")
        edits = (HERE / "runtime" / (filename + ".diff")).read_text(encoding="utf-8")
        generated[filename] = apply_edits(source, edits, filename)
    wrapper = (runtime / "interrupts_block_audio.c").read_text(encoding="utf-8")
    if wrapper.count('#include "interrupts.c"') != 1:
        raise ValueError("Review the block audio scheduler against the framework pin")
    generated["interrupts_block_audio.c"] = wrapper
    generated["hfr_shaders.h"] = "".join(embed_shaders())
    # A changed framework pin must fail before updating any translation unit.
    for filename, text in generated.items():
        write(output / filename, text)
    # The framework still stages and audits a single complete title catalog.
    catalog = GAME / "mods/preloaded"
    files = {
        p.relative_to(catalog): p.read_bytes()
        for p in sorted(catalog.rglob("*"))
        if p.is_file()
    }
    # A removed package must disappear from the catalog on reconfiguration.
    layout = digest("\n".join(p.as_posix() for p in files).encode())[:12]
    dest = build / ("catalog-" + layout)
    for rel, data in files.items():
        write(dest / rel, data)
    prepare_package(dest / "packages" / PACKAGE)
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runtime", type=Path)
    parser.add_argument("build", type=Path)
    args = parser.parse_args()
    print(prepare(args.runtime, args.build).as_posix())
