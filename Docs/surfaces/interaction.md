---
title: Masks, eaves and footprints
description: Mask brushes, roof captures, drip lines, footprints and water underfoot.
---

## Masks and roofs

A **mask brush** (`ADreamSurfaceMask`, or `UDreamSurfaceMaskComponent` on anything) multiplies
what the weather leaves beneath it — 0 masks an amount out, above 1 strengthens it, per wet / water / snow / dust (the
glaze follows the wet, frost and rime the snow): a
heated square with no snow, a path kept clear, more water in a gutter. A box or circle seen from above (the weather
zones' footprint function), fading over *Fade Distance*; overlapping brushes multiply; `SampleSurface` and the maps
(a mask map beside the cover, `RT_DreamSurfaceMask`) both see it. A **roof capture box** (`ADreamSurfaceRoofCapture`)
captures from above the height of what stands inside it — a roof, a canopy, a deck — with a depth capture when it
registers in a game world, when it moves and on `CaptureNow`, so what lies beneath stays dry and free of snow with no
shelter box placed by hand. The heights go to the cover map (up to four boxes near the camera) and are read back once
per capture, so the box is a weather shelter as well: exposure, the rain's fall paths and `SampleSurface` see it too.

## Eaves

A **drip line** (`ADreamSurfaceDripLine`, or `UDreamSurfaceDripLineComponent` on anything; along its X
axis, *Length* long) along a roof's lower edge drips while it rains and after: how hard (`DSF_EaveDrip`) follows the
rain landing on the roof and, once it stops, the roof's own film (the state in the open at the eave,
`SampleOpenSurface`) — it drips on while the film stays above *Drip From Wetness* (0.55 of a soaked film), fewer and
fewer drops as it dries, so a shaded, still eave drips longest; frozen, it stops. *Drops Per Metre* (8 a second in a
full rain) sets how many. The drops (`NS_DreamEaveDrips`: they form along the eave, fall freely and splash on the
ground traced below each end) ring the puddles they land in (the trail map, near the view). `GetDripStrength`,
`GetDropRate` ask it; `DreamSurface.Dump` lists every drip line with its strength, rate and live particles. The
showcase's hut and porch have them on their edges. `DreamSurface.EaveDrips` checks the rain, the drying and the
puddles' rings.

## Footprints

A **surface interaction** component (`UDreamSurfaceInteractionComponent`) on a character, a foot or a
wheel leaves prints: every *Step Distance* it moves (or on `PrintNow`) it traces down to the ground, asks what is
there (`UDreamSurfaceSubsystem::SampleContact`: dry, wet, puddle, snow, dust, ice or frost, with the state, the
puddle's depth, the snow's and the grip left) and calls `OnContact` with it — the place for a footstep sound or a splash — then presses a print
with `Stamp(Location, Radius, Strength)`. The prints go to a **trail map** around the camera
(`RT_DreamSurfaceTrails`, 1024² over *Trail Extent*, 51.2 m; placed by `DDW_SurfaceTrails`): how deep a print is and
how stirred the water. The materials sink the snow and the dust where it was trodden (the terrain function lowers
its snow too, the toon function cuts hard-edged holes) and ring the puddles where a step went in. Prints fill in as
fresh snow falls (*Print Fill Hours* of snow), the wind blows them over (*Print Wind Hours*) and they fade in any
case (*Print Fade Hours*, in game hours); the stirred water settles in *Ripple Seconds*, real time. The map follows
the camera in eighths of its size and keeps what it carried over; prints that leave it are gone. The trail map is
for the look: `SampleSurface` does not see the prints.

## Water underfoot

The trail map's other two channels are the puddles' water surface, a small wave field (its height
and how fast it moves) stepped on the GPU with each update (`TrailsCS`: a nine-point wave equation, the same every way
round so a ring stays round on the grid). A step into a puddle pushes the water away under the foot, down to the
ground; the water then rushes back, a ring runs out across the puddle and dies away, and the surface settles level —
*Wave Speed* (40 cm/s), *Wave Seconds* (1.2: how long a wave lives) and *Flow Back Seconds* (1.5), real seconds, in
*Project Settings ▸ Dream Surface ▸ Trails ▸ Water*. While the water moves the trail map updates every frame. The
materials (`DSM_Wave`) open the puddle where the water is pushed away, down to the wet ground beneath, and tilt its
surface along the waves (`WaveStrength`; the toon function draws a hard bright line on a steep wave, `ToonWaveThreshold`,
`ToonWaveBrightness`). An eave's drops push the water too, so a drip line rings the puddle below it. Like the prints, it
is for the look. `DreamSurface.Gpu.PuddleWaves` checks the hole, the ring and the level water after.

## A walker

`ADreamSurfaceWalker` walks an ellipse round *Center* (*Radii*) at *Speed* (1.2 m/s), on the ground
(traced from *StepUp*, 50 cm, above its feet: it climbs a curb or a step, but under a roof or into a box taller than
that it walks on through at the ground, never on top) and facing the way it goes, its two feet (surface interaction components) stepping in turn every half
*Stride*: prints in the snow and the dust, puddles pushed away and ringing, with no character or animation. Its body is
any mesh standing on its pivot; anything else that moves with a body can be attached to it.
`DreamSurface.Walker.Frame [behind] [height] [pitch] [side]` puts the view behind it (a shot tour's following view).
`DreamSurface.Walker` checks its pace, its loop and its alternating prints.

Console: `DreamSurface.Dump`, `DreamSurface.Remap` (integrate afresh), `DreamSurface.SaveMaps [name]` (PNGs under
`Saved/DreamSurface`), `DreamSurface.IntegrateEveryFrame 1` (to measure an integration), `DreamSurface.Stamp <x> <y>
[radius] [strength]` (one print) and `DreamSurface.Walk <x0> <y0> <x1> <y1> [stride]` (a line of footprints).
