---
title: Using DreamDynamicWorld from another plugin or a project
description: The DreamDynamicWorldInterface module, the one part of the plugin other code depends on: what it offers, how to depend on it, and what it leaves out.
---

## One module to depend on

Another plugin or a game reads the time, the weather, the ground and the wind, and tells the world about its shelters,
rooms, crowds and footprints, through **`DreamDynamicWorldInterface`**, and through nothing else of the plugin. Its
headers name none of the plugin's own types (they have a `DDW` prefix of their own: `UDDWInterfaceSubsystem`,
`FDDWWeatherSample`, `FDDWHandle` …), so what the plugin changes inside does not reach the code that uses it.

```csharp
// YourModule.Build.cs
PrivateDependencyModuleNames.Add("DreamDynamicWorldInterface");
```

```json
// YourPlugin.uplugin
"Plugins": [ { "Name": "DreamDynamicWorld", "Enabled": true } ]
```

```cpp
#include "DreamDynamicWorldInterface.h"   // everything: the subsystem, the library, the types, the wind snapshot
```

**Version.** `DREAMDYNAMICWORLD_INTERFACE_VERSION` (1) is what the headers you build against say;
`UDDWInterfaceLibrary::GetInterfaceVersion()` is what the module running says. A version only grows: what version 1
offers stays (the plugin's tests hold every function, parameter, event and field of it), and what is added is new.

**Without the plugin.** Code that should build with or without DreamDynamicWorld defines a macro of its own in its
`Build.cs` when the plugin is there (how it finds out is the project's affair, for example whether the plugin's folder
is beside its own) and puts its uses of the interface under it:

```cpp
#if DDW_INSTALLED
    if (UDDWInterfaceSubsystem* DDW = UDDWInterfaceSubsystem::Get(this))
    {
        Wetness = DDW->SampleSurface(GetActorLocation()).Wetness;
    }
#else
    Wetness = 0.0f;   // the project's own simple stand-in
#endif
```

**When.** The module loads in the PreDefault phase. Module code that runs earlier (PostConfigInit, PreDefault of its own)
must not call it. The subsystem exists per world (game, play-in-editor and editor worlds; not previews or inactive
worlds): ask for it from `BeginPlay` on, or from a world subsystem's `Initialize` after
`Collection.InitializeDependency<UDDWInterfaceSubsystem>()`. Everything on it is for the game thread, but
`FDDWWindSnapshot` (below).

## Reading

`UDDWInterfaceSubsystem::Get(WorldContextObject)` (Blueprint: *Get Dream Dynamic World*):

| | |
| :-- | :-- |
| Time | `GetDateTime`, `GetTimeOfDay` (hours), `GetTimeScale`, `IsClockRunning`, `GetDate` (the calendar's year, month, day, week day and their names), `SetTimeOfDay`, `SetDateTime` (jumps), `SetTimeScale`, `PauseClock(Source)`, `ResumeClock(Source)` |
| An outside clock (C++) | `BeginExternalDrive(Driver)`, `DriveWorldSeconds(Seconds)`, `EndExternalDrive(Driver)`, `GetWorldSeconds`: a cinematic or a game's own clock drives the time while any driver is on |
| Sun and season | `GetSunDirection` (toward the sun), `GetSunElevation` (degrees), `IsDaytime`, `GetDayPhase` (day, twilight, night adding to 1), `GetSeason`, `SetSeasonOverride(Source, Season)`, `ClearSeasonOverride(Source)` |
| Weather | `SampleWeather(Position)` (cover, rain, snow, hail, sleet, fog, dust, lightning, temperature, wetness, exposure…), `GetTemperatureAt`, `GetExposureAt` (1 open sky, 0 covered), `IsSheltered`, `GetWeatherName`, `GetWeatherDisplayName`, `IsWeatherActive`, `StrikeLightning(Location, Intensity)` (a strike a script or a story beat calls for, whatever the weather), `IsDrawingLeaves`, `SuppressLeaves(Source, bSuppress)` |
| Ground | `SampleSurface(Position)` (wetness, water, snow, dust, ice, frost, rime, hail, flooding), `GetSnowDepthAt` (cm), `GetGripAt` (0 ice .. 1 dry) |
| Wind | `SampleWind(Position)`, `SampleWindVisual(Key, Position)`, `GetGlobalWind`, `CaptureWindSnapshot` |
| All at once | `GetWorldState()`: the time, season, sun, the weather and the ground at the view, the global wind, how far the view is indoors; worked out on the first call of a frame and kept for the rest of it |

**The clock.** `SetTimeScale(Scale)` is game seconds per real second (1 real time, 72 a 20-minute day), above 0 and at
most 14400; 0 or less changes nothing. `PauseClock(Source)` holds the clock while any source does: each source counts
once however often it pauses, and the clock runs again once every source has called `ResumeClock` (a jump still moves
it). While an outside driver is on (`BeginExternalDrive`) the clock stops running on its own by itself, and runs again
once every driver has ended. Several drivers may be on at once, but they do not combine: the time is whatever
`DriveWorldSeconds` was last called with, so have one drive at a time.

**The season** is a number from 0 to 4 and round again: 0 the middle of spring, 1 of summer, 2 of autumn, 3 of winter.
The seasons are the meteorological ones, each a quarter of the year from 1 March (spring is March to May north of the
equator), and the number runs in a straight line with the date: whole at each season's middle, an eighth of the year
after its first day (about 15 April, 15 July, 15 October and 15 January), 3.5 on 1 March. It is the fraction of the
year since 1 March (over that year's 365 or 366 days) times 4, less 0.5, round the circle. It does not hold at the whole
numbers: holding a season over its middle, or any other shape of the turns, is the user's to do. South of the equator
(the clock's latitude below 0) it is half a year on (+2). Always in [0, 4): it never returns 4.

`SetSeasonOverride(Source, Season)` has `GetSeason` (and `GetWorldState`) give a season whatever the date, wrapped into
[0, 4); of several sources the one set last wins, and setting one again makes it the last. `ClearSeasonOverride(Source)`
takes it away: the one set before it, or the date's season, again. **The override changes only what the interface
reports**: the plugin's own sky (the sun's path), its blown leaves and its other seasonal looks follow the date. A game
that holds the season with an override will see the two disagree; to keep them together, set the date as well
(`SetDateTime`) or hold back what does not fit (`SuppressLeaves`, for one).

**Leaves.** In a strong wind the plugin's weather effects blow leaves round the view, more in autumn.
`IsDrawingLeaves()` says whether they are being drawn now; `SuppressLeaves(Source, true)` keeps them away while any
source asks (each counted once), for a game that draws its own, and `SuppressLeaves(Source, false)` lets go.

**Two winds.** `SampleWind` is the wind for gameplay: the global wind, its gusts, the terrain's lee and the live wind
sources, rooms calm. It is worked out on the CPU from the world time alone, so it is the same on every machine, after a
load, and wherever the camera is. `SampleWindVisual` adds what the wind fluid on the GPU makes of walls and movers --
eddies, wakes, the calm behind a fence -- read back two or three frames late, one point per `Key`, up to 16 a frame: for
sound, the camera and what only looks, never for gameplay. The shelter boxes below calm only the second: under an
arcade the gameplay wind is still the open's. Where gameplay must feel a calm (a covered market), register it as a
room, which `SampleWind` does see.

**On other threads.** `CaptureWindSnapshot()` on the game thread gives an `FDDWWindSnapshot`: `Sample` and `SampleMany`
on any thread answer, bit for bit, what `SampleWind` answered that frame. It is cheap to copy and keeps its frame
however long it is held; a default one is not valid and answers no wind.

## Events

Dynamic multicast delegates on the subsystem (bind in Blueprint or with `AddDynamic`):

| Event | When |
| :-- | :-- |
| `OnTimeJumped` | the clock was set, scrubbed or loaded: work out at once what follows the time |
| `OnHourChanged(Hour)`, `OnMinuteChanged(Hour, Minute)`, `OnDateChanged(Date)` | as the clock runs (not on jumps; the minute once a frame at most) |
| `OnSunrise`, `OnSunset` | |
| `OnTimeEvent(Name, Hour)` | each day the clock passes an hour registered with `RegisterTimeEvent(Name, Hour)` |
| `OnWeatherChanged(Previous, Current)` | by the weather assets' names |
| `OnPrecipitationStarted`, `OnPrecipitationStopped` | rain, snow or hail at the view |
| `OnLightningStrike(Lightning)` | the flash: where, how strong, how far from the view, the thunder's delay |
| `OnThunder(Thunder)` | the strike's thunder reaches the view, `ThunderDelay` later (what startles someone) |

A thunder's `Loudness` is the strike's intensity times 1 − 0.85 · smoothstep(0, 1, distance / 15 km): full close by,
a far rumble at the edge of hearing, and no thunder at all beyond 15 km. A strike at the view thunders with the flash.
The delay counts real seconds as the world ticks: a paused game holds its thunder, a paused clock (`PauseClock`) does not.

## Telling the world

Every registration returns an `FDDWHandle`; `Unregister(Handle)` takes it away again (handles stay unique per world).
Register when what they stand for is built or streams in, unregister when it goes.

**Shelters**, `RegisterShelters(Boxes)`: boxes that keep the weather off what is under them (an arcade, a bus stop, an
awning). `bWeather`: nothing falls under the box (exposure 0 inside, fading out over `FadeDistance` round it), the
ground stays dry and the particles stop at it. `bWind`: the wind fluid is calm in it -- the fluid alone, the nearest
`MaxFluidShelters` (32, *Project Settings ▸ Dream Wind ▸ Volume ▸ Fluid*) to the view each frame; `SampleWind` does not
see them (see *Two winds*). The boxes go into one grid, so thousands cost a lookup of the few in a point's cell.

**Rooms**, `RegisterRooms(Rooms, Openings)` and `SetOpeningOpenness(Handle, Index, Openness)`: rooms with their doors
and windows, as the plugin's own [rooms and portals](interiors.md) -- nothing falls in them, their air is still to
`SampleWind` and to the fluid, the view inside hears and sees the weather through the openings, and an open opening that
`bVentilate`s lets a draught through. They are made as the plugin's own components on a hidden actor; that is right for
a few hundred rooms near the player. A thousand and more at once wants registering the
ones near the view as it moves.

**Crowds and traffic**, `RegisterMoverProvider(Provider)` (C++): a delegate asked every frame for the moving bodies
nearest a point, at most a number of them; they push and drag the wind fluid as the plugin's mover components do,
sharing the same `MaxMovers`. What only looks: `SampleWind` does not feel them.

**Footprints and tracks**, `PushDisturbances(Disturbances)` (Blueprint: *Push Disturbances*) each frame: they pack
snow and dust down and stir puddles. Only those within 51.2 m of the view count, up to 256 a frame, the nearest first.
`Velocity` and `Kind` are reserved: accepted, not used yet.

**Walls that changed**, `MarkObstaclesDirty(Bounds)`: something in the box was built, knocked down or streamed in, and
the wind looks at its walls there again.

**The sky's glow**, `SetSkyGlow(Glow)` and `ClearSkyGlow()`: how much the artificial lights below brighten the night
sky at the horizon, 0..1, held until set again or cleared. It maps straight onto the sky's light pollution: 1 is 0.3 of
the sky's own measure, the strongest glow it draws at the horizon, 0.5 is 0.15.

## Quality and the pass-wind tag

`UDDWInterfaceLibrary::GetQualityLevel(Group)` is the level (0 low .. 4 cinematic) the plugin runs a group at (`Sky`,
`Surface`, `Particles`, `Fog`, `Wind`), to scale one's own effects with it. `GetPassWindTag()` is the actor tag the wind
lets through (a fence, foliage: no wall to the fluid), `SetActorPassesWind(Actor, bPasses)` adds or takes it away.

## Materials and Niagara

These assets are part of the interface, kept by path and name:

| | Path | In | Out |
| :-- | :-- | :-- | :-- |
| Wind | `/DreamDynamicWorld/Wind/MaterialFunctions/MF_DreamWindSample` | `WorldPosition` | `Velocity` (cm/s), `Gust`, `Speed`, `Direction` |
| Ground | `/DreamDynamicWorld/Surface/MaterialFunctions/MF_DreamSurfaceSample` | `WorldPosition` | `Wet`, `Water`, `Snow`, `Dust`, `Exposure`, `Ice`, `Frost`, `Rime`, `FrozenWater`, `Hail` |
| Parameters | `/DreamDynamicWorld/MPC_DreamDynamicWorld` | | `DDW_Time`, `DDW_SunDir`, `DDW_Weather0`, `DDW_Weather1`, `DDW_Interior`, `DDW_SurfaceNear`, `DDW_SurfaceFar`, `DreamWind_P0`..`P2` |

The collection's parameters keep their ids (made from their names), so a material that reads one keeps reading it.
In Niagara, the **Dream Wind** data interface (`UNiagaraDataInterfaceDreamWind`) offers `SampleWind(Position)` →
`Velocity`, `Gust`; `GetGlobalWind()` → `Direction`, `Speed`; and `SampleWindDeviation(Position)` → `Deviation` (what
the fluid adds, cm/s), `TopHeight` (the top surface under the point).

## Not in version 1

Turning the weather dry or the wind still from outside, weather tags, the season and the ground's wetness for materials (in the collection), weather and ground data interfaces
for Niagara, and the shelter boxes for `SampleWind` are not part of it yet.
