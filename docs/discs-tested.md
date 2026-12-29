# Disc images tested

What a player gets from each kind of disc image. `tools/discs_test.sh` runs these checks with the launcher's own
buttons; it runs before every release.

"Works" means: the disc is accepted, **Generate & rebuild** ends, **Play** starts the game, a race can be
started, and the game starts again after a quit.

## 0.12.0, the published kit for macOS (2026-12-28)

| Disc image | Mac | Result |
|---|---|---|
| European (EDC), `.cue` + `.bin` | Mac mini M6 | Works, HD Textures too |
| European (EDC), `.chd` | Mac mini M6 | Works, but **HD Textures stop the game from starting** and **a second set-up fails** |
| Other European pressing, `.cue` + `.bin` | Mac mini M6 | Works, HD Textures too |
| Other European pressing, `.chd` | Mac mini M6 | Works, with the same two faults as above |
| American, `.cue` + `.bin` | Mac mini M4 | Works |
| American, `.chd` | Mac mini M4 | Works the first time |
| `.bin` chosen instead of the `.cue` (European and American) | Mac mini M6 | Accepted with a warning, works |
| A `.bin` alone, without its `.cue` (European) | Mac mini M4 | Accepted with two warnings, works. The **Generate & rebuild** button is lower down: scroll to reach it |
| American disc given to the European program | Mac mini M6 | Refused: "This disc is SLUS-00559. This build needs SLES-00016." |
| European disc given to the American program | Mac mini M4 | Refused: "This disc is SLES-00016. This build needs SLUS-00559." |

## 0.12.1, trial kit for macOS (2026-12-28)

Update: a folder set up with the published 0.12.0, the new kit unzipped over it, **Generate & rebuild**.

| Disc image | Mac | Result |
|---|---|---|
| European (EDC), `.cue` + `.bin` | Mac mini M4 | Updates; memory cards, settings, HD pack and a save state are still there; HD Textures work |
| European (EDC), `.chd` | Mac mini M4 | Updates, memory cards unchanged, HD Textures work |
| Other European pressing, `.chd` | Mac mini M4 | Updates, memory cards unchanged, HD Textures work |
| American, `.chd` | Mac mini M4 | Updates, memory cards unchanged |
| European (EDC), `.bin` beside its `.cue` | Mac mini M4 | Updates, memory cards unchanged, HD Textures work |
| European (EDC), `.bin` alone | Mac mini M4 | Updates; memory cards, settings and a save state are still there; HD Textures work |
| Other European pressing, `.bin` beside its `.cue` | Mac mini M4 | Updates; memory cards, settings, HD pack and a save state are still there; HD Textures work |

New folder, both European `.chd` images, every mod together (HD Textures, 16:9, far zoom, 8 cars, High Frame
Rate): a race runs (Mac mini M4).

## Not tested

- An American `.bin` without its `.cue`.
- A save state made before an update with a `.chd`.
- Windows with anything else than the European `.cue` and `.bin`: that one was set up, built and started on a Windows 11
  PC with 0.12.1.
- Linux with a disc image.
