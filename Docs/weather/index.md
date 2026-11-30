---
title: Weather
description: Channels, schedules, zones, queries, shelters, lightning, rain and snow.
---

Drop an **`ADreamWeather`** in the level to turn the weather on (without one the sky keeps to its style).

## Channels

The weather is a set of named numbers (`Dream.Weather.Channel.*` gameplay tags): cloud coverage
and darkness, precipitation and snow ratio, fog, dust, wind, lightning, temperature offset, wetness, snow cover,
freezing rain. **Freezing rain** (`Dream.Weather.Channel.FreezingRain`) is the share of the precipitation's rain that
is supercooled, 0..1: what falls near freezing turns to snow whatever the weather says, all but that share, so a
freezing rain stays rain below freezing (the rain's particles and sounds as any rain); what it does to the ground is
the surfaces' (it glazes what is frozen). The snow ratio channel itself still wins: a weather that says snow snows.
A project adds its own (ash, spores, miasma) in *Project Settings ▸ Dream Weather ▸ Custom Channels*; every
query, preset, zone and modifier handles them like the built-in ones. Each channel has its own transition time
and **lead**: clouds and wind start changing before the weather turns, rain and lightning follow, the ground
lags — a change of weather reads as coming.

## Schedule

The actor's *Selector* chooses the weather over time — `Fixed`, `Sequence` (a scripted cycle),
`Random` (weighted, with persistence) or `Seasonal` (weights per season, either hemisphere). Every selector is a
pure function of the world time and seed: the same moment has the same weather on every machine, after every
load, in every replay, and `GetForecast` is just the function evaluated ahead. Presets (`UDreamWeatherPreset`)
hold channel values; the plugin ships `WP_Clear / Cloudy / Overcast / Rain / Storm / Snow / Fog / Dust / Frost /
FreezingRain / FreezingFog`. A preset
can name a *Sky Modifier* (see [sky modifiers](../sky/modifiers.md)): the sky takes it on as far as that weather is in effect
where the view is, through the schedule's transitions, forced or pushed presets and zones alike, weighed by the
rules the channels blend by (an Override pulls what is under it back by its weight; the other blends add theirs).
An influence of your own brings a preset the same way by overriding `GetWeatherInfluencePreset`.

## Bending it

`PushModifier` (a scripted storm, a spell that brings rain: channel values or a preset,
Override / Add / Multiply / Max / Min, a weight, a priority, real-time fades) and `ForceWeather(Preset)` (a second
forcing blends in over the first, which holds until it has arrived: the schedule never shows through between).
**Zones** (`ADreamWeatherZone`, or `UDreamWeatherZoneComponent` on anything) give a region weather of its own: a
box, circle or polygon footprint, a blend distance, a priority (equal priorities apply in a fixed order, never by
registration order). A **polygon** is any outline seen from above, up to 64 points in the zone's frame (`Points`,
`SetPolygonPoints`), or a closed spline: `ADreamWeatherOutlineZone` takes its footprint from its `Outline` spline, a
point every `OutlineSpacing` (call `UpdateFootprint` after moving the spline at run time; a spline tagged as an
outline is never taken for a storm's path). The blend runs out from the outline's nearest edge, so a snowfield with a
bay cut into it stays clear in the bay. **The footprint is where the zone is at full strength**: the blend lies
outside it, fading to nothing `BlendDistance` beyond the outline (half strength at half of it). The weather map, the
precipitation, the sounds, the surfaces and `DreamWeather.MarkEdge` all follow it, so a snow zone's snow reaches past
its outline: given time to settle, snow lies nearly as deep in the blend as inside. To keep the weather close to the
outline, shorten `BlendDistance`. A zone's clouds (its cover and darkness) fade over at least 2 km whatever
`BlendDistance` says, or over the zone's own size if that is smaller (`DWX_ZoneCloudBlend`): they form in cells some 3
km across, and a cover that turned from clear to overcast within one curled them into hooks, while a patch of ground
weather -- a snowfield some metres across -- keeps its clouds to itself; its precipitation and the ground under it keep
the zone's own blend. A zone's channels are the weather's, so its **`Temperature` is an offset** on
the climate's temperature for the date and hour, not a temperature: a snowfield on a midsummer afternoon (some 25 °C)
needs about −30 to freeze, and `DreamWeather.MarkEdge Air` (below) rings where it does. Anything else can bend the
weather where it is by implementing `IDreamWeatherInfluence`.

## Queries and events

`SampleWeather(Position)` — every channel there, rain and snow (precipitation turns to
snow near freezing, so a mountain top snows in the valley's rain; a freezing rain's share stays rain), the temperature (climate, season, hour,
height, the weather's offset) and `Dream.Weather.State.*` tags for gameplay conditions. Events:
`OnWeatherChanged`, `OnPrecipitationStarted / Stopped` (with hysteresis), `OnWeatherTagsChanged`. The modifiers
are saved in the world snapshot; the schedule needs nothing saved.

## What it drives

The sky (cloud cover, a greyer and dimmer sky under cloud, more fog, an exposure lift), the
wind's speed and gusts, and the shared collection (`DDW_Weather0/1` at the view). The zones are also drawn by a
compute pass into a **weather map** around the camera (`RT_DreamWeatherMap`); the sky material looks the clouds
up in it where each direction meets the cloud layer, so a storm zone's dark clouds show from afar. The zone
falloff is one function (`Shaders/Shared/DreamWeatherShared.h`) compiled for the weather map, the surface maps and
the CPU queries: what the sky shows over a valley is where the ground gets wet and what gameplay reads there. A
polygon's points follow the zone records in the maps' zone buffers. `DreamWeather.MarkEdge [channel] [radius m] [step
m] [level] [post height m]` puts red posts on the ground where the point queries cross a level of a channel around
the view (`DreamWeather.MarkEdge off` takes them away), to see a zone's edge as gameplay has it beside the clouds and
the ground. The channel `Air` is the air's temperature at the base height rather than the `Temperature` channel (an
offset on the climate's hour). In a warm season a cold zone's snow lies where the air stays below freezing
(`DreamWeather.MarkEdge Air 5000 40 0.5 150` rings the showcase's snowfield); where it freezes all round, snow lies
wherever any falls (`DreamWeather.MarkEdge Precipitation 40 0.5 0.03` in the surface test level). Rain, snow and
lightning are held to what
the clouds allow, after every preset, modifier and zone (*Project Settings ▸ Dream Weather ▸ Clouds*): no
precipitation below 75% cover, in full from 90% (`PrecipitationCloudCover`), and lightning only from a dark, closed
cover (`LightningCloudDarkness` 0.45–0.75, `LightningCloudCover` 0.85–0.97). A change of weather therefore stops
raining before its clouds break up, and starts only once they have closed in.

## Shelter

Every query carries an *Exposure* (0 under a roof .. 1 in the open) and `RainHere / SnowHere`,
the rain and snow that actually land on the point. Shelters are boxes (`ADreamWeatherShelter`, or
`UDreamWeatherShelterComponent` inside a house, under a bridge, in a cave mouth) or anything implementing
`IDreamWeatherShelterProvider`; the level's own roofs count too, from the wind's runtime terrain map (or a baked one,
`ADreamWindGlobal`, where the runtime map has not looked yet), and rain blown by the wind reaches in under the
windward eaves. `IsSheltered(Position)` for gameplay.

## Lightning

Strikes come out of the Lightning channel — around the view, preferring wherever the lightning is
strongest, so a far storm flashes on the horizon — at `StrikesPerMinute` real-time strikes at full strength
(real, so a storm looks the same at any day length), from the world seed (the same frames give the same storm).
`OnLightningStrike` gives the place, intensity, distance and the thunder's delay (`ThunderSecondsPerKm`, the
speed of sound by default). A `UDreamLightningRodComponent` (a rod, a sword held high, a tall tree) draws
strikes landing within its reach and reports `OnStruck`. Each strike flashes for about a second — a few bright
strokes, then a fading afterglow — in the clouds over it, the ambient light and the sky's flash light (a
directional light from the strike, shadows optional). The flash is brightened with the exposure
(`LightningExposureCompensation`), so it still reads at noon. Within `BoltMaxDistance` (15 km) of the view a bolt comes
down from the cloud base (`BoltHeight`, 1.2 km over the ground) to the strike point (`NS_DreamLightningBolt`: a jagged
main channel and a few branches) and flickers with the flash's strokes, older bolts fading out; *Project Settings ▸
Dream Weather Effects ▸ Lightning* turns the bolts off (`bLightningBolts`) or gives another system. `DreamWeather.Strike
[metres ahead] [count] [interval]` strikes in front of the view whatever the weather.

## Rain and snow

module `DreamWeatherFX`. Around the view, a buffer of *fall paths* (1024 by default) is
traced a few hundred a second: each starts high above, falls down and downwind and ends where it hits something
— ground, roof, canopy — or passes under a shelter (`FDreamWeatherFallPaths`). The effects (`NS_DreamRain`, from
`DFX/Effects/NS_DreamRain.dfs`) draw thousands of drops by picking paths at random (`DreamFallPath.dfm`): a drop
falls along its path, from that path's own start to its end at the speed it was traced with (a gust after the trace
never slants it through a roof), and dies where it lands, and splashes open where landed paths end. No drop queries
collision, no rain falls indoors, and the splashes land on what the rain lands on. Amounts, fall speeds, wind
drift and the paths are in *Project Settings ▸ Dream Weather Effects*; an effect only lives while its
precipitation falls. The weather hands every frame to listeners through `UDreamWeatherSubsystem::OnWeatherFrame`.

Console: `DreamWeather.Set <preset> [seconds]`, `DreamWeather.Clear`, `DreamWeather.Forecast [hours] [step]`,
`DreamWeather.Dump`.
