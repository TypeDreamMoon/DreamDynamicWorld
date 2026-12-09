---
title: Tests and tools
description: The automation tests, the test host and the measuring scripts.
---

## Running the tests

The plugin's automation tests run in a **test host**: a minimal project on a stock installed engine whose
`Plugins/DreamDynamicWorld` is a git worktree of the plugin, so work in progress never reaches a working project and
the plugin is built file by file (`Tools/TestHost/README.md` says how to make one with
`New-DreamDynamicWorldTestHost.ps1`).

```powershell
pwsh -NoProfile -File <host>\Plugins\DreamDynamicWorld\Tools\TestHost\Invoke-DreamDynamicWorldTests.ps1
```

It builds the editor target and runs the tests headlessly (`-nullrhi`, no window, below-normal priority): by default
every prefix the plugin has, `DreamWind.`, `DreamWorld.`, `DreamSky.`, `DreamWeather.`, `DreamCloud.`, `DreamSurface.`,
`DreamAtmosphere.` and `DreamWater.`. `-NoBuild` skips the build, `-Filter` picks other prefixes. The report lands in
`<host>/Saved/DreamDynamicWorldTests/<stamp>/` (`index.json`, `editor.log`). Exit codes: `0` all passed, `1` the build
failed or nothing ran, `2` a test failed. The editor starts from a window layout of the run's own, a new file in that
folder, so the Dream World Panel is not open in it; `-SharedLayout` starts it with the layout every editor shares, and
with the panel open there the panel's tests do not begin. The summary says how many tests the open panel held back. In
the editor, `Automation RunTests DreamWind.` (or any prefix) runs them
there. (`DreamQA.*` is not among them: those tests need the editor with a renderer. `DreamQA.Captures.*` watches a
world beside each kind of capture, in the editor and in play: none may be taken for the view. `DreamQA.Edges.*` fills
what a frame never writes (`r.RDG.ClobberResources`): no picture may change; the clouds' test first makes sure that
clouds stand along the sides it looks at. `DreamQA.Edges.Paths` does the same in play, split between two players
under a planar reflection, where a picture may change by the level or two that two sessions differ by anyway.
`DreamQA.Edges.LookForClouds` tries that look on made-up pictures and,
unlike the others, needs no renderer.) Tests that need a
renderer (the `.Gpu.` ones and a few more) say so and pass without checking anything under
`-nullrhi`; run them with a renderer to have them check.

**Save your level before you run tests in your own editor.** Those of the panel (`DreamWorld.Tuning.*`), among others,
open a new level in place of yours, without asking, and clear the undo history. **Close the Dream World Panel first:**
open, it would take what they do to the sky for yours and keep it in your settings, so they do not begin while it is
(an editor started for tests opens it again if your saved layout has it; `Invoke-DreamDynamicWorldTests.ps1` starts
one with a layout of its own unless `-SharedLayout`). The panel's make their assets in a new
folder each time, `DreamWorldPanelTest_` and an id in the project's `Content`. They delete only what they made
themselves, and a file only if it is still as they wrote it. What they cannot be sure of they leave, and say so. An
editor that closes or crashes in the middle of one can leave such a folder behind. `DreamWorld.Tuning.OwnAssets` lists
the folders it finds and never deletes them; look at what is in one, then delete it yourself.

## What they cover

`DreamWorld.*` covers the clock (run, events, jumps, transitions,
snapshots), the sun and moon (artistic path; Tokyo's solstice noon, the equinox, Sydney; the 2026 lunar and
solar eclipses for the moon's phase), the stars' sidereal time (the epoch, a January evening in both modes, four
minutes a night, no jump at midnight), the scheduler, the parameter ids, `DreamWorld.Interior.*` (a room's view shut
and with its door and window open, every change told, the weather kept out inside and not right outside, the wind calm
inside and blowing in through the open door, not through the glass window; with a renderer
`DreamWind.Gpu.FluidPortals`, the fluid's draught through a hut) and the view probe (a closed room, a
porch, the open; rays spread over the round, easing, teleports). `DreamWorld.Tuning.*` covers the Dream World Panel
(every lens setting on one card, once, and each way of leaving one out found; edits, undo and reset reaching the source
style and not a level's copy; the plugin's styles read-only, the same files after being copied, and no name ever
overwritten; several skies, deleted, renamed and empty styles, other levels, play sessions; the flare's switch and
preset agreeing; console variables found in the way and put back; its rows and filters; its menus, also once it is
closed; and that these tests clean up only what they made themselves). `DreamSky.*` checks that a style's
day is continuous (the main light never jumps, sun and moon never light at once, exposure eases), drives a
sky actor in a game world (snap on jumps, easing while the clock runs, the night hand-over) and the indoor and
flash lighting. `DreamWeather.*`
covers the selectors (determinism, weights, persistence, seasons and hemispheres), the schedule (every channel
eases; clouds gather before a change and rain follows it), modifiers (fades, priorities, forced weather), zones
(falloff, priorities, the fixed order of equal priorities, and the weather map's records run through the shared
falloff on the CPU agreeing with the point query), events with hysteresis, the wind and the environment the sky
reads, temperature with height and snow above the freezing line, snapshots of modifiers, shelters, lightning
(strike counts, determinism, rods, the multi-stroke flash), the fall paths (a roof, the open, a shelter without
geometry, wind, the forward bias, spreading, a drop's own segment across a gust) and `DreamWeather.FX.*` the rain
effects driven by real weather.
`Automation RunTests DreamWind.` — `DreamWind.Shared.*` are pure C++ over the shared model
(determinism, continuity across lattice cells and in time, calm wind, source blending incl. jets and
shelters, packing, terrain, occlusion: max-height atlas, tap levels, wall shadow both ways, holes/ripple),
`DreamWind.Perf.CpuSample` times the CPU sample, `DreamWind.Subsystem.TickAndImpulse` drives a real
subsystem tick with an impulse in whichever editor/game world is up, `DreamWind.Terrain.GridShadow` the runtime
terrain map's CPU grid (a wall's lee and its wedge, the wind turning, unswept cells). With a renderer, on the wind
field test level: `DreamWind.Gpu.RuntimeTerrain` (the GPU's map has the house's lee where the wedge says and none
upwind, the CPU grid agrees, and the lee follows the house when it moves, found by the refresh strips alone),
`DreamWind.Gpu.Fluid` (in a steady wind, averaged over six reads: the air turns back in the house's lee, blows faster
past its sides than in the open, spins opposite ways behind its two downwind corners, turns back in the L's pocket and
not in the open, stays still in the house's walls, with the walls from the distance field — twice, 300 frames apart —
and from the heights; and the residual divergence), `DreamWind.Gpu.FluidDisturbances` (in a calm: a body walking at
3 m/s leaves a wake behind and little before or beside it; an explosion before the long wall bursts out on the open
side and barely behind the wall; a rotor's downwash goes down under it and out over the ground all round),
`DreamWind.Quality.Tiers` (what each quality level runs), `DreamWind.Gpu.FluidQuality` (switching epic, high,
cinematic, medium, low and back while it runs: the volume fades and never jumps, the grids change only once it is out,
high at once on epic's grids, the flow round the house as at epic at high and cinematic, medium's one coarse grid, low
without volume or runtime map),
`DreamWind.Gpu.FluidPlayInEditor` (while a play session runs only it solves the volumes; back in the editor none of its
blast is left in them), `DreamWind.Twister.*` (a whirlwind's wind: Rankine, the hollow updraft, the inflow along the
ground, added to the wind; one standing in the CPU's wind and in the clock's register; a year of the spawner's
whirlwinds: the same for the same seed, in their seasons and hours, spinning up and dying out), `DreamWind.Gpu.FluidTwister`
(the fluid turns, rises and draws in round a dust devil) and `DreamWind.Gpu.DistanceFieldProbe`.
`DreamAtmosphere.Model.*` hold the shared model on the CPU to closed forms and to what skies do (the transmittance
overhead, the red sun on the horizon, the earth's shadow, the tables' coordinates both ways, a blue noon zenith about
as bright as a clear sky's, a paler horizon, the haze's glow round the sun, a warm sunset, twilight dimming to night
with a blue zenith, the haze along the ground: its closed-form transmittance, blue, building up with distance, bright
toward a low sun); `DreamAtmosphere.Gpu.*` (with a renderer) the GPU's tables and aerial perspective volume to the
CPU's integrals, and that the tables are rebuilt only when the air changes.
`DreamSurface.Flood` holds a flood to the CPU's state only (under the water, on the bank, beside the pond, the wet mark
drying, the silt staying). The surface maps' flood is tested on made-up ground only (`DreamSurface.Gpu.UnknownGroundFlood`,
below); how far a flood reaches in a level is checked on the showcase instead -- the forced tour's `PondReceded` shot and
`DreamSurface.SaveMaps`' flood map after a flood.
Nine tests hold what reads the wind's runtime terrain map to ground it knows, and to the right place:
`DreamSurface.Gpu.EmptyGroundLow` (no lows on ground that is not known, as the camera moves up and down),
`DreamSurface.Gpu.GroundEdgeLow` (no hollows at the edges of flat and even sloping ground; a real one stays),
`DreamSurface.Gpu.UnknownGroundFlood` and `DreamSurface.Gpu.UnknownGroundWindFactor` (no flood and no lee where no ground is
known), `DreamSurface.Gpu.UnknownGroundFarShapes` (the far level's speed-up and steering beside such cells, against
means worked out separately), `DreamSurface.Gpu.GroundNotCapturedYet` (areas new to the window, and another
world's old heights), `DreamSurface.Gpu.GroundFromHighCamera` (no roof and no lee made up from high above),
`DreamSurface.Gpu.CoverMovesWithNearMap` (the cover and mask maps, read frame by frame where the materials read them, as
the near map moves or changes its width), and `DreamWind.Terrain.GridUnknown` (the CPU grid beside gaps). The eight
`DreamSurface.Gpu.` ones need a renderer.

## Tools

| Script | What it does |
| :-- | :-- |
| `Tools/TestHost/New-DreamDynamicWorldTestHost.ps1` | makes or checks a test host (`-WhatIf` reports only) |
| `Tools/TestHost/Invoke-DreamDynamicWorldTests.ps1` | builds the host and runs the tests (above) |
| `Tools/TestHost/Take-DreamSkyShots.ps1` | one shot per hour on the sky test level (`DreamWorld.ShotTour`) and a contact sheet |
| `Tools/TestHost/Invoke-DreamSkyScript.ps1` | runs a `DreamWorld.Script` file (`-Script`) or lines (`-Lines`); `-FixedFps 30` steps the game clock 1/30 s a frame |
| `Tools/TestHost/Measure-DreamSkyGpu.ps1` | GPU time of the dome, the sky capture and the cloud renderer per look, weather and view |
| `Tools/TestHost/Measure-DreamSkyStability.ps1` | flies the view at `-Speeds` (m/s) and counts the frames where the sky jumps |
| `Tools/Showcase/Invoke-ShowcaseTour.ps1` | the showcase's shot tours ([showcase](showcase.md#looking-it-over)) |
| `Tools/Showcase/Make-ShowcaseSheet.py` | lays a tour's screenshots out as contact sheets |
| `Tools/Showcase/Measure-ShowcaseGpu.ps1` | times the GPU features one at a time ([showcase](showcase.md#timing-it)) |

The game-window scripts refuse to start while a game runs unless `-Force`, and `-OffScreen` puts the window off the
desktop (it still renders). The GPU numbers are only as quiet as the GPU: another editor or game on it shows up in them.

`DreamWorld.Script <file>` runs one line at a time: a console command, or `wait <frames>`, `settle [frames]` (until no
shader compiles, then that many frames), `time <hours>`, `aim <pitch> [yaw]` (or `aim sun|moon|antisun [pitch offset]`), `fov <degrees>` (0 gives it back),
`move <x> <y> [z]`, `rise <dz>`, `home`,
`fly <m/s> [heading] [climb m/s]`, `shot <name>`, `frames <name> <count>`, `mark <label>`, `quit`. `time` stops the
clock (it sets the hour paused), and `settle` and `wait` only let frames go by: for weather to build up over hours
(snow lying, rime, puddles, the surfaces' memory), let the clock run: `DreamWorld.Pause 0`, `wait <frames>`,
`DreamWorld.Pause 1` (as `Tools/Showcase/tour_cold.dws` does).
