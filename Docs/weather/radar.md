---
title: Radar and HUD widgets
description: A weather radar texture and the clock and weather widgets.
---

## Weather radar

`UDreamWeatherRadar` draws the weather map as a weather radar round the view (or a middle `SetCenter` holds), north
up: the precipitation in the radar's colour steps (by default muted: a grey green, a grey yellow, a terracotta and a
dull rose, from light to extreme, each from its threshold; snow's own grey blue as the view's precipitation falls as
snow), the cloud cover a faint veil under it,
range rings and a cross at the middle -- into a texture any UI can show (`GetRadarTexture`, redrawn every
`RefreshSeconds`), with `UDreamWeatherRadarImage`, a UMG image (the *Dream Weather* palette) that shows it, and
`ADreamWeatherRadarDisplay`, a screen in the world showing it (the showcase has one ahead of the start). Its look --
reach, rings, every step's colour and threshold, the veil, the background, the marks -- is `FDreamWeatherRadarLook`
(`SetLook`). For a game's UI and gameplay: `WorldToRadar` / `RadarToWorld` place a point on the picture and back
(markers), `SampleRadar` says what it shows at a point and its step, `FindNearestPrecipitation` finds the nearest rain
within a reach (an approaching shower). The material, `M_DreamWeatherRadar`, can go on any surface: `ApplyTo` sets a
dynamic instance of it.

## Clock and weather widgets

Two UMG widgets in the *Dream Weather* palette, drawn by Slate (no textures), as examples of reading the world in a
HUD: **`UDreamClockWidget`** shows the world clock's time -- an analog dial (with a sun or a moon for day and night), a
digital time (24 or 12 hour, `FormatTime`), or both -- and the calendar's date under it (`FormatDate`: the weekday,
day, month and year of the calendar in use, a custom one's names too); **`UDreamWeatherWidget`** shows the weather at
the view: an icon (`IconFor`: a storm before hail, sleet, snow and rain, then fog, dust and the cloud cover; a sun or a
moon by the hour), the name of the weather showing (`GetWeatherShown`: a forced one, else the schedule's) and the
temperature in Celsius or Fahrenheit.
Their colours (`FDreamWorldWidgetColors`) are muted by default. **`UDreamWorldWidgetsExample`** lays the two out with
the radar on a dark card (Create Widget with it, or copy its layout into a widget blueprint), and
**`ADreamWorldWidgetsDisplay`** shows that card on a screen in the world, as the showcase does beside the radar.
