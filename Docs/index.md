---
title: Overview
description: A world clock, sky, weather, surfaces, water, sound, atmosphere and wind for Unreal Engine 5.8, sharing one model on the CPU and the GPU.
---

DreamDynamicWorld is a set of systems that make a world feel alive, for Unreal Engine 5.8: a world clock with the sun
and the moon, a sky, weather that changes with time and place, what the weather leaves on the ground, water that rises
with the rain, the sound of it, the air's scattering and the wind.

They share one set of conventions:

- **One model, evaluated identically on the CPU and the GPU.** Each subsystem's model is a single header compiled as
  both HLSL and C++, so gameplay, cloth, materials and Niagara never disagree and nothing reads back from the GPU: the
  wind a gameplay query gets is the wind the grass bends in, the wetness a footstep finds is the wetness a material
  draws.
- **A pure function of the world time.** The schedule, the storms, the surfaces' state and the clouds' shapes follow
  the world clock and seed, so the same moment looks the same on every machine, after a load and in a replay.
- **Small camera-following volumes and maps** for what must be simulated locally: the wind fluid round walls, the
  surface maps, the weather map, the footprints.
- **One Material Parameter Collection**, `MPC_DreamDynamicWorld`, that every subsystem writes. A material may
  reference only two collections, so a material that reads the wind and the sky still leaves one for the project.

## Subsystems

| Subsystem | Modules | Content | Pages |
| :-- | :-- | :-- | :-- |
| World clock, sun and moon, shared parameters | `DreamDynamicWorld`, `DreamWorldEditor` | `/DreamDynamicWorld/MPC_DreamDynamicWorld` | [world clock](world/clock.md), [indoors](world/interiors.md) |
| Sky | `DreamSky` | `/DreamDynamicWorld/Sky/**` | [sky](sky/index.md), [clouds](sky/clouds.md), [night sky](sky/night.md), [optics](sky/optics.md), [modifiers](sky/modifiers.md), [moments](sky/moments.md) |
| Cloud volumes | `DreamCloud` | `/DreamDynamicWorld/Cloud/**` | [cloud volumes](sky/cloud-volumes.md) |
| Atmosphere | `DreamAtmosphere` | — | [atmosphere](atmosphere.md) |
| Weather | `DreamWeather`, `DreamWeatherFX` | `/DreamDynamicWorld/Weather/**` | [weather](weather/index.md), [fog](weather/fog.md), [precipitation](weather/precipitation.md), [storms](weather/storms.md), [climate](weather/climate.md), [radar](weather/radar.md) |
| Sound | `DreamWeatherAudio` | `/DreamDynamicWorld/Audio/**` | [sound](sound.md) |
| Surfaces | `DreamSurface` | `/DreamDynamicWorld/Surface/**` | [surfaces](surfaces/index.md), [materials](surfaces/materials.md), [masks and footprints](surfaces/interaction.md), [interactive plants](surfaces/plants.md) |
| Water | `DreamWater` | `/DreamDynamicWorld/Water/**` | [water](water.md) |
| Wind | `DreamWind`, `DreamWindNiagara`, `DreamWindEditor` | `/DreamDynamicWorld/Wind/**` | [wind](wind/index.md), [terrain and fluid](wind/terrain-and-fluid.md), [whirlwinds](wind/whirlwinds.md) |
| Sequencer and the gameplay showcase | `DreamWorldSequencer`, `DreamWorldPlayEditor` | `/DreamDynamicWorld/Play/**`, `/DreamDynamicWorld/Showcase/**` | [sequencer](sequencer.md), [showcase](tools/showcase.md) |
| Use from other plugins and projects | `DreamDynamicWorldInterface` | — | [interface](world/interface.md) |

Each subsystem keeps its own modules, content folder, settings section (*Project Settings ▸ DreamPlugin*) and console
prefix. They share the core module: the world clock, its scheduler and snapshots, and the shared parameter collection.
[Quality levels](quality.md) says how each follows the engine's scalability.

## Where to start

- [Setup](getting-started/setup.md): enable the plugin, run the Setup commandlet and place the actors.
- [Showcase and test levels](tools/showcase.md): everything the plugin does in one level.
- [Editor tools](tools/editor.md) and [console commands](tools/console.md): try a time of day, a weather or a debug view.
- [The Dream World Panel](tools/panel.md): change settings by category (so far the lens effects).
- [Tests and tools](tools/tests.md) and [architecture](contributing/architecture.md) for working on the plugin.
