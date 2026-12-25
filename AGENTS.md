# Rules for this repository

Micro Machines V3 (Europe, SLES-00016) translated to native code with psxrecomp. [README.md](README.md) explains the game and its mods,
[CHANGELOG.md](CHANGELOG.md) what each version brought.

- **No game data**, BIOS, disc image, memory capture, or original or enlarged game texture in any commit, kit or issue. Pictures of the
  running game are fine.
- **Never edit generated code.** A correction goes in the configuration, then a mod, then the framework. Before a framework fix, look for an
  open pull request that already does it, and keep its author's name.
- **Say what was measured**, on which system, and what was not tested. "Played" means played; a kit that was only built and checked is "built".
- **Read the open pull requests and issues of this repository** before asking for a release, and again just before the tag.
- **Release order**: a branch with `VERSION`, `CHANGELOG.md` and `packaging/release/RELEASE_NOTES.md`; trial kits without a tag
  (`gh workflow run setup-kit.yml --ref <branch>`); their contents compared with the last release; the Windows and Linux smoke test by run id;
  the macOS kit installed and played as a new player would; the owner's yes; the tag on `release`; then `main`.
- `main` and `release` use the same framework commits; `framework_pins.txt` names them. Commits by BenGlut with the GitHub noreply address,
  no co-author line; a contributor's commits keep their author.
- **Test a tool the way the program starts it**: same arguments, stdin held open, then a cancel. After a change of `tools/assets/mmv3_hdpack.py`:
  `python3 tools/assets/selftest_hdpack.py` and `python3 tools/assets/selftest_launcher.py`. Its version number is also in
  `mods/plugins/mmv3_hd_textures.cpp`; raise both when the pictures change.
- Once in each clone: `git config core.hooksPath tools/hooks` (refuses to push a private address). Before a push: `python3 tools/checks.py`.
- `tools/checks.py`, `tools/hooks/pre-push`, `.github/workflows/checks.yml` and `.github/ISSUE_TEMPLATE/` are copies: ask for changes in
  [DragonBallFinalBoutRecomp](https://github.com/BenGlut/DragonBallFinalBoutRecomp), then copy the new version.
- Everything written here is in English.

## The public site

Players read https://benglut.github.io/Recomp-Playstation-Games-PSX/ , not this repository. The site takes this game's facts from `site/game.toml` here, and the latest
version, file names, sizes and dates from this repository's releases by itself.

When your change alters anything a player sees or does, update `site/game.toml` in the same commit: the disc and its tracks, the program's
name, the build tools, the build time, where the saves are, a mod (new, changed, removed, tested differently), the HD textures method,
the status table, known issues, which systems were played. Write what was measured and on which system. "played" means the game was played
there; a kit that was only built and checked is "built".

New or changed sentences need a translation: add them to `text/<lang>.toml` in `BenGlut/Recomp-Playstation-Games-PSX`, for every language there. If the
steps a player follows change, or a new kind of thing appears that `site/game.toml` cannot say, change the pages there too, by its `AGENTS.md`.

After a release is published, run `gh workflow run deploy.yml -R BenGlut/Recomp-Playstation-Games-PSX`, open the game's page and check the version, the
download buttons and the status.

Never put game data, a place to download games, a private address, or the name of a tool used to write this project in the site or in
`site/game.toml`. Do not wait to be asked: this rule is part of finishing any change.
