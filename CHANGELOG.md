# Changelog

What changed in each version of Micro Machines V3 Recompiled, newest first.

## 0.13.0 (2026-12-29)

- **No more grain on the picture.** The console's dithering is now off: at 4x resolution its dots covered the textures. A setting you chose yourself is kept, and it can be turned back on.
- **The mods on the American disc.** `Micro_Machines_V3_USA` now has 16:9, HD textures (with their HD shadows), up to 8 cars in Challenge, the cup, the hidden stages and the race zoom. High Frame Rate and online play stay European only.
- **Setting up the second disc.** Building the American program after the European one, or the other way round, within six hours no longer warns that building again would very likely loop.
- **Setting up with a `.bin` and no `.cue`.** **Generate & rebuild** is on screen; it took a scroll to reach it.

## 0.12.1 (2026-12-28)

- **Updating, or running the setup again, with a `.chd`.** The second **Generate & rebuild** in a folder failed with "the static overlay shard is built from the disc's raw sectors", so the game could not be updated. It now works.
- **HD Textures with a `.chd` disc image.** The game could be set up and played from a `.chd`, but the HD Textures tool could not read it. It now does.

## 0.12.0 (2026-12-28)

- **The American disc.** A second program, `Micro_Machines_V3_USA`, builds the American game (SLUS-00559) from your own disc. It has its own build folder and settings. The mods of this project are not available with it yet.
- **A newer engine.**

## 0.11.10 (2026-12-28)

- **The other European pressing is accepted.** `Micro Machines V3 (Europe) (En,Fr,De,Es,It)` without `(EDC)` has the same game on it, and the setup refused it. It gets the same compiled races and the same High Frame Rate.
- **A newer engine.**

## 0.11.9 (2026-12-28)

- **Missing shadows repaired.** Shadows of objects were missing on Macs with the original textures and OpenGL: a few on an M1, such as the pepper mill's in a restaurant race, and more on an M6. The cause was our High Frame Rate option, even when it was off: a few lines it added to the engine's drawing program made the Mac's compiler draw the shadows black. The option now has a drawing program of its own, and the engine's is no longer changed.
- **High Frame Rate: the setup compiles its two race parts too.** The mod changes two parts of each race program; the setup now compiles them, in the five languages, so the game no longer has to do it during your first race.
- **A new kit over an old folder.** It now asks for the rebuild instead of starting the old game, and compiles everything again whatever the dates of the files are.
- **A newer engine**, with the repair of a short gap in the sound during the first play on macOS.
- The README lists every package that Linux needs.

## 0.11.8 (2026-12-27)

- **A slow race repaired.** Until now the game kept a record for developers: after every frame it read the whole video memory back from the graphics chip, and waited for it. With HD textures at 4x, that could be too much for the Rack 'n Roll race of track 9 on an Apple M1: down to 32 steps a second instead of 50, with gaps in the sound. The game that the setup builds no longer has this record, nor the other ones made for developers.
- **Every Challenge race measured.** On the same Mac, with HD textures at 4x, the 29 races of the Challenge ran at 49.7 to 49.9 steps a second (the console: 49.75), with no gap in the sound, ten seconds each. The highest memory use of a session over seven tracks fell from 1.3 GB to 880 MB.
- **Play works just after the HD pack is made.** The launcher no longer takes the new pictures for a change in the mods.

## 0.11.7 (2026-12-27)

- **The shadows of objects on the tables are now HD.** The game draws the outline of each object, then shrinks it to 64 x 64 pixels. The port reads the outline before it is shrunk, so the shadow has its true shape; nothing is guessed. Shadows come with *HD Textures (from your disc)* and need the OpenGL renderer; with another renderer the original shadows stay. The HD pack does not change.
- In the restaurant, 99.1 % of what the game draws now finds an HD picture, instead of 79 %; in the seven places counted, at least 98.5 %. `docs/hd-coverage.json` gives what was counted.
- On an Apple M1, the restaurant race keeps its full speed with HD shadows: no frame lost in four runs of 20 seconds. An HD session over many tracks used up to 1.3 GB of memory.
- The framework writes smaller lists for the game's programs, which take less memory to compile, and can take an HD picture made while the game runs.
- **Replays are no longer recorded unless you turn them on**: *Playable Replays* in Mods is now off by default. A choice you already made is kept. You can delete the files in `saves/replays` if you do not want them.
- Known limit: loading a save state during a race brings back the original shadows until the next race loads.
- **Still original**: the films (intro and moving portraits).

## 0.11.6 (2026-12-26)

- **The moving figures of the menus are now HD**: the sumo wrestlers, the walking children, the dog, the kite, the shining cup and the other animations, 277 more pictures. The programs of the menus store them as a first picture followed by changes; the tool now rebuilds every picture of the 40 animations, in the five languages. A pack made by an earlier version is completed, not made again: 27 seconds for a 0.11.5 pack on an Apple M1, with the same result as a new pack. With the two sumo wrestlers moving, every picture drawn is HD (97.9 % before); in the menus of the five languages, 99.9 %.
- **Still original**: the films (intro and moving portraits) and the shadows of objects on the tables.

## 0.11.5 (2026-12-26)

- **The races are ready from the first start.** The setup now compiles the five race programs, one per language. Before, the game compiled them in the background while you played. On an Apple M1, with the High Frame Rate mod on a restaurant track, the first race of a new install ran at 49.7 new pictures a second without a gap in the sound, in two runs; 0.11.4 gave 44.9 to 48.3, with 5 to 19 gaps.
- **The setup takes longer for it**: 5 min 22 s instead of 1 min 42 s on the same Mac, and the finished folder takes 1.7 GB instead of 1.0 GB. All its tools together used up to 3.8 GB of memory. A computer with little memory compiles fewer files at a time.
- The first menus can still be slower while the game compiles them in the background.
- **Not HD yet**: the shadows of objects on the tables, and about 70 small animation pictures of the menus, such as the walking figures, the dog, the kite and the shining cup. In one race of each of the seven places, 94.5 to 98.9 % of what the game draws finds an HD picture, but only 79 % in the restaurant, where most of the pictures without HD are shadows. The program of the menus stores them as animations, not as separate pictures, so the tool only reads the first one of each. The notes of 0.11.4 only named the films. `docs/hd-coverage.json` now gives what was counted.
- How it was checked: a recorded game (start, menus and one minute of the first Challenge race, in English) plays back identically with this setup and with one that compiles everything it can. The automatic kit tests on Windows and Linux now also build made-up race programs, since no game data can be there.

## 0.11.4 (2026-12-26)

Thanks to Gregware-p, who tests the HD textures on Windows, reported both points and sent the test that shows the second one.

- **331 more HD pictures.** The game keeps some pictures inside its programs instead of its data files: the language screen, the intro and most of the menus, once for each of the five languages. The tool now reads them too, so the menus are HD: roads, houses, signs, players and prizes. On the menu screens we went through in each language, 99.5 % of what the game draws finds an HD picture. What stays original: the moving portraits of the characters, which are a film and not textures, the intro film, and about 70 small animation pictures of the menus (corrected in 0.11.5: this text only named the films). A pack made by an earlier version is completed, not made again: about a minute on an Apple M1.
- **When the graphics card fails during pass 2, another one is tried.** On a GeForce RTX 5090 the AI program lost the card, returned noise and still reported success. The tool now gives each card one small made-up picture first, stops the program at the first such error, and tries one other card, for example the graphics chip of the processor. The Mods page has a new choice, *Graphics card for pass 2*, and `status.txt` names the card that was used. A pack that stayed with pass 1 for this reason is made again once. Tested with a program that imitates the failure, not on a real RTX 5090.

## 0.11.3 (2026-12-26)

- **Cleaner edges in the HD textures.** Some drawings were smoothed on a plain background before that background was cut out, and the AI of pass 2 turned those edges into steps and dashes: the big character names in the menus, the letters of the menu texts, the "Prize Car" sign. The tool now finds that background and gives it to the AI, so these edges come out smooth: 228 of 6010 pictures change. A pack made by an earlier version is not made again: only these pictures are, in less than a minute. The idea comes from Micro Maniacs, which uses the same method.
- **A newer engine.** The kit moves to the psxrecomp of 25 December 2026, now shared by all our recompiled games. What a player can notice:
  - Save states made with 0.11.2 or earlier do not load, and the game says so: save on the memory card before updating. A save state made from now on records what it needs, so that a later version can try it.
  - The kit can be built from a folder whose name has accents or non-Latin letters on Windows.
  - When a mod stops the game from starting, the launcher says why.
  - A dead zone for player 1's stick in the in-game menu.
- With two texture packs in the folder chosen in *HD Texture Packs*, the game cannot choose between them; the automatic pack now stays on. Before, no HD texture was shown at all.

## 0.11.2 (2026-12-25)

The first two points were reported by Gregware-p, who tested the HD textures on Windows.

- **The two HD switches are now independent.** *HD Textures (from your disc)* alone always shows the pack made from your disc: before, it showed the folder last chosen in *HD Texture Packs*. With both on, your own pack comes first and the automatic pack fills in the textures it does not have. The automatic pack moves to its own folder, `mods/texture-packs/SLES-00016-dualpass`: two packs in one folder stopped each other from loading.
- **Damaged pictures are refused.** On some graphics cards the AI of pass 2 returns noise or coloured stripes without any error. The tool now compares every picture with the one it was made from; a damaged one keeps pass 1. If more than 5 % come back damaged, the whole pack stays with pass 1. A pack made by 0.11.0 or 0.11.1 is not made again: it is moved to its new folder, checked and corrected, in less than a minute. A pack in which you added or changed a picture is left alone.
- **No more black dots round smoke and shadows.** The rounded outline of a see-through drawing went slightly over its edge, where the game drew solid dark dots. The outline of these drawings now stays inside the original one. Found in Micro Maniacs, which uses the same method.
- Texture packs whose file names are plain numbers load from a `replacements` folder; before, the game ignored them without a word. The log now says when a pack has no usable picture.
- **New name: DualPass HD**, for the method that makes the pack in two passes. It was TwinPass HD up to 0.11.1. Nothing changes for you.

## 0.11.1 (2026-12-25)

- **HD textures on Windows** (fix by Gregware-p, [#3](https://github.com/BenGlut/MicroMachinesV3Recomp/pull/3)): in 0.11.0, *HD Textures (from your disc)* could stay stuck on Windows while the launcher made the pack. The launcher keeps a line open to the tool for its Cancel button, and waiting on it blocked the tool's workers. The command line was not affected, and macOS packs do not change.
- The automatic kit tests now run the HD tool the way the launcher does, with a cancel, on Windows and Linux.

## 0.11.0 (2026-12-25)

- **HD textures with one switch.** Turn on *HD Textures (from your disc)* in the launcher's **Mods** page. The launcher makes the pack on your computer, with a progress bar and a Cancel button: a few minutes, once. Then press Play. OpenGL renderer, internal resolution 4x or more. [How it looks and how it works](https://github.com/BenGlut/MicroMachinesV3Recomp#hd-textures).
  - The method, **TwinPass HD**, works in two passes: a clean-up that rounds the outlines (2 times larger), then an AI that smooths the clean picture (2 times larger again). Small letters stay readable.
  - Pass 2 downloads [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN/releases/tag/v0.2.5.0) once (about 50 MB) from its own release page and checks the file. It needs a graphics card with Vulkan or Metal. Without a connection or a suitable card, the pack is made with pass 1 only.
  - The colours now match the original: the AI of pass 2 moved flat colours by up to 9 levels out of 255, now about 1 at most in the flat areas measured.
  - A pack made by hand is never changed: move it away first if you want the automatic one. A pack made with the 0.10.0 tool is made again once.
  - No picture is included in the kit. Tested on macOS; on Windows and Linux the tool is checked by CI, but the switch has not been tried in the game yet.
- **The whole HD pack is loaded at the start** (by Gregware-p, proposed to psxrecomp as [#1180](https://github.com/RetroPortingToolKit/psxrecomp/pull/1180)). HD textures are kept compressed in memory: all 6010 pictures take 320 MiB, where 2395 filled 512 MiB before.
- New README: what the project adds, the HD method explained with an animation, and the contributors.

## 0.10.0 (2026-12-25)

- **HD textures, made from your own disc.** A new tool, `tools/assets/mmv3_hdpack.py`, is included in the kits. One command reads your CUE/BIN and writes an HD texture pack with every texture 4 times larger, on your computer. Nothing is downloaded and no picture is included in the kit. [How to use it](https://github.com/BenGlut/MicroMachinesV3Recomp/blob/main/tools/assets/README.md).
  - An optional second stage runs [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN/releases/tag/v0.2.5.0) (a separate download) on the clean result of the first one. Curves, lettering and drawings come out smoother.
  - Turn on **HD Texture Packs** in the launcher's **Mods** page. OpenGL renderer, internal resolution 4x or more.
  - Movies, including the moving portraits before a race, and flat-coloured surfaces do not change.
- With an HD texture pack: no more thin dark line on the edge of ground tiles, no lighter squares on the ground, and the vehicles, the whole ground and the water of the ponds use the pack. These fixes are proposed to psxrecomp ([#1183](https://github.com/RetroPortingToolKit/psxrecomp/pull/1183), [#1184](https://github.com/RetroPortingToolKit/psxrecomp/pull/1184), [#1186](https://github.com/RetroPortingToolKit/psxrecomp/pull/1186), [#1187](https://github.com/RetroPortingToolKit/psxrecomp/pull/1187), [#1188](https://github.com/RetroPortingToolKit/psxrecomp/pull/1188)).

## 0.9.0 (2026-12-24)

- New mod **High Frame Rate** (`mmv3.high-frame-rate`, Visual, experimental), by Gregware-p. The original game runs most races at 50 steps per second, but halves that on the four restaurant tracks and in multiplayer races with five or more vehicles. Three modes:
  - *Restaurant fix only*: full speed on the restaurant tracks.
  - *50 FPS in all races*: full speed everywhere, with up to 8 local players.
  - *50 FPS + interpolation*: the same, plus extra frames drawn in between, in races, menus or both. The default target is 100 FPS; the other targets go from 150 to 1000. OpenGL only.
  - Offline play only: the mod is switched off by itself in netplay. Each timing keeps its own save states. Interpolation can leave artifacts around fast-moving edges and may add latency.
- The mod is still under development, and its author has not finished checking this version. If something looks wrong, switch it off in the Mods page and open an issue. Tested in game (macOS): a restaurant track in all three modes, 8 cars in 16:9, a cup, save states, and an 8-player TEAMS race. With interpolation, races and the cup stay at full speed. In the first races of a new install the speed can drop while overlays compile.
- **HD texture packs** (fixes by Gregware-p): when a pack replaces them, menu titles keep their letters aligned and the map keeps its detail when a menu opens over it (OpenGL). No pack is included; without one, nothing changes.
- The kits now use the current psxrecomp framework, the same one as the repository's `main` branch.
- psxrecomp: idle waits were no longer skipped when a mod scales the CPU speed, which slowed High Frame Rate races down; fixed here and proposed as #1163.

## 0.8.0 (2026-12-22)

- **Eight controllers** (fixes by Gregware-p, proposed to psxrecomp as #1146, #1147 and #1148): the kits now keep the controller settings of all eight players (before, only five) and read two multitaps the way the console does when a game polls them every frame.
- The README explains how to play with 3 to 8 controllers, and what to try when Windows only sees four Xbox controllers.

## 0.7.0 (2026-12-21)

- **Golden Grommet cup: any Challenge track.** New option *Tracks in a cup* on the cup (Mods page): *Any Challenge track (random)* races every cup on tracks drawn at random, all different, among the 29 tracks of the Challenge, so a BEGINNERS cup can visit ROCK HARD tracks; the computer cars keep the group's difficulty. *The group's tracks* stays the default. Tested in game (macOS, English): a whole BEGINNERS cup on four drawn tracks, won, then a new draw for TRICKY.
- **Golden Grommet cup: right portrait.** The character movie beside the CURRENT STANDINGS now shows the cup leader, and a won cup's group-completed screen shows the player (before, both kept the last race's winner). Tested in game (macOS, English): a whole BEGINNERS cup won without winning its last race, final standings and congratulations screen.

## 0.6.0 (2026-12-20)

- **Golden Grommet cup: random track order.** New option *Race order in a group* on the cup (Mods page): *Random* draws a new order of the group's tracks for every cup; *Original* stays the default. The computer cars keep each track's own difficulty. Hidden stages and the cup now share one small internal package (`mmv3.ladder`, switched on automatically by the mods that need it), so both can be used together. Tested in game (macOS): a whole BEGINNERS cup in English played in a random order, then a new order for the next group; the draw in French; the hidden stages unchanged (SECRET 1 still starts on its first track). Known issue, unchanged: when a cup is won without winning its last race, the standings and group-completed screens can show another character's portrait above the player's name.
- Development: the repository's `main` branch now follows the current psxrecomp framework (the kits stay on the kit framework, see the README).

## 0.5.0 (2026-12-20)

- New mod **Golden Grommet cup** (`mmv3.cup`, Gameplay, experimental): every single-player Challenge group is raced as a points cup. Each race gives 10, 8, 6, 5, 4, 3, 2 or 1 points by finishing place and no life is lost after a race; the game's own CURRENT STANDINGS screen, filled with the cup points, follows each RACE RESULTS screen. After the last race, first on points wins the group (a tie goes to the better place in that race); otherwise the Challenge is over and the game offers to race it again. Offline play only. Tested in game (macOS): a whole BEGINNERS group lost (final standings, then the game's Game Over and the offer to race again) and won (group completed, next group starts) in English; the standings in French, German, Italian and Spanish; and 8 cars with More cars in Challenge (eight standings rows, every opponent scored separately). Known issue: when a cup is won without winning its last race, the standings and group-completed screens can show another character's portrait above the player's name.
- **Up to 8 players** (contributed by Gregware-p): the game is built for two multitaps (8 players). Normal pads stay the default; enable **Multitap** in Settings → General → Input for 3 to 8 local players, and leave *Multitap analog* off. With Multitap on, a held direction can occasionally skip a menu choice (a framework limit), so turn it off again for 1 and 2 players. Tested here: solo, local 2 players and 2-player netplay with Multitap off; 8 controllers were tested by the contributor.
- The repository now has a license: PolyForm Noncommercial 1.0.0, the same as psxrecomp. It covers this project's code only, not the game.
- New asset tools in the repository (`tools/assets/`, not in the kits): export the textures, cars, track scenes, front end, FMV, music and sounds from your own disc.

## 0.4.0 (2026-12-18)

- New mod **Hidden stages** (`mmv3.stages`, Gameplay, experimental): no track was cut from the game, but 14 of its 43 tracks only appear in the multiplayer tournaments. Once ROCK HARD is won, the Challenge group list shows SECRET 1, SECRET 2 and SECRET 3 (4, 5 and 4 races) with 13 of them, raced at ROCK HARD speed. The list can show six groups, so the secret groups take the rows of BEGINNERS, TRICKY and DIFFICULT; Select on the group list switches between the secret groups and the original ones. Progress in the secret groups is kept in save bits the game never uses, so saves stay compatible with and without the mod. TOAD RAGE is left out: the computer cars never finish it. Offline play only. Tested in game: the list, Select and the first race in all five languages, and a whole SECRET 1 group to its congratulations screen in English.

## 0.3.0 (2026-12-14)

- New mod **Race zoom** (`mmv3.zoom`, Visual, experimental): three camera distances in races, Close, Normal (the original) and Far. Choose the one a race starts with in the Mods page (Far by default); during a race, Select switches to the next one with a short transition. With the far camera the game's culling window grows with the picture, so the scenery at the edges is still drawn, in 4:3 and in widescreen. Menus, the pre-race screen and the results keep the original view. Tested in all five languages. Netplay matches keep the original camera.

## 0.2.0 (2026-12-13)

- New mod **More cars in Challenge** (`mmv3.challenge`, Gameplay, experimental): a single-player Challenge race starts with up to 8 cars, you and up to 7 computer opponents. The game normally races 5. The four original opponents stay; the extra ones are the characters not already in the race, so all eight are different. The race, the results (1st to 8th), lives and game over work as usual, in all five languages. Choose 5 (original), 6, 7 or 8 cars.
- README: a step-by-step guide to install and play.

## 0.1.1 (2026-12-12)

the kits no longer carry an unused copy of the recompiler (psxrecomp/overlay_toolchain/psxrecomp-game.exe and psxrecomp-bios.exe) that could not start without its DLLs.
