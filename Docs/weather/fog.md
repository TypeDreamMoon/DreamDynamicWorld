---
title: Fog
description: Fog banks, wind fog, terrain fog and the marched ground fog.
---

## Ground fog and wind fog

Two actors for fog of a place rather than of the whole sky (module `DreamWeatherFX`):

- **Fog bank** (`ADreamFogBank`): patches of fog filling a box (*Extent*, the actor at its floor), each a local fog
  volume hugging the ground (*Height Falloff*), *Patch Radius* across, drifting on the wind (the wind at each patch,
  taken up at *Wind Drag*) and wrapping round within the box, coming and going over half a minute: a bank lying in a dip
  or along a valley, its fog moving through it in patches. How thick (*Density*) follows the weather's fog channel at the
  bank, down to *Clear Weather Share* of it with none. Drawn marched (see *Marched ground fog* below) it is a mist over
  the box's floor thinning upward over *Height Falloff*, broken into patches some two and a half *Patch Radius* across
  by a noise drifting on the wind, thinning out toward the box's sides; at the low quality level the patches draw as
  local fog volumes (with or without the scene's volumetric fog). `DreamWeather.FogBank [density] [clear share]` lists
  the banks and sets them.
- **Wind fog** (`ADreamWindFog`) samples a layer from the actor's height up to *Thickness*. The pass stops at opaque
  geometry or *Reach*. Two scales of cloud noise vary the shape. Nearby obstacles shelter the low wisps and spray.
  The wind and fog at the weather focus set the wisp strength. *Amount* scales the whole pass.

*Drift Speed* is a fraction of the wind's travel for this actor only. It defaults to 0.65. Set it to 0 to hold the
wisps, or 1 to match the air. Each change applies to movement from that frame forward. The shared wind,
`DDW_FogDrift`, foliage, particles and fog banks keep their own motion. Pausing the calendar alone does not pause
wind time. Use `DreamWind.TimeScale 0` to hold the wind.

*Rain Veil* defaults to 0.5 and adds light spray near the ground and two soft curtains behind the falling drops in
heavy liquid rain. The curtains lean with the drops. Setting this control to 0 leaves the wind fog intact. Snow and a
disabled precipitation layer contribute no veil. Split-screen cameras share one weather focus for this global pass.
The showcase places a bank near the pond. The forced tour covers `FogDay` and `WindFog`. `DreamWeather.FX.Fog` checks
drift, wind time, bank density, the rain controls and the slab.

## Terrain fog

Morning, valley and advection fog that come by themselves (`ADreamTerrainFog`, module
`DreamWeatherFX`). The actor reads the ground in its box (*Extent*, *Cells* along a side; traces, or heights handed in
with `SetTerrainHeights` and kept with the level, for land without collision) and finds its hollows: a closed basin up
to where it would spill over, a valley up to the mean height of the land round it (*Hollow Radius*, a quarter of the
box by default). It reads the air over the lowest ground: the weather's temperature, cloud, what falls and wetness
(*Humidity*, plus *Wet Ground Humidity* times the wetness and a quarter of the weather's fog), the wind there (the
wind subsystem's `SampleWindVelocity`), the sun's elevation. Two amounts, 0..1 each (`GetFogState`):

- **radiation fog** (morning and valley fog): under a clear, calm sky the ground radiates its warmth away and the air at
  it cools by *Sky Cooling* degrees; once that closes the gap to the dew point (some two degrees a tenth of humidity
  short of saturation) it fogs. It builds over the night (*Build Hours*), is deepest about sunrise, and the sun burns
  it off (a full fog within *Clear Hours* of the sun at 15 degrees in a clear sky; cloud slows it); a wind over
  *Calm Wind* (half of it already thins it), cloud or rain stop it forming, and below *Driest Cold* the air is too
  dry. It fills each hollow toward its brim, no deeper than *Pool Depth*, with a thin mist (*Mist Thickness*) over the
  rest;
- **advection fog** (with *Advection* on, beside cold water or snow): moist air warmer than *Cold Surface Temperature*
  carried in on a wind within *Advection Wind* (a gale lifts it as low cloud) lays a fog over all the low ground,
  *Advection Depth* over the lowest, at any hour; the sun only thins it.

Traced ground has what stands on it narrower than *Ground Filter* cells either side taken off (trees, posts, props, a
shelter at 3: a morphological opening of the heights), so the fog lies on the ground under them, not on their tops.
The fog draws marched (below), *Noise Size* (five cells by default) and *Patchiness* shaping its billows. At the low
quality level it draws with local fog volumes instead: *Patches* of them laid on the cells under the pooled fog (each
*Patch Cells* across, keeping its cell while that stays under the fog and fading over to a new one), *Mist Patches*
spread over the box. A local fog volume is a sphere (the engine makes its scale uniform), so each layer is its height
fog, thinning from the ground to a seventh at the fog's top, with as much radial fog to soften its sides; the engine
draws at most 32 of them a view (`r.LocalFogVolume.TileMaxInstanceCount`, up to 256). A jump of the clock settles the
fog (the last twelve hours run through, the
weather as it is now). Gameplay can ask `GetFogDepthAt`, `IsInFog`, `GetHollowAt`, `GetGroundHeightAt`; *Force* holds
a given state (cinematics). `DreamWeather.TerrainFog [radiation [advection] | auto | dump]` lists them and holds or
releases them (`dump` writes each one's cells, ground and hollow, to `Saved/DreamTerrainFog_<name>.csv`). The showcase has a morning mist over the set (pooling in the dip by the pond) and valley fog in the hills to
the south-west; the forced tour shoots both just after sunrise after a clear, still night (`TerrainFog`).
`DreamWeather.FX.TerrainFog.Model` checks when each fog forms, builds and clears; `.Actor` the hollows, the depth, the
marched fog's layer and box and the local fog volumes in a bowl at dawn, and their going by mid-morning.

## Marched ground fog

The terrain fog and the fog bank draw their fog as a participating medium marched over their
box (`UDreamGroundFogComponent`, `M_DreamGroundFog`, on the clouds' march and light: `DreamCloudMarch.ush`,
`DreamCloudLight.ush`, the fog's own field in `Shaders/Private/DreamGroundFog.ush`). The owner hands the component a
small map over the box (one texel a cell: the ground's height, how deep the hollow may fill, where there is ground)
and each frame the fog's state; the material fills the layer that deep -- the pooled fog dense to near its top and
thinning over its upper half, the mist over all the ground --, breaks it up with the clouds' 3D noise drifting with the
wind (`DDW_FogDrift`) and churning slowly (which also lifts and lowers its top, so it lies in billows and patches), and
thins it out to nothing toward the map's rim. Light: the main light through the fog above each sample -- for a layer
the depth to its top over the light's sine, averaged over each step in closed form, so the thin skin a low sun lights
on a thick fog's top is not stepped past --, with the clouds' phase and multiple scattering octaves; the sky above
(and the ground's bounce below) and the sunlight diffused down through the fog above, some 1 / (1 + 0.3 tau) of it.
The light is cut by the terrain and the clouds: the terrain fog works out, per cell, how high the ray toward the light
stands under the ground on its way out of its map (one cell a step over its heights, again when the light has moved a
quarter of a degree; kept in the layer map's alpha), so a valley's fog in the hills' shadow stays grey while the fog in
the open glows; and where the sky draws its clouds, the cloud renderer's shadow on the ground (ADreamSky's cloud shadow
map, read where the light's ray meets the cloud layer) is multiplied in. At sunrise the top of a fog sea glows in the
low sun and its depths go grey; inside it the sun is a dim disc.

The engine's unit cube is drawn over the box, its back faces only with the depth test off (as the cloud volumes are),
so the fog shows from outside and from in it, and the scene cuts the march where its depth says; it draws under the
other translucency (rain, snow). No limit on how many: each is one translucent draw over the part of the screen its box
covers, the box kept round the fog there is. A ray takes `DreamWeather.Fog.Samples` fine steps (none longer than an
optical depth of 1.5 in the fog it is in -- the densest fog's at first, then the last sample's, growing at most twice a
step, so through the thin mist it strides four times as far as through the pooled fog; clear air above the fog is
skipped; it stops once 2 % of what lies behind shows through; the noise read at a level of detail to the step; the
clouds' shadow read at the ray's two ends and between along it); `DreamWeather.Fog.Volumetric 0` draws the local fog
volumes instead. The fog quality level (`sg.ShadowQuality`, or `r.DreamWorld.Quality`) sets both: low the local fog
volumes, then 16, 18, 32 (epic) and 64 samples. An actor's
*Density* (and *Mist Density*) times 0.04 is the extinction per metre (1: some 75 m of sight inside it).
`DreamWeather.Fog.Debug 1` paints the map under what each ray meets (ground in 2 m bands, hollow, ground there), `2` the
fog's opacity alone, `3` how many steps each ray took (green few .. red the most it may take, twice the samples and 8).

What it costs (1400 x 788 internal, the showcase's morning mist with the camera in it, so every pixel marches): 0.41,
0.53, 0.68 and 0.94 ms at 16, 24, 32 and 48 samples; the valley fog seen from the set 0.11 ms; the local fog volumes
0.06 ms. `Measure-ShowcaseGpu.ps1` times the fogs by their own draws (2026-11-29, medium / high / epic): the ground fog
0.37 / 0.53 / 0.68 ms in the morning mist, 0.40 / 0.51 / 0.58 ms looking into the fog bank in the pond's dip, 0.25 /
0.30 / 0.31 ms in the freezing fog; the wind fog's pass 0.10 -- 0.13 ms at every level. Since (2026-11-30: the steps by
the fog they are in, the clouds' shadow at the ray's ends, 18 samples at high, the picture the same at the three views):
high 0.39 ms in the morning mist, 0.40 ms over the pond's fog bank, 0.24 ms in the freezing fog (thinner since);
epic 0.63 ms in the morning mist.

## Lamps and headlights in a fog

The cones of light round a street lamp or a car's headlights in a fog are the engine's volumetric fog scattering the
lights; DDW only has to make the air as thick as the weather says, and it does: the sky's height fog takes the weather's
fog channel (`UDreamSkyStyle::ApplyWeather`: the clear air's density times `Lerp(1, WeatherFogScale, Fog²)`, 100 at a
full fog, half as much again in a full rain), and the engine's volumetric fog takes its extinction from that same
height fog density (density / 1000 per cm, times the height fog's *Volumetric Fog Extinction Scale*). With the physical
sky's aerial perspective on, the height fog keeps only the weather's part (the clear air's haze is the atmosphere's),
so a clear night has next to no volumetric fog and a fog bank closes within a few metres: the showcase's porch
lantern (60 cd, under the porch roof by the hut's door) stands in a cone of lit air. A light scatters by its own
*Volumetric Scattering Intensity* (1 by default).

A fog's droplets send most of the light on the way it was going (a strong forward scattering, a Henyey-Greenstein g of
some 0.7 -- 0.85), so a lamp in a fog wears a bright halo with its light's cone round it rather than lighting the
whole fog round it into a dome: as the weather's fog thickens the sky's height fog takes *Fog Forward Scattering*
(*Project Settings ▸ Dream Weather Effects ▸ Fog*, 0.75; 0 leaves the fog's own) as its volumetric scattering
distribution, from the clear air's (the engine's 0.2) under rain's haze to all of it in a fog bank
(`UDreamWeatherFXSubsystem::FogScattering`). `DreamWeather.FX.FogForwardScattering` checks it.

The volumetric fog is on from the high quality level: the levels set `DreamSky.VolumetricFog` (0 at low and medium, 1
from high; `r.DreamWorld.Quality` or the engine's `sg.ShadowQuality`), and a level set while the game runs takes at the
next frame. At low and medium the fog is the height fog alone, and lights do not scatter in it. To turn it off at every
level, or on at every level, tick *Volumetric Fog* in the sky's *Ambient Overrides* (it wins over the levels);
`DreamSky.VolumetricFog 0` turns it off by hand where the overrides do not set it, -1 leaves it to the height fog
component's own setting. It costs the engine's volumetric fog passes (light injection and integration over its froxel
grid), only where there is fog: with the physical sky's aerial perspective on (*Dream Atmosphere ▸ Aerial
Perspective*, the default) the height fog holds only the weather's fog, none at all in clear air, and the engine leaves
a height fog of no density out of the scene -- its volumetric fog with it. So a clear day or night costs nothing even
at high and epic (the frosty morning's mist, the terrain fog's own, ran no volumetric fog pass at either); with the
aerial perspective off, the clear air's haze stays in the height fog and the passes run whatever the weather.
`Measure-ShowcaseGpu.ps1` (2026-11-30, its passes): 0.28 ms on a foggy night at the porch lantern (epic); 0.32 / 0.27
ms (high / epic) in the fog bank's valley on a foggy morning, 0.30 / 0.32 ms in a freezing fog's wind; nothing at
medium, where it is off. A fog bank's or the marched ground fog's own fog does not scatter
the lights either: the local fog volumes go into the volumetric fog where it is on
(`r.LocalFogVolume.RenderIntoVolumetricFog`), the marched fog is a pass of its own. `DreamSky.Fog.*` checks the chain,
the levels, a level set while playing and the overrides winning.
