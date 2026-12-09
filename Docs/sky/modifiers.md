---
title: Sky modifiers and conditions
description: Changes to the sky that come and go, and post processes blended in by condition.
---

## Sky modifiers

A sky modifier (`UDreamSkyModifier`, a data asset) is a change to the sky that comes and goes while the game
runs: a cave's gloom, a cursed red sky, a dream. Tick what it changes: the sun's and moon's intensity and tint,
their disks' brightness, the sky light, the ambient tint, the exposure (stops), the fog's density and colour, the
haze, the dome's tint and saturation, the stars, and the clouds' cover, darkness and tones. Intensities scale,
tints multiply, the exposure is offset, the cover, darkness, haze and fog colour are approached; part way (an
alpha below 1) each goes that share of the way. The cover and darkness reach the sky cloud renderer's clouds
wherever the weather map gives them as well (`DDW_SkyModClouds`). A modifier can also carry a post process,
blended in with it.
In C++ or Blueprint, on `UDreamSkySubsystem`: `AddModifier(Modifier, FadeInSeconds)` and
`RemoveModifier(Modifier, FadeOutSeconds)` fade it in and out (a negative time takes the asset's own, with its
easing); `SetModifierAlpha(Modifier, Alpha, Seconds)` holds it at a strength something else drives (a player's
distance to a place); `ClearModifiers`, `GetModifierAlpha`, `GetModifiers`. Several stack: the higher `Priority`
goes on later. They go on over the eased lighting, before a lightning flash. The stack is kept in world
snapshots (`FDreamWorldSnapshot`), so a save restores it mid-fade. Console: `DreamSky.Modifier.Add <asset path>
[seconds]`, `.Remove`, `.Alpha <asset> <alpha> [seconds]`, `.Clear`, `.List`; instead of a path, `Gloom`,
`Crimson` or `Clear` take a ready-made one to try. A weather preset can carry a modifier too (its
*Sky Modifier*): the sky then holds it at that weather's weight at the view, apart from the scripted stack and
not saved with it (the weather gives it again). A modifier played for a while — a quest done, a memory, a boss — is a
[moment](moments.md).

<a id="sun-ways"></a>

### The sun's three ways

A modifier's *Sun Split* parts the sun into three ways, each following where the sun is, offset from it (degrees
round and up) or placed on its own (against north or the view): the *Picture* (the disk and its glow, the halos
and the pillar, the lens flare, the eclipses, and the rainbow and the glory opposite it), the *Scene Light* (the
shadows, the clouds' shadow on the ground and their light shafts, Lumen, the engine's height and volumetric fog,
the materials that read the sun, what other plugins are told of it) and the *Clouds and Fog* (the clouds' light
and shade, the sky's colours, the air's haze far off, the plugin's own ground and terrain fog). A sunset can so
stand in the frame while the light still falls from high, or the clouds glow as at dusk under a noon sun. The
moon is not parted. Parted part way (an alpha below 1), each way goes that share of its turn. Nothing parted,
the three are the very same direction, to the bit. `UDDWInterfaceSubsystem::GetSunDiskDirection` gives other
plugins the picture's way; the sun's direction they read stays the light's. The Dream World Panel's *Moments*
page says what each way does now and shows them on a compass seen from above (north up, the horizon the rim):
the square where the sun is, a ring a way. `DreamSky.SunSplit.Picture`, `.SceneLight` and `.CloudsFog
<azimuth> <elevation>` offset that way over the modifiers, for looking and pictures, until `off`.

## By condition

The sky actor's *Post Processes* list blends post processes in by a condition (a cold grade on
snowy nights, a warm one at dusk, a soft bloom in fog), and its *Conditional Modifiers* list holds sky modifiers
the same way. A condition (`FDreamSkyCondition`) is any of: an hour window (it may run past midnight, faded at
each end), weather values at the view within a range with soft edges (cloud cover, darkness, rain, snow,
precipitation, fog, dust, wind, lightning, temperature), and indoors or outdoors (the view probe); the parts
multiply. Each entry's weight follows its condition over its *Blend Seconds*. `GetPostProcessWeight(Index)` reads
one; a conditional modifier is not kept in snapshots (its condition gives it again). `DreamSky.Conditions.Demo [Off]`
gives the level's sky a rain grade and a blue night to try them.

### With the clock stopped

A conditional entry keeps fading in and out over its *Blend Seconds* while the clock is stopped (paused, or held
by a pause source such as a menu): with the clock paused, a player walking through a door still sees the indoor
grade fade in rather than cut. A jump of the
clock is different: setting the time, scrubbing it, loading a snapshot (and every frame in cinematic updates) puts
each entry's weight where its condition now holds at once, with no fade. The sky's own lighting works the other
way round and snaps while the clock stands still, so the two can differ for the length of a fade.
