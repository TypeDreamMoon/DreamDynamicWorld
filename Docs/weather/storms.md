---
title: Storms and painted cloud cover
description: Moving storms, storms that come by themselves, and cloud cover painted by hand.
---

## Moving storms

Any zone can move: *Motion* (`FDreamWeatherZoneMotion`) gives it a drift (km per game hour) or a
path (the first spline of its actor, at `PathSpeed`, looping or not), a lifetime and fades in and out (game hours).
Where it is and how strong is a pure function of the world time from `StartSeconds` — the same on every machine, after
a load, in a replay, and for a past moment the surfaces integrate over (`ApplyWeatherInfluenceAt` places the zone for
the time it is asked about). A zone whose motion has no start time has no effect until `StartMotion`. The actor itself
stays where it was placed (`GetFootprintCenter` says where its weather is); the weather map, so the sky's clouds, and
the lightning (it strikes where the lightning is strongest) go with it. `ADreamWeatherStorm` is a ready one: a round
zone of `WP_Storm` 15 km in radius with a `Path` spline; spawn it and call `StartMotion`, give it a start time, or tick
`bStartOnBeginPlay`. `bAffectsQueries` off leaves a zone only drawing into the weather map.

## Storms that come by themselves

`ADreamWeatherStormSpawner` cuts time into slots (`SlotHours`); each slot holds a
storm or not by the season's chance (`SeasonChance`), drawn from the world seed and the slot alone. A storm is of a
kind drawn by the season's weights (`Kinds`: a preset with spring–winter weights), starts somewhere in its slot, lives
`LifetimeHours`, and crosses on a straight line from the prevailing direction (± `DirectionVariation`) through a point
within `PassRadius` of the spawner — place it where storms should pass. The spawner is itself the weather influence:
a query for any moment, now or past, gets the storms alive then, so the surfaces' integration sees storms long gone.
While a storm lives the spawner keeps an `ADreamWeatherStorm` for it that only draws it into the weather map (the
sky). `GetStormsAt(WorldSeconds)` lists the storms of any moment, for a forecast.

## Painted cloud cover

Where the clouds are can be painted by hand. A **`UDreamCloudPainting`** asset holds a square grid (256 x 256 by
default) of two values: the cover painted (clear to overcast) and how far it pulls the weather's own cover to it. An
**`ADreamCloudPaint`** in the level (its `UDreamCloudPaintComponent`) lays it over a square of the world, `Size` across
(40 km by default) round the actor, axis-aligned; `Strength` scales it, `bEnabled` turns it off. The weather map draws
it (`DreamWeatherMap.usf`) and the weather's samples read it (`SampleWeather`, `GetChannelAt`), the same bilinear
lookup both ways, after the zones: where it is painted it has the last word on the cloud cover, and the precipitation
follows the cover as everywhere -- clear sky painted over a storm zone stops its rain. One painting is used at a
time, the latest one placed (`UDreamWeatherSubsystem::GetActiveCloudPaint`); `DreamWeather.CloudPaint 0` ignores it,
to compare. Paint it in the editor (Dream World >
Paint Cloud Cover, see [editor tools](../tools/editor.md#painting-the-cloud-cover)) or from code: `PaintAt` (a soft round brush toward a cover, or erasing), `Fill`, `Resize`.
The showcase paints a bank of cloud along its north horizon (`CP_ShowcaseClouds`), adding cloud only, so the weathers
shown over the set stay as they are.
