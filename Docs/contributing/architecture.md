---
title: Architecture
description: The shared models, the parameter collection and the source layout.
---

Notes for working on the plugin: how the subsystems share their models and their parameters, and where the code
lives. The conventions every subsystem follows are in the [overview](../index.md); building and testing it is in
[tests and tools](../tools/tests.md).

## The shared wind model

* `Shaders/Shared/DreamWindShared.h` is the single source of the analytic model. It is written in the
  HLSL/C++ common subset and included by the compute shader, the Niagara DI template, the DreamShader
  `Function` blocks (via `#include` hoisting) **and** by C++ through `DreamWindHlslShim.h`. Value noise
  with analytic derivatives on an integer-hashed lattice; curl of the noise gives divergence-free
  turbulence; gust fronts are stretched across the wind and advected downwind.
* Sources are never *added*: consumers blend toward a source's velocity by its footprint weight, so a
  source can never accumulate beyond its own strength and the result is frame-rate independent. On the
  GPU the volume blends the *total* wind toward the source (residual toward `source − analytic`).
* The volume is re-based every frame by the update pass (semi-Lagrangian back-trace through the
  previous window), so following the camera costs no copy; cells that were outside the old window start
  from zero. Two levels share one shader: the far level runs the same pass with 4× voxels; consumers
  take the near level inside its window and the far level outside it. Only one world drives the shared
  render targets at a time (the plugin's shared render target rule: see [shared render targets](../world/clock.md#shared-render-targets)).
* The wind's part of the shared collection is ten float4 (`DreamWind_P0..P2`, `V0`/`V1` near window,
  `V2`/`V3` far window, `T0..T2` terrain map) in exactly the layout `DW_UnpackParams` / `DW_UnpackVolume` /
  `DW_UnpackTerrain` expect; the DI and the compute pass use the same packing. Parameter ids are derived
  from the names, so a regenerated collection keeps them.
* Every function of the shared header carries `DW_FN` — `inline` in C++ — because every C++ file that
  includes the header compiles the whole model; built one file at a time (a project's adaptive non-unity
  build, the test host) plain functions would be defined in each.
* Terrain: the map is a data asset of plain floats (`UDreamWindTerrainMap::Texels`), so the CPU sample
  reads the very numbers the GPU does; the subsystem uploads the active map into `RT_DreamWindTerrain`
  (a fixed 2D render target materials reference) whenever it changes. Height relative to a box-blurred
  copy = exposure → speed multiplier; the blurred slope, clamped, → steering toward lower ground. Texels
  with nothing under them count as the lowest ground seen, not as a pit.

## Shared headers

Every model that both sides evaluate is one header in `Shaders/Shared/`, written in the HLSL/C++ common subset and
compiled into C++ through a small shim:

| Header | Model |
| :-- | :-- |
| `DreamWindShared.h` | the analytic wind, sources, terrain map and wind shadow |
| `DreamWeatherShared.h` | the zones' falloff and the split of what falls |
| `DreamSurfaceShared.h` | the surfaces' state, puddles, snow edges, glass rain, floods |
| `DreamAtmosphereShared.h`, `DreamAtmosphereScattering.h` | the air's scattering and its tables' coordinates |
| `DreamSkyGradeShared.h` | the sky style's grade |

## Layout

```
DreamDynamicWorld/
  DreamDynamicWorld.uplugin
  Config/DefaultEngine.ini        CoreRedirects for the old /DreamWind mount point and MPC_DreamWind
  Source/
    DreamDynamicWorld/            core: world clock, sun and moon, calendar, shared parameters, scheduler, snapshots,
                                  view probe and rooms, shared render targets, quality levels, configs, console
    DreamSky/                     sky actor, style, lighting, modifiers, sky cloud renderer, night sky, lens effects
    DreamCloud/                   cloud volumes
    DreamAtmosphere/              the atmosphere's tables and aerial perspective
    DreamWeather/                 channels, presets, selectors, modifiers, zones, storms, queries, shelters,
                                  lightning, fall paths, weather map, cloud painting, radar, clock and weather widgets
    DreamWeatherFX/               rain, snow, hail, sleet and dust around the view, fog actors, whirlwinds,
                                  weather status, camera shake
    DreamWeatherAudio/            the weather's sound, thunder, ambiences
    DreamSurface/                 surface state and maps, masks, roof captures, drip lines, footprints, vehicle glass
    DreamWater/                   water bodies, caustics
    DreamWind/                    wind subsystem, settings, sources, global actor, volumes and fluid, terrain maps,
                                  force component, demo actors
    DreamWindNiagara/             UNiagaraDataInterfaceDreamWind
    DreamWorldSequencer/          the Time of Day and Weather tracks
    DreamWorldEditor/             toolbar menu, cloud painting tab, DreamDynamicWorldSetup commandlet, editor tests
    DreamWorldPlayEditor/         Sequencer track editors, DreamWorldPlaySetup commandlet
    DreamWindEditor/              Tools menu, terrain baker, DreamWindSetup commandlet
  Shaders/Shared/                 the models shared by the CPU and the GPU (above)
  Shaders/Private/                the compute and pixel passes and the material includes
  DShader/                        DreamShader sources of the materials and material functions
  DFX/                            DreamFX sources of the Niagara systems and modules
  Content/                        the generated and hand-made assets, one folder per subsystem
  Tools/TestHost/                 the test host template, its generator, the test runner and sky scripts
  Tools/Showcase/                 the showcase tours, contact sheets and the GPU measurements
  Docs/                           these pages; Docs/zh-CN/ their Chinese translation
```
