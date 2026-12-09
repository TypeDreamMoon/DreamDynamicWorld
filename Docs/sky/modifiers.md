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

## By condition

The sky actor's *Post Processes* list blends post processes in by a condition (a cold grade on
snowy nights, a warm one at dusk, a soft bloom in fog), and its *Conditional Modifiers* list holds sky modifiers
the same way. A condition (`FDreamSkyCondition`) is any of: an hour window (it may run past midnight, faded at
each end), weather values at the view within a range with soft edges (cloud cover, darkness, rain, snow,
precipitation, fog, dust, wind, lightning, temperature), and indoors or outdoors (the view probe); the parts
multiply. Each entry's weight follows its condition over its *Blend Seconds*, with the clock stopped too, and
cuts on a jump of the clock (and every frame in cinematic updates). `GetPostProcessWeight(Index)` reads one; a
conditional modifier is not kept in snapshots (its condition gives it again). `DreamSky.Conditions.Demo [Off]`
gives the level's sky a rain grade and a blue night to try them.
