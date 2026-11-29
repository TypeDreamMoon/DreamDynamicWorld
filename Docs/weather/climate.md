---
title: Temperature, climate and characters
description: Temperature volumes, Köppen climates and a character's weather status.
---

## Temperature and climate

`ADreamTemperatureVolume` (or `UDreamTemperatureVolumeComponent`): a sphere or box with a temperature of its own,
fading out over `Falloff` — **Offset** (a campfire: +20 °C) or **Replace** (a heated room, a cave; `Weight` is its
insulation, and it measures itself against the air of the moment asked). It is a weather influence, so every query
sees it (`GetTemperatureAt`, snow turning to rain by the fire, the characters' weather status).

## Climates

The *Climate* selector (`UDreamWeatherSelector_Climate`) takes a Köppen type (25 of them, `Af` … `EF`,
each a table of representative seasons: mean high and low, precipitation, cloudiness, whether dust blows;
`FDreamClimate::Koppen`) or your own `UDreamClimatePreset`, and from it draws the weather — clear, cloudy, overcast,
rain, storm, snow, fog, dust, by each season's odds (wet seasons rain, cold ones snow, warm wet ones storm) — and
gives the temperature model its yearly mean and swings in place of the project settings'.

## Weather status

The weather status component (`UDreamWeatherStatusComponent`, module `DreamWeatherFX`) goes on the player. A few times a
second it asks what reaches the actor — rain and snow after the weather's shelters and a trace for a roof above it,
the wind field's speed there, dust, the temperature with temperature volumes — and keeps `GetStatus()`: the exposures
now, and what has built up (`Wetness`, `SnowCover`, `Dustiness`, `Chill`; real-time rates: soaked in `WetSeconds` of
full rain, drying faster in warm and windy air, snow melting into wetness above freezing, rain washing dust off) and
how cold it `FeelsLike` (wind and wet clothes). `OnExposureChanged(Exposure, bStarted)` fires with hysteresis for
rain, snow, wind, dust, cold, heat, soaked and freezing. With `bWriteMaterialParameters` it sets `DreamWet` /
`DreamSnow` / `DreamDust` / `DreamWind` on every mesh of the actor (dynamic material instances); with
`bFreezingBreath` it breathes out mist (`NS_DreamFreezingBreath`) at `BreathSocket` when it feels colder than
`BreathTemperature`.
