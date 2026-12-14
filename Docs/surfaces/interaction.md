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

Attach a **Dream Surface Interaction** component (`UDreamSurfaceInteractionComponent`) to each foot socket.
Enable *Shoe Print* and aim local X toward the toes. At each *Step Distance* it traces to the ground. For animation-driven
steps, turn off *Start with Tick Enabled* and call `PrintNow` on the corresponding foot in each landing notify.
Allow enough trace distance to reach the collision surface beneath deep snow. The component calls `SampleContact`
once for the state, puddle and snow depths, and grip. `OnContact` can trigger audio. The same step can bend
[plants](plants.md). Leave *Shoe Print* off for a disc. `Stamp` still uses a disc. In C++, a walking `ReportStep`
points the sole along the horizontal velocity. Wheels and stationary contacts keep the circular brush.

### Walking away and back

`RT_DreamSurfaceTrails` is a 1024² local map covering 51.2 m by default, shifted one eighth of its extent at a time.
Red carries pressure. Green and the other channels carry the water disturbance and waves. A sparse history in this
world stores individual snow contacts by position. With the clock paused, moving the camera restores just the
incoming strip. As time advances, the local snow layer catches up with weather at each site. An observer under
a roof can still see outdoor prints fill with snow. Returning to an area never replays splashes, sounds or plant events. Distance alone never expires a record. Dust and moving water stay local.

Under **Dream Surface → Trails** or the advanced settings of **Footprints and Ripples**, *Snow Print Budget*
defaults to 131,072 records. The oldest go first at the limit. Zero turns off history. By default snow, wind and
settling soften the marks over *Print Fill Hours*, *Print Wind Hours* and *Print Fade Hours* in game time.
Enable *Keep Snow Prints Until Thaw* to keep the original pressure through those changes. A thaw or flood can
still remove the snow. When observed weather and flood levels leave the ground map's rolling window, the
system applies them to older contacts in batches. It does not extend a weather override across a skipped date.
Changing the world or winding the clock back clears the timeline. This feature does not write a save game
or replicate steps to another client.

Each update accepts up to 256 immediate surface contacts. With history enabled, excess snow contacts still
reach the pressure layer through the spatial index without stirring water again. When the rolling ground
window no longer supports any snow at a footprint, fresh snowfall cannot bring the old pressure back.

Count every actor and both legs when choosing the budget. A single 100 km walk out and 100 km back
at 50 cm per step needs 400,001 contacts including the first. A budget of 524,288 covers that route with
some room for other contacts. Entries are allocated as the track grows. The maximum is 1,048,576.
Only enable preservation if fresh snow should leave old impressions unchanged.

Use `DreamSurface.Prints` or `GetSnowPrintCount` to count stored contacts. A returning area catches up with
any weather the background pass has not applied yet. `DreamSurface.Prints clear` or `ClearSurfacePrints` clears pressure and history
and lets the water settle normally. The [terrain material](materials.md#snow-prints) handles the depression.
Collision, `SampleSurface` and the snow depth returned by `SampleContact` describe the undisturbed ground.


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
