---
title: Whirlwinds
description: Dust devils and tornadoes: their wind, dust and funnels, and the spawner.
---

A whirlwind (`ADreamWindVortex`, module `DreamWeatherFX`) is a dust devil or a tornado standing on the ground.

* **Its wind** is a source of its own (`EDreamWindSourceType::Twister`, the shared model: the same on the CPU and the
  GPU, so gameplay forces feel it as the grass and the rain do): the air turns round its core as a Rankine vortex
  (`TangentialSpeed` at the core's edge, `CoreRadius`; solid body inside, falling off as 1/r out to `Radius`), rises in
  the core's wall (`Updraft`, a hollow tube of rising air: the axis rises less) and is drawn in along the ground
  (`Inflow`), up to `Height`; it is added to the wind it stands in (it is carried along) rather than blended toward.
  The fluid takes it on top of its background, and its core near the ground is a sink there, so the pressure draws the
  air round it in along the ground and round the walls near it.
* **Its dust** (`NS_DreamWindVortex`, `M_DreamWindVortexDust`) is a thin turning column: puffs ride up its wall, each
  round the axis at its own pace, the column a little wider at the top and its top downwind with the wind aloft (a
  tornado's is the cloud of dirt round its foot). They are placed, not carried by the wind field: away from the view
  the wind's grids are too coarse for a core a few metres across, and carried puffs drifted off as a plume of blobs.
  The dust is lit by the sky and the ground, greyed as the sky's grade greys the weather and never brighter than the
  horizon behind it. How far it is seen goes with its size: it thickens a little with the distance (to twice by 8
  times its height, against the horizon's haze), fades from 8 to 20 times its height, and its puffs keep a few pixels'
  size (`MinPuffAngle`), so far off it is a faint thread rather than nothing -- a dust devil of a few metres is lost
  within some hundred metres, a big one is seen kilometres off. **Its debris** is thrown round by the wind field
  (`DreamWindForce`).
* **A dust devil needs dry, sunlit ground** (`bFollowWeather`): in rain, on wet or snowy ground, under a heavy overcast
  or with the sun low or down it dies down over some seconds, and comes back when the weather lets it.
* **A tornado's funnel** is the sky's: the vortex registers itself with the clock (`UDreamWorldSubsystem::SetVortex`:
  where it stands, how far it reaches, how strong, which way it turns, how fast, its lean with the wind aloft, when it
  formed) and the cloud renderer draws the funnel down from the cloud base. A dust devil is not registered.
* `Kind` (`SetKind`) fills the sizes, speeds and looks: a dust devil 8 m across, 40 m high, 12 m/s round its core; a
  tornado 120 m across, 600 m high, 50 m/s. `Intensity` (0..1) scales it all; `bClockwise`.
* **They come by themselves** (`ADreamWindVortexSpawner`), as the storms do: time is cut into `SlotHours` slots, each
  holding a whirlwind or not by the season's chances (`DustDevilChance`, `TornadoChance`: most in summer, none in
  winter by default), drawn from the world seed and the slot alone -- every machine, load and replay has the same ones.
  A dust devil only starts in the afternoon (`DustDevilHours`, 11..17). Each lives some minutes (`DustDevilMinutes`,
  `TornadoMinutes`), crosses the area on a straight line through a point within `PassRadius` of the spawner (from
  `PrevailingYaw`, give or take `DirectionVariation`), spins up over its first sixth and dies out over its last quarter.
* The showcase has a middling dust devil on the open ground west of the square (a core some 8 m across, 100 m high:
  a faint column still from 300 to 900 m off), and a spawner's tornado in the afternoon's
  storm: it crosses 2.5 km east of the hut from south to north, 18 minutes from 14:03, its whole life in view from
  beside the hut -- forming, touching down, moving on, roping out and breaking (one tornado a day on one line; Setup
  takes the first seed offset whose tornado on the showcase's day is half way through its life at 14.2 h, so every run
  of the level has the same one). `DreamWeather.Vortex <DustDevil|Tornado> x y
  [intensity] [scale]` stands one anywhere (`DreamWeather.Vortex off` takes them away); `DreamWind.DebugDraw 1` draws
  the column and its core.
* Measured (`DreamWind.Gpu.FluidTwister`, a dust devil in a calm): the fluid turns at 1120 cm/s round its core's edge,
  rises at 720 up its wall and draws the air in along the ground at 310.
