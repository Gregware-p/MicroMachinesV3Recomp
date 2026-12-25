<h1 align="center">Micro Machines V3 Recompiled</h1>

<p align="center">
  <b>The 1997 PlayStation classic, running as a native game on your computer.</b><br>
  Widescreen, high resolution, HD textures, smoother motion, up to 8 players. Built from <i>your own</i> disc.
</p>

<p align="center">
  <a href="https://github.com/BenGlut/MicroMachinesV3Recomp/releases/latest"><img src="https://img.shields.io/github/v/release/BenGlut/MicroMachinesV3Recomp?label=download&style=for-the-badge&color=2f6fd6" alt="Download the latest release"></a>
  <a href="https://github.com/BenGlut/MicroMachinesV3Recomp/releases"><img src="https://img.shields.io/github/downloads/BenGlut/MicroMachinesV3Recomp/total?style=for-the-badge&color=555" alt="Downloads"></a>
</p>

<p align="center">
  <b>First time?</b> The step-by-step guide:
  <a href="https://benglut.github.io/Recomp-Playstation-Games-PSX/games/micro-machines-v3/">English</a> ·
  <a href="https://benglut.github.io/Recomp-Playstation-Games-PSX/fr/games/micro-machines-v3/">Français</a> ·
  <a href="https://benglut.github.io/Recomp-Playstation-Games-PSX/de/games/micro-machines-v3/">Deutsch</a> ·
  <a href="https://benglut.github.io/Recomp-Playstation-Games-PSX/es/games/micro-machines-v3/">Español</a> ·
  <a href="https://benglut.github.io/Recomp-Playstation-Games-PSX/it/games/micro-machines-v3/">Italiano</a>
</p>

<p align="center">
  <img src="docs/screenshots/race.gif" alt="A demo race along the edge of a billiard table, recompiled, in 16:9" width="860">
</p>

> [!IMPORTANT]
> **You need your own copy of the game.** This project contains no game code or data. On the
> first start, the game is built on your computer from your disc image.

## What it adds

The game plays as it did in 1997, in its five languages. Everything below is optional: turn on what you like in the
launcher's **Mods** and **Settings** pages.

| | |
|---|---|
| **Widescreen 16:9** | See more of the table at the sides, with no stretching |
| **High resolution** | Up to 4K and beyond, with anti-aliasing and texture filtering |
| **[HD textures](#hd-textures)** | Every texture 4 times larger, made on your computer from your own disc |
| **High Frame Rate** | Every race at full speed, with extra frames in between for smoother motion |
| **Up to 8 players** | Eight controllers on one computer |
| **More cars** | Challenge races with up to 8 cars instead of 5 |
| **Golden Grommet cup** | Challenge groups raced as a points cup |
| **Hidden stages** | 13 tracks the single-player Challenge never shows |
| **Race zoom** | Three camera distances, changed during the race |

It is not an emulator: the game's code is translated to C and compiled for your computer, so races run natively at the
original 50 Hz. The framework that does this is [psxrecomp](https://github.com/RetroPortingToolKit/psxrecomp).

## Contents

- [What it adds](#what-it-adds)
- [Play in four steps](#play-in-four-steps)
- [Once it is installed](#once-it-is-installed)
- [The mods](#the-mods)
- [HD textures](#hd-textures)
- [Troubleshooting](#troubleshooting)
- [Screenshots](#screenshots) and [status](#status)
- [Contributors and credits](#contributors-and-credits)
- For developers: [building from source](#building-from-source), [framework](#framework),
  [repository layout](#repository-layout), [asset tools](#asset-tools)
- [License](#license) and [legal](#legal)

## Play in four steps

### 1. Download the game for your system

| <img src="https://img.shields.io/badge/-macOS-000000?style=flat-square&logo=apple&logoColor=white" alt="macOS"> | <img src="https://img.shields.io/badge/-Windows-0078D6?style=flat-square&logo=windows&logoColor=white" alt="Windows"> | <img src="https://img.shields.io/badge/-Linux-FCC624?style=flat-square&logo=linux&logoColor=black" alt="Linux"> |
|:---:|:---:|:---:|
| Apple Silicon (M1 or newer), macOS 13+ | Windows 10 / 11, 64-bit | x64 |
| `…-macos-arm64.zip` | `…-windows-x64.zip` | `…-linux-x64.zip` |
| **Tested** | Built and checked automatically, not yet played | Built and checked automatically, not yet played |

All three are on the **[latest release page](https://github.com/BenGlut/MicroMachinesV3Recomp/releases/latest)**
(about 55 MB). Unzip it into a folder of its own, for example `Documents/Micro Machines V3`.

### 2. Have your disc image ready

You need the **European (PAL) disc, SLES-00016**, as a **CUE + BIN** image (a `.chd` works too):

```
Micro Machines V3 (Europe) (En,Fr,De,Es,It) (EDC).cue
Micro Machines V3 (Europe) (En,Fr,De,Es,It) (EDC).bin
```

To make one from your own disc, use [redumper](https://github.com/superg/redumper) with a CD
drive. Keep the `.cue` and the `.bin` side by side.

### 3. Install the build tools (once)

The game is compiled on your computer, so it needs a C compiler and a few tools. You do this
only once.

| System | What to do |
|---|---|
| **macOS** | Open **Terminal** and run the two lines below. The first one opens an Apple installer: click *Install*. The second needs [Homebrew](https://brew.sh). |
| **Windows** | Nothing: on the first start, the setup offers to download a portable toolchain (CMake, Clang, Python) for you. |
| **Linux** | Install `cmake`, `ninja`, `python3` and `gcc`/`g++` (or `clang`) from your package manager. |

```bash
xcode-select --install
```

```bash
brew install cmake ninja
```

### 4. Start the game and let it build itself

1. In the folder you unzipped, open **`Micro_Machines_V3`** (`Micro_Machines_V3.exe` on Windows).
2. The **First-run setup** opens:
   - **PlayStation BIOS**: leave it as it is. The free OpenBIOS is included; no BIOS file needed.
   - **Disc image**: click **Browse Disc** and choose your `.cue` file.
   - Click **Generate & rebuild…**
3. Wait while the game is built: about **2 minutes** on an Apple Silicon Mac. The launcher then
   restarts by itself.
4. Click **▶ PLAY**. Enjoy!

<p align="center">
  <img src="docs/screenshots/first-run-setup.png" alt="The First-run setup: BIOS (optional), disc image, Generate & rebuild" width="620">
</p>

> [!TIP]
> **macOS says the app "cannot be opened" or "is damaged"?** The download is not signed by
> Apple. In Terminal, run this once on the folder you unzipped (adjust the path), then open
> the game again:
> ```bash
> xattr -dr com.apple.quarantine ~/Documents/"Micro Machines V3"
> ```

## Once it is installed

- **Start the game**: open `Micro_Machines_V3` again; it goes straight to the launcher.
- **Turn on a mod**: launcher → **Mods**. The mods of this game are off at first. See [the mods](#the-mods).
- **Resolution, filtering, controllers**: launcher → **Settings**. Tick *Skip launcher on
  boot* to go straight into the game next time.
- **3 to 8 controllers**: launcher → **Settings** → **General** → **Input** → turn on *Multitap*
  (leave *Multitap analog* off), then give each player a controller. In the game's MULTI PLAYER
  and TEAMS menus, move to the ► arrow and press Cross to add cars, then choose OK.
- **Your saves** (`card1.mcd`, `card2.mcd`) live in `build-release/saves`, inside the kit's folder.
  If that folder does not exist, look in `saves` at the top of the kit's folder.
- **The first minutes are a little slower**: menus and each new circuit are compiled in the
  background the first time you see them, then cached.
- **A new version**: unzip it into a new folder and run the setup again with your disc. Then
  quit the game and copy the two card files from the old kit into the new kit's
  `build-release/saves`. Keep the old folder until you have seen your saves in the new version.

## The mods

Each one has its own switch in the launcher's **Mods** page.

- **Widescreen.** Races show more of the table at the sides: the floor and the ground patches are widened, not
  stretched. Menus, the pre-race screen and the Prize Car stay 4:3, and animated side shutters close and open over
  the picture when a race starts and ends.
- **High Frame Rate** (experimental, by [Gregware-p](https://github.com/Gregware-p)). The original game runs most
  races at 50 steps per second, but halves that on the restaurant tracks and in multiplayer races with five or more
  vehicles. The mod keeps all of them at 50, and can draw interpolated frames in between (100 to 1000 per second,
  OpenGL) in races and menus. Three modes, described in [tools/hfr](tools/hfr/README.md). Offline only.
- **More cars in Challenge.** Pick 6, 7 or 8 cars: the four original opponents plus the characters not already
  racing, all different. Results, lives and game over work as usual.
- **Race zoom.** Pick the distance a race starts with: Close, Normal (the original) or Far. During a race, **Select**
  switches between them. The scenery at the edges is still drawn with the far camera, widescreen included. Netplay
  matches keep the original camera.
- **Hidden stages.** The single-player Challenge never visits 14 of the game's 43 tracks. Once ROCK HARD is won, three
  secret groups bring 13 of them, with ROCK HARD opponent speeds: SECRET 1 (4 races), SECRET 2 (5) and SECRET 3 (4). They
  take the place of BEGINNERS, TRICKY and DIFFICULT in the list; **Select** switches between the two pages. Your save
  stays compatible. TOAD RAGE is left out: its computer cars never finish a race.
- **Golden Grommet cup** (experimental). Every Challenge group is raced as a points cup: 10, 8, 6, 5, 4, 3, 2 and 1
  points by finishing place, and no life is lost after a race. The game's own CURRENT STANDINGS screen follows each
  race. After the last one, first on points wins the group; a tie goes to the better place in that race. Options:
  a random race order, or tracks drawn at random among the 29 of the Challenge. Offline only.
- **HD Textures (from your disc).** See the next section.

**Netplay** (experimental) comes from the framework: two peers stayed in sync in a test on one Mac. The host's
widescreen choice applies to every player.

## HD textures

<p align="center">
  <img src="docs/hd/two-passes.gif" alt="On the left the original texture; on the right the same texture going through pass 1, then pass 2" width="760">
</p>

Turn on **HD Textures (from your disc)** in the **Mods** page. The launcher makes the pack right away, with
a progress bar and a Cancel button. It takes a few minutes, once. Then press **PLAY**.

**How it works.** A PlayStation texture is tiny: a small letter can be six pixels wide. An AI that enlarges it directly has to
guess, and it often breaks thin letters and wipes out faint patterns. Our method, **TwinPass HD**, does the work in two
passes:

1. **Clean up, 2 times larger.** A simple rule (Scale2x) rounds the staircase outlines. It invents nothing.
2. **Smooth, 2 times larger again.** The AI ([Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN)) starts from that
   clean picture, so shapes and letters stay readable.

The result is 4 times larger in each direction. Pass 2 downloads Real-ESRGAN once (about 50 MB) and needs a graphics
card with Vulkan or Metal. Without it, pass 1 is used alone.

**For the best picture**, choose an internal resolution of 4x or more. HD textures need the OpenGL renderer.

**Two kinds of pack.** The game loads one pack at a time:

| | Automatic pack | Hand-made pack |
|---|---|---|
| Made by | Your computer, from your own disc | An artist who redraws the textures |
| How to get it | Turn on *HD Textures (from your disc)* | Put the artist's pack in `mods/texture-packs/SLES-00016`, next to the game's program (in `build-release` with a kit), and turn on *HD Texture Packs* |

The automatic pack never replaces a hand-made pack that is already there. This project includes no pack and no artwork.
The pack made from your disc is for your own use: do not share it. The same tool also runs from the command line: see
[tools/assets](tools/assets/README.md).

## Troubleshooting

<details>
<summary><b>"Native build tools are missing"</b></summary>

Step 3 is not done yet, or a tool is not found. On macOS run both commands of step 3, then
check the tools again from the setup. On Linux check that `cmake`, `ninja`, `python3` and a
C/C++ compiler work in a terminal.
</details>

<details>
<summary><b>The setup does not accept my disc</b></summary>

The game is checked against the European disc SLES-00016. Choose the `.cue` file (not the
`.bin`), keep it next to its `.bin`, and use an unmodified image (Redump format). Other
regions (US, Japan) are not supported.
</details>

<details>
<summary><b>"No portable toolchain found" (Windows)</b></summary>

Turn on the automatic download in the setup: it fetches the portable toolchain (CMake, Clang
and Python) once and keeps it for later starts.
</details>

<details>
<summary><b>Still stuck?</b></summary>

[Open an issue](https://github.com/BenGlut/MicroMachinesV3Recomp/issues) with your system,
the step where it stops, and the last lines shown by the setup.
</details>

<details>
<summary><b>"4 CONTROLLERS ARE REQUIRED" blinks on a dark menu</b></summary>

This is the game's own message: it counts the controllers it can see and there are not enough
for this menu. Turn on *Multitap*, give each player a controller in the launcher's settings, or
press Triangle to go back.
</details>

<details>
<summary><b>Windows only sees four Xbox controllers</b></summary>

Windows' usual Xbox controller interface (XInput) stops at four. Start the game from a Command
Prompt opened in its folder with these lines, which make SDL read each controller by itself:

```bat
set SDL_JOYSTICK_RAWINPUT=1
set SDL_JOYSTICK_RAWINPUT_CORRELATE_XINPUT=0
Micro_Machines_V3.exe
```

Vibration and triggers may behave differently in this mode, so it is not the default. It has not been tested
with this game's kits yet: reports are welcome. A built-in option is proposed in
[psxrecomp#1147](https://github.com/RetroPortingToolKit/psxrecomp/pull/1147).
</details>

## Screenshots

| | |
|:---:|:---:|
| <img src="docs/screenshots/race-desk.jpg" alt="A race across an office desk"> | <img src="docs/screenshots/race-dinner.jpg" alt="A race between peas and carrots on a dinner table"> |
| <img src="docs/screenshots/race-pond.jpg" alt="Boats racing on a garden pond"> | <img src="docs/screenshots/race-felt.jpg" alt="A race on green felt"> |
| <img src="docs/screenshots/front-end.jpg" alt="The main menu, kept at 4:3 between the widescreen side bars"> | <img src="docs/screenshots/race-billiards.jpg" alt="Racing along the edge of a billiard table"> |

<p align="center"><sub>Captured from the recompiled game: 1080p internal resolution, widescreen mod on, attract-mode demo races. Menus stay 4:3.</sub></p>

## Status

| | |
|---|---|
| Game | Micro Machines V3, Codemasters, 1997 |
| Disc | Europe (PAL), SLES-00016, `Micro Machines V3 (Europe) (En,Fr,De,Es,It) (EDC)` |
| Languages | English, French, German, Italian, Spanish |

- The game boots and plays, from the intro and front end to races, in all five languages.
- The macOS kit is tested. The Windows and Linux kits are built and checked automatically, but not played yet:
  [reports are welcome](https://github.com/BenGlut/MicroMachinesV3Recomp/issues).
- The English, French, Italian and Spanish menus are slower for about two minutes on the first launch, while they are
  compiled in the background ([psxrecomp#1130](https://github.com/RetroPortingToolKit/psxrecomp/issues/1130)). The
  German ones are ready from the start.

## Contributors and credits

**[Gregware-p](https://github.com/Gregware-p)**
- The High Frame Rate mod.
- Up to 8 local players, tested with eight real controllers, and the framework fixes that go with it
  ([#1146](https://github.com/RetroPortingToolKit/psxrecomp/pull/1146), [#1148](https://github.com/RetroPortingToolKit/psxrecomp/pull/1148)).
- With an HD pack: menu titles that stay aligned, and a map that keeps its detail behind the menus.
- HD textures compressed in memory, so that the whole pack is ready before the first race
  ([#1180](https://github.com/RetroPortingToolKit/psxrecomp/pull/1180)).
- The HD pack made from the launcher on Windows ([#3](https://github.com/BenGlut/MicroMachinesV3Recomp/pull/3)).

**Taktloss**: the portable toolchain used when a computer has no build tools.

**[BenGlut](https://github.com/BenGlut)**: the port, the other mods, the HD texture tool, the asset tools and the kits.

Want to help? Windows and Linux reports, fixes and mods are welcome: open an
[issue](https://github.com/BenGlut/MicroMachinesV3Recomp/issues) or a pull request. Fixes that help every game go to
[psxrecomp](https://github.com/RetroPortingToolKit/psxrecomp).

**Built on**
- The original game: Codemasters, 1997.
- The framework [psxrecomp](https://github.com/RetroPortingToolKit/psxrecomp) and the launcher interface
  [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui), both by RetroPortingToolKit.
- The bundled BIOS: OpenBIOS (MIT), from the [PCSX-Redux](https://github.com/grumpycoders/pcsx-redux) project.
- [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) by Xintao Wang and contributors, downloaded only for HD textures.
- Sister project: [Micro Maniacs Recompiled](https://github.com/BenGlut/MicroManRecomp).

## Building from source

You need CMake, Ninja, a C/C++ compiler and Python 3.11 or newer. The first-time setup is
described in [psxrecomp's GETTING_STARTED](https://github.com/RetroPortingToolKit/psxrecomp/blob/master/docs/GETTING_STARTED.md).

```bash
git clone --recursive https://github.com/BenGlut/MicroMachinesV3Recomp.git
cd MicroMachinesV3Recomp
python3 psxrecomp/psxrecomp_cli.py generate --config game.toml --project-root . \
  --disc "/path/to/Micro Machines V3 (Europe) (En,Fr,De,Es,It) (EDC).cue"
python3 psxrecomp/psxrecomp_cli.py rebuild --config game.toml --project-root . \
  --build-dir build-release --no-pgo
```

- `generate` checks the disc, writes the game C to `generated/`, then compiles the overlays
  listed in `aot/overlays.json` ahead of time. Expect from several minutes to a couple of hours
  on the first run, depending on the machine.
- On a 16 GB machine keep `PSXRECOMP_AOT_WORKERS` low (2 to 4): each worker can use several GB.
- `generated/` stays local (gitignored): never commit it.

### macOS

Tested on Apple Silicon with Apple clang and Homebrew CMake and Ninja:

```bash
xcode-select --install          # Apple clang
brew install cmake ninja
```

Rendering is OpenGL on Metal.

## Framework

The `psxrecomp` submodule points to
[BenGlut/psxrecomp, branch `micro-machines-v3-20261224`](https://github.com/BenGlut/psxrecomp/tree/micro-machines-v3-20261224):
upstream `master` (2026-12-23) plus these commits:

| Commits | What they do for this game |
|---|---|
| Portable toolchain fallback | Linux/macOS: uses the portable toolchain when native build tools are missing (by Taktloss; not yet proposed upstream) |
| Previous `recomp-image-core` | The newest one does not compile on macOS; fix proposed in [recomp-image-core#12](https://github.com/RetroPortingToolKit/recomp-image-core/pull/12) |
| HD textures compressed in memory | The whole pack is loaded when the game starts, in less memory (three commits by Gregware-p, proposed as [#1180](https://github.com/RetroPortingToolKit/psxrecomp/pull/1180)) |
| HD titles and HD menu backdrop | With an HD texture pack (none is included): aligned menu titles, and a map that keeps its detail behind the menus (nine commits by Gregware-p) |
| First-run setup and background overlay compile | Needed by the release kits; upstream retired self-compile kits on 2026-12-05 |
| Wait loops with High Frame Rate | The runtime skips idle waits again when a mod scales the CPU speed; proposed in [#1163](https://github.com/RetroPortingToolKit/psxrecomp/pull/1163) |
| HD texture fixes | No dark line on the edge of a tile ([#1183](https://github.com/RetroPortingToolKit/psxrecomp/pull/1183)); vehicle skins ([#1184](https://github.com/RetroPortingToolKit/psxrecomp/pull/1184)), the whole ground ([#1187](https://github.com/RetroPortingToolKit/psxrecomp/pull/1187)) and the water of the ponds ([#1188](https://github.com/RetroPortingToolKit/psxrecomp/pull/1188)) are replaced too; same brightness as the original ([#1186](https://github.com/RetroPortingToolKit/psxrecomp/pull/1186)) |

Save states made with an earlier framework do not load with this one. Memory card saves are not affected.

The `recomp-ui` submodule points to
[BenGlut/recomp-ui, branch `micro-machines-v3-kit`](https://github.com/BenGlut/recomp-ui/tree/micro-machines-v3-kit):
upstream `master` plus the build tools page of the first-run setup, which upstream removed.
Upstream pulls shared cores as nested submodules: clone with `--recursive`, or run
`git submodule update --init --recursive`.

Two things keep races native: the boot loader, the intro and the five race engines (one per language) are compiled ahead
of time, and the engine's VSync wait loops are skipped instead of spun (`idle_skip_poll_sites` in `game.toml`).

**Release kits** hold no game code: the player's first start generates the game from their own
disc and builds it. They are built from the `release` branch, with the same framework as `main`.

## Repository layout

| Path | Contents |
|---|---|
| `game.toml`, `game_options.toml` | Title configuration: disc, recompiler, runtime, widescreen, controller, netplay |
| `seeds/`, `aot/overlays.json` | Function seeds and the ahead-of-time overlay profile |
| `mods/plugins/` | Game plugins: `mmv3_widescreen.c`, `mmv3_hfr.c`, `mmv3_challenge.c`, `mmv3_zoom.c`, `mmv3_stages.c`, `mmv3_cup.c`, `mmv3_ladder.c` (track and AI speed lookups shared by stages and cup), `mmv3_netplay.c` |
| `mods/preloaded/packages/` | Mod packages shown in the launcher (`mmv3.widescreen`, `mmv3.challenge`, `mmv3.zoom`, `mmv3.stages`, `mmv3.cup`, `mmv3.hd-textures`, and the hidden `mmv3.ladder` they require). `mmv3.high-frame-rate` is generated by `tools/hfr` when the build is configured |
| `symbols.toml`, `psx_symbols.h` | Progressive symbol map |
| `packaging/` | Release recipe and Linux desktop entry |
| `scripts/`, `tools/` | Helper scripts, and the checks run on every push (`tools/checks.py`) |
| `site/game.toml` | The facts shown on the [public site](https://benglut.github.io/Recomp-Playstation-Games-PSX/) |
| `docs/screenshots/` | The screenshots above |
| `assets/` | App icon |
| `psxrecomp/`, `recomp-ui/` | Framework submodules |

### Symbols

`symbols.toml` → `python3 tools/sync_symbols.py` → `psx_symbols.h` (`PSX_FN_*`).
See `psxrecomp/docs/SYMBOLS.md`.

## Asset tools

[`tools/assets/`](tools/assets/README.md) holds standard-library Python tools that read your own disc and
export the game's assets: textures (PNG), cars, track props and whole track scenes (textured OBJ),
front-end screens and models, FMV (MP4, with ffmpeg), music, speech and sound effects (WAV, MIDI).
They contain no game data, and their output stays on your machine.

## License

The code in this repository is licensed under the
[PolyForm Noncommercial License 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0)
(see [LICENSE](LICENSE)), the same license as the [psxrecomp](https://github.com/RetroPortingToolKit/psxrecomp)
framework it builds on. You may use, modify and share it for any noncommercial purpose; selling it
or using it commercially is not allowed. The license covers only the code written for this project:
it grants no rights to the original game, its assets or its trademarks.

## Legal

- You must own the original game.
- Disc images, BIOS dumps and saves are gitignored and must never be committed.
- `generated/` (the recompiled game C) and `.cache/` (bytes read from the disc) are **not**
  committed: they are derived from the copyrighted disc. This repository holds only
  configuration, mods, screenshots and the framework pins.
- The runtime uses the bundled MIT OpenBIOS; no retail BIOS is needed or redistributed.
- This is a fan project, not affiliated with or endorsed by Codemasters. Micro Machines is a
  trademark of its respective owner. Screenshots show the original game as recompiled here.

<!-- retcomm-readme-raid -->
---

<p align="center">
  <sub><b>R.A.I.D. — Retro AI Development</b> · a Discord for AI-assisted retro reverse-engineering, decomp &amp; recomp</sub>
</p>

<p align="center">
  <a href="https://discord.gg/Ad9BwSzctP"><img src=".github/raid-discord.png" alt="Join the Retro AI Development (R.A.I.D.) Discord" width="200"></a>
</p>
<!-- /retcomm-readme-raid -->
