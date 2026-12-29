"""Let the setup compile the two race functions that High Frame Rate changes.

The setup compiles the race programs of the disc. High Frame Rate replaces 22
instructions in two functions of each, so those two ran in the interpreter
until the game had compiled them in the background: the first races with the
mod were slow. This writes aot/hfr/ (the package's own replacement
instructions, no disc data) and the entries of aot/overlays.json that name
the two functions of each language with the replacements applied.

  aot.py <folder with MICRO.ENG, .FRA, .GER, .ITA, .SPA from the disc>

Run it again after a change of tools/hfr/prepare.py or package.toml;
test_hfr.py compares aot/hfr/ with what prepare.py generates.
"""

import hashlib
import json
import sys
from pathlib import Path

from prepare import GAME, LAYOUTS, _segments, digest, prepare_package

FOLDER = GAME / "aot/hfr"
VIEW = "high-frame-rate"
BASE, HEADER = 0x80013A40, 0x800
# Start of the function before the first replaced instruction, and its size.
VEHICLES = (0xBC, 0xF0)  # active-car limit
LOOP = (0x3AC, 0x594)  # race loop


def functions(lang, stock):
    """(address, bytes with the replacements) of the two changed functions."""
    layout = LAYOUTS[lang]
    late = 0x80000000 | layout.pc
    ram = late - layout.late  # disc_user offset to RAM address, one extent per file
    image = bytearray(stock)
    changed = set()
    for i, (offset, before, after) in enumerate(_segments(lang)):
        if not i:
            continue  # the restaurant table is data
        at = offset + ram - BASE + HEADER
        if image[at : at + len(before)] != before:
            raise ValueError(f"MICRO.{lang}: unexpected bytes at {offset + ram:#x}")
        image[at : at + len(after)] = after
        changed.update(range(offset + ram, offset + ram + len(after), 4))
    spans = []
    for first, (back, size) in ((layout.threshold + ram, VEHICLES), (late, LOOP)):
        start = first - back
        at = start - BASE + HEADER
        spans.append((start, bytes(image[at : at + size])))
        changed -= set(range(start, start + size, 4))
        if image[at + size - 8 : at + size - 4] != bytes.fromhex("0800e003"):
            raise ValueError(f"MICRO.{lang}: {start:#x} does not end with jr ra")
    if changed:
        raise ValueError(f"MICRO.{lang}: replacement outside the two functions")
    return spans


def main(folder):
    for old in FOLDER.glob("*"):
        old.unlink()
    prepare_package(FOLDER, ".words")
    manifest = (FOLDER / "manifest.toml").read_bytes()
    extents = []
    for lang in LAYOUTS:
        for address, body in functions(lang, (folder / f"MICRO.{lang}").read_bytes()):
            extents.append(
                dict(
                    file=f"MMV3/MICRO/MICRO.{lang}",
                    file_offset=hex(HEADER),
                    base=hex(BASE),
                    address=hex(address),
                    size=hex(len(body)),
                    sha256=hashlib.sha256(body).hexdigest(),
                    load_addr=hex(address),
                    entries=[hex(address)],
                )
            )
    for name in ("overlays.json", "overlays.full.json"):
        path = GAME / "aot" / name
        profile = json.loads(path.read_text(encoding="utf-8"))
        images = [i for i in profile["images"] if i.get("mod_package") != VIEW]
        had = sum(len(i["extents"]) for i in profile["images"] if i not in images)
        images.append(dict(method="fixed_address_extents", mod_package=VIEW, allow_missing=True, extents=extents))
        profile["images"] = images
        profile["mod_packages"] = [
            dict(
                name=VIEW,
                manifest="aot/hfr/manifest.toml",
                manifest_sha256=digest(manifest),
                id="mmv3.high-frame-rate",
                version="1.0.0",
                features={"high-frame-rate": {"mode": "smooth"}},
                plugins=["mmv3.high-frame-rate"],
            )
        ]
        profile["expected_records"] += len(extents) - had
        path.write_text(json.dumps(profile, indent=1) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
