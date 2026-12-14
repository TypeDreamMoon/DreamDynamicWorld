---
title: Setup
description: Enable the plugin, run the Setup commandlet and place the actors.
---

## Requirements

- Unreal Engine 5.8.
- The engine's **Niagara** and **MetaSound** plugins (the plugin enables them).
- A desktop renderer (Shader Model 5) for the sky cloud renderer, the wind fluid, the surface maps and the atmosphere's
  tables. On the mobile renderer each falls back to a cheaper form; [quality levels](../quality.md) says which.

The materials and effects are written as [DreamShader](https://shader.toolchain.64hz.cn) sources (`DShader/`) and
[DreamFX](https://fx.toolchain.64hz.cn) sources (`DFX/`). The assets generated from them are committed with the plugin,
so those plugins are needed only to change them.

## Setting up a project

1. Copy the plugin into the project's `Plugins/DreamDynamicWorld`, enable it and build.
2. Copy the `[CoreRedirects]` of the plugin's `Config/DefaultEngine.ini` into the project's `Config/DefaultEngine.ini`.
   They keep references to the old `/DreamWind` content and to `MPC_DreamWind` loading (the wind was a plugin of its
   own, DreamWind, until 2026-08-18; its module names, class names, `DreamWind.*` console variables and parameter
   names are unchanged). Package redirects are read before plugin configs are merged, so the plugin's copy alone
   does not apply.
3. Optionally run the Setup commandlet (below). Every asset it makes is committed with the plugin already; run it to
   repair them, or after changing what they are made from.
4. Drop an **`ADreamSky`** in the level and remove the level's own directional lights, sky light and height fog: the
   sky owns and drives them.
5. Drop an **`ADreamWeather`** to turn the weather on (without one the sky keeps to its style), and for wind optionally
   an **`ADreamWindGlobal`** ([setting up a level](../wind/index.md#setting-up-a-level)).

The [showcase](../tools/showcase.md) level has every actor placed and wired up; open it from the editor's *Dream World ▸
Demo Maps* menu to see what a level looks like.

## The Setup commandlet

```powershell
UnrealEditor-Cmd.exe <project>.uproject -run=DreamDynamicWorldSetup [switches] -unattended
```

Without switches it creates (or repairs) the shared assets: the shared parameter collection
(`MPC_DreamDynamicWorld`) with every subsystem's parameters, the wind's render targets and presets, the default sky
style, the weather map and presets, the surface maps, the clouds' panorama and 3D noise, the star map, the Milky Way,
the moon map and the sky light's white cubemap.

| Switch | What it does |
| :-- | :-- |
| `-TestMap` | also writes the sky test level, `Lvl_DreamSkyTest` (with `-Force` over an existing one) |
| `-CloudTestMap` | also writes the cloud volume test level, `Lvl_DreamCloudVolumeTest` (with `-Force` over an existing one) |
| `-SurfaceTestMap` | writes the surface test level, `Lvl_DreamSurfaceTest` |
| `-PlantMeshes` | rebuilds the five [plant meshes](../surfaces/plants.md) and `MI_DreamPlantLow`. For a source rebuild, run setup for the targets and collection first, then compile `MF_DreamPlantMotion` and `M_DreamPlant` in that order before using this switch. |
| `-WindFieldTestMap` | writes the wind field test level, `Lvl_DreamWindFieldTest` |
| `-WorldShowcase` | writes the showcase level, its dusk level and their assets (afresh on every run) |
| `-ForceStyle` / `-ForcePresets` | writes the class defaults over the existing default sky style / weather presets |
| `-ForceCloudNoise` | generates the clouds' 3D noise again |
| `-StarCatalogue=<path>`, `-ForceStarMap` | where the star catalogue is read from (default `<project>/Saved/StarData/bsc5.dat.gz`), and builds the star map again ([stars](../sky/night.md#stars)) |
| `-ForceMilkyWay`, `-MilkyWayPreview` | bakes the Milky Way again; the preview also writes `Saved/DreamDynamicWorld/MilkyWay.bmp` |
| `-MoonMap=<path>`, `-ForceMoonMap` | where NASA's moon image is read from (default `<project>/Saved/MoonSource/lroc_color_2k.jpg`), and bakes the moon map again ([the moon's face](../sky/night.md#the-moons-face)) |
| `-AllowCommandletRendering` | without `-nullrhi`: also bakes the default style's sky table for mobile ([atmosphere](../atmosphere.md#without-shader-model-5-mobile)) |

Two more commandlets set up a part of the plugin:

- `-run=DreamWorldPlaySetup -ShowcaseMap` writes the gameplay showcase level and the audio assets (the sound graphs,
  the forest ambience preset and the two sound classes); `-ForceAudio` builds the graphs again, `-Force` the level.
  Run it after `DreamDynamicWorldSetup`.
- `-run=DreamWindSetup` creates or repairs only the wind's assets, as *Tools ▸ DreamWind: Setup Assets* does.

## Where to go next

- [World clock](../world/clock.md): the time of day, the sun and the moon, and what every other subsystem runs on.
- [Sky](../sky/index.md) and [weather](../weather/index.md): the two actors every level places.
- [Surfaces](../surfaces/index.md), [water](../water.md) and [wind](../wind/index.md): what the weather does to the world.
- [Console commands](../tools/console.md) and the [editor tools](../tools/editor.md) for trying things out.
