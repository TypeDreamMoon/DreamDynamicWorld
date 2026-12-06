---
title: Wind
description: The wind's layers and setup, and reading it in materials, Niagara and gameplay.
---

Modules `DreamWind`, `DreamWindNiagara` and `DreamWindEditor`. A dynamic, world-scale wind field, built to be
**cheap where it counts and consistent everywhere**: an analytic model evaluated identically on the CPU and the GPU,
plus small camera-following volumes for local air. The [terrain map and the fluid](terrain-and-fluid.md),
[whirlwinds](whirlwinds.md), [debug views](debugging.md) and [performance](performance.md) have pages of their own.

| Layer | What | Cost | Who reads it |
| :-- | :-- | :-- | :-- |
| **L0 analytic** | direction · speed · travelling gust fronts · curl turbulence, a pure function of (position, time) | ALU only, 3 (cheap) or 6 (full) noise evaluations; 0.05 µs / 0.09 µs on the CPU | everyone |
| **L1 terrain** | a baked 2D map over the level: ridges blow harder, hollows are sheltered, wind steers toward valleys, and level geometry casts a **wind shadow** (walls, rocks, hill crests; calm inside solids) | 1 bilinear fetch + 25 for the shadow march, ~1 MB per 256² map (2 MB with its max-height chain) | everyone |
| **L2 volume** | two 64×64×32 RGBA16F windows that follow the camera (near: 1 m voxels / 64 m, far: 4 m voxels / 256 m); a fluid round walls (flow round buildings, corner eddies, backflow in the lee), sources' impulses and wakes; or, with the fluid off, the residual wind advected and decayed | 0.2 ms for both grids (fluid), ~8 MB | materials (on by default), Niagara GPU |
| **L3 sources** | velocity fields with a footprint: directional / radial / vortex spheres (directional and vortex can be **stretched** into a jet along their axis) and **shelter** boxes (calm interiors, wind zones); transient impulses or components that follow an actor | per source, ≤ 64 uploaded | CPU sample, volume, Niagara |

Consumers, all fed from the same `UDreamWindSubsystem`:

* **Materials** — the shared `MPC_DreamDynamicWorld` + `MF_DreamWindSample` (DreamShaderLang, `DShader/`)
* **Niagara** — `UNiagaraDataInterfaceDreamWind` (`SampleWind`, `GetGlobalWind`) on CPU VM and GPU, and the `DreamWindForce` module (DreamFXLang, `DFX/`)
* **C++ / Blueprint** — `UDreamWindSubsystem::SampleWind`, no GPU read-back
* **Everything that reads the engine's `WindDirectionalSource`** — SpeedTree, Chaos Cloth, AnimDynamics, Groom, Niagara *Wind Force* — through one driven engine wind component

## Setting up a level

The plugin-wide [setup](../getting-started/setup.md) creates the wind's assets. **Tools ▸ DreamWind: Setup Assets**
(or `-run=DreamWindSetup`) creates or repairs only the wind's part: the shared collection, the volume and terrain render
targets at the paths in *Project Settings ▸ DreamPlugin ▸ Dream Wind*, and the wind presets
`/DreamDynamicWorld/Wind/Presets/DWP_Calm | DWP_Breeze | DWP_Storm`. All are committed with the plugin already.

1. Optionally drop an **`ADreamWindGlobal`** actor in the level to author the global wind (direction, speed, gusts,
   turbulence). Without it the project default applies.
2. Its **Bake Terrain Map** button traces the level's collision into a `UDreamWindTerrainMap` (`<Level>_WindTerrain`
   next to the map), assigns and applies it. Bake bounds default to the level's static geometry; the bake settings
   (resolution, blur radius = the size of a "ridge", exposure gain, steer gain, max steer, texel sweeps) live on the
   actor. Each texel column is swept with a texel-sized box, so walls and posts thinner than a texel still register —
   pick a resolution that gives ~0.5–1 m texels where you want wind shadows (512 over 200 m = 39 cm). Actors that carry
   a **`UDreamWindPassThroughComponent`** (or the actor tag `DreamWind.PassThrough`) are left out: fences, foliage, thin
   props, anything whose collision should not block the wind. Re-bake after changing them. So are actors that move
   through the wind themselves (a `UDreamWindMoverComponent`) and, with DreamSurface, whatever carries a water body.
3. Remove hand-placed `WindDirectionalSource` actors — DreamWind drives one for you.

## Materials

Call `MF_DreamWindSample(WorldPosition)` → `Velocity` (cm/s), `Gust`, `Speed`,
`Direction`. Bend geometry with `Velocity * (Response * TipMask)` in World Position Offset. Two static
switches, exposed on every material instance:

* **Wind Volume** (on) — adds the dynamic volume inside its windows: up to two texture fetches. This
  is what makes grass answer impulses and wakes; turn it off on the cheapest foliage.
* **Wind High Quality** (off) — 2 gust octaves + 2 curl octaves + vertical turbulence instead of the
  3-evaluation cheap wind. Hero foliage, cloth-like sheets.

The flags reach the HLSL as literal constants, so the shader compiler folds the branch away. See
`DShader/Materials/M_DreamWindGrass.dsm` and `M_DreamWindDebug.dsm` (paints direction as hue, speed as
brightness — put it on a big plane).

## Niagara

Add a `Dream Wind` data interface (User parameter) and use `DreamWindForce(Wind, Drag,
Strength, Lift)` in Particle Update before *Solve Forces and Velocity*; or call
`Wind.SampleWind(Particles.Position, Velocity, Gust)` in your own module. `NS_DreamWindLeaves` (GPU)
and `NS_DreamWindDebug` (CPU arrow grid) are the references.
* **Setting a system's parameters from C++** (`UNiagaraComponent::SetVariableFloat`, `SetVariableLinearColor`, ...):
  the name is the full one, `User.` and all (`TEXT("User.Intensity")`); without it the call finds nothing and is
  silently ignored.
* **A particle material reads the particle's colour with *Particle Color*** (`UE.ParticleColor()` in DreamShader), not
  *Vertex Color*: on a Niagara sprite the vertex colour carries none of it (it reads white and opaque), so a tint and
  an alpha fade written in the system would never show. Every weather and wind particle material here does.

## Gameplay

```cpp
UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(this);
FDreamWindSampleResult W = Wind->SampleWind(Location);          // analytic + live sources, CPU only
Wind->AddRadialImpulse(Explosion, 800.f, 3000.f, 0.3f);          // shockwave
Wind->SetGlobalWindDirectionAndSpeed(FVector(0,1,0), 900.f, 2.f); // blend over 2 s
```
`UDreamWindSourceComponent` on an actor gives a persistent, moving source (fan, wake, vortex).

## How far a fan blows

Sources *blend* the wind toward their own velocity by a footprint weight —
they never add — so `Strength` is the speed *inside* the footprint and only `Radius` and `Stretch`
decide the reach. Turning Strength up makes the edge harder, not farther. For a jet set **Stretch**:
the sphere becomes an egg that reaches `Radius × Stretch` ahead of the centre along +Direction (and
one radius behind it); `Stretch 5` on a 7 m radius is a 35 m fan lane. Vortices stretch into columns
the same way; radial sources ignore it.

## Weather states

`UDreamWindPreset` is a data asset holding one global wind; the plugin ships
`DWP_Calm` (150 cm/s), `DWP_Breeze` (600) and `DWP_Storm` (2200). `Wind->ApplyPreset(Preset, 3.f)`
blends to it, `ApplyPresetKeepDirection` changes strength without turning the wind, and
`ADreamWindGlobal` can be pinned to a preset (*Preset*, which then replaces its inline *Wind*).

## Interiors and wind zones

The terrain bake looks straight down, so it cannot know that a house is
hollow. Place a source of type **Shelter** instead: an oriented box (`BoxExtent` in the component's
frame, rotation and scale from the transform) inside which the wind becomes `Direction * Strength` —
`Strength 0` is calm air (rooms, caves, the lee of a wall), `Strength > 0` is a wind zone blowing along
+X (corridor draft, wind tunnel). Shelters are seen by every consumer like any other source: the CPU
sample and the Niagara DI apply them directly, materials get them through the dynamic volume (a
`InjectRate` of 60 settles in a few frames). Shelters are kept ahead of everything else when the source
cap is reached. `ADreamWindSourceActor` draws the box.

## Wind pushes things

`UDreamWindForceComponent` (module `DreamWind`) puts, on an actor whose primitives simulate
physics, aerodynamic drag from the wind field at each body (½ ρ C<sub>d</sub> A |v| v, A from the bounds facing the
wind, the body's own velocity taken off), `ForceScale`, `MaxForce`, and with `bTestBlocking` a trace upwind for walls
the wind field does not know of.

## Camera shake

`UDreamWindCameraModifier` (module `DreamWeatherFX`): from `Threshold` wind speed at the camera to
`FullSpeed`, the view buffets (pitch, yaw, roll), in bursts with the gusts, calmed indoors by the view probe.
*Dream Weather Effects ▸ Wind Camera Shake* adds it to every local player; `Enable(PlayerController)` does it by hand.
