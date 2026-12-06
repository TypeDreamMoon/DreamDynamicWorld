---
title: Terrain map and wind fluid
description: Wind shadows from the runtime and baked terrain maps, and the fluid round walls.
---

## The runtime terrain map

Without baking anything, the wind looks at the level round the camera while it runs
and works out the same three things a baked map gives — where walls cast a wind shadow, how the ground speeds the
wind over ridges and slows it in hollows, and which way slopes steer it — for streamed, moving and procedural worlds
alike. *Project Settings ▸ Dream Wind ▸ Terrain | Runtime*, on by default (`bRuntimeTerrain`):

* Two levels follow the camera: **near** 256 m at 1 m texels (`RuntimeNearExtent`, `RuntimeNearResolution`) for the
  shadows of walls and houses, **far** 2 km at 8 m (`RuntimeFarExtent`, `RuntimeFarResolution`) for hills: its
  speed-up and steering, and shadows out to `RuntimeFarShadowRange` (500 m). Each is a ring buffer over the world, so
  as the camera moves only the strip that came into view is looked at (one eighth of the level at a time).
* The heights come from a top-down depth capture `RuntimeCaptureAltitude` (1 km) above the camera, without foliage,
  grass, particles, translucency, skeletal meshes, decals and pass-through actors (movers and water bodies among them:
  the capture renders, so a mesh out of collision still shows unless it is left out). At most one capture runs a frame:
  what came into view first, and otherwise, every `RuntimeRefreshInterval` frames (4), the next of each level's
  `RuntimeRefreshStrips` (16) refresh strips, the levels in turn, so a moved building or a streamed-in cell shows up
  within about two seconds by itself. Gameplay that moves big blockers calls **`MarkObstaclesDirty(Bounds)`** on the
  wind subsystem to have the box looked at again at once.
* **Where no ground is known.** A height is either a real height or one of two marks: *captured, nothing there*
  (only pass-through or uncaptured things below, or nothing at all), or *not captured yet* (an area that has just come
  into view). Neither mark follows the camera's height. Where a cell is marked, the wind's speed multiplier is 1, it
  is not steered and casts no shadow of its own; a known obstacle's shadow still reaches over it. Near such a cell,
  the far level's speed-up and steering come from the known heights around it only, as the CPU grid's do, each at
  its own cell size. On the GPU, an area not captured yet leaves the surfaces' roof height to the baked map, if there
  is one; the CPU grid's cells not swept yet leave the sample to it.
* **How far down it sees.** The GPU capture sees ground down to 1 km below the camera, whatever the settings;
  `RuntimeCaptureAltitude` only sets how far above the camera it looks from. The CPU grid's sweeps reach
  `RuntimeCaptureAltitude` (1 km by default) above and below the camera, so changing it moves that limit. Ground
  further below than that is not known: from higher up, the wind is the open's (no speed-up, steering or wind shadow
  from that ground), and on the surface maps it makes no puddles' lows, floods or roofs. Ground deeper than 10 km below
  the world's origin is not supported and reads as not known, on the GPU and the CPU alike.
* Compute passes turn the heights into the derived map whenever they change or the wind turns by 5°: the speed-up and
  steering from the blurred heights (the bake's `RuntimeShape` settings), and the wind shadow height swept along the
  current wind (`OcclusionRange` near, `RuntimeFarShadowRange` far, falling `OcclusionSlope` per cm). A sample under
  the shadow height loses wind by `OcclusionStrength`, fading in over `RuntimeShadowFadeBand` (1 m) below it. One
  texture read per level replaces the baked map's 12-tap march.
* **CPU side.** Gameplay, cloth, the weather's roof check and the CPU wind sample read a grid of their own: 64×64 cells
  of 4 m round the camera, its heights from asynchronous box sweeps through the level's collision (256 a frame, then a
  row a frame again), derived the same way. It needs no renderer, so dedicated servers have it too. Cells not swept
  yet leave the sample to the baked map.
* Who reads it: materials (`MF_DreamWindSample`), Niagara (the wind DI), the dynamic volume, the weather's exposure and
  the surface cover map. Only one world at a time owns the shared render targets (`DreamWorldSharedTargets`): in PIE
  with several worlds the others fall back to the baked map; every world has its own CPU grid.
* **The baked map stays** as the fallback: for where the runtime map is off (`bRuntimeTerrain`, `DreamWind.RuntimeTerrain
  0`, no SM5 compute, mobile) and for the puddles' ground dips. Both on, the runtime map wins wherever it has looked.
* Measured on the wind field test level (RTX 4070 Ti SUPER, 1920×1080, 40 000 grass blades, `Measure-ShowcaseGpu.ps1
  -Scene WindField`): the wind shadow costs **0.04–0.30 ms** of the frame with the runtime map, against 0.71–0.74 ms for
  the baked march; its capture scatter and derive passes take 0.06 ms in the frames they run. Each scene capture is a
  render with a fixed cost of about 0.3 ms, which is why they are spread out.

**Not tested:** wind materials such as grass close to the edge of the captured ground, the wind debug materials, the
top height Niagara's GPU wind interface returns, whether the boundary between the near and far levels can be seen,
vehicles, and several worlds running at once. Floods where no ground is captured were tested with a GPU test only, not
in a level.

## Walls block the wind

With a baked terrain map, every sample also marches upwind through the
baked heights (12 taps over `OcclusionRange`, dense near the sample, each reading the max-height level
whose texel is at least as wide as the step, at the tap and at the mid-step — so a one-texel wall is
never stepped over and the shadow stays smooth). Anything that rises above the sample shades it: right
behind fully, fading to nothing at `rise / OcclusionSlope` downwind (0.2 = five heights). Inside a
solid the wind is calm. `OcclusionStrength` (0.9: a little air still moves in the lee), `OcclusionRange`
(30 m) and `OcclusionSlope` are project settings; the shadow follows the *current* wind direction, so
turning the wind moves every shadow — the CPU sample, materials, Niagara and the volume all march the
same way. It is 2.5D: overhangs, bridges and roofed rooms need a `Shelter` box for the space
underneath. Things that must not shade — see the pass-through component in [setting up a level](index.md#setting-up-a-level).

## The wind fluid

The dynamic volumes are solved as a fluid round the camera (*Project Settings ▸ Dream Wind ▸
Volume | Fluid*, `bFluid`, on by default): the air flows round buildings and speeds up past their sides, eddies spin
off their corners and fill an L's pocket, and behind them it turns back toward the wall. It is the visual wind —
materials and Niagara read it (`MF_DreamWindSample`, the wind DI) as before; the CPU sample does not (gameplay stays
deterministic, a dedicated server has none).

* Two grids, the volumes' (`VolumeResolution` 64×64×32, at the epic quality level; the others scale them, see
  [quality levels](../quality.md)): **near** at 1 m cells (64 m across, 32 m tall), **far** at 4 m (256 m, 128 m), stepped every
  `FluidFarStepInterval` (2) frames, each step as long, holding its window in between. They sit on the ground under the camera (`FluidCellsBelowGround` cells into it; they rise with a camera
  high above it) and follow it by whole cells; a jump of more than a quarter of a grid starts it afresh.
* Each frame, per grid: carry the air along itself (semi-Lagrangian; on the near grid MacCormack, `bFluidMacCormack`,
  sharp enough for the shear off a corner to roll up), vorticity confinement on the near grid (`FluidVorticity`, 0.4),
  the sources, the pull back toward the background, then the pressure: red-black Gauss-Seidel from last frame's pressure
  (`FluidPressureIterations` 8 near, `FluidFarPressureIterations` 4 far, over-relaxed by `FluidPressureRelaxation` 1.5),
  free slip along the walls, a speed limit (`FluidMaxSpeed`) and a NaN guard.
* What the grids hold is the fluid's deviation from the background wind (analytic + terrain maps). The background is
  evaluated afresh at every cell and every point, so its gusts pass through unblurred; the fluid pulls toward it without
  the terrain maps' wind shadow (its walls make the lee) over `FluidNudgeTime` (10 s) inside, tightening to
  `FluidSpongeTime` over the `FluidSpongeCells` (4) along the sides and the top, so the open borders do not reflect.
  Across that sponge the near grid takes the far grid's wind (what lies outside it comes in); inside, it solves its own
  walls. The volumes' deviation is measured against the shadowed background consumers evaluate, so they add it as before.
* **Walls.** From the engine's global distance field (`bFluidDistanceField`): 3D, so air passes under bridges and
  through arches. The wind asks the renderer to keep the field up to date while the fluid runs (the project needs
  *Generate Mesh Distance Fields*; see [global distance field](debugging.md#global-distance-field)), and its views look the walls up after the scene
  (new cells at once, the others an eighth a frame, so a moved building shows within eight frames). A cell is a wall when
  a surface lies within `FluidWallThickness` (0.45) of a cell of its centre — a wall thinner than a cell stays watertight,
  a face on a cell boundary stays where it is; the far grid uses the same thickness in cm. Where the field has nothing
  (outside its clipmaps, `DreamWind.Fluid.DistanceField 0`, no distance fields), the walls come from the terrain maps'
  heights (2.5D: the runtime map's texel under the cell, or the baked map's max heights over it). Actors whose meshes do
  not affect distance field lighting are not walls in 3D (the grass field's are off). A sheet has no inside for the
  distance field, so a ground made of a plane mesh is invisible to the fluid (the air runs under it to the grid's
  floor): give the ground thickness (a landscape, a slab).
* Wall cells hand consumers what the air beside them does (grass on the ground, leaves on a wall sit in them).
* **What stirs it.** The sources (`UDreamWindSourceComponent`, the impulses) blend the air toward their velocity as
  before, except radial ones: in the fluid a radial source is an **expansion** — air appearing in its sphere, pushed out
  by the pressure, so a blast goes round walls and curls back behind them (the CPU sample keeps the radial burst).
  `AddExplosion(Position, Radius, Strength, Duration)` is one: `Strength` cm/s out through the sphere's surface.
  **Moving bodies** — `UDreamWindMoverComponent` on anything that moves (visual only: the CPU sample does not see them;
  the nearest `MaxMovers`, 32, to the camera count): a *Capsule* (a character, a vehicle; standing along the component's
  Z, centred on it) whose air moves with it (`bObstacle`: standing in the wind it has a lee) and that drags a wake
  `WakeLength` widths behind it at `Push` of its speed (0.5 a character, 1 a vehicle); a *Rotor* whose downwash
  (`RotorThrust` cm/s along −Z, `RotorReach` down) spreads over the ground in a ring. The velocity is how the component
  moved since last frame. Each record reaches only the 8×8×8-cell tiles under its footprint; one smaller than a cell is
  spread over one and weakened as much.
* **Who reads it.** Materials and Niagara as before (the wind DI's `SampleWind` adds the volumes; falling leaves and
  debris follow the eddies). Precipitation: each fall path is slanted by the CPU's wind where it comes down (straighter
  behind a wall), and every rain drop, flake, mote, hail pellet and sleet piece adds the fluid's deviation on top
  (`DreamWindDeviation` module, the DI's `SampleWindDeviation`) times its layer's `WindResponse` (rain and freezing rain
  1, sleet 0.5, hail 0.05), within a few metres of its path (`MaxOffset`); one the wind blew below the top surface under
  it (in under a roof) dies there, so the snow stays outdoors. Sound (the listener) and the wind's camera shake read
  `SampleWindVisual`: the CPU sample plus the fluid at the point, read back from the GPU two or three frames late (up to
  16 points a frame, `bFluidProbes`); `UDreamWindForceComponent::bUseVisualWind` (off by default) pushes decorative
  bodies with it. Gameplay keeps the CPU sample.
* The residual volume (sources' wakes carried and decaying, no walls) remains with `bFluid` off.
* Measured on the wind field test level (RTX 4070 Ti SUPER, 1920×1080, `Measure-ShowcaseGpu.ps1 -Scene WindField`):
  near grid **0.13 ms**, far grid 0.08 ms on the frames it steps (every other one: 0.04 ms a frame), the walls' lookup
  0.01 ms; the distance field's own update about 0.09 ms
  (paid only by projects that would not keep it anyway: not with software Lumen or distance field AO). Fluid instead of
  the residual volume: +0.2 ms of the frame. What the pressure leaves of the divergence: 0.2 % of the speed on average.
