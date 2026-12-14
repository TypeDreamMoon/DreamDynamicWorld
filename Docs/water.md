---
title: Water
description: Shape rivers, lakes and coastlines, add boats and swimmers, and tune weather, ice and camera effects.
---

Use `DreamWater` to draw a pond, a river or an ocean and let the weather change the level and turbidity.
For an existing mesh or the engine's Water plugin, add just a [water body component](#water-levels-and-queries).
For the features below, use the supplied surface or river actor and its default materials. Distances are in
centimetres and speeds in cm/s unless stated otherwise.

| To build | Start with |
|---|---|
| A stream, rapid or river mouth | [Shape the riverbed](#shape-the-riverbed), then [connect the water bodies](#connect-the-water-bodies). |
| A boat, a swimmer or a dry cabin | [Set up contact and buoyancy](#ripples-and-buoyancy), then [choose a contact mode](#boats-swimmers-and-dry-spaces). |
| A sheltered bay or a freezing lake | Select the surface's [Coast component](#local-wind-and-lake-ice). |
| A beach with tide pools and night glow | [Set up the sea and shore](#sea-and-shore). |
| Off-screen reflections or drops on the lens | Enable the [camera effects](#reflections-and-water-on-the-lens) on each relevant surface. |
| A guided tour in PIE | [Preview the water journey](#preview-the-water-journey) |

## Place a surface or river

1. Follow [setup](getting-started/setup.md). Place `ADreamSky` to supply the default materials with light and sky
   colours through `MPC_DreamDynamicWorld`. Add `ADreamWeather` for wind, rain and changes in water level.
   Supply banks, a bed and collision. The water mesh has no collision. Placement leaves the Landscape untouched.
2. For a pond, drag **Dream Water Surface** (`ADreamWaterSurface`) to the usual water level. *Extent* gives the
   half lengths in cm. The default (5000, 5000) makes a 100 m square. Set *Depth* on `WaterBody` for the bed used by
   queries and buoyancy (600 cm by default).
3. For a river, drag **Dream Water River** (`ADreamWaterRiver`) and edit the open `Path` spline from upstream to
   downstream. Move a point in Z to change the level there. *Width* spans both banks (900 cm by default).
   At unit component scale a point's *Scale Y* of 1.5 widens it to 1350 cm. *Depth* defaults to 240 cm.

Keep at least two distinct points and avoid loops, crossings and vertical drops. Sharp bends can narrow the channel.
If the mesh disappears, smooth the bend or reduce the width. *Grid Spacing* is a target. Large meshes coarsen to
stay within 65536 vertices. After changing the shape, spacing or material at runtime, call `RebuildSurface` once.
It clears the local ripples.

To divert foam and ripples around a fixed rock or pier, add an entry to the river's *Flow Obstacles*.
Use actor-local XY in cm for *Center*. Set *Radius* to the half-width at the waterline (1 to 10000 cm).
At runtime, edit the list and call `RebuildSurface` once. Each entry represents a cylinder at every level.
Use `UDreamWaterInteractionComponent` for moving objects. By default, obstacles affect shading only.
Enable *Hydrodynamics* to include them in current and buoyancy queries. Supply collision on the rocks or piers.

The desktop renderer uses a local lookup table of at most 1 MiB per river. It considers the first 1024 entries
and keeps up to four nearby cylinders per cell. Spread out dense clusters or use one larger proxy.
An empty list needs no table.

## Shape the riverbed

1. On **Dream Water River**, turn on *Preview Sections* in the editor. Cyan lines span the channel, orange lines
   show the bed and arrows show the current. Arrows turn from yellow near the bank to green farther out.
2. Add a *Sections* entry for each spline point in path order. Try three widths of 900, 480 and 900 and depths
   of 180, 55 and 200. *Width* of 0 inherits the river width times point scale Y. *Elevation* offsets the point
   vertically. *Speed Scale* multiplies *Flow Speed*. Use 0 to stop a reach. Raise *Bank Shoaling* from 0 toward 1
   to make the banks shallower.
3. To read an existing bed, turn on *Sample Bed* and leave the corresponding section depths at 0. A downward
   trace checks static collision below each key. Positive depths override the trace. After changing collision,
   click *Refresh Bed Samples*.
4. **Optional Landscape edit.** Load the terrain under the entire reach. Keep the river and Landscape upright
   and the Landscape scale positive. In the level editor, click *Stamp Riverbed Layer* to add a separate
   `Riverbed <actor label>` height layer. It raises or lowers the merged terrain toward the resting bed, fading
   at the banks. It leaves the other layers untouched. Previewing or rebuilding the river never stamps terrain.

Each river tracks its layer on each Landscape by ID. You can hide the layer to see the earlier terrain.
Clicking again while the layer exists, even hidden or renamed, leaves it alone. Other rivers can have their
own layers. To revise a stamp, protect any hand edits on that layer, undo the stamp or remove the layer, then
let the Landscape update before stamping again. If no layer appears, check the Output Log. The editor needs
one eligible Landscape with changed heights, room for a new layer and at most 4,194,304 vertices in the
affected rectangle. If the bed overlaps two eligible Landscapes, the tool leaves both alone even if one
already matches the requested height.

For a lake, island or embankment, *Bed Grid* accepts a regular grid of signed depths between *Local Min* and
*Local Max* in actor XY. Set *Size* to at least 2 × 2. Enter one row along X, then move to the next Y.
For example, a 2 × 2 grid of `[-100, 100, -100, 100]` rises 1 m above the usual level on the west (−X)
edge and lies 1 m below it on the east (+X) edge. The grid overrides ordinary depth inside the rectangle.
Match the visible terrain and collision to it. Call `RebuildSurface` after a batch of runtime edits.
The river mouth cache tracks bed contents, including changes to depth values in the same array.

## Connect the water bodies

- **Current and rapids.** Enable *Hydrodynamics* on the river. Use the narrow, shallow reach above and try
  *Flow Speed* 200 and *Rapids* 1. Place a *Flow Obstacles* cylinder around a rock. Check the standing crest
  upstream and the return current behind it. Reverse *Flow Speed* to swap sides. *Rapids* ranges from 0 to 2.
- **Floating props.** Pass a copy of a branch's world position and the frame time in seconds to
  `DriftWithWater`. Apply the position on success. With *Hydrodynamics* on, a branch can slide around a rock,
  turn briefly in the return current and drift back toward the faster water beside it. This adjustment only
  affects prop motion. Use `QueryHydro` for the actual current, rest level, bed, wave speed and whitewater
  before oscillating waves. Check the return value of either call. Drift can stop at a dry boundary and leave
  the position at the last valid substep. It rejects steps longer than 2 s. Supply collision for other scenery.
- **Longer wakes.** Enable *Interactive* and *Hydrodynamics* on each receiving surface. A coarse 48 m patch
  carries long waves beyond the 12 m contact patch. Depth affects speed and exposed ground blocks propagation.
  Set *Bank Reflection* per section or *Reflection* on a bed grid, near 0 for sand and near 1 for rock.
  Propagation is local to each surface.
- **River mouth.** Extend the river end into the rectangle of a lake or ocean. On the river, set
  *Confluence Target* to that sheet. Use *Inlet Target* for a lake feeding the start. Match the levels near
  each edge and start with *Confluence Length* or *Inlet Length* of 700. As the river approaches the
  rectangle, the level, bed, current, turbidity and background waves blend toward the target. The target
  owns only its wet part of the overlap. A wet source channel can take over as the tide exposes the bed.
  Keep the rest of the path outside the rectangle. Pick a wet sheet in the same world. Call `FindWaterAt`
  at the query position. If the returned component belongs to an `ADreamWaterSurface`, call `SampleWater`
  on that owner at the same position. Each actor keeps its own wake history.

## Add a waterfall

Place **Dream Waterfall** (`ADreamWaterfall`) at the lip with local +X pointing downstream. Set *Width*
to the lip width and *Drop* to the approximate height above the pool. Assign the lower surface to *Basin*
and enable *Interactive* on it. Check that `GetLandingPoint` falls inside the pool.

Without a basin the sheet uses the authored drop. With a basin the corrected endpoint must reach a wet
column. If it misses the pool, the pool dries out or the ice becomes load-bearing, the airborne sheet
can continue while pool spray and waves stop. Existing rock wetness fades. Flooding the lip hides the
sheet until the drop reopens. Allow one flight time before checking the next impact.

Leave *Upstream* empty to use *Lip Speed* (210 by default). If assigned, the source must cover the point
15 cm behind the lip and flow toward +X. The sheet thins near the lip with a 2–18 cm wave margin. A lower water
level, a buried lip, a missing sample, supporting ice or a reversed current stops the supply.
Adjust *Flow*, *Impact* and *Mist* from 0 to 2. Set *Flow* to 0 and allow the falling sheet and ripples to finish.
Drive a rock material with `GetRockWetness` or query `MistAt` at a world position.

## Waves and underwater views

*Wave Height* (cm), *Wavelength Scale* and *Wave Heading* (local degrees) set the swell. *Flow Speed* (cm/s)
follows local X on a sheet (0) or the path on a river (95). Negative values reverse it. *Weather Influence* scales
wind and rain rings at the actor origin. Set it to 0 to remove their influence. Use *Hold* separately to fix the level
and turbidity. `SetWaveTime(12, true)` freezes the waves at 12 s and `SetWaveTime(12, false)` resumes them.
The world clock runs independently. The swell uses a double precision clock and a 2048 s phase cycle on CPU and GPU.

The defaults under `/DreamDynamicWorld/Water/` are `M_DreamWaterSurface` (translucent, two-sided) and
`M_DreamImmersion` (post process). Adjust *Detail* for fine ripples, *Foam* for contacts, *Refraction* for distortion
and *Caustics* for moving light above and below the waterline. *Absorption* and *Scattering* are linear RGB
coefficients per metre. Turbidity changes how far you can see.

The lake defaults to clear blue and the river to blue-green. A submerged receiver loses light on the way
down and again along the path to the eye. Fine waves fade into surface roughness with distance. At the
waterline a narrow band bends the image inside each view. Bubbles spread and fade separately from wake height.

*Scene Reflections* and *Trace Refraction* are on by default. Both trace in the current view on the desktop
deferred renderer. By default, missing reflections above water use the sky. Underwater, the surface can sample a local
view of the bed, then falls back to the water colour. The `ES3_1` surface estimates transmission from opaque depth and uses
short waves moving with the current, sky colour and sunlight. With *Underwater* and *Scene Reflections*
enabled, the immersion pass can reproject objects in the same view at the waterline and in the region of total
internal reflection. Away from the waterline the mobile surface reflects only the sky. There is no mobile bed
capture. Check depth reads and post processing on the target device.

With *Scene Reflections* and *Underwater* enabled, a viewer near or below the surface can trigger a
512 × 512 bed capture (2 MiB per active surface). A 256 × 256 sun depth map (0.25 MiB) adds shadows from
opaque objects to the underwater light shafts during daylight. Use `DreamWater.SunProbe 0` to disable
this shadow or `DreamWater.BedProbe 0` to disable both. Set either variable back to 1 to restore it.
Each map covers 20.48 m. In normal play the maps update every two seconds of simulation at rest,
up to five times per second in motion. Moving shadows can lag. Cinematic mode (`DreamWorld.CinematicMode 1`)
tracks the eye on every requested underwater frame, adding up to two orthographic renders in daylight. Split-screen players share the world-space maps. A distant player outside the maps
still has independent screen traces and water colour. A top-down bed capture cannot see beneath an overhang.

*Underwater* is on by default. Each split-screen view gets its own waterline and light shafts. Keep the camera
inside the banks and above the bed. Overlapping volumes favour a submerged eye, then the nearest still surface.
The underwater view uses the local slope and bank directions, so it can misjudge distant edges around tight bends.

## Reflections and water on the lens

For reflections of nearby trees and bridges after they leave the screen, keep *Scene Reflections* on and
enable *Local Reflections*. Pan sideways beside a quiet stretch. This needs desktop deferred rendering at
SM5 or above. At most two surfaces per world receive a local capture. Each view shares that surface's capture.
It covers a 124° field of view out to 240 m. Objects outside it or behind an occluder can disappear and moving
objects can lag. Use opaque scenery for the comparison.

For water on the lens, enable *Underwater* and *Exit Lens* on the surface. Use a player view with post
processing at SM5 or above. Lower the camera at least 2 cm into the water, stay immersed for at least
0.09 s and rise at least 1.5 cm clear in the same continuous shot. The amount of water depends on depth,
exit speed and camera pitch. Start with *Exit Lens Strength* 1 (0 disables the effect) and
*Exit Lens Seconds* 4 (range 0.25–10). Each view drains separately in game time, even with waves frozen.

Dive again to clear the film. A camera cut, a large teleport or a gap longer than 0.5 s between view
samples resets the history. Leaving the water footprint or entering a dry cabin does not trigger a new
film. To compare two shots, include the dive and ascent in each.

`DreamWater.LocalReflections` and `DreamWater.ExitLens` work independently. Each still requires its actor
switch. Use `0` for off, `1` for regular reflections or light lens effects, `2` for high reflections or full
lens effects and `-1` to follow *Sky* quality. At automatic quality, reflections are off at 0, regular at
1–2 and high from 3. The lens uses the light version at 0–1 and the full version from 2.

For a moving shot, set `DreamWater.LocalReflections 3` to refresh up to two selected sheets every frame
at the high resolution. This reduces reflection jumps on turns and near the surface. It adds scene draws
and is never selected automatically. Return to `-1` after filming.

## Ripples and buoyancy

- In Blueprint, call `SplashAt` with a world position, a radius (default 32 cm) and strength (default 4 cm).
  It projects to the surface at that XY. A dry box at either the supplied XYZ or the projected point blocks
  the splash, as does load-bearing ice. *Interactive* starts on. `ClearRipples` clears wakes and preserves swell.
- Attach **Dream Water Interaction** (`UDreamWaterInteractionComponent`) to a foot socket, wheel or hull at the
  waterline. *Ripples* starts on, *Buoyancy* off. Tune *Splash Strength* and *Wake Spacing* for motion relative to
  the current. Use `IsInWater` or `GetImmersion` (0..1 of the sphere volume between the moving surface and bed).
  At a river mouth, each sphere uses the nearest rest level among columns that touch it. Overlaps count once.
  The public `FindWaterAt` query still uses the nearest rest level regardless of contact.
- For a boat, enable *Simulate Physics* on the hull and *Buoyancy* on one child interaction component. Replace the
  default sphere with four non-overlapping *Pontoons*, one on each side of the bow and stern. Up to eight count.
  *Offset* is local and *Radius* is in world cm. A 25 cm sphere displaces about 65 kg of fresh water when fully
  immersed. Allow enough volume for the hull mass. Call `ResetInteraction` after changing the layout.

Lift and drag act on the nearest simulating parent on the same actor, on authority only. They follow the swell
and current independently of visual wakes. Dedicated servers skip automatic ripples. Views share up to four
12 m square patches per surface. Nearby impacts share a patch. A fifth distant impact reuses the least recently
disturbed patch. Patches expire after 7 s without impacts and are absent from snapshots.

## Boats, swimmers and dry spaces

Choose *Contact Mode* on each **Dream Water Interaction**. Leave *Automatic* to keep the original sphere
response. Check that *Ripples* is on and that the receiving surface has *Interactive* enabled.

| Mode | Placement and check |
|---|---|
| *Hull* | Use the hull component with the bow and stern pontoons. Turn across the current to see the wake spread unevenly, then stop and let the spray fall back. |
| *Paddle* | Attach a separate component to the blade. Leave buoyancy off. Move the blade through the water to make a stroke. |
| *Foot* | Attach one component to each foot socket. Fit the sphere to the shoe so its first contact makes a single main ring. |
| *Hand*, *Torso* | Attach hand samples to the animated hands and a larger sample to the torso. Let the character controller handle the change from wading to swimming. |

`GetContactWater` returns the water column depth and current at the sphere displacing the most water.
Use `GetImmersion` for the immersed fraction. Bind `OnDisturbance` to play sound on accepted contacts.
The event supplies surface, world position, kind, strength and an entry flag. Calling `SplashAt` again for
that event would double the impulse. Call `ResetInteraction` after a teleport.

For more detail bind `OnWaterContact` on the same component. Break `FDreamWaterContactRecord` to read
the source, receiving surface, zero-based pontoon index, kind, game time in seconds, world position in cm
and velocity relative to the water in cm/s. The radius and requested wave height (`ImpulseCm`) are in cm
before wave distribution. Keep rigid-body forces separate. Check `bEntry` for a new entry and
`bRippleApplied` for a local wave write. With ripples and interaction enabled, a dedicated server can
report contacts to a bound listener without writing a visual wave field. The events are local. On a rendering client with both events
bound, the existing disturbance event runs first. Drive each sound from one handler. A dedicated server
only dispatches `OnWaterContact`. It skips `OnDisturbance` and leaves `GetSplashCount()` unchanged.
Each component checks up to the first eight pontoons and accepts up to four primary wakes per step.

To check airborne spray, set *Foam* above zero on the receiving surface and use SM5 or above. Compare
`DreamWater.Spray 0` and `DreamWater.Spray 1` beside a moving hull. The switch controls airborne sheets
and droplets. The wake and small rings where spray lands can continue with the airborne pass off.

For a cabin, add **Dream Water Dry Volume** (`UDreamWaterDryVolumeComponent`) to the hull's actor. Set the
local *Extent* to half the interior dimensions and cover the waterline as the boat rolls. Enable
*Hull Interior* so the same actor's buoyancy and hull probes keep sampling water. Leave *Drain Ground* off
on a boat. For a fixed chamber, attach the box to the room and leave *Hull Interior* off.

Test a point below the waterline on either side of the wall with `IsDryAt` on the water subsystem. The box
follows its component transform and excludes water at the actual XYZ. Only the part intersecting the surface
cuts a hole, so water can still cover a submerged roof. The supplied materials skip caustics inside the box
and subtract the air portions of underwater view paths, counting overlapping boxes only once. Walls, glass
and collision come from your scene.

Turn on *Drain Ground* for a fixed room that should stay out of the [ground flood mask](#floods-on-the-surfaces).
`IsGroundDry` on the water subsystem tests only boxes with that option enabled.

## Local wind and lake ice

Select the **Coast** component on the water actor. *Region Center* and *Region Extent* locate the centre and
half lengths of the detailed area in local XY. Keep the action away from its fading edges. *Resolution* is
the number of samples per axis, from 32 to 256. The default of 96 over half lengths of 5500 gives a cell
about 1.15 m across at unit scale. Make the region smaller or raise the resolution for narrow features.

- **Wind.** Enable *Local Wind* and supply wind from DreamWind or, if disabled, DreamWeather. Add a *Shelters*
  entry under a bridge. Start with a local *Center*, *Radius* 425 and *Exposure* 0.15. Compare it with the open
  lake during a gust. *Wind Response* sets the response time in seconds (1.6 by default). Turning down the
  surface's *Weather Influence* leaves this local control active.
- **Freezing.** Enable *Lake Ice*. Use *Initial Ice* for the starting thickness in a quiet shallow bay.
  A fast channel can stay open. Leave *Climate Hours Per Second* at 0 and *Temperature Override* at −1000
  to follow the world clock and weather. For a short preview, call `AdvanceClimate(18, -18, 0.6)` for
  18 hours of frost with snow, then `AdvanceClimate(32, 17, 0)` for a thaw. The arguments are hours, air
  temperature in °C and snowfall from 0 to 1. Each call advances at most 720 hours.
- **Gameplay.** Read *Ice Thickness* and *Load Bearing* from `SampleWater` or `SampleCoast` at a world
  position. *Bearing Thickness* defaults to 14 cm. This threshold supplies a gameplay flag. Add collision and
  movement rules in your game if characters need to stand on ice.

## Sea and shore

The following example uses a level **Dream Water Surface** at unit scale with open water toward local +X.
Keep the near shore close to the actor origin for this example.

1. Set *Extent* to (250000, 250000) for a 5 km square. On **Coast**, enable *Ocean*, leave *Region Center*
   at (0, 0), set *Region Extent* to (5500, 5500) and *Resolution* to 192. *Ocean Near Radius* (6500)
   concentrates vertices around the action. The mesh has fixed outer limits. Check the far edge from the
   highest planned camera. Call `RebuildSurface` after changing the ocean mesh or its focus at runtime.
2. Set the actor's *Wave Heading* to 170° so waves approach the shore. Set *Swell Height* to 32 and
   *Swell Length* to 3900 on **Coast**. This long swell adds to the actor's *Wave Height*. Try *Tide Range*
   27 and *Tide Period* 64 for a quick cycle. The range is the rise above and fall below the mean in cm.
   The period uses wave seconds. *Tide Phase* is in degrees.
3. Enter *Shore* points in increasing local Y. Start with (0, −4000), (0, 0) and (350, 4000).
   At the first two points, try *Slope* 0.085 and *Hardness* 0.08 for sand. At the third, try 0.45 and 0.95
   for rock. Lower *Exposure* in sheltered coves. This profile describes one shore position per Y and replaces
   the ordinary bed. Use a separate sheet or a signed *Bed Grid* for other shore shapes.
4. Add a *Pools* entry centred at (−180, −1300) with *Radius* 235, *Floor* −25, *Sill* 12 and
   *Initial Level* 8. These heights are relative to the usual water level. Set *Mouth Heading* to 0° to face
   +X and *Exchange Time* to 1.25 s. Observe a rising tide overtop the sill and an ebb leave water behind.
   `GetPoolLevel(0)` reports the first pool's level.

**Beyond the detailed region.** A standalone sheet with just a shore or pools retains the static bed
outside the local grid. A regular row of 2,048 samples along local Y takes 16 KiB. For knots closer than
eight sample intervals, the material uses the cubic segments and their tangents directly to retain narrow
headlands. Past each end, the shore
continues at the last X. Pool floors and openings outside the grid use extra rows of up to 1,024 descriptors
each. Keep breaking waves, active sand and tidal basins within *Region Extent* for full detail. On a long
shore, check tight bends and navigable channels against `ShoreHeight`.

**Wet sand and backwash.** Fit the shore mesh to `Coast.ShoreHeight` at each world XY. This gives the
authored world Z before sand moves. For the supplied `M_DreamRiverbed` material, put the usual water Z in
UV0.x and set vertex colour alpha to 1 on sand. Create a dynamic material instance, apply it to the mesh and
call `Bind` on **Coast** with that instance after rebuilding the surface. Bind again if you move the region
or replace its texture. *Sand Depth* limits temporary erosion and deposition. Use 0 to keep the bed fixed.
`SampleCoast` exposes the wet line, remaining foam, puddles, suspended sand and bed displacement.
The source mesh, collision and Landscape retain their authored shape.

**Night glow.** On the ocean's **Coast**, enable *Bioluminescence*. Try *Bay Center* (1400, −1300),
*Bay Radius* 1750 and *Glow Gain* 2.25. At night, use a paddle or `SplashAt` in the bay. Check the bubbles
from below and wait for the trail to fade. Breakers can keep a strip near shore lit. *Night Override* −1
follows the sun, 1 forces the night response and 0 suppresses it. The override leaves the scene lighting alone.

Use `ResetHistory` on **Coast** to restore initial ice, pool levels and clean sand. A world snapshot can restore
shore and ice history with the same actor name and compatible region layout. Transient spray and glow events
are omitted.

For stones, shells and tracks, add `ShoreDetails` to a coast with a `Shore` profile. Give each mark a
local XY centre, two radii and a signed `Rise` in cm. Try radii (13, 16) and a rise of 6 for a shell,
or (13, 5) and −2.5 for a shallow print. The bed sampler and the river junction share this relief.
Enable *Hydrodynamics* and *Interactive* on the sheet and keep the wave clock running for split ripples
around the raised edges. Negative heights only form hollows. `ShoreHeight` returns the base shore and
pool height, excluding `ShoreDetails` and dynamic `SandOffset`. Place matching visible geometry and supply
gameplay collision separately. Walking does not edit this array.

## Water levels and queries

Both actors include **Dream Water Body** (`UDreamWaterBodyComponent`). Leave *Move Owner* and the component's
*Caustics* off on them. To keep your own renderer, place the component alone at the usual surface of the pond mesh,
lake or engine water body. It provides the same weather model and an optional [caustics decal](#caustics).

- On a standalone component, the placed height is the **usual level**. *Extent* gives the half lengths of a
  rectangle rotated by the component's yaw. *Depth* sets the bed below the usual level.
- **the level** is a bucket (*Rules*): the weather's rain over it (`SampleWeather` there, *Rain At Full* mm an hour at
  full rain) falls on the water and on *Catchment Ratio* times its surface round it, and runs in; a rise drains back out
  over its outlet, half of it every *Drain Hours*; a fall fills back from the ground water, half every *Refill Hours*
  (slowly: a dry spell draws it down); warm, clear days evaporate *Evaporation Per Day* (at 20 C and more, none below
  -5 C, a third under full cloud); it stays within *Max Rise* above and *Max Drop* below the usual level. With the
  defaults an hour of full rain raises a pond some 16 cm and a day of it fills it to its brim;
- **turbidity**, 0 clear .. 1 as muddy as it gets: each cm the rain brings in muddies it by *Turbidity Per Cm*, the mud
  settling half every *Clear Hours*;
- **bands**: low (below *Low Below*), normal, high (above *High Above*), overflow (at *Max Rise*), with a couple of cm of
  margin at each edge; `OnBandChanged` (Blueprint) and `OnBandChangedNative` (C++) say when it moves to another;
- what it says: `GetLevelOffset` (cm against the usual level), `GetSurfaceHeight`, `GetBaseHeight`, `GetBottomHeight`,
  `GetTurbidity`, `GetBand`, `GetState` / `SetState` (a level set by hand; *Hold* keeps it there), `Covers`,
  `GetDepthBelowSurface`. *Move Owner* lifts the actor it is on with the level (a pond's mesh rides on it).

On each weather frame, `UDreamWaterSubsystem` advances the level and turbidity using world time in steps of up to
15 minutes. After a forward clock jump it applies at most 48 hours of the current weather. A world snapshot
(`FDreamWorldSnapshot`) saves and restores these values by actor and component name. For bodies at the same XY,
`FindWaterAt` selects the nearest still surface. `GetViewWater` returns the data written to `DDW_Water`.

| | |
|---|---|
| x | local still surface height (world cm, -1e6 with none) |
| y | its turbidity, 0..1 |
| z | how deep the view is under its surface (cm, 0 above it or below the bed) |
| w | its level against its usual one (cm) |

`FindWaterAt` can return a body even above water. On sloping rivers the height getters without a position
refer to the component origin. Use `GetDepthBelowSurface` for still-water depth at a world point (0 above the
water or below the bed), or `QueryHeightsAt` in C++ for both local heights. `GetViewWater` and `DDW_Water` share
one view. For split screen, query each camera position separately.

For the moving surface, call the actor's `SampleWater`. The returned `FDreamWaterSample` includes height,
bottom height, normal, velocity, turbidity and distance to the bank. `Submersion` is surface height minus
point Z in cm, even below the bed. The call returns false outside the footprint, inside a dry volume or on
exposed ground. Where you use a bed grid, shore or pool, a wave crest can cover a point that `QueryHydro`
reports as dry at rest. When the whole surface dries out, it hides its mesh and clears its ripples.

`DreamWater.Bodies [offset cm [turbidity] | hold | release]` lists the bodies, their level, band, turbidity and rain.
Arguments apply to **all** bodies. `DreamWater.Model` checks rainfall, overflow, drainage, settling, dry spells and
bands. `DreamWater.Body` checks a pond in steady rain, band events, movement, queries and snapshots.

## Caustics

With *Caustics* on, a standalone component projects sunlight onto the bed, walls and submerged objects.
It skips receivers inside enabled dry volumes even with *Drain Ground* off. The `M_DreamWaterCaustics`
decal extends from just above the surface to below the bed. It draws a moving net of light
(two layers of wandering cells, *Caustic Size* across, bent by a slow swell, *Caustic Speed*),
shifted along the light by the depth (it lies where the light that made it lands), added to what it lands on without
changing its material. Only the decal's emissive is written. The engine multiplies it by opacity, so this light-only
decal uses opacity 1. Brightness follows the main light's colour and illuminance
(`DDW_MainLight`, so it follows the sun, the overcast and the night) times *Caustic Strength*, fading with depth over
*Caustic Fade Depth*, with the turbidity, toward the surface (none on it) and as the sun goes low. It shows through a
clear water surface (the demo's `M_DreamWaterClearDemo`, translucent) and under the water of a cut-away; a decal knows
nothing of shadows, so the net also lies in the shade a basin's own wall casts. The decal moves only when the level has
moved half a cm. After changing the decal toggle or its appearance at runtime, call `SetState(GetState())`
to refresh it immediately.

The caustics come in colour: water bends blue light more than red, so the light that makes a line reaches the bottom
a little further along the light for red than for blue, and each line splits into a faint warm and a cool edge, wider
the deeper the water (`DSF_CausticSplit` in `Shaders/Shared/DreamSurfaceShared.h`, red's, green's and blue's refraction
at the surface followed down to the depth; with the sun overhead nothing bends sideways, and a floor of half the spread
times the depth stands for the colours focusing at different depths). *Caustic Dispersion* is how far: the spread
between red's and blue's refractive index (0.03, some six times water's own, so the fringe shows; 0 white lines). The
other two channels are worked out only near a line (the rest of the bottom costs what it did).
`DreamSurface.Dispersion.Caustics` checks the split, `DreamWater.Body` that the decal is told it.

The showcase has two: the pond (its mesh rides on its level and reaches out under the bank, so the risen water spreads
over the hollow's sides and joins the next hollow; its brim 30 cm up) and a raised basin of clear water in the sun with
the caustics on its floor, walls and a stone. The forced tour shoots the basin at noon, then the pond dry, after six
hours of rain (at its brim, muddy) and after a dry day (`Caustics`, `Caustics_Close` for the colour, `PondDry`,
`PondRain`, `PondAfter`).

## Floods on the surfaces

Flood history and surface maps share a budget of eight rectangles per step. Standalone bodies come first,
then sheets. Rivers share the rest. Each reach uses a rectangle inside the banks at its lowest level.
Bends, steep reaches and other bodies can leave gaps in the flood mask. River queries on the actor still use
the full channel.

Enabled dry volumes with *Drain Ground* use separate records and leave all eight water rectangles available.
DreamSurface tests each point against the box at that step, using the queried XYZ for history and terrain
height for the surface map. Inside, flood water and its turbidity contribute nothing. Earlier wet marks and
silt still fade normally. The box does not shelter ground from rain or snow.

Where a recorded water level stands over the ground, the surfaces are under water
(DreamSurface, `DSF_FloodWater` / `DSF_StepFlood` in `DreamSurfaceShared.h`, the CPU and the surface maps alike): the
film and the hollows full, the snow, the dust and the hail gone with the water. Each step of the surfaces' memory
records the bodies as they stood (their area, yaw, surface and turbidity; a step this session never saw takes them as
they are now), so a flood is integrated like any weather: when the water goes down the ground is left wet, its dips
full, and dries as wet ground does -- a wet mark that outlasts the flood by hours. A muddy flood leaves silt (the state's
`Silt`, S3.z; `Flooded` is S3.y): it builds while the water stands (full in six hours of the muddiest), settles into the
ground once it has gone (half every two days) and washes off in the rain (a full rain takes it in four hours). The
surface materials show it under the weather's layers -- the colour toward *Silt Color* by *Silt Amount* (full from half
the silt), the roughness toward *Silt Roughness*, on what faces up, thinner in patches --, so it is dark wet mud while the
ground is wet and a pale crust of dried mud after. A surface query checks its point against the records.
The maps use the wind's runtime terrain map for ground height and skip places with no surface data.
The wind passes through whatever carries a water body, so the map holds the bed under the water, not its
top. `DreamSurface.At x y z` prints
the state at a point, `DreamSurface.SaveMaps` adds the flood (flooded red, silt green). The forced tour shoots the pond's
flooded ring a few hours after the water went down (`PondReceded`). `DreamSurface.Flood` checks it under water, out of
it, drying and the silt staying.

## Driving the engine's Water plugin

DreamWater does not depend on the Water plugin; drive its bodies from the offset
in your project (a Blueprint or a small component next to the Dream Water Body):

- **a lake or the sea** (`AWaterBodyLake`, `AWaterBodyOcean`): move the water body actor up by `GetLevelOffset()` from its
  placed height (or set the Dream Water Body's *Move Owner* on the water body actor itself); the shore it laps follows
  the actor;
- **a river** (`AWaterBodyRiver`): raise its spline points by the offset (`USplineComponent::SetLocationAtSplinePoint`,
  keeping each point's placed height), most at the middle reach if the banks should hold the ends;
- UE 5.8 exposes `UpdateAll` and `MarkForRebuild` in C++. To use these calls from Blueprint, wrap them in a project component or function library.
  After changing a body, the Water Zone that renders it has to be told (`UWaterBodyComponent::UpdateAll` or
  `AWaterZone::MarkForRebuild`): that redraws the zone's textures, so do it when the level has moved a few cm, not every
  frame (the level moves over minutes of game time; `OnBandChanged` or a change of a few cm is a good moment);
- the turbidity is the water material's to show: feed `GetTurbidity()` (or `DDW_Water.y` where the view is) into its
  absorption or scattering colour.

## Preview the water journey

Use a separate PIE session or a local game world in an Editor build. The tour needs a player controller,
the supplied `M_DreamRiverbed` material and space around (0, 0, 12000) cm. Provide the level's sky and
weather for the daylight and shower changes. The camera follows a 180 s route from melting ice down the
river, past a waterfall, swimmers and a boat, then out to the beach and the glowing bay. Use a separate
capture tool to record video. The command is unavailable in packaged games and on dedicated servers.

| Console command | Result |
|---|---|
| `DreamWater.Journey build [seconds]` | Replace the temporary set with a new one and hold at the requested time, default 0. |
| `DreamWater.Journey hold [seconds]` | Hold the current shot or jump to a time. Water and other simulation continue. |
| `DreamWater.Journey play [seconds] [speed]` | Start or resume. Time is clamped to 0–180 s and speed to 0.05–8×. Each call defaults to 1×. |
| `DreamWater.Journey glow 0` or `glow 1` | Disable or restore bay light in the active tour. Daylight still suppresses the glow. |
| `DreamWater.Journey flow 0` to `flow 2` | Set waterfall discharge in the active tour. The default is 1. At 0, water already in flight still falls into the pool. |
| `DreamWater.Journey cycle wade hold` then `DreamWater.Journey cycle go` | All `cycle` studies require `NM_Standalone`. Resume with `cycle go`. Plain `play` or `hold` returns to the main journey. Follow a runner into the lake, pause, swim, turn and walk back onto land over 25 s. Use `DreamWater.Journey status` after the last frame to check disturbance counts and foot plant drift. |
| `DreamWater.Journey cycle ice`, `tide`, `flood` or `bay` | Standalone study world only. Fixed cameras cover freeze and thaw, a tidal pool, runoff or an underwater paddle. The first three accelerate environmental processes. The flood study primes 49.5 game hours and affects weather and surface histories. Use a disposable `-game` process. Append `hold` and issue `DreamWater.Journey cycle go` after warm-up. `status` prints probe values. |
| `DreamWater.Journey status` | For an active tour, print the time, camera position, hour, impact point, rock wetness, pool level and contact diagnostics in the Output Log. |
| `DreamWater.Journey split [offset]` | Add a temporary second view to a standalone game with one local player. The second camera follows the same path five seconds later by default. Both share the current world and water. |
| `DreamWater.Journey solo` | Remove just the temporary second player and camera. |
| `DreamWater.Journey clear` | Remove the temporary set and diagnostic view and release the view and environment overrides. |

To check two exits, run `DreamWater.Journey build 105`, `DreamWater.Journey split -5` and
`DreamWater.Journey play 105` in sequence. The layout follows the game's split-screen settings.
The single-camera tour needs no `split` command.

`DreamWater.Journey` alone plays. Both `hold` and `play` create a missing set at 0 s if no time is given.
Try `DreamWater.Journey play 17 0.5` to follow the branch around the rocks. Use
`DreamWater.Journey hold 102` to inspect the dry stair behind glass from underwater. For the
[exit lens](#reflections-and-water-on-the-lens), let `DreamWater.Journey play 87 1` run continuously
through the dive and the ascent around 108 s. Jumping directly above water skips the crossing.

Seeking moves the camera, scripted actors and lighting. It cannot reconstruct every wave, wet mark or
lens history. For a fresh run, use `DreamWater.Journey build 0` followed by `DreamWater.Journey play`.
At 180 s the view stays on the last shot until you replay or clear it.

**Finish with `DreamWater.Journey clear`.** The tour uses the first player's camera, pauses the normal
advance of the DreamWorld clock and drives the time, moon and weather. Clearing restores the saved time
and moon setting, removes the tour's own pause and reinstates the previous forced weather preset if still
valid, otherwise releasing forced weather. The previous view target must still exist and the player must
still be using the tour camera for the view to switch back. Simulation history, interrupted transitions
and your console settings stay outside this restore. The tour and `DreamWater.Study` share a temporary
set. Building or clearing either removes the other in that world. No map is saved.

## Editor study and checks

In an Editor build, run these console commands in PIE or a game world. `DreamWater.Study lake` or
`DreamWater.Study river` replaces the previous temporary scene at (0, 0, 12000) cm. Move the camera there.
The scene uses `M_DreamRiverbed` and the level's sky. The command is unavailable in packaged games.

| Try in the study | What to look for |
|---|---|
| `DreamWater.Study river` then `DreamWater.Study set Speed=255 Obstacles=1` | Compare the surface near a rock with `DreamWater.Study set Obstacles=0`. Try `Speed=-112` to reverse the current. |
| `DreamWater.Study set Hydro=1` or `DreamWater.Study set Hydro=0` | Changing hydrodynamics rebuilds the surface and clears wakes. Set this before adding a splash or launching a boat. `Obstacles` is a separate material comparison. |
| `DreamWater.Study set AbsorbR=0.76 ScatterG=0.174` | Change the red absorption and green scattering. Each control accepts an R, G or B suffix. |
| `DreamWater.Study lake` then `DreamWater.Study set Time=12 Freeze=1 Caustics=0` | Cross the waterline at a fixed phase. Compare with `DreamWater.Study set Caustics=1`. |
| `DreamWater.Study set Freeze=0` then `DreamWater.Study splash 0 0 32 4` | Watch the rings at world X and Y in cm. |
| `DreamWater.Study boat 200` then `DreamWater.Study boat status` | Launch at 200 cm/s and read the position, speed, mass, immersion and splash count in the log. |
| `DreamWater.Study boat off` or `DreamWater.Study clear` | Remove the boat or the entire study. |

Use `CsvProfile FRAMES=180` to sample the scene. `DreamWater/SurfaceTick` includes all sheets in the frame.
Look at `MouthBlend`, `RippleSolve` and `CoastAdvance` to isolate river mouths, contact waves and coastal work.
Scopes are nested and cannot be added to get the frame cost.

`Automation RunTests DreamWater.` covers water queries, geometry, flow, interaction, wakes, optics, the
coast and waterfalls. Focused filters include `DreamWater.River.LandscapeLayer` in the editor,
`DreamWater.River.RockDrift`, `DreamWater.Hydro.DryOptics`, `DreamWater.Wake.History` and
`DreamWater.Optics.ExitLens.`. Run `Automation RunTests DreamSurface.Drainage` separately for the ground
flood mask. The material bindings in `DreamWater.Surface.Materials` need a rendering RHI and are skipped
with `-nullrhi`. Inspect reflections, waterline crossings and split screen visually. See
[tests and tools](tools/tests.md).
