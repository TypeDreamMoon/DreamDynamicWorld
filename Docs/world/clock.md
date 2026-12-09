---
title: World clock
description: World time, the sun and the moon, calendars, events and the shared render targets.
---

Module `DreamDynamicWorld`. The world clock, `UDreamWorldSubsystem`, keeps the world time: a double count of seconds in the world's own
calendar; real time times the time scale moves it (*Day Length Minutes*, default 24 = one real minute per
game hour). Sun and moon are a pure function of it: *Artistic* mode (sunrise and sunset hours, the sun's
height at midday, the moon kept opposite the sun if you like — the same every day; the stars turn with the
local sidereal time of that date and hour, so the constellations rise when they really do) or *Realistic* mode
(latitude, longitude, UTC offset, the date: NOAA sun, low-precision moon with its real phase; about a
degree). Setting the time, a snapshot or scrubbing puts the whole sky exactly where it would have been.

```cpp
UDreamWorldSubsystem* Clock = UDreamWorldSubsystem::Get(this);
Clock->SetTimeOfDay(18.5f);                       // jump (events skipped, OnTimeJumped fires)
Clock->TransitionToTimeOfDay(6.f, 5.f);           // run forward to 06:00 over 5 real seconds
FDreamWorldSnapshot Save = Clock->CaptureSnapshot();   // into a save game; ApplySnapshot on load
Clock->OnSunset.AddDynamic(this, &AMyActor::LightTheLamps);
```

Events (Blueprint-assignable): `OnHourChanged`, `OnDateChanged`, `OnSunrise`, `OnSunset`, `OnTimeJumped`.
Other subsystems update inside the clock's tick, in order, through `OnWorldTick`, and spread occasional heavy
work through its scheduler (`GetScheduler()`, a per-frame millisecond budget).

## Calendar and events

The realistic sky can stand at a built-in city (`FDreamCelestialSettings::City`: Tokyo, Beijing, London, New York,
Sydney and some thirty more, `UDreamWorldCalendar::GetCityPresets`) -- its latitude, longitude, standard time and
daylight saving written into the clock's settings as the config is applied -- or at the place typed in. Daylight
saving (`DaylightSaving`: Europe, North America, south-eastern Australia, New Zealand) puts the clock an hour forward
while its rule says, the clock telling local time as a wall clock does (`UDreamWorldCalendar::IsDaylightSaving`). A
custom calendar (`UDreamCalendarAsset`: its months' names and days, its week, its era, the year it counts from; the
clock config's `Calendar`) tells the dates -- `UDreamWorldSubsystem::GetCalendarDate` gives the year, month, day,
weekday, their names and the time -- while the sun and the seasons still go by the Gregorian year underneath. Besides
the hour, the date, sunrise and sunset, the clock fires `OnMinuteChanged` each game minute (once a frame at most) and
`OnTimeEvent` for each time registered with `RegisterTimeEvent` (a name and an hour, every day) as it passes it. A
weather's name for a player is its preset's `DisplayName`, localizable (the built-in presets' under the namespace
`DreamWeatherPresets`); `UDreamWeatherSubsystem::GetCurrentWeatherDisplayName` gives the current one's.

## The view

Much of the plugin stands round where the world is watched from (`GetViewLocation`, `GetViewRotation`): the sky's dome,
the clouds' shadow on the ground, the drops on the lens, the lightning and its thunder, whether the view is indoors, and,
unless a view focus is pushed (below), the weather, its effects and its sound and the surface maps. That is a player's
view (in split screen the one drawn last), or an editor viewport's in a world that has had no game view.

What all views' clouds read (their sun maps, which that shadow is made from, and the panorama the sky light shows)
stands round the view that is drawn, an editor viewport's in a world that has had a game view as well (ejected from the
player in play, say): captures beside it do not change that. Where there has been no such view for three frames, it
stands round `GetViewLocation`.

Captures never count -- 2D and cube scene captures, planar reflections, reflection captures, the sky light's
(`DreamWorld::IsWatchingView`) --, so a minimap, a mirror or a security camera leaves all of it where the player is.

While there is a local player, that is the player's camera, **even with the world's rendering off**
(`bDisableWorldRendering`, as behind a loading screen or a full-screen menu): the engine still sets the player's view up
every frame, and so after a teleport the weather and the surface maps are already in place when the world is shown
again. `ReportView` does not move it there: the player's next view replaces what it says. To have the simulations
somewhere else, push a view focus.

Only a project with no local player and no view of the world (no player's or editor's view draws it) says itself where
it is watched from, whenever that place moves: `UDreamWorldSubsystem::ReportView(Location, Rotation, true)`, in C++, on
the game thread. It counts at once. (Where a view watched the world before, what all views' clouds read follows it once
there has been none for three frames.) The wind follows the player's camera, and where there is none (as in the
editor) the view; such a project tells it the same: `UDreamWindSubsystem::ReportViewOrigin(Location, true)`.

### The view focus

The simulations' windows centre on the **view focus** (`GetFocusLocation`), which is the camera's location until the
project pushes one of its own: the weather map, the weather sampled for the sky, the effects and the sound, the weather
zones that apply, the near, far and footprint surface maps and the surface's own state, the drips that stir puddles,
the rain's, snow's and dust's fall paths, the wind's volume and terrain maps, and the interface's `ViewSnowDepth` and
`PushDisturbances`. What is drawn or heard from the camera stays with the camera: the dome, the clouds, the lens, the
lightning and its thunder, the funnel clouds, the water round the eye, the indoor probe, the sky's moment volumes, and
the weather's sound (unless `bListenAtViewFocus` in the weather sound's settings: then it listens at the focus, the
indoor muffling still the camera's).

Push one where the camera is not where things happen:

- a loading screen or a cut that should find the place it goes to ready (the weather and the ground already there);
- a top-down or strategy camera high over a character, the simulations round the character;
- a split screen that should follow one player rather than the one drawn last.

```cpp
UDreamWorldSubsystem* World = UDreamWorldSubsystem::Get(this);
const int32 Id = World->PushViewFocus(Destination, /*Priority*/ 10, TEXT("Loading"));
// ... while it moves:
World->UpdateViewFocus(Id, Destination);
// ... done:
World->PopViewFocus(Id);

// Follow the second local player's view in split screen:
const int32 Second = World->PushViewFocusPlayer(1);
```

All of them are Blueprint-callable too (Dream World | View Focus). Each push returns an id: whoever pushes pops. Of the
focuses pushed, the one of the highest priority holds, of equal ones the last pushed, so a loading screen can push over a
top-down camera's focus and pop back to it. A player's focus follows that player's view (`GetPlayerViewPoint`, the
camera of the frame before, as the view location is); while that player is not there it gives way to the next one
down. `GetViewFocusId` and `GetViewFocusReason` say which holds (0 and none while it is the camera's).

The camera's own surroundings have no surface maps or weather effects of their own while the focus is elsewhere: a focus
farther than `ViewFocusWarnDistance` (World settings, 100 m by default, 0 never) from the camera is logged once as a
warning, and again only after it came back within the distance. Nothing moves the focus back by itself.

## Shared render targets

Declared in `DreamWorldSharedTargets.h`. The weather map, the surface maps, the wind's
volumes and terrain map and the clouds' panorama are assets, one each for the whole engine, while every world
(the editor's, a play-in-editor one) keeps its own clock, weather, view and material parameter collection. One
world owns them at a time: a game world, else the first play-in-editor world (Simulate too), else the editor
world; a test's or tool's own world takes part by its kind once it asks. Every writer asks before it draws
(`DreamWorld::SharedTargets::FWriter`) and draws everything afresh when they come back to it (play in editor
ended). Without this the play session's ground flickered between its own maps and the editor world's.
`DreamWorld.SharedTargets 0` lets every world write them again, to compare.

## Shared parameters

For any material or character shader the shared collection, `MPC_DreamDynamicWorld`, carries the lighting: `DDW_MainLight` (direction
toward the main light, illuminance), `DDW_MainLightColor` (rgb, 0 sun / 1 moon), `DDW_AmbientSky /
Equator / Ground`, `DDW_DayPhase` (day, twilight, night weights and the sun's elevation), plus `DDW_SunDir`,
`DDW_MoonDir` (phase in w) and `DDW_Time`. In C++/Blueprint: `UDreamSkySubsystem::GetLighting()`.

## Editor

The level toolbar has a time-of-day slider (scrubbing also sets the level's start hour,
undoably); the actor's *Time Of Day* does the same. Console: `DreamWorld.Time <hours>`, `DreamWorld.Date
<yyyy-mm-dd>`, `DreamWorld.Pause`, `DreamWorld.DayLength <minutes>`, `DreamWorld.Transition <hours>
[seconds]`, and `DreamWorld.ShotTour Hours=0,6,12,18 Prefix=Day Quit` (screenshots each hour into
`Saved/Screenshots/DreamWorld`, for scripted checks of a day).
