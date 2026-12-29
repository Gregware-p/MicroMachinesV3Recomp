# Asset tools

Helper scripts for Micro Machines V3 (PAL PS1, SLES-00016). Python 3, standard library only.
None of them ship or embed game data: they read files from your own disc.
Keep everything they extract or export outside this repository: it is game data.

| Script | Purpose |
|---|---|
| `mmv3_iso.py` | Extract the ISO9660 file system of a raw MODE2/2352 BIN (XA/STR kept as raw sectors) |
| `mmv3_dat.py` | Info, unpack, repack and check the sector-table DAT containers |
| `mmv3_gfx.py` | Export every texture (deduplicated PNGs + `catalog.json`), TIM and VRAM helpers |
| `mmv3_hdpack.py` | Make an HD texture pack for the game from your own disc (4 times larger, optional AI stage) |
| `mmv3_ramcheck.py` | Compare a RAM dump of a running race with the track DAT (layers, cells, props) |
| `mmv3_vramcheck.py` | Compare the VRAM built from a track DAT with a captured VRAM (texture pages, CLUTs, UVs) |
| `mmv3_model.py` | Export vehicles (8 paint skins), track props and whole track scenes (surface lattice + placed props) as textured OBJ + MTL, previews, primitive histogram |

## `mmv3_iso.py` - the disc
```bash
python3 tools/assets/mmv3_iso.py "Micro Machines V3.bin" disc/        # files + index.tsv
```
Plain files are written as 2048-byte data; XA and STR files (any Form 2 sector) as raw 2352-byte
sectors with the suffix `.raw2352`.

## `mmv3_dat.py` - DAT containers
```bash
python3 tools/assets/mmv3_dat.py info   disc/MMV3/MICRO/VEHICLES.DAT
python3 tools/assets/mmv3_dat.py unpack disc/MMV3/MICRO/VEHICLES.DAT --out veh/   # NN.bin (+ NN.pad, tail.pad)
python3 tools/assets/mmv3_dat.py repack veh/ --out VEHICLES.DAT                   # byte-identical if unchanged
python3 tools/assets/mmv3_dat.py check  disc/MMV3/MICRO/*.DAT disc/MMV3/MICRO/*/*.DAT
```
Sector 0 holds `{u32 size, u32 start_sector}` pairs. Entries are chunk lists (`u32 len` + data: TIM, TMD, VAB)
or, in track DATs, record streams (`u32 len, u32 type` + data). Verified: `check` reports 53 of 53 DATs
byte-identical (sector padding is not always zero, so it is kept in `.pad` files). Layouts are documented at
the top of the script. `FRONTEND/*.DAT` are not tables; they are scanned for TIMs.

## `mmv3_gfx.py` - textures
```bash
python3 tools/assets/mmv3_gfx.py textures disc/MMV3 --out textures/   # PNGs per family + catalog.json
python3 tools/assets/mmv3_gfx.py tim some.tim --out tim.png
```
Every TIM of every DAT (track graphics sections, car skins, screens, FRONTEND by scan). One PNG per distinct
(pixels, palette) pair, deduplicated by hash. `catalog.json` lists per texture the hash, size, depth, VRAM x/y,
CLUT position and every source (file, entry, index, section), plus the count per family.

## `mmv3_hdpack.py` - an HD texture pack made from your disc
The easy way: turn on **HD Textures (from your disc)** in the launcher's **Mods** page. The launcher runs this tool for
you right away; press Play when it has finished. The commands below do the same by hand.

```bash
python3 tools/assets/mmv3_hdpack.py "Micro Machines V3.cue" --out mods/texture-packs/SLES-00016-dualpass
python3 tools/assets/mmv3_hdpack.py "Micro Machines V3.cue" --out mods/texture-packs/SLES-00016-dualpass --ai
```
With a setup kit, first build the game with the setup program, then run this in the kit's folder (on Windows type `python` instead of `python3`):

```bash
python3 tools/assets/mmv3_hdpack.py "path/to/Micro Machines V3.cue" --out build-release/mods/texture-packs/SLES-00016-dualpass
```

From source, run it in the folder of the game's executable as shown above. Then turn
**HD Textures (from your disc)** on in the launcher's **Mods** page, with the OpenGL renderer and an internal resolution of 4x or more.

- Stage 1, always: every texture is enlarged 4 times with rounded outlines (Scale2x with a colour tolerance). Nothing to install.
- Stage 2, with `--ai`: stage 1 at 2x, then the x2 `realesr-animevideov3` model of
  [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN/releases/tag/v0.2.5.0) on that clean picture. `--ai` alone downloads
  Real-ESRGAN once (about 50 MB) and checks its SHA-256; `--ai <folder>` uses a copy you already have. It needs a GPU with
  Vulkan or Metal. The model alone, on the raw pixels, breaks small letters and wipes out faint patterns; starting from
  stage 1 avoids both.
- On an Apple M1: under a minute and 20 MB for stage 1, a few minutes and 200 MB with both stages.
- A palette that is only made while the game runs (fades, highlights) uses the stage 1 picture.
- Flat-coloured polygons have no texture, so a pack does not change them.

The pack is made from the game's artwork: keep it on your machine and do not share it.

## `mmv3_model.py` - models
```bash
python3 tools/assets/mmv3_model.py export vehicles disc/MMV3 --out models/            # 32 cars x 8 paint skins
python3 tools/assets/mmv3_model.py export tracks   disc/MMV3 --out models/            # props of each track (slotNNN groups)
python3 tools/assets/mmv3_model.py export scenes   disc/MMV3 --out models/            # tracks/<NAME>/scene.obj (surface + props)
python3 tools/assets/mmv3_model.py preview scene   disc/MMV3 LAB/LAB1 --out top.png --size 1100   # textured top view
python3 tools/assets/mmv3_model.py preview vehicle disc/MMV3 24 --skin 3 --out car.png  # top / rear / side
python3 tools/assets/mmv3_model.py preview track   disc/MMV3 BEACH/BEACH1 --out t.png   # contact sheet of the props
python3 tools/assets/mmv3_model.py modes disc/MMV3 --out x                              # primitive mode histogram
```
Standard Sony TMD models. Each (texture page, CLUT) pair a primitive uses becomes one 256x256 PNG decoded from a
model of VRAM that holds the model's own TIMs at their own x,y; the MTL maps them. OBJ is Y-up with `v x y z r g b`
vertex colours. A car's 8 paint variants are 16-colour palettes written over the base CLUT at VRAM (0,0).
`export tracks` writes the scenery props alone (group `slotNNN`, slot number = model id; empty slots skipped; type-1
animation sections take no slot number). `export scenes` writes `scene.obj`: every surface layer is a lattice of textured
quads (tile = one 64x64 TIM of entry 0, heights from the cells, placed by the layer's pos/rot), and every prop record
instances its TMD at its position (rotation about Z). The trailer layout is documented at the top of `mmv3_model.py`;
the per-cell pattern indices (surface/collision data) are parsed but not exported.

Keep extracted and exported output outside any repository: it is game data.

## `mmv3_fe.py` - front-end and screen data
```bash
python3 tools/assets/mmv3_fe.py export disc/MMV3 --out out/frontend --textures out/textures/catalog.json
python3 tools/assets/mmv3_fe.py sheet    disc/MMV3 --out out/frontend/contact_sheet_images.png
python3 tools/assets/mmv3_fe.py tmdsheet disc/MMV3 --out out/frontend/contact_sheet_models.png
```
FRONTEND/*.DAT and MICRO/PRERACE|PRESENT|RESULTS|TROPHY.DAT are recursive chunk lists (`{u32 len; payload}`, len 0 = empty slot,
leaf = TIM or TMD, otherwise a nested list). All 11 files parse to the last byte with no unknown block. `export` writes PNGs
(`img/`, only what `textures/catalog.json` does not already hold; hashes are reused), textured OBJ/MTL for every TMD (`models/`) and
`catalog.json` (source, path = slot indices, absolute offset, kind, size, VRAM x/y, CLUT, palettes, per-file coverage).
It loads `mmv3_model.py` as a library by running its source minus the trailing `main()` (that file calls `main()` at import).

## `mmv3_fmv.py` - FMV
```bash
python3 tools/assets/mmv3_fmv.py all disc/MMV3 --out out/fmv --jobs 3     # needs ffmpeg
```
84 `*.STR.raw2352` -> `<group>/<name>.mp4` (H.264 + AAC, forced 25 fps: ffmpeg's psxstr demuxer guesses 15) + `<name>_f0.png` + catalog.json.

## `mmv3_sound.py` - sound and music
```bash
python3 tools/assets/mmv3_sound.py all  disc/MMV3 --out out/sound            # everything + catalog.json (about 4 min, 7 jobs)
python3 tools/assets/mmv3_sound.py xa   disc/MMV3/MICRO/TUNES.XA.raw2352 --out o/   # XA / STR audio, one WAV per channel clip
python3 tools/assets/mmv3_sound.py vab  disc/MMV3/MICRO/TT.SND --vb disc/MMV3/MICRO/TT.VB --out o/   # one WAV per VAG
python3 tools/assets/mmv3_sound.py vab  disc/MMV3/MICRO/BREAKY/BREAKY.VH --out o/   # VH + sibling .VB
python3 tools/assets/mmv3_sound.py scan disc/MMV3 [--extract o/]             # list every pBAV / pQES
```
- XA/STR: sectors with the audio bit, grouped by (file, channel, coding) and cut at EOF; rate and stereo come from
  the coding byte (37800 / 18900 Hz); output `<path>_ch<N>.wav`, per-channel stats (duration, peak, clipping,
  `silent`) in the catalog.
- VAB: VH+VB, SND+VB (SND = VAB header + `pQES` sequences, exported as `.mid`), and VABs embedded in
  VEHICLES.DAT and the FRONTEND/INTRO EXEs (header + body in one blob). One WAV per VAG named
  `<bank>_<program>_<tone>.wav`; a VAG shared by several tones is written once (`also_used_by` in the catalog).
  VEHICLES.DAT engine VAGs have their ADPCM blocks at +4 (mod 16); the tool detects it (`align` in the catalog).
- A VB has no sample rate: default 44100 Hz (`rate_assumed`), `center` / `shift` / ADSR are in the catalog to retune.
  Loops: WAV `smpl` chunk, `loop` / `loop_start` in the catalog.
- Formats are documented at the top of the script. No game data inside; stdlib only.

## `mmv3_ramcheck.py` - RAM ground truth
```bash
python3 tools/assets/mmv3_ramcheck.py race.bin --mmv3 disc/MMV3 [--dat BREAKY/BREAKY1] [--json out.json]
```
Input: a 2 MB main-RAM dump from 0x80000000. Locates the loaded track layers and props and diffs them with what `mmv3_model.py` computes from the DAT. The RAM layout is documented at the top of the script.

## `mmv3_vramcheck.py` - VRAM ground truth
```bash
python3 tools/assets/mmv3_vramcheck.py vram.bin --dat BREAKY/BREAKY1 --mmv3 disc/MMV3
```
Input: a 1024x512 u16 little-endian VRAM capture. Reports differing TIM rectangles and, for every textured prop primitive, the texels that decode differently through the built and the captured VRAM.
