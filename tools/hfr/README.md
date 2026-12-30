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

## Interpolation under load

The target is an upper bound. Each pair uses the original PAL field numbers.
The presenter skips expired intermediate poses, backs off on a low audio
buffer or a blocked producer, and resumes in stages. It still blits the
game frame. GPU timer queries are optional. A driver stall, a slow native
frame or an audio device failure can still interrupt playback.

If six of eight timestamp pairs remain outstanding for eight consecutive
native frames, the presenter inserts a single fence. It polls with zero
timeout once per native frame. If the fence signals while older timestamps
are still unavailable, the presenter stops issuing queries for that context
and uses CPU and swap costs. While the fence is pending the queue still
limits optional work. A zero-width timestamp counter selects CPU timing
from the start.

When interpolation is active, the audio ring has room for a burst of
samples as the host catches up. Its extra capacity covers the pacer's
12-field limit, one incoming PAL field and two device blocks. Playback
still starts at the configured target. A burst can temporarily increase
latency while the existing rate controller drains the extra samples.

Menu smoothing includes the language selection row, the controller and
cards in Player Share, the moving boxes and results in Keepsies, and the
transition from star to car in Prize Car. Missing geometry, a discontinuity
or a failed capture keeps the original pose.

With HD textures, a fresh unmasked GP0(A0) upload can stay on the render
queue. The completed transfer owns its pixels. A read, abort or context
handoff must first publish any partial rows. Masked and restored transfers
retain the synchronous path. The rendering facade identifies new uploads.
The GL backend tracks their payload using the existing GP0 counter.
Keep the framework's original gpu.c in the target. It is part of execution
identity, which older snapshots without a build record require exactly.
Do not override state or netplay checks. When changing framework pins,
review the GP0 counter timing for both direct and DMA writes.

## Implementation and checks

- Menu sprite coverage is captured on the GPU from the texture selected for
  each draw. The texture shader resolves native or replacement pixels, live
  palettes and STP into a page atlas. Only the two endpoints and queued pages
  are retained. No pack-specific masks, CPU readback or PNG rescan are needed.
  HD captures use the mapped source texel span on each axis. Each output
  pixel integrates a 4x4 grid of resolved contributions. Native draws and
  HD draws exceeding the page budget keep the viewport-density path with
  their original texture. Full non-windowed replacements with independent
  alpha can share a capture within a page, never across generations.
  Visibility IDs use the display viewport. Intermediate frames replay sprites
  in order over the clean background, including the four PS1 blend modes.
  Composite panels and 3D movement still use their own reconstruction paths.
  An incomplete atlas or destination stencil dependency skips interpolation
  for the affected page.
- Compare a native sprite and two replacements at different scales. Include
  a hole over opaque native ink, new detail beyond the native silhouette,
  mirrored crops, a changing palette, a black STP shadow and overlapping
  draws that uncover an area hidden at both endpoints. Repeat at two viewport
  sizes, after cache eviction and across native preview and pack changes.
  Compare fine diagonals and scrolling credits against the earlier 4x4
  sampler. Measure first intermediate latency, steady presentation intervals
  and peak atlas memory separately with the 250 Hz target.
- The renderer owns [HD title alignment](https://github.com/BenGlut/psxrecomp/pull/2)
  and [HD menu backdrops](https://github.com/BenGlut/psxrecomp/pull/3), including
  when interpolation is off. HFR records the same vertical offset for intermediate
  frames and keeps both menu views available for the preview key. A view change
  breaks interpolation across the switch, even after two toggles in one field.
- Check native and HD menus with the mod off, in full-rate mode and with
  interpolation. Compare slanted titles, small text and italics. Enter the Spider
  selection screen and return to the map. Check the dimmed logo and sumos for a
  flash, stale tiles or a brightness change. Repeat while switching views.

- `mods/plugins/mmv3_hfr.c` reads the selected options at session start and
  gates extra CPU capacity on the race loop. A VBlank arriving during another
  interrupt gets a fresh handler entry for the controller poll. The two signals
  for one video field share a single pending bit. PAL clocks keep running.
- `tools/hfr/prepare.py` generates the guarded overlays for all five languages
  and embeds the OpenGL shaders. CMake stages one combined title catalog.
- The pinned runtime exposes no public hook for several presentation and
  session operations. CMake builds local copies of seven translation units,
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
