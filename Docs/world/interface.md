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

**Version.** `DREAMDYNAMICWORLD_INTERFACE_VERSION` (3) is what the headers you build against say;
`UDDWInterfaceLibrary::GetInterfaceVersion()` is what the module running says. A version only grows: what version 1
offers stays (the plugin's tests hold every function, parameter, event and field of it), and what is added is new.
Version 2 adds forcing the weather, holding the wind down, the season override driving the plugin's own looks, the
`DDW_Season` parameter and `SampleWater`; code that must also build against version 1 puts them under
`#if DREAMDYNAMICWORLD_INTERFACE_VERSION >= 2`. Version 3 adds `GetSunDiskDirection`: the sun's disk as the sky shows
it, which a sky modifier can set apart from the sun that lights the scene (`GetSunDirection`); `>= 3` for it.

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
| Sun and season | `GetSunDirection` (toward the sun that lights the scene), `GetSunDiskDirection` (toward its disk as the sky shows it; version 3), `GetSunElevation` (degrees), `IsDaytime`, `GetDayPhase` (day, twilight, night adding to 1), `GetSeason`, `SetSeasonOverride(Source, Season)`, `ClearSeasonOverride(Source)`, `SetSeasonOverrideDrivesLooks(bDrive)` |
| Weather | `SampleWeather(Position)` (cover, rain, snow, hail, sleet, fog, dust, lightning, temperature, wetness, exposure…), `GetTemperatureAt`, `GetExposureAt` (1 open sky, 0 covered), `IsSheltered`, `GetWeatherName`, `GetWeatherDisplayName`, `IsWeatherActive`, `StrikeLightning(Location, Intensity)` (a strike a script or a story beat calls for, whatever the weather), `IsDrawingLeaves`, `SuppressLeaves(Source, bSuppress)`, `ForceWeather(Source, Weather, TransitionSeconds)`, `HoldWeather(Source, TransitionSeconds)`, `ClearForcedWeather(Source, TransitionSeconds)`, `IsWeatherForced` |
| Ground | `SampleSurface(Position)` (wetness, water, snow, dust, ice, frost, rime, hail, flooding), `GetSnowDepthAt` (cm), `GetGripAt` (0 ice .. 1 dry), `SampleWater(Position)` (a lake, a pond: its surface, how deep the point is, its bottom, turbidity, level) |
| Wind | `SampleWind(Position)`, `SampleWindVisual(Key, Position)`, `GetGlobalWind`, `CaptureWindSnapshot`, `SetWindScale(Source, Scale)`, `LockWind(Source, Direction, Speed)`, `ClearWindModifier(Source)`, `IsWindModified` |
| All at once | `GetWorldState()`: the time, season, sun, the weather and the ground at the view focus ([the camera unless a project pushed one](clock.md#the-view-focus)), the global wind, how far the camera is indoors; worked out on the first call of a frame and kept for the rest of it |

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
takes it away: the one set before it, or the date's season, again. **By default the override changes only what the
interface reports** (as in version 1): the plugin's own seasonal looks follow the date. `SetSeasonOverrideDrivesLooks(true)`
has them follow the override too -- the amount and colour of the blown leaves and the ambience's seasons -- for as long
as an override is set; `false` gives them back to the date. The weather schedule, the temperature and the sun's path
follow the date either way: to move those as well, set the date (`SetDateTime`).

**Forcing the weather.** `ForceWeather(Source, Weather, TransitionSeconds)` makes the weather a preset while `Source`
asks, whatever the schedule says: `Weather` is the preset's asset name (`WP_Rain`, as `GetWeatherName` gives it) or its
object path, or `None` for no weather -- every channel at its fair default, no rain, snow, hail, fog or lightning (and
`GetWeatherName` gives `None`). The plugin's own sky, weather effects, ground and water follow it. Each source counts
once; of several, the one set last shows, and `ClearForcedWeather(Source)` brings back the one set before it, or the
schedule. `HoldWeather(Source)` holds the weather showing now. Changes blend over `TransitionSeconds` (real seconds;
0 at once). An unknown name returns `false` and changes nothing. The plugin's console command `DreamWeather.Set` forces
the same way: whichever was last wins until the other is cleared.

**Holding the wind.** `SetWindScale(Source, Scale)` holds the global wind at `Scale` (0..1) of its speed -- 0 is calm --
while `Source` asks; every source's scale multiplies. `LockWind(Source, Direction, Speed)` holds its direction and
speed (cm/s) whatever the weather says meanwhile; of several locks the one set last wins, and scales apply on top.
`ClearWindModifier(Source)` takes away what that source asked. The gusts and turbulence go with the speed. From the
next frame, `SampleWind`, `CaptureWindSnapshot` (still bit for bit), `GetGlobalWind`, `GetWorldState` and what the
plugin draws all read the modified wind; wind sources, impulses and moving bodies still blow.

**Water.** `SampleWater(Position)` says whether a point is over or in one of the plugin's water bodies (of those whose
area it is in, the one whose surface is nearest), and if so its surface height, how deep the point is under it, its
bottom, its turbidity and its level against the usual one. Without the plugin's water module there is no water.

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

Call **Push Disturbances** (`PushDisturbances(Disturbances)`) each frame for footprints and tracks. The nearest
contacts within 51.2 m of the view pack snow and dust down and stir puddles. With [plant motion](../surfaces/plants.md)
enabled, the same batch bends vegetation on the selected floor. `Velocity` (cm/s) supplies travel direction, and
`Kind = Wheel` extends the contact behind the wheel. Prints and plant contacts each accept up to 256 per frame.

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
| Parameters | `/DreamDynamicWorld/MPC_DreamDynamicWorld` | | `DDW_Time`, `DDW_SunDir`, `DDW_Weather0`, `DDW_Weather1`, `DDW_Interior`, `DDW_SurfaceNear`, `DDW_SurfaceFar`, `DDW_Season`, `DreamWind_P0`..`P2` |

The collection's parameters keep their ids (made from their names), so a material that reads one keeps reading it.
`DDW_Season` (version 2) is x the season `GetSeason` reports (0..4, the override included), y the ground's wetness, z its
standing water and w its snow at the view (0..1 each), written every frame.
In Niagara, the **Dream Wind** data interface (`UNiagaraDataInterfaceDreamWind`) offers `SampleWind(Position)` →
`Velocity`, `Gust`; `GetGlobalWind()` → `Direction`, `Speed`; and `SampleWindDeviation(Position)` → `Deviation` (what
the fluid adds, cm/s), `TopHeight` (the top surface under the point, cm: the runtime terrain map's height (on the GPU the near
level's, else the far's); the baked terrain map's where the runtime map has not swept that spot yet, as just after a
start or a teleport; -1e30 where the runtime map swept it and found nothing, or where neither map reaches). CPU and GPU
simulations follow the same rule; their runtime heights come from different sweeps (the CPU's grid, the GPU's
height maps), so they agree closely, not exactly.

## Not in version 3

Weather tags, weather and ground data interfaces for Niagara, and the shelter boxes for `SampleWind` are not part of it
yet.
