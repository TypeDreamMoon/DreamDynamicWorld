---
title: Showcase and test levels
description: The showcase level, the gameplay showcase and each subsystem's test level.
---

The plugin ships one level that shows everything together, a smaller gameplay level, and a test level per subsystem.
Most are written by the Setup commandlets ([setup](../getting-started/setup.md)); the editor's *Dream World ▸ Demo Maps*
menu opens them.

## Showcase

Everything the plugin does in one place, to look it over as a whole: **`/DreamDynamicWorld/Showcase/Maps/Lvl_DreamWorldShowcase`**,
written by `-run=DreamDynamicWorldSetup -WorldShowcase` (with the dusk level and its assets below). It is built afresh
on every run, so rerun it after updating the plugin to take in what it has gained.

To repair the join visible in reflections and snow, run `-run=DreamDynamicWorldSetup -ShowcaseTerrainOnly -nullrhi`
with the original `SM_DreamSurfaceGround` in place. It reads the border positions and normals of that 80 m square
and rebuilds only `SM_DreamShowcaseFarLand` and `SM_DreamShowcaseRoad`. Both maps stay untouched.

## The set

Rolling ground and a paved square under the surface materials (the terrain is soft ground, the square
hard), realistic props (stone, metal, wood) and a toon group (toon props and a toon figure) on the square. Beyond it a
**hut** to step into — stone walls, a Dream Interior inside them (indoors for the view, the sound, the weather and the
wind: the rain goes dull), a doorway (an open portal the air blows through), a wide glass window looking out (a portal
for the light and the sound, not the air), a roof the rain knows, a dim warm lamp over the table so the room reads by day and night —
and a **porch** before its door that only a roof capture box tells the weather about. A **window** stands in the open with the rain on its glass; a **pond** fills the dip (its rim follows
the bank just inside the waterline); a **grove** on the rolling ground has green crowns tagged as leaves (the rain
sounds on them); a **campfire** warms the air around it (a temperature volume) and keeps the ground round it clear of
snow and puddles (a mask brush); **crates** slide and tip in a gale (`UDreamWindForceComponent`); an irregular
**snow field** (a polygon zone) lies far ahead; it always hails on a **hail patch** south-east of the start (a circle zone); a **storm** drifts in from the west in the morning of the first day. A
wind terrain map baked over the set gives the roofs and the dips the puddles follow (props, posts and the crates are
pass-through). Ahead of the start stand two screens: the weather radar, and beside it the clock and weather widgets'
example card (`ADreamWorldWidgetsDisplay`). A bank of cloud is painted along the north horizon (`CP_ShowcaseClouds`
on an `ADreamCloudPaint`, see [painted cloud cover](../weather/storms.md#painted-cloud-cover)).

## The far land

Beyond the set the land runs on to the horizon (`SM_DreamShowcaseFarLand`, rings out to 35 km under
the terrain material, so snow lies on it): it meets the set's ground without a step and rises into near hills 5–7.5 km
out to the south-west and north-east (to some 600 m), mid mountains 12–16 km to the west (to 1.3 km) and a far range
24–30 km to the south (to 2 km), with low ranges closing the horizon all round. Past them, on a coast some 30–34 km
out, it sinks under a still sea (`SM_DreamShowcaseSea`), as it does from 700 m out in the open horizon to the east.
The sea runs on 600 km, past the horizon seen from 20 km up, bending away with the sky's planet, so from high up the
set is an island and the sea meets the sky on the planet's horizon, no edge of the land or the sea showing. The land
is there for what lies between the eye and the land — the aerial perspective, the fog — and has no collision.

## The day

Twelve real minutes a day, from 8:00 on 20 January (so the snow settles). The weather is a schedule
(`UDreamWeatherSelector_Sequence`) that repeats every 24 hours:

| Hours | Weather |
| :-- | :-- |
| 0–9 | clear (the night before, the morning) |
| 9–11 | cloudy |
| 11–13 | rain |
| 13–15 | storm (thunder) |
| 15–17 | after the rain (`WP_Overcast`, the ground still wet) |
| 17–20 | snow |
| 20–22 | dust |
| 22–24 | clear |

From 20:00 to 5:00 a sky modifier (`DSM_ShowcaseAurora`, an entry in the sky's *Conditional Modifiers*) lights the
aurora; the sky shows it only once it is dark.

## The dusk level

`Lvl_DreamWorldShowcaseDusk` is the same set with a level sequence playing at once in cinematic
mode (no movement, no HUD): `LS_DreamWorldShowcaseDusk`, twenty seconds of dusk into night (the time track, 17:00 to
23:00) while the clear sky turns to rain (the weather track: clear, then rain eased in over four seconds). Open the
sequence in Sequencer to scrub it.

## Looking it over

A shot tour stops the clock in each weather of the schedule and takes seven views — the wide
shot, the toon group, inside the hut, the doorway, the pond, the grove, the snow field — and in the storm the tornado
from beside the hut at its five stages (its own sheet) — then forces snow and dust by
day and a storm by night (the schedule has them the other way round), a winter morning after an evening's rain and a
clear, still night — frost and black ice at dawn, the thaw by late morning, then rime in a freezing fog (`-Parts cold`,
its own sheet) — looks at the far land from beside the hut (9 m
up, to the south-west) at noon, in the evening, overcast and in fog with the aerial perspective and the height fog each
on and off (`-Parts far`), shoots the sky's optics from the shot camera at an hour and in a weather that shows each,
drawn and not -- the fogbow in a fog bank at 16:00 looking north-east, a rainbow as a shower clears beside it, the
glory on the fog from 30 m up at 9:00 and on an overcast from 4 km up at 10:00 (the realistic clouds), the sun pillar
over the sunrise at 6:36 under a sheet of high ice cloud, the sun squashed on the horizon at 6:02 from 3 km up
(the air's own, none, three times), and the green flash on its last sliver at 5:46 (forced), the road mirage from head height at 13:00 (forced), the circumzenithal arc and
the 46 degree halo under the clear morning's sheet of high cloud at 8:00, iridescent cloud toward the sun on the
cloudy morning at 10:00, the anticrepuscular rays away from the low sun on the cloudy afternoon at 16:30
(`-Parts optics`, `SHOW_Optics_<name>[_Off].png`) -- and takes a frame every three seconds of the dusk sequence:
`Tools/Showcase/Invoke-ShowcaseTour.ps1 -Project <host>.uproject`, then `python Tools/Showcase/Make-ShowcaseSheet.py
<screenshots> <out>` for the overviews (rows the weathers, columns the views — the cars and the walker going round the square among them; the cold's, the far land's and the tornado's own sheets). The tour is plain `DreamWorld.Script`
files (`Tools/Showcase/tour_*.dws`: `time`, `move`, `aim`, `fov`, `settle`, `shot` lines). After each jump of the clock they
wait four seconds, for the drops of the weather before to land; inside the hut, two seconds before the shot, for the
indoor exposure to settle. `DreamWorld.ShotTour Hours=8/12/16/22` takes a quick round from the level's camera.
`DreamWorld.Showcase.Contents` and `DreamWorld.Showcase.DuskSequence` check that the levels hold all of the above (the
tornado half way through its life at the hour the tour shoots it, whose stages' hours the tour has).

## One storm in a single shot

Run `pwsh -NoProfile -File Tools/Showcase/Invoke-ShowcaseFront.ps1 -Project <host>.uproject` with a built host
and the showcase installed. This starts an off-screen game at 30 fps. The 55-second take goes from a dry morning
through wind, drizzle, steady rain and thunder to a clearing sky over wet ground. Eight stills go to the game's
DreamWorld screenshot folder. The log check also verifies the remaining puddles, pond mist and release of the override.

Use `-Capture` **instead** of the default stills to save 1,650 numbered PNG files. Set `-ResX` and `-ResY` first
if storage is limited. Keep earlier `SHOW_Front*` takes in a separate folder. `-LinesOnly` just returns the timeline.
To use a non-blocking recorder supply its console command with `-RecorderCommand`.

## Timing it

`Tools/Showcase/Measure-ShowcaseGpu.ps1` times the GPU features one at a time on the showcase level at
1920x1080, each at a fixed view and weather: the surface maps, the surface materials, trails, ripples, window glass,
the rain, snow, dust and debris particles, the cloud renderer, light shafts, the aurora, the star map, the lens flare,
drops and frost on the lens, heat haze, the rainbow, the fogbow, the glory (on fog, on the clouds below), the sun pillar and an eclipse; the base pass, as a control (a run whose base pass
reads well above the usual had the GPU shared); and the fogs by their own GPU events -- the ground fog's draws
(`M_DreamGroundFog`), the wind fog's pass (`M_DreamWindFog`) and the height fog's volumetric fog -- in three views
(`MorningMist`, the terrain fog held full over the set at dawn; `ValleyFog`, the fog bank in the pond's dip;
`WindFog`, the wisps in a freezing fog) at medium, high and epic (`-Only MorningMistGround2,ValleyFogWind3,...`). A
whole frame's difference drowns in another program's use of the GPU; a feature's own events do not. A feature with a switch is timed off and on (its own
GPU events, or the whole frame), one with passes of its own by those passes; each figure is the median of `-Samples`
(7) ProfileGPU dumps. It starts only on a quiet GPU (under `-MaxBusy`, 15 %, by nvidia-smi; after `-WaitMinutes` it
gives up and names the processes using it, stopping none), samples every process's GPU use while it runs, and writes a
Markdown table next to the run's log: the feature, whether it is on by default, its cost, and how busy the GPU was with
other work meanwhile. A whole run takes some minutes; `-Only Rain,LensFlare -Samples 1` is a quick check, `-Shots`
pictures each feature's view, `-Log` reads a run again.

## Gameplay showcase

`UnrealEditor-Cmd.exe <project> -run=DreamWorldPlaySetup -ShowcaseMap` (after `DreamDynamicWorldSetup`) writes
`/DreamDynamicWorld/Play/Maps/Lvl_DreamWorldPlay` and the audio assets under `/DreamDynamicWorld/Audio`: a hut (go
in: the rain goes dull; stand in the door), a porch (a roof overhead, open all round), a grove (leaves), a campfire
(warm air), crates the wind pushes, a storm that drifts in from the west on the morning of 21 June (over the area around ten, gone by half
past twelve), a storm spawner, and 7 km to the north a snowfield of no regular shape (an outline zone some 7 km
across with a bay cut into its south side) over land that reads the surface maps, under weather that runs clear → rain
→ storm → cloudy every three hours.
`-ForceAudio` builds the graphs again, `-Force` the level.

## Sky test level

`/DreamDynamicWorld/Sky/Maps/Lvl_DreamSkyTest` (`-run=DreamDynamicWorldSetup -TestMap`): grey floor, primitives, the sky, random
weather, a thunderstorm zone 35 kilometres away, and a camera looking south-west so the sunset and the storm
are in frame.

## Surface test level

`/DreamDynamicWorld/Surface/Maps/Lvl_DreamSurfaceTest` (`-run=DreamDynamicWorldSetup -SurfaceTestMap`): a pavement under a canopy with
a shelter box (dry beneath it), a pergola found by a roof capture box, a heated circle (a mask brush), a pond, a window, a wind
terrain map baked over the test area (roofs, and the dips the puddles follow), realistic
props (stone, metal, wood) and toon props and a toon figure, rolling ground,
and a snow zone of no regular shape far ahead (an outline zone) whose border shows on the ground. The schedule is clear; force the weather
(`DreamWeather.Set WP_Rain`) with a short day (`DreamWorld.DayLength 0.5`) to watch it change.

## Wind test level

Open **`/DreamDynamicWorld/Wind/Maps/Lvl_DreamWindTest`** (Content Browser ▸ Settings ▸ *Show Plugin Content* ▸
DreamDynamicWorld Content ▸ Wind ▸ Maps; make sure the viewport is **Realtime**). It is built by hand, not by Setup, and has everything wired up:

* a 9 000-blade `ADreamWindGrassField` (engine cone + `M_DreamWindGrass`, bounds-based tip mask), the
  green tips lean with the global wind and ripple with the gusts;
* a `WindDebugPlane` (`M_DreamWindDebug`: hue = direction, brightness = speed) with the CPU
  arrow grid on top (`NS_DreamWindDebug`), and the GPU leaves (`NS_DreamWindLeaves`) drifting over the field;
* four "hills" (cubes) and a baked `Lvl_DreamWindTest_WindTerrain` on `DreamWindGlobal`, so wind speeds
  up on the tops and steers around them;
* an `ADreamWindSourceActor` **fan lane** (a directional source with `Stretch 5`: a 35 m jet, arrow
  shows the push), a **vortex** source, and an `ADreamWindImpulseEmitter` that fires a radial burst
  every 4 s — all live in the editor viewport, no PIE needed;
* a roofless **hut** with a `Shelter` source (the grass inside stands still, the debug ground goes
  dark) and a two-wall **corridor** whose shelter is a 900 cm/s wind zone along it;
* a solid **wall** and, beside it, a **fence** tagged `DreamWind.PassThrough`: the wall drags a wind
  shadow across the grass behind it, the fence does not; the tall "hills" trail long shadows downwind
  (the terrain map is baked at 512, 39 cm texels).

Try: select `DreamWindGlobal` and drag *Wind ▸ Direction / Speed / Gust Strength*; type
`DreamWind.DebugDraw 3` for the 3D arrow field (`DreamWind.DebugDraw.Range 3000` to see more of it,
`.Color 1` for direction hues); toggle *Wind Volume* off on a grass instance to see what the analytic
layer alone gives; `DreamWind.Volume 0` to A/B the whole volume. The PlayerStart sits between the fan
lane and the hut, so PIE drops you in the middle of it.

The three demo actors (`DreamWindDemoActors.h`, `DreamWindImpulseEmitter.h`) are plain C++ and stay
usable in your own levels; none of the runtime depends on them.

## Wind field test level

`/DreamDynamicWorld/Wind/Maps/Lvl_DreamWindFieldTest` is generated (`-run=DreamDynamicWorldSetup -WindFieldTestMap`)
for measuring and comparing the wind field itself: flat ground with 40 000 blades of wind grass, a 10 x 8 x 6 m house, a
24 m wall across the wind off to its side (in the fluid a wall's wake runs tens of metres: nothing stands right behind
it but the hill, 40 m on), an L-shaped corner opening downwind, a conical hill, a clearing with a radial burst every
4 s (an expansion in the fluid), a walker going round over the grass with a body in the fluid (its wake parts the
grass), a 900 cm/s wind along +x with no weather actor, and the terrain map baked over it. Where its pieces stand is in
`DreamWindTestMap.h` (`DreamWorld::Setup::WindTest`). `Measure-ShowcaseGpu.ps1 -Scene WindField` times the wind on it
(the volume update, the wind shadow, the runtime terrain map, the fluid's grids and walls, the distance field's update,
the volume's material reads, the grass).

## Cloud volume test level

`/DreamDynamicWorld/Cloud/Maps/Lvl_DreamCloudVolumeTest` (`-run=DreamDynamicWorldSetup -CloudTestMap`): the cloud
volumes' three looks side by side, a box, a sphere and a merged mesh, a toon cloud with a tunnel and a realistic one
to fly through and carve, and a painted castle high up; see [cloud volumes](../sky/cloud-volumes.md#test-level).
