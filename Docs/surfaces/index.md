---
title: Surfaces
description: Wetness, puddles, snow, dust, ice and hail the weather leaves, on the CPU and in the surface maps.
---

Module `DreamSurface`: what the weather leaves on the ground. Each surface carries four amounts, 0..1
(`FDreamSurfaceState`): **Wetness** (the film of water: dark and glossy), **Water** (water standing where the surface lies low:
rising, it fills the deepest dips first; full, a real dip holds it all over and flat ground in its deepest small hollows
only, some tenth of it), **Snow** (of the deepest cover, *Max Snow Depth*,
30 cm by default) and **Dust**; and what the cold makes of them, four more: **Ice** (a glaze of clear ice), **Frost**
(hoarfrost), **Rime** and **Frozen Water** (how much of the standing water is frozen over); and **Hail**, the
hailstones lying on it.

## How they change

Rain soaks a surface within minutes, then fills its hollows; after the rain the film dries in
an hour or two of sun and wind (slower in the shade, the cold or still air), the puddles outlast it. Snow settles
below freezing (warm ground melts the flakes as they land), melts above it — faster in the sun and the rain — and
the melt wets the ground. A dust storm lays dust, a dry wind a little, and rain washes it off. Under a roof
(shelters, the wind's baked roofs) nothing lands, and the shade keeps the sun off. The rates are in *Project
Settings ▸ Dream Surface ▸ Rates*, in game hours.

**At the edge of the known ground.** How low a point lies is judged only from ground the wind's runtime terrain map
knows. A point counts only where all four of the map's texels around it are known, and of the points compared with
it, opposite ones only count together, so an even slope is not taken for a hollow at the edge of the ground. The result
is 0 within about half a near-level texel of where the known ground ends (about 50 cm at the default 1 m texels), and
where no ground is known. Water there still gathers in the surface's small hollows.

## The cold

What freezes is the ground, not the air: its temperature is the air's, warmer in the sun (*Sun Warming*,
6 °C in a full sun) and at night colder under a clear sky, which it radiates its warmth away to (*Sky Cooling*, 4 °C
under a clear, still sky, less in a wind; cloud and roofs keep it in). So on a clear, still night with the air at a
couple of degrees above freezing the ground freezes, and once the sun is on it it thaws. On frozen ground:

- **black ice** — the wet film freezes into a glaze within the half hour (*Freeze Hours*, at −2 °C on the ground), and
  rain landing on it freezes as it lands, wetting nothing; the glaze melts back into the film as the ground warms
  above freezing (*Thaw Hours*, at 5 °C in the sun);
- **frozen puddles** — the standing water freezes over in a few hours (*Puddle Freeze Hours*) and while frozen neither
  fills nor dries;
- **frost** — hoarfrost grows under a clear, still sky (*Frost Hours*; a fifth as fast under cloud, none in a wind or
  while something falls) and goes within the half hour once the sun is on it;
- **rime** — a freezing fog (the weather's fog channel) builds it on everything, some three times as fast in a full
  wind (*Rime Hours*), and in the materials most on the faces turned into the wind (its feathers grow upwind; a lee
  face keeps little).

## The wind where it lies

*Wind Drift*, on. The weather's wind is the open's; where a surface lies the wind's runtime
terrain map knows how much of it gets there (`UDreamWindSubsystem::GetTerrainWindFactor`: its speed-up times what its
wind shadow leaves, 1 in the open). Behind a wall or a rise the falling snow and dust come down in the lee — up to two
and a half times as much in a full lee —, a ridge where the wind blows harder keeps less and has a cold, dry cover blown
off it; a lee also dries slower, frosts sooner and rimes less. The open is as it was. The surface maps read the GPU's
terrain map (its near level's speed-up, both levels' shadow), the CPU's queries its CPU grid, so they agree; at the
wind's low quality level (no runtime terrain map) the maps take the weather's wind everywhere. The lees are the terrain
map's as it stands, for the whole memory: they move as the wind turns. `DreamWind.TerrainFactor x y` prints it.

Where the terrain map knows no ground, the GPU's factor is 1, as in the open: such ground is never in a lee.

## Hail

Hailstones heap up as fast as they land: a full hailstorm whitens the ground within minutes (*Hail Settle
Hours*, 0.08), even on warm summer ground. They melt with the ground above freezing — a full cover in half an hour at
10 °C (*Hail Melt Hours*), within minutes on warm ground in the sun, over hours near freezing, not at all on frozen
ground — and the melt wets the surface (*Hail Melt To Water*). Hail lies on what faces up; under a roof none lands, and
a mask brush keeping the snow off keeps it off too. It rolls underfoot (the grip's *Hail*, 0.55) and a contact says
`Hail` where it covers. Sleet lands half as rain, half as snow. The preset `WP_Hail` and the showcase's hail patch show it.

The weather has no rain below some −1 °C of air (what falls turns to snow near freezing), so the glaze comes from a
wet surface freezing after the rain or from rain on ground still frozen. The presets `WP_Frost` (a clear, still, cold
night) and `WP_FreezingFog` show them.

## Deterministic, nothing saved

A surface's state is the weather integrated over its past (*Memory Hours*, 48 by
default, in *Step Minutes* of 15) on the timeline's own grid: the same moment gives the same state whenever and
however often it is asked, on any machine, after a load or a jump in time. The weather of a past step comes from:

- **the schedule** — a pure function of the time and seed, known for any past moment;
- **what this session saw** — modifiers and forced weather fade in real time, so their past values cannot be worked
  out afterwards: each step the session runs through records the weather it had (modifiers included) when it began.
  A modifier therefore counts from the moment it took effect in this session; before that, and for every step the
  session never saw (before it started or was loaded, across a jump in time), the schedule stands. A loaded game has
  its modifiers back from the world snapshot, so they count again from the load on, the same on every machine.

Zones apply at each step's own time (`IDreamWeatherInfluence::ApplyWeatherInfluenceAt`), so a zone that moves with
the world time is where it was then. The formula is one file, `Shaders/Shared/DreamSurfaceShared.h`, compiled for the
CPU queries and the GPU surface map alike.

## Queries

`UDreamSurfaceSubsystem::SampleSurface(Position)` (and `SampleSurfaceAt(Position, WorldSeconds)`),
`GetSnowDepthAt(Position)` in cm, `GetGripAt(Position)` — how much grip is left there, a multiplier on a surface's own
(1 as dry .. some 0.1 on black ice or a frozen puddle; the worst of the ice, frozen puddle, frost or rime, snow,
standing water and wet film there, each by how much of it covers the point, each one's grip at full cover in *Project
Settings ▸ Dream Surface ▸ Grip*) — and `GetViewState()`, the state in the open at the view this frame. A query
integrates the whole memory (some 190 steps of the weather at that point, about 0.1 ms), so ask it for the places
that matter (the player, a footstep), not for thousands of points a frame.

## Surface maps

For the materials, the subsystem keeps the same state on the GPU in maps around the camera
(`Shaders/Private/DreamSurfaceMap.usf`): a **near map** (`RT_DreamSurfaceNear`, 256², *Near Map Extent* 128 m,
moving in eighths of its size), a **far map** as wide as the weather map (`RT_DreamSurfaceFar`, 128²), and a
**cover map** (`RT_DreamSurfaceCover`); beside each state map an ice map of the same size holds the cold's four
(`RT_DreamSurfaceNearIce`, `RT_DreamSurfaceFarIce`), and a hail map the hail lying (`RT_DreamSurfaceNearHail`,
`RT_DreamSurfaceFarHail`: x the hail, the rest free). Each texel integrates the same steps a query does — the global weather of each
step, the zones applied where the texel is (their footprint as the weather map has it; on cloud cover, darkness,
precipitation, snow ratio, temperature, dust, wind, fog, freezing rain, hail and sleet), each where it stood and as strong as it was at that step (a
moving storm leaves its snow along its way, not 48 hours of it wherever it is now), then the shared formula — so a
map texel and `SampleSurface` at its centre agree (`DreamSurface.Gpu.MatchesCpu`, `DreamSurface.Gpu.MovingZone` for a
moving zone across a time jump and a forced change, and `DreamSurface.Gpu.PolygonZone` for an outline with a corner
cut out, `DreamSurface.WindDrift` for the lee's snow and dust, a ridge blown clean, the open unchanged, a lee drying
slower and riming less, `DreamSurface.Gpu.Ice` for frost, a glaze and rime in a freezing fog zone through a night, a thaw and a
jump, `DreamSurface.Gpu.Hail` for a hailstorm zone and a sleet zone in summer showers, the melt after them and a jump,
`DreamSurface.RegionState` for a cold zone round the camera that snows on the view's state and not on the region's),
and a snow zone's border shows on the ground from afar. The whole
memory is integrated when a step goes by, the map moves or the zones change; in between each update only adds the
part of the current step gone by. The maps hold the state **in the open**; the cover map holds, per texel, the height
up to which something keeps the sky off (the wind's baked roofs, shelter boxes), and a material lowers the state of a
surface below it. What differs from a query: under partial cover (the windward edge of the eaves) a query integrates
the reduced weather while a material scales the open state; the map takes the hour's temperature at the height of each
texel's top surface (the wind's runtime terrain map's; where it knows none, the ground's under the view), not at the
surface asked about (with each texel's own cloud cover, which takes some of the daily swing off, and its zones' offset),
so a hill is colder toward its top as a query has it and a camera high above changes nothing; and like the weather map
it takes Override zones only, without their height limits. The maps are
placed by `DDW_SurfaceNear / Far` in the shared collection; beyond both the land takes the **region's** state
(`DDW_SurfaceView`, `DDW_SurfaceViewIce`, `DDW_SurfaceViewHail`; `GetRegionState`): the weather with no zone, no wind
lee and no water body over it, integrated at the ground under the view (not at the view's height) beside the view's own
state (`GetViewState`) -- what the far map holds
away from the zones, so the far land meets it without a seam, and a zone or a flood round the camera does not reach
the horizon. (Steep slopes take no dust and hold no standing water, so on the horizon a far range stands apart from a
dusty or flooded plain before it: it keeps its own colour while the plain greys -- under the aerial perspective and the
fog it hardly shows.) `DDW_SurfaceViewHail.w` says whether the maps may hold hail or silt at all (hail in some step of the
memory or a zone, a muddy water body); while it is 0 the materials do not read the hail maps. GPU cost: some 0.03 ms a
frame (both maps and the cover); an integration (a step going by) costs the near map some 0.37 ms and the far one 0.20 ms
on the showcase (2026-11-29), the far map after the near one so no frame pays both. A live map spreads an integration
over *Integrate Slices* frames (4): a slice of the memory's steps a frame, every texel going on from where the last
slice left it in the step start, the map showing what it showed until the last slice, which writes it (and moves it,
if it moved); a step going by, the map moving on or the zones changing midway starts it over. The same work in all, a
quarter of it a frame: some 0.11 ms (2026-11-30; `DreamSurface.IntegrateEveryFrame 2` keeps integrating a slice a
frame to measure it, `1` all at once). What an integration spends
goes mostly on the zones: a zone that stands still over the steps has its shape at a texel worked out once, not at
every step, and a zone that does not reach a texel (or weighs nothing at a step) is passed over -- the same result to
the bit (`DreamSurface.ZoneCache 0` works every zone out at every step, to compare). The hail's part of the integral is
stepped only where some step or zone brings hail, the flood's only inside the box the water bodies reach; a material
skips the hail, the silt and the cold's patterns where there is none of them, and works the cover's exposure and the
mask brushes out once a pixel for all its layers (the surface materials' draws: some 0.18 ms at the showcase's view).

* **When the maps move.** The cover map and the mask map beside it are drawn where the near map lies, and move (and change
  width) with it, in the same frame. With an integration spread over slices, the near map moves with the last slice.
* **Very fast cameras (not tested).** If the view enters a new step of the near map before the slices for the last one
  are done, they start over, so the near map can stay behind until the view slows down, and the cover and mask maps stay
  there with it. With the default settings, this starts at about 120 m/s at 30 fps and 240 m/s at 60 fps (calculated,
  for movement straight along one axis; lower across a corner). If the maps stay behind for long, their edges can lie
  outside the area the near level of the wind's runtime terrain map covers. There they use the baked map, if there is
  one, or have no heights.
* **Teleports (the pictures and the roof shelter not tested).** After a teleport, the near map stays at the old place until its
  slices are done. If the cover map is redrawn during that time, the old place can lose its roof shelter for those frames.
