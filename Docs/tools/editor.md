---
title: Editor tools
description: The Dream World toolbar menu, cloud painting and configs.
---

## The toolbar

Beside the time of day slider on the level editor's toolbar, the **Dream World** menu:

| Entry | What it does |
| :-- | :-- |
| Time of Day | jumps to dawn, morning, noon, afternoon, dusk or night (the slider scrubs) |
| Weather | forces a weather preset (two seconds' transition), or *Back to the Schedule* |
| Cloud Look | `DreamSky.CloudRender.Look` for every sky: each sky's own, toon, realistic, painted |
| Quality | `r.DreamWorld.Quality`: following the engine's scalability, or low to cinematic |
| Debug Views | the plugin's debug views, toggled: every `...Debug` / `...DebugDraw` console variable of it (found by name, so new ones show up) |
| Dream World Panel... | opens the [Dream World Panel](panel.md): the settings by category, each effect on its own card (so far the lens effects) |
| Paint Cloud Cover... | opens the cloud painting tab |
| Wind | re-captures the obstacles around the view (`MarkObstaclesDirty`, after moving buildings); bakes the level's terrain wind map |
| Configs | saves and switches whole sets of settings (below) |
| Demo Maps | opens the showcase and test maps |
| Project Settings | each of the plugin's settings pages |

## Painting the cloud cover

The *Dream Cloud Paint* tab shows the level's painting from above, north up, with a
line every 5 km and the viewport as a dot and its heading. *Add to Level* places an `ADreamCloudPaint` over the view
with a new painting in `/Game/DreamWorld/CloudPaint` (*New Painting* gives one to a painting actor that has none).
Drag to paint clouds, Shift-drag to erase (the weather's own cover back), Ctrl-drag for clear sky; the modes, the
brush's radius (km; the wheel sizes it too) and strength are above the canvas, and *Clear the Painting*, *Overcast
Everywhere* and *Clear Sky Everywhere* fill it. Each stroke is one undo; the sky and the radar follow as you paint.
The Content Browser makes paintings too (*Dream Cloud Painting*).

By default painted clouds are the painter's: a bank or a sheet closes by its own cover into stratocumulus, as
painted. Tick *Convective* before a stroke to paint towering cumulus instead: those clouds are weighed against the
cover round them, as a weather zone's shower is, so a narrow band of cloud in a clear sky stands as a row of towers
(`UDreamCloudPainting::Convective`; `PaintAt`'s `bConvective` from code).

Heaps painted with an earlier version come out **smaller** (39% less cloud in all over 400 test heaps, 45% less painted
*Convective*): use a larger radius or more strokes where they should cover more. See
[where the clouds' edges stray to](../sky/clouds.md#where-the-clouds-edges-stray-to).

## Configs

A **`UDreamWorldConfig`** asset is a whole set of the plugin's settings put back in one go: every
project settings object of the plugin (any `UDeveloperSettings` in one of its modules, found by reflection -- settings
added later are included without changes here), the plugin's console variables set above their scalability level and
off their defaults, and what the world shows (the time of day, the weather; modules add their own with
`UDreamWorldConfig::RegisterWorldState`). `Capture` fills it from what is in effect, `Apply` puts it back (only what
differs, each setting announced as if edited in Project Settings; the plugin's other console variables set from the
console go back to what they were under it; the weather is forced), `DescribeDifferences` lists what differs. In the
menu: *Save Current as New Config...*, *Update ... from Current* and *Log Differences from ...* (the config applied
last), *Write Current Settings to the Project* (the project's config files), and every config to apply for this
session. Games can switch configs at run time too (`Apply` is Blueprint callable).
