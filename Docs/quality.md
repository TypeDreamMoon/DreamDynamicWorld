---
title: Quality levels
description: How each feature follows the engine's scalability, and what each level costs.
---

Dream Dynamic World follows the engine's scalability: each group of its features takes the level of the engine group it
belongs with -- the sky (`sg.EffectsQuality`), the surface maps (`sg.TextureQuality`), the weather's particles
(`sg.EffectsQuality`), its volumetric fog (`sg.ShadowQuality`) and the wind (`sg.EffectsQuality`) -- or Dream Dynamic
World's own, `r.DreamWorld.Quality` (0 low .. 4 cinematic, -1 the engine's; `UDreamWorldQuality::SetQualityOverride`
from a settings menu). When a level changes the world clock sets the console variables its group maps to, at the
scalability's priority, so anything set by hand (the console, an ini, a device profile) still wins; switching while the
game runs swaps them in place -- the clouds keep drawing, their history starting afresh, nothing goes blank.

| Level | Clouds | Light shafts | Sky extras (`DreamSky.SkyDetail`) | Particles | Volumetric fog |
|---|---|---|---|---|---|
| Low | the flat clouds (`DreamSky.Clouds.Flat 1`) | off | none (no aurora, halos, meteors, noctilucent clouds) | 35% | off |
| Medium | a third resolution, 96 samples, sun maps in 8 slices | off, 12 samples | aurora and halos; no meteors, satellites or noctilucent clouds | 60% | off |
| High | half resolution, 128 samples, 6 slices | on, 16 samples | all | 85% | on (in fog; clear air costs nothing) |
| Epic | half resolution, 160 samples, 6 slices (as tuned) | on, 24 samples | all | 100% | on (in fog; clear air costs nothing) |
| Cinematic | full resolution, 256 samples, the sun maps whole | on, 48 samples | all | 100% | on (in fog; clear air costs nothing) |

The wind takes its level from `r.DreamWind.Quality` (-1 = as above); only the GPU's field changes with it -- the CPU's
wind (`SampleWind`, forces, gameplay) is the same at every level:

| Level | Terrain map (L1) | Volume (L2) | GPU: the wind's own passes; the whole frame against low |
|---|---|---|---|
| Low | the level's baked map: speed and steering (its wind shadow, 25 texture reads a vertex, is left to the CPU) | none | none of its own; the frame's baseline |
| Medium | the runtime map | one fluid grid, 64×64×16 at 4 m (256 m across), 4 pressure iterations, no far grid | 0.09 ms; frame +0.24 ms |
| High | the runtime map | epic's grids with a quarter fewer pressure iterations near (6), the far grid every third frame | 0.19 ms (near 0.12, far 0.08 every third frame, walls, terrain map); the frame not timed apart from epic's |
| Epic | the runtime map | the settings, as tuned: near 64×64×32 at 1 m (8 iterations, MacCormack, vorticity), far 64×64×32 at 4 m stepped every other frame | 0.24 ms (near 0.13, far 0.08 every other frame, walls 0.01, terrain map); frame +0.41 ms |
| Cinematic | the runtime map | near 128×128×64 at 50 cm (64 m), 16 iterations; far 96×96×48 at 4 m (384 m), every frame | 0.96 ms (near 0.75, far 0.16); frame +1.13 ms |

(Medians, RTX 4070 Ti SUPER, 1920×1080, the wind field test level's 40 000 blades of grass, `Measure-ShowcaseGpu.ps1
-Scene WindField`; the frame row includes what the materials read.) The levels are drawn from the project settings: epic is them as they stand -- as the sky's epic is its tuned defaults,
and the engine's scalability is epic on a PC that has not detected its own, so that is what such a machine gets --, the
others scale them. A level with the
same grids takes effect at once; one with other grids fades the volume out over half a second, starts the new grids
from the wind as consumers had it without them (the terrain maps' shadow), and fades them in -- nothing jumps.
Without compute shaders (the mobile renderer) or a renderer at all, the wind runs as low: the analytic wind and the
baked terrain map, the volume's reads in the materials masked off (the same `MF_DreamWindSample`).

The surface maps take theirs from
`r.DreamSurface.Quality` (-1 = as above) as the world starts -- their state maps at half their size at low and medium,
three quarters at high, as authored above -- and keep that size while the game runs: a level changed then takes effect
at the next load (resizing would drop the wetness and snow they have gathered, a visible jump); `UDreamWorldQuality::GetLevel` gives any group's, and `QualityTable` the console variables
each group's levels set.
