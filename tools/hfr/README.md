# High Frame Rate

Open **Mods → Visual → High Frame Rate** in the launcher. This is an experimental
offline feature for the European PAL release. It is off by default.

| Mode | Race simulation and input | Presentation |
| --- | --- | --- |
| Disabled | Original timing | Original rendering |
| Restaurant fix only | Removes the four restaurant track dividers. Five or more active vehicles still select half rate. | Game frames only |
| 50 FPS in all races | One step per PAL field with up to eight local players | Game frames only |
| 50 FPS + interpolation | Same full-rate race timing | Extra OpenGL frames in races, menus or both |

**Menus only** selects where extra frames are drawn. It still enables full-rate
races. Additional frames never poll controllers or advance the game. Changing
from half-rate to full-rate input can change a trajectory, especially when a
button is tapped for a single field.

The names use nominal PAL rates. The 0.6.0 console clock is approximately
49.75 Hz. The default 100 FPS target draws twice per field, about 99.5 FPS
during continuous movement. Choose a multiple of 50 between 100 and 1000.
Try 100 for 60/75 Hz, 150 for 120/144 Hz, 200 for 165/180 Hz or 250 for
240 Hz. Higher targets cost more GPU time. Display refresh, driver settings,
loading and held poses limit what you see. Interpolation may add latency or
leave artifacts around fast-moving edges. Confetti retains its original timing.

With High Frame Rate enabled on OpenGL, press **F** to show measured host
presents per second (including intermediate frames), the game clock in Hz
and the speed ratio. Present counts completed swaps, including repeats.
It does not measure unique images or the monitor refresh rate. Disabled
sessions and netplay keep the original readout.

Save states use separate groups for original timing, the restaurant fix and
full-rate races. Both full-rate modes share a group. Netplay omits the mod
before constructing the session plan and preserves your offline selection.
A session that still requests it cannot start.

## Implementation and checks

- `mods/plugins/mmv3_hfr.c` reads the selected options at session start and
  gates extra CPU capacity on the race loop. A VBlank arriving during another
  interrupt gets a fresh handler entry for the controller poll. The two signals
  for one video field share a single pending bit. PAL clocks keep running.
- `tools/hfr/prepare.py` generates the guarded overlays for all five languages
  and embeds the OpenGL shaders. CMake stages one combined title catalog.
- The pinned runtime exposes no public hook for several presentation and
  session operations. CMake builds local copies of five translation units,
  leaving the submodule unchanged. Review the exact edits in `tools/hfr/runtime/`
  when updating the framework. Missing or ambiguous context fails configuration.
- The rendering thread hands off the frame, projected geometry and panel
  bounds in one presentation slot. The presentation thread reads the game
  before host overlays and copies the final opaque panels after interpolation.
  The normal slot fences protect both textures. No GPU readback is required.
- If the driver refuses an OpenGL context transfer during interpolation,
  wait for pending swaps to finish and retry once. Flush the return fence
  explicitly on held frames that skip the window swap.
- Run `python -B tools/hfr/test_hfr.py -v` with the submodules present. A C11
  compiler on PATH enables the timing and overlay tests. CMake checks both
  audio configurations. No game data is needed.

For an in-game check, compare Baguette Balance with Stinky Sinks in time
trial. Repeat with eight local vehicles through elimination and restart.
Check the world map, character selection, pre-race cards, results and trophy
at two targets. Disable the feature and restart to compare original timing,
then check the lobby and return to offline play. Test with and without HD
textures, including the native preview shortcut while interpolating.
