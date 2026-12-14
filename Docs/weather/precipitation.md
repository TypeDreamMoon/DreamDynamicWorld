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

**Under the clouds only.** The particles round the view fall under the clouds' base (the sky's style's *Cloud Layer
Height*, or its overrides' *Base Altitude*): from 50 m under the base they fade out, and a view at or over it -- flying
over a storm -- has no rain or snow round it (`UDreamWeatherFXSubsystem::BelowClouds`). The rain and snow a view on
the ground sees far off (the storms' shafts under the clouds) are the sky's and are not touched.

**Within the emitters' room.** Each layer keeps the drops in the air within `MaxParticles` (rain 36000, snow 60000,
hail 30000, sleet 36000, dust 30000: a little short of what its emitter has room for): the spawn rate is lowered so
the rate times how long a drop lives -- its fall, at most the effect's `Lifetime` (rain and hail 3 s, sleet 6 s, snow
and dust 20 s) -- stays within it (`BudgetedRate`). A long fall (a high view, a slow snow, paths that find no ground)
thins the fall instead of running past the emitter; so does the quality's particle density
(`DreamWeather.ParticleDensity`), which scales the rate before it. When the view jumps (a teleport, a cut) what was
falling round the old place goes at once, and the air round the new one fills within the same room.
`DreamWeather.FX.UnderTheClouds` checks both.

## Drops, splashes and flakes

The `NS_DreamRain.Drops` emitter uses its own material, `M_DreamFallingRain`, for nearby rain. The streaks
vary in length and width. Most of what you see through each one is the background, refracted across its width.
The edges pick up a faint glint from ambient light and the main light. Streaks fade softly near the camera
and where they meet a surface.

`BendPixels` limits the offset across the streak (1.85 view pixels by default). `Transmission` sets the share
of the sampled background retained by the water (0.84). `Brightness` adjusts the reflection. The offset fades
as the drop becomes smaller than a pixel and backs off at foreground edges. On SM5 and above this uses a copy
of the scene colour. Other translucent particles may be absent from that copy. ES3.1 uses a faint reflection
without sampling the background.

Sleet and drips from the eaves still use `M_DreamRainDrop`. The streak material leaves rainfall and splashes
unchanged. Each splash throws up small beads that disperse into spray. The initial size varies the arc and lean
without spawning extra particles. The distant veil of heavy rain is controlled separately on [Wind Fog](fog.md).

`NS_DreamSnow` rolls and turns uneven clusters. `M_DreamFallingSnow` uses a soft spot below three pixels across and
gradually reveals individual tufts as the flake approaches. Hail and dust keep their regular particle material.
For snow underfoot see [Footprints](../surfaces/interaction.md#footprints).

## Rain and snow against the light

On `M_DreamFallingRain`, `ForwardScatterG` (0.6) controls how strongly a streak catches the main light when
you look towards it. `ForwardScatterCap` (6) limits that gain. Both settings affect the faint glint along
the edges. The background still shows through the drop.

`M_DreamFallingSnow` (snow) and `M_DreamSnowFlake` (hail) use 0.35 and a cap of 4. To compare the light from
different angles, use `WP_Sunshower` or the optics tour's *Sunshower* views. `DreamWeather.FX.ForwardScatter`
checks the scattering function and material defaults.

## Dust and debris

The weather's effects have a third layer of fall paths, the **dust layer** (*Dream Weather Effects ▸ Dust and
Debris*): nearly flat, downwind, a few metres up, ending at walls, roofs and shelters — traced only while dust blows or
the wind is strong. `NS_DreamDust` streams motes along them, swirling about their paths, with a few large soft puffs
for the near haze (its amount is the Dust channel; what is already flying fades with the dust within half a second,
so no haze outlives the storm though its particles live 20 s). In a strong wind (`DebrisWindSpeed`) the wind's debris — leaves,
and the odd twig — starts along the same paths (`NS_DreamWindLeaves`, its Debris emitter; `M_DreamWindDebris`) and the
wind field carries it. How much debris and its colour follow the season (`DebrisSeasonAmount`, `DebrisSpring` …
`DebrisWinter`: autumn leaves, a bare winter). Nothing blows in indoors.

## Diamond dust

On a clear, still day of frost the air holds a few ice crystals, too few to see until one turns its face to the
sun and the eye and flashes. `NS_DreamDiamondDust` keeps them round the view (*Dream Weather Effects ▸ Diamond Dust*):
small plates drifting with the wind and sinking slowly, some lying nearly flat, each wobbling a little, so a crystal
glints for a moment where its face lies halfway between the sun and the eye (a mirror flash) and those seen toward the
sun twinkle, the light bent through them (diamond dust is seen best toward the sun); a point a pixel or so across,
added to the scene and lit by the main light (`M_DreamDiamondDust`: warm in a low sun). How much the air holds (`UDreamWeatherFXSubsystem::DiamondDustAmount`) is the cold at the view —
none warmer than `DiamondDustTemperature`'s first value (−5 °C), all of it by its second (−15 °C) — times a clear sky
(none above `DiamondDustMaxCloud`, 0.4; a little cloud thins it), nothing falling (snowflakes are not diamond dust), the
sun up and the open air: none in a room that keeps the weather out or under a roof. What is flying fades with it in a
few seconds (a cloud over the sun, a step indoors). `DiamondDustPerSecond` (3000) crystals spawn at the most, each
living some five seconds within 6 m of the view, fewer at a lower particle density. The preset `WP_DiamondDust` (clear,
calm, −24 °C on the climate) makes it; the cold tour's *DiamondDust* views look toward the sun, across it and from
inside the hut (none). `DreamWeather.FX.DiamondDust.*` checks when the air holds it and the effect at the view.

## A dust storm's sky

the style's *Weather* group: the air turns the dust's hue (`DustColor`; the fog, the horizon and
the zenith, the sun's light and the ambient, with the physical sky as with the style's own gradient) and thickens
(`DustFogScale`, and the fog's `FogMaxOpacity` goes to 1 with the dust, so the far land is gone), the dome and the
clouds go behind the dust (`DustSkyHaze`, by the dust's square root: at `WP_Dust` the clouds are faint shapes) and the
sun dims to a pale disc (`DustSunDimming`). At night it is the same dust in the dark: no brighter than the night.
