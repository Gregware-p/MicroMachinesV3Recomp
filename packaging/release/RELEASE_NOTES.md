Micro Machines V3 as a native program for Windows, Linux and macOS (Apple Silicon), built on your computer from **your own** PAL disc (SLES-00016, CUE/BIN). No game code and no disc in the download.

**[How to install and play](https://github.com/BenGlut/MicroMachinesV3Recomp#play-in-four-steps)** · [All the mods](https://github.com/BenGlut/MicroMachinesV3Recomp#the-mods) · [Something does not work?](https://github.com/BenGlut/MicroMachinesV3Recomp#troubleshooting)

**New in 0.11.1**

- **Fixed on Windows: making the HD pack from the launcher could stay stuck.** If you use Windows, take this version instead of 0.11.0. Thanks to Gregware-p, who found and fixed it. On macOS nothing changes.

**New in 0.11.0**

- **HD textures with one switch.** Turn on *HD Textures (from your disc)* in the launcher's **Mods** page and choose an internal resolution of 4x or more. The launcher makes the pack from your disc: a few minutes, once. Then press Play. [See the difference](https://github.com/BenGlut/MicroMachinesV3Recomp#hd-textures).
  - The second pass downloads Real-ESRGAN once (about 50 MB). Without a connection or a suitable graphics card, you get the first pass only.
  - The colours now match the original better than with the 0.10.0 tool.
- **The whole HD pack is ready from the start**, and takes less memory. Thanks to Gregware-p.

**Updating**

- Copy `card1.mcd` and `card2.mcd` from the old kit's `build-release/saves` into the new one, after its setup. Keep the old folder until you have seen your saves.
- Save states made before 0.9.0 do not load: save on the memory card first.

**Tested**

- macOS: played. Windows and Linux: built and checked automatically, not played yet. The HD tool is tested there the way the launcher runs it, on made-up textures; the switch itself has not been tried with a real disc. Reports are welcome.
- The first menus and the first race of a new install can run a little slower, once.

[Full history](https://github.com/BenGlut/MicroMachinesV3Recomp/blob/main/CHANGELOG.md)
