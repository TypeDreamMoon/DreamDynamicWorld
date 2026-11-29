# DreamDynamicWorld

Systems that make a world feel alive, for Unreal Engine 5.8: a world clock with the sun and the moon, a sky with its
own cloud renderer, weather that changes with time and place, what the weather leaves on the ground, water that rises
with the rain, the sound of it, the air's scattering and the wind.

They share one set of conventions: **one model evaluated identically on the CPU and the GPU** (a single header
compiled as both HLSL and C++, so gameplay, cloth, materials and Niagara never disagree and nothing reads back from the
GPU), state that is a pure function of the world time, small camera-following volumes for what must be simulated
locally, and one Material Parameter Collection, `MPC_DreamDynamicWorld`, that every subsystem writes.

**Documentation: <https://world.toolchain.64hz.cn>** (English and Chinese). The same pages are in [`Docs/`](Docs/README.md).

| Subsystem | Modules |
| :-- | :-- |
| World clock, sun and moon, shared parameters | `DreamDynamicWorld`, `DreamWorldEditor` |
| Sky and its clouds, night sky, lens effects | `DreamSky` |
| Cloud volumes | `DreamCloud` |
| Atmosphere | `DreamAtmosphere` |
| Weather: zones, storms, fog, rain, snow, hail, lightning, radar | `DreamWeather`, `DreamWeatherFX` |
| Sound | `DreamWeatherAudio` |
| Surfaces: wetness, puddles, snow, dust, ice, hail, footprints | `DreamSurface` |
| Water | `DreamWater` |
| Wind: terrain maps, fluid, sources, whirlwinds | `DreamWind`, `DreamWindNiagara`, `DreamWindEditor` |
| Sequencer tracks and the gameplay showcase | `DreamWorldSequencer`, `DreamWorldPlayEditor` |

## Quick start

1. Copy the plugin into `Plugins/DreamDynamicWorld`, enable it (it needs Niagara and MetaSound) and build.
2. Copy the `[CoreRedirects]` of the plugin's `Config/DefaultEngine.ini` into the project's `Config/DefaultEngine.ini`.
3. Drop an `ADreamSky` in the level (and remove the level's own directional lights, sky light and height fog), an
   `ADreamWeather` for weather and, optionally, an `ADreamWindGlobal`.

Everything the plugin does is in one level, `/DreamDynamicWorld/Showcase/Maps/Lvl_DreamWorldShowcase`. See
[setup](Docs/getting-started/setup.md) for the Setup commandlet and [tests and tools](Docs/tools/tests.md) for the
test host.
