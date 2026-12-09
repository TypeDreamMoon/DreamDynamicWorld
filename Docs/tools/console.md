---
title: Console commands
description: Every console command and variable of the plugin, by prefix.
---

Every subsystem has its own console prefix. A variable set from the console, an ini file or a device profile wins over
what the [quality levels](../quality.md) set; most `-1` values mean "the style's" or "the project setting". The editor's
*Dream World ▸ Debug Views* menu lists every `...Debug` / `...DebugDraw` variable.

## DreamWorld — the clock and the world

| Command or variable | What it does |
| :-- | :-- |
| `DreamWorld.Time <hours>` | jumps to an hour of the current day (e.g. 18.5); without an argument prints the date and time |
| `DreamWorld.Date <yyyy-mm-dd>` | moves to a date, keeping the time of day |
| `DreamWorld.Pause [0\|1]` | stops or restarts the clock (toggles without an argument) |
| `DreamWorld.DayLength <minutes>` | real minutes per game day |
| `DreamWorld.Transition <hours> [seconds]` | runs the clock forward to an hour |
| `DreamWorld.CinematicMode` | cinematic updates (every frame a full update, no easing): -1 while a Movie Render Queue render drives the frames (default), 0 never, 1 always ([sequencer](../sequencer.md)) |
| `DreamWorld.SharedTargets` | 1 (default): one world at a time writes the shared render targets; 0: every world does, to compare ([shared render targets](../world/clock.md#shared-render-targets)) |
| `DreamWorld.Portals <openness> [name]` | opens or closes the doors and windows whose actor's name or label holds the name, and lists them ([rooms](../world/interiors.md)) |
| `DreamWorld.Vortex Id X Y Z Radius Strength [Spin] [LeanX] [LeanY] [Speed] [Decay]` | registers or moves a whirlwind by hand (Id 0 a new one) ([funnel clouds](../sky/clouds.md#funnel-clouds)) |
| `DreamWorld.Vortex.Remove Id` | removes a whirlwind registered by hand |
| `DreamWorld.ShotTour Hours=0,6,12,18 Prefix=Day Quit` | a screenshot at each hour into `Saved/Screenshots/DreamWorld` |
| `DreamWorld.Script <file>` | runs a script of console commands and camera moves ([tests and tools](tests.md#tools)) |
| `DreamWorld.Editor.Snapshot [dir]` | draws the editor tools (the toolbar menu, the cloud painting tab) off screen into PNGs |
| `r.DreamWorld.Quality` | the plugin's quality for every group: 0 low .. 4 cinematic; -1 each group follows its engine scalability group |
| `r.DreamWind.Quality`, `r.DreamSurface.Quality` | the wind's and the surface maps' quality alone (-1 = `r.DreamWorld.Quality`) |

## DreamSky — the sky

| Command or variable | What it does |
| :-- | :-- |
| `DreamSky.CloudRender.Enable` | 0 leaves the cumulus out (the sky, the high cloud and the rain shafts are still drawn) |
| `DreamSky.CloudRender.Look` | -1 each sky's `CloudLook`, 0 toon, 1 realistic, 2 painted |
| `DreamSky.CloudRender.Downsample` | one ray per this many pixels across and down (1..4; 2) |
| `DreamSky.CloudRender.Samples` | the most samples of the cloud field a ray takes (16..512) |
| `DreamSky.CloudRender.History` | how much of the previous frames the clouds keep (0.9; 0 none) |
| `DreamSky.CloudRender.Cinematic` | 1: in cinematic mode and while a sequence drives the clock, every frame stands on its own at full resolution |
| `DreamSky.CloudRender.SunMapSlices` | in how many slices a sun map cascade is redrawn over the frames (6) |
| `DreamSky.CloudRender.Atmosphere` | 1: the clouds' light through the air from the atmosphere's tables; 0: the analytic air |
| `DreamSky.CloudRender.MultipleScattering` | (debugging) the realistic clouds' multiple scattering over the style's: 0 octaves, 1 two tails, 2 a diffuse field, 3 the tails with the field's confidence (the default); -1 the style's |
| `DreamSky.CloudRender.Colours` | the toon and painted clouds' colours: 0 from the physical sky's light, 1 the style's curves; -1 the style's |
| `DreamSky.CloudRender.Debug` | 1 where the clouds go into the sky, 2 rays that found no cloud, 3 how each ray took the frames before, 4 the jitter held still |
| `DreamSky.CloudRender.GroundShadowReference <steps>` | works the ground shadow out by an even march per texel, a reference for the sun maps |
| `DreamSky.Clouds.Flat` | the flat clouds: -1 wherever the renderer does not draw, 1 instead of it, 0 never ([flat clouds](../sky/clouds.md#flat-clouds)) |
| `DreamSky.StormCellStage <0..1>` | holds every storm cell's cumulonimbus at that point of its life (0.3 a tower near the top, 0.5 grown, 0.85 dying); -1 the world clock's |
| `DreamSky.EveningCoherence` | how whole the evening's cumulus stand from base to top whatever the style says (0 pieced together, 1 whole; -1 the style's) |
| `DreamSky.ShowerTowers` | how far a shower's cloud stands as towers of their own heights whatever the style says (0 one heap, 1 wholly; -1 the style's) |
| `DreamSky.CloudClearing <scale>` | scales the clouds' clearing round the sun and the moon (0 none; -1 the style's) |
| `DreamSky.SkyLightSource 0..3` | the sky light's source: 0 real-time capture, 1 captured when changed, 2 a fixed cubemap, 3 a tinted one |
| `DreamSky.SkyDetail` | the sky's extras: 0 none, 1 aurora and halos, 2 all (set by the quality levels) |
| `DreamSky.VolumetricFog` | the height fog's volumetric fog where the sky's ambient overrides do not set it: 0 off, 1 on, -1 the fog's own (set by the quality levels: on from high; taken again when it changes) |
| `DreamSky.StarField` | 0 the stylized scatter, 1 the catalogue's stars; -1 the style's |
| `DreamSky.Meteors <scale>` | scales the meteors' and satellites' rates (-1 the style's) |
| `DreamSky.LightShafts` | multiplies the light shafts (0 leaves them out) |
| `DreamSky.LightShafts.Samples` | samples a ray of the light shafts takes (4..128; 24) |
| `DreamSky.LightShafts.Debug` | 1 shows in grey how much of the sun the air along each ray gets |
| `DreamSky.LensFlare`, `DreamSky.LensFlare.Preset` | multiplies the lens flare (0 none); forces a preset: 0 none, 1 natural, 2 anamorphic, 3 stylized (-1 the style's) |
| `DreamSky.ScreenDroplets`, `DreamSky.ScreenFrost` | rain drops / frost on the lens at this intensity whatever the style says (-1 the style's) |
| `DreamSky.HeatHaze`, `DreamSky.Rainbow`, `DreamSky.Glory`, `DreamSky.SunPillar` | the heat haze / the rainbow (and the fogbow) / the glory / the sun pillar at this intensity whatever the style says (-1 the style's) |
| `DreamSky.SunGlow` | the round glow beside the sun at this strength whatever the style says, its height curve, radius and falloff the style's (0 none, -1 the style's) |
| `DreamSky.HorizonRefraction` | the sun's and the moon's disks lifted and squashed near the horizon this many times the air's own (0 round, -1 the style's) |
| `DreamSky.GreenFlash` | the green flash at this strength whatever the style's switch, the horizon, the air and the clock say -- on a stopped clock too, while the sun's upper edge is under a third of a degree over the horizon (0 none, -1 as the sky and style say) |
| `DreamSky.Mirage` | the road mirage at this strength (0..1) whatever the style and the weather say (0 none, -1 the style's, as hot as it is) |
| `DreamSky.Iridescence` | iridescent clouds at this intensity whatever the style says (-1 the style's) |
| `DreamSky.LogLighting <seconds>` | logs the lighting the sky applies every this many seconds (0 off) |
| `DreamSky.Modifier.Add <asset \| name> [seconds]` | fades a sky modifier in; ready-made names: `Gloom`, `Crimson`, `Clear`, `Aurora`, `City`, `Eclipse`, `BloodMoon`, `ToonSteps`, `ToonSoft`, `PaintedCrisp` |
| `DreamSky.Modifier.Remove`, `.Alpha <asset> <alpha> [seconds]`, `.Clear`, `.List` | fades one out, holds one at a strength, fades every scripted one out, lists the stack ([sky modifiers](../sky/modifiers.md)) |
| `DreamSky.SunSplit.Picture`, `.SceneLight`, `.CloudsFog <azimuth> <elevation> \| off` | offsets that way of the sun from where it is, over the modifiers; not saved ([the sun's three ways](../sky/modifiers.md#sun-ways)) |
| `DreamSky.Conditions.Demo [Off]` | gives the level's sky a rain grade and a blue night to try conditional entries |
| `DreamSky.BakeSky [style]` | (editor) bakes a style's sky table for mobile beside it |
| `r.DreamSky.PhysicalSky` | 1 the sky from the physical atmosphere, 0 from the style's curves alone |
| `r.DreamSky.GradientBlendOverride <0..1>` | overrides the grade's *Gradient Blend* (below 0 the style's) |

## DreamAtmosphere — the air

| Variable | What it does |
| :-- | :-- |
| `r.DreamAtmosphere.AerialPerspective` | 0 takes the aerial perspective off the scene |
| `r.DreamAtmosphere.AerialFar` | 0 leaves what lies past the aerial perspective's volume (64 km) only its last slice's air, not the far slices' |
| `r.DreamAtmosphere.AerialWeather` | 0 keeps the aerial perspective clear air whatever the weather |
| `r.DreamAtmosphere.ForceBakedSky` | 1 takes the sky from the style's baked table, as on mobile |

## DreamCloud — cloud volumes

| Command or variable | What it does |
| :-- | :-- |
| `DreamCloud.Spawn <realistic\|toon\|painted> <sphere\|box\|blob\|cube\|spheremesh\|/Path/To.Mesh> <x> <y> <z> [size]` | spawns a cloud volume (`@<forward> <right> <up>` places it relative to the view) |
| `DreamCloud.Set <property> <value> [name filter]` | sets a property of every cloud volume as the editor would, baking again when the shape changed |
| `DreamCloud.CarveView <radius>` | the view carves the clouds it passes through (0 stops) |
| `DreamCloud.Clear`, `DreamCloud.Dump` | removes every cloud volume; logs each one's field, box and material parameters |
| `DreamCloud.Quality` | 0 low .. 3 epic (2) |
| `DreamCloud.UseLightMap` | 1 the light map (default), 0 a march toward the light to compare, 2..4 debug views |

## DreamWeather — weather, fog and sound

| Command or variable | What it does |
| :-- | :-- |
| `DreamWeather.Set <preset> [seconds]` | forces a weather (`WP_Rain`, or an object path) until `DreamWeather.Clear` |
| `DreamWeather.Clear [seconds]` | drops the forced weather |
| `DreamWeather.Forecast [hours] [step]` | prints the scheduled weather ahead |
| `DreamWeather.Dump` | prints every channel at the view |
| `DreamWeather.Strike [metres ahead] [count] [interval]` | scripted lightning in front of the view, whatever the weather |
| `DreamWeather.MarkEdge [channel] [radius m] [step m] [level] [post height m] \| off` | posts on the ground where the point queries cross a level of a channel ([what it drives](../weather/index.md#what-it-drives)) |
| `DreamWeather.CloudPaint` | 0 ignores the level's cloud painting, to compare |
| `DreamWeather.ParticleDensity` | how many of the weather's particles are spawned (set by the quality levels) |
| `DreamWeather.FogBank [density] [clear share]` | lists the fog banks and sets them |
| `DreamWeather.TerrainFog [radiation [advection] \| auto \| dump]` | lists the terrain fogs, holds or releases them, or dumps their cells |
| `DreamWeather.Fog.Volumetric`, `DreamWeather.Fog.Samples`, `DreamWeather.Fog.Debug` | marched or local fog volumes; fine steps per ray; 1 the layer map, 2 the fog's opacity ([fog](../weather/fog.md)) |
| `DreamWeather.Vortex <DustDevil\|Tornado> <x> <y> [intensity] [scale] [dust shade] \| off` | stands a whirlwind there ([whirlwinds](../wind/whirlwinds.md)) |
| `DreamWeather.Audio.Dump` | logs every weather voice, the outdoor occlusion and thunder on its way |
| `DreamWeather.Audio.Record <seconds> <name>` | records the game's audio into `Saved/DreamWeatherAudio/<name>.wav` |

## DreamSurface and DreamWater

| Command or variable | What it does |
| :-- | :-- |
| `DreamSurface.Dump` | the state in the open at the view, where the maps stand, and every drip line |
| `DreamSurface.At x y z` | the state of a surface at that point now |
| `DreamSurface.Remap` | integrates the surface maps afresh on the next frame |
| `DreamSurface.SaveMaps [name]` | saves the maps as PNGs under `Saved/DreamSurface` |
| `DreamSurface.IntegrateEveryFrame` | 1 integrates the whole memory on every update, to measure it |
| `DreamSurface.Stamp <x> <y> [radius] [strength]`, `DreamSurface.Walk <x0> <y0> <x1> <y1> [stride]` | one print; a line of footprints |
| `DreamSurface.Walker.Frame [behind] [height] [pitch] [side]` | puts the view behind the first surface walker |
| `DreamWater.Bodies [offset cm [turbidity] \| hold \| release]` | lists the water bodies and sets or holds them |

## DreamWind — the wind

| Command or variable | What it does |
| :-- | :-- |
| `DreamWind.Enable`, `DreamWind.Volume`, `DreamWind.Fluid`, `DreamWind.Fluid.DistanceField`, `DreamWind.Occlusion`, `DreamWind.RuntimeTerrain` | override the project settings: -1 the setting, 0 off, 1 on |
| `DreamWind.TimeScale` | scales the wind's time (0 freezes it, and the ground fog's drift with it) |
| `DreamWind.SetWind <speed> [gust] [turbulence] [yaw]` | the global wind at once |
| `DreamWind.Explode <x> <y> <z> [radius] [strength] [duration]` | an explosion of the wind |
| `DreamWind.Rotor <x> <y> <z> [radius] [thrust] [reach] \| off` | a hovering rotor's downwash |
| `DreamWind.DistanceField <1\|0>` | asks the renderer to keep the global distance field up to date for the wind |
| `DreamWind.Fluid.Stats`, `DreamWind.Fluid.ShowDivergence` | logs the fluid's deviation, walls and NaNs; puts the residual divergence in the volumes for `Slice 5` |
| `DreamWind.TerrainFactor <x> <y>` | how much of the wind reaches the ground there |
| `DreamWind.DebugDraw` and `DreamWind.DebugDraw.*` | the arrow field ([wind debug views](../wind/debugging.md#arrow-field)) |
| `DreamWind.Slice <mode> [height] [size] [yaw] \| off` | a debug plane under the camera ([slices](../wind/debugging.md#slices)) |
