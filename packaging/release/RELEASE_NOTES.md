Micro Machines V3 as a native program for Windows, Linux and macOS (Apple Silicon), built on your computer from **your own** disc (CUE/BIN): the European one (SLES-00016) or the American one (SLUS-00559). No game code and no disc in the download.

**[How to install and play](https://github.com/BenGlut/MicroMachinesV3Recomp#play-in-four-steps)** · [All the mods](https://github.com/BenGlut/MicroMachinesV3Recomp#the-mods) · [Something does not work?](https://github.com/BenGlut/MicroMachinesV3Recomp#troubleshooting)

**New in 0.13.0**: the mods for the American disc, and a picture without grain.

- **No more grain.** The console's dithering is now off: at 4x resolution its dots covered the textures. A setting you chose yourself is kept, and it can be turned back on.
- **`Micro_Machines_V3_USA` now has** 16:9, HD textures with their HD shadows, up to 8 cars in Challenge, the cup, the hidden stages and the race zoom. High Frame Rate and online play stay European only.
- **Both discs in one folder.** Building the second game no longer warns that building again would very likely loop. The two programs share the remembered disc: going from one to the other, choose its disc again with **Browse Disc**.
- **Only a `.bin`, without its `.cue`?** **Generate & rebuild** is on screen; you had to scroll to reach it.

**In the versions before**: 0.12.1 repaired updating and HD textures with a `.chd`, 0.12.0 added the American disc, 0.11.10 accepted the other European disc, 0.11.9 repaired missing shadows on Macs, 0.11.8 gave the 29 Challenge races their full speed with HD textures at 4x and used less memory.

**Updating**

- Unzip the new kit over your old folder, open it and click **Generate & rebuild**: your saves, save states, settings, mods and HD pack stay.
- Prefer a new folder? Start the new game once, then copy `card1.mcd` and `card2.mcd` from the old kit's `saves` folder (or `build-release/saves`) over the new ones, and `build-release/mods/texture-packs/SLES-00016-dualpass` to the same place. Keep the old folder until you have seen your saves.
- Save states of an older version may not load: save on the memory card first.

**Tested**

On a Mac mini (Apple M4), with the kit's own buttons. With this kit:

- **Update from 0.12.1** with a `.cue` of the European disc: this kit unzipped over the folder, then **Generate & rebuild** and **Play**. Memory card files unchanged, settings kept, a save state made with 0.12.1 loaded, a race ran with HD textures. With no choice of the player's, the grain is off after the update.
- **Three Challenge races** (281 s of sound) after that update, HD textures at 4x and High Frame Rate: full speed, no sound gap, no code the set-up had not compiled.

With the trial kit made before the grain was turned off (same engine, same program):

- **Update from 0.12.1** with a `.chd` of the European disc and of the American disc: memory card files unchanged, settings kept, save states loaded. The European HD pack was still there, and a race ran on it.
- **Generate & rebuild a second time** in the same folder (European `.chd`): built and started.
- **Both discs in one folder:** the European game set up, then the American one; a race ran on each.
- **American `.bin` without its `.cue`:** set up, a race ran.
- **Mods:** on both discs, HD Textures were made and drawn, and with every mod of the program together a race ran.
- **20 minutes** of 12 Challenge races on the European game, HD textures at 4x and High Frame Rate: full speed, no sound gap, no code the set-up had not compiled. Its HD pack has the same files as 0.12.1's (first pass compared).
- **Set-up window:** **Generate & rebuild** is on screen without scrolling with a `.cue`, a `.bin` beside its `.cue` and a `.bin` alone.

Windows: the set-up program starts on a clean Windows, without a disc. Nothing of 0.13.0 was tried with a disc on Windows or Linux.

[Full history](https://github.com/BenGlut/MicroMachinesV3Recomp/blob/main/CHANGELOG.md)
