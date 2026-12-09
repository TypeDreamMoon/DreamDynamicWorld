---
title: Wind debug views
description: Overrides, the arrow field, slices and the global distance field.
---

The wind's console variables override its project settings for A/B tests and draw what it holds. Every command is
also listed in the [console reference](../tools/console.md).

## Overrides

`DreamWind.Enable 0|1|-1` and `DreamWind.Volume 0|1|-1` override the settings (-1 = the project setting);
`DreamWind.TimeScale` scales the wind's time (0 freezes it, and the ground fog's drift with it).

* `DreamWind.Occlusion 0|1|-1` switches the terrain maps' wind shadow off for every consumer (to time it, or to compare);
  `DreamWind.RuntimeTerrain 0|1|-1` the runtime terrain map (off: back to the baked map).
* `DreamWind.Fluid 0|1|-1` the fluid (0: the residual volume), `DreamWind.Fluid.DistanceField 0|1|-1` its walls from the
  global distance field (0: the terrain maps' heights), `DreamWind.Fluid.Stats` reads the volumes back and logs the
  largest and mean deviation, the walls and any NaN.
* `DreamWind.Explode x y z [radius] [strength] [duration]` an explosion there; `DreamWind.Rotor x y z [radius] [thrust]
  [reach] | off` a hovering rotor's downwash; `DreamWind.SetWind speed [gust] [turbulence] [yaw]` the global wind at once.

## Arrow field

* `DreamWind.DebugDraw 1` — volume windows, sources (spheres / shelter boxes), the global arrow;
  `2` — also the **arrow field**; `3` — the arrow field only.
* The arrow field is a **3D lattice fixed in world space** (anchored at the world origin in X, Y and Z),
  and only the cells inside `DreamWind.DebugDraw.Range` (cm, default 2000) of the **player camera**
  (the viewport camera in the editor) are drawn — walk through it and the arrows stay put. Each cell is
  one CPU sample (analytic + terrain + sources, what cloth and gameplay see): the arrow points along the
  wind, its length is `Speed × DreamWind.DebugDraw.Scale` (default 0.25 cm per cm/s), and its colour is
  `DreamWind.DebugDraw.Color` — `0` speed ramp blue → green → yellow → red up to
  `DreamWind.DebugDraw.MaxSpeed` (1500), `1` direction hue (the same wheel as `M_DreamWindDebug`),
  `2` gust factor (blue lull → white → red gust). Calm cells (shelters, the eye of a vortex) draw as dots.
* `DreamWind.DebugDraw.Spacing` (default 250 cm) is widened automatically if the range would need more
  than 4096 cells; `DreamWind.DebugDraw.Field3D 0` gives flat sheet(s) instead — `DreamWind.DebugDraw.Layers` planes
  from world Z `DreamWind.DebugDraw.Height` upward.

## Slices

Slices are seen in the 3D view and in screenshots, which the arrows are not. `DreamWind.Slice <mode> [height] [size]
[yaw]` lays a plane under the camera (`ADreamWindSliceActor`, also placeable): `0` the whole wind (hue = direction,
brightness = speed; the runtime terrain map where it runs), `1` the baked terrain map alone (grey = how much wind its
shadow leaves, red inside a solid, warm where it speeds the wind up, cool where it slows it), `2` the dynamic volume
alone (its residual — the fluid's deviation — the near window's edge, the fluid's walls grey), `3` the engine's global
distance field (red on a surface, white near one, blue farther off, magenta where the view had none), `4` the runtime
terrain map alone (as `1`), `5` what the fluid's pressure left of the divergence (black none, red 5 %, yellow 10 % of
the speed; walls grey; it turns `DreamWind.Fluid.ShowDivergence` on). A yaw stands the plane up, 15 m ahead of the
camera, across that yaw. `DreamWind.Slice off` takes it away.

`DreamWind.TerrainFactor x y` prints how much of the wind reaches the top surface at a point, as the runtime terrain
map's CPU grid has it (1 open, under 1 a lee, over 1 a ridge), with its speed-up, wind shadow height and top there.

## Global distance field

The renderer keeps the global distance field up to date only while something uses it: Lumen *with software tracing*
(with hardware ray tracing Lumen never asks for it), distance field AO, or a material or Niagara system that reads it.
`DreamWind.DistanceField 1` asks for it on the wind's behalf (`r.AOGlobalDistanceField.DetailedNecessityCheck 0` and
`r.GlobalDistanceField.DetailedNecessitySufficient 1` while asked, put back after); the project still needs *Generate
Mesh Distance Fields*. `DreamWind.Gpu.DistanceFieldProbe` checks it on the wind field test level.
