---
title: Precipitation, dust and debris
description: Rain, freezing rain, snow, sleet and hail, the dust layer and a dust storm's sky.
---

## Precipitation types

What falls is the Precipitation channel split into kinds: the Hail channel's share first (at any temperature -- a
summer storm hails), the Sleet channel's share of what is left, the rest rain and snow by the snow ratio (snow near
freezing whatever the weather says, all but the FreezingRain channel's supercooled share of the rain). The sample
carries each (`Rain`, `Snow`, `Hail`, `Sleet`, and what lands on the point, `...Here`) and the state tags
(`Dream.Weather.State.Hail`, `.Sleet`); the presets `WP_Hail`, `WP_Sleet` and `WP_FreezingRain` make each.

| Type | Channel | Particles (`UDreamWeatherFXSettings`) | Fall speed | `WindResponse` | Sound |
|---|---|---|---|---|---|
| Rain | Precipitation, the rest | `NS_DreamRain`: streaks, splashes | 900 cm/s | 1 | rain light, heavy, on roofs, on leaves |
| Freezing rain | FreezingRain (of the rain) | as rain | as rain | 1 (as rain) | as rain |
| Snow | SnowRatio (of the rest) | `NS_DreamSnow`: swaying flakes | 130 cm/s | 1 | snow |
| Sleet | Sleet | `NS_DreamSleet`: short wet streaks, slush splashes | 450 cm/s | 0.5 | half as rain, half as snow |
| Hail | Hail | `NS_DreamHail`: bright icy pellets, a little stretched along the fall, scattered off the paths; bouncing off the surface | 1800 cm/s | 0.05 | its own slot (empty: the rain on a roof's) |

Each layer's `WindResponse` goes to its effect (`User.WindResponse`): how much of the wind field's per-particle
deviation its particles take. On the surfaces the sleet lands half as rain, half as snow, and the hail lies as its
own layer ([surfaces: hail](../surfaces/index.md#hail)); the split of what falls is one function both use, `DWX_SplitPrecipitation` in
`Shaders/Shared/DreamWeatherShared.h`.

## Dust and debris

The weather's effects have a third layer of fall paths, the **dust layer** (*Dream Weather Effects ▸ Dust and
Debris*): nearly flat, downwind, a few metres up, ending at walls, roofs and shelters — traced only while dust blows or
the wind is strong. `NS_DreamDust` streams motes along them, swirling about their paths, with a few large soft puffs
for the near haze (its amount is the Dust channel; what is already flying fades with the dust within half a second,
so no haze outlives the storm though its particles live 20 s). In a strong wind (`DebrisWindSpeed`) the wind's debris — leaves,
and the odd twig — starts along the same paths (`NS_DreamWindLeaves`, its Debris emitter; `M_DreamWindDebris`) and the
wind field carries it. How much debris and its colour follow the season (`DebrisSeasonAmount`, `DebrisSpring` …
`DebrisWinter`: autumn leaves, a bare winter). Nothing blows in indoors.

## A dust storm's sky

the style's *Weather* group: the air turns the dust's hue (`DustColor`; the fog, the horizon and
the zenith, the sun's light and the ambient, with the physical sky as with the style's own gradient) and thickens
(`DustFogScale`, and the fog's `FogMaxOpacity` goes to 1 with the dust, so the far land is gone), the dome and the
clouds go behind the dust (`DustSkyHaze`, by the dust's square root: at `WP_Dust` the clouds are faint shapes) and the
sun dims to a pale disc (`DustSunDimming`). At night it is the same dust in the dark: no brighter than the night.
