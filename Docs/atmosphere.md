---
title: Atmosphere
description: One physical model of the air for the sky, its light and the aerial perspective.
---

Module `DreamAtmosphere`. The air's scattering from one physical model, `Shaders/Shared/DreamAtmosphereShared.h` and
`DreamAtmosphereScattering.h`, compiled as HLSL for the GPU and as C++ (`DreamAtmosphereHlslShim.h`) for the CPU: a
planet with a shell of air, Rayleigh scattering from the gas (blue, an 8 km scale height), Mie scattering and absorption
from the haze (white, forward, 1.2 km), an ozone layer that absorbs (some 25 km up: it keeps the twilight zenith blue),
the ground's albedo, and the light scattered many times folded into one table (Hillaire 2020). Luminance comes out per
unit of the light's illuminance outside the air, so the sun and the moon read the same tables.

The air is `FDreamAtmosphereParameters` (coefficients per megametre; an earth's by default), from *Project Settings ▸
Dream Atmosphere* until a sky style sets its own (`UDreamAtmosphereSubsystem::SetParameters`). From it the world's
`UDreamAtmosphereSubsystem` builds three lookup tables on the GPU (`UDreamAtmosphereTables`, render targets a material
can sample), and rebuilds them only when the air changes:

| table | size | holds |
|---|---|---|
| transmittance | 256 × 64 | the light's transmittance to the top of the air, by height and zenith angle (Bruneton's coordinates) |
| multiple scattering | 32 × 32 | the light scattered many times, by height and light angle (dense about the horizon) |
| sky | 64 × 32 × 32 | the sky seen from near the ground, by view elevation, angle round from the light and light elevation (both dense about the horizon, the light from 20 degrees under it) |

The CPU's integrals are exact and slow (some milliseconds a sky value): they are for the few values gameplay and the sky
want, and for the tests, which hold the GPU's tables to them (`DreamAtmosphere.Gpu.TablesMatchCpu`: 4 %, 8 % in
twilight, where the earth's shadow edge is read from tables of finite resolution).

## The sky style's air and grade

A sky style carries the air it is made of (*Atmosphere*, an
`FDreamAtmosphereParameters`) and its look over it (*Grade*, `FDreamSkyGrade`): the air gives how the sky's colours
turn with the sun and spread over the sky; the grade gives the style's look on top, the same for every colour that comes
from the air (the dome, the fog, the clouds' sky, the ambient light), by one function shared by the shaders and the CPU
(`Shaders/Shared/DreamSkyGradeShared.h`, `DSG_Grade`). A new grade is the identity. Its controls:

| control | what it does |
|---|---|
| *Gradient Blend* | 0 (every built-in style): the physical sky, graded. 1: the analytic gradient of the *Dome* group, the old sky exactly (lighting and dome alike). Between: a blend, for a hand-drawn look over the air or to compare. |
| *Match Style Brightness* | On (default): the sky as bright as the *Dome* group's zenith and horizon curves at every hour, its colours and their spread the air's, so the style's exposure, light and ambient keep their tuning. A real twilight falls off by thousands, which a game's exposure does not follow: off, the air's own brightness (for a physical camera). |
| *Light Saturation* | How much of the air's colour the sunlight keeps: 1 the air's deep reds at sunset, the default 0.7 a restrained warm light, 0 white. |
| *Exposure*, *Saturation*, *Hue Shift*, *Contrast* | Curves over the sun's elevation: brighter or dimmer, richer (an anime sky) or greyer, turned toward cyan or violet, the contrast about a middle grey. |
| *Tint*, *Zenith Tint*, *Horizon Tint*, *Tint Spread* | A colour over the whole sky, and one overhead and one at the horizon blending down the sky (below 1 the zenith's reaches low), each a curve over the day. |
| *Afterglow* | The twilight (sun from 0 to 12 degrees under) scaled. |
| *Grade ▸ Weather* | What an overcast leaves of the saturation and takes off the exposure, the dust's colour and strength, how grey fog makes the sky. |

`DreamSky.Grade` checks the grade (the identity, each control, the tints down the sky, the weather).

## The sky on the air

With the atmosphere's tables built (a renderer; the CPU keeps a copy of the sky table, read back
once per build), the sky is drawn and lit from them (`DreamSky::AtmosphereBridge`, after the style's weather):
the dome shows the physical sky lit by the sun and the moon (`DSky_SkyBackdrop`, which the sky cloud renderer calls the
same way for the air between its clouds: the sky table, `DDW_AtmosphereSun` / `DDW_AtmosphereMoon`, the grade's
`DDW_SkyGrade0..3`); the style's sun halo, moon halo and painted afterglow belong to the gradient and fade with it (the air
has its own glow and twilight). The sun light is the sun outside the air times its transmittance (the weather's dimming
kept), its colour softened by *Light Saturation* and tinted by the grade; the ambient light, the fog colour and the dome's
zenith and horizon (which the sky light's capture watches) come from the sky sampled on the CPU through the grade; the
height fog keeps only the weather's density (the clear air is the aerial perspective's). In the sky's colour the moon
lights as the real one does (*Project Settings ▸ Dream Atmosphere ▸ Moon Sky Illuminance*, its share of the sun's), so
the twilight keeps the sun's indigo instead of a moonlit blue; where the air has next to no light of its own (the sun far
under, the moon down) the style's night takes over. The moon's light on the scene keeps the style's curves. Without the
tables everything is the style's curves. `DreamSky.Atmosphere.PhysicalSky` (with a renderer) checks the sun through the
air, the matched brightness, the haze left to the aerial perspective, and that a gradient blend of 1 gives the style's
lighting exactly.

## Without Shader Model 5 (mobile)

Where the GPU cannot build the tables the sky comes from a sky table baked ahead for
the style's air (the style's *Atmosphere ▸ Baked Sky*: a volume texture `<style>_SkyTable` in half floats, its values times
10^4 so the twilight keeps its digits, and for the CPU the zenith and the horizon all round for each light elevation).
Setup bakes the default style's when it runs with a renderer (`-run=DreamDynamicWorldSetup -AllowCommandletRendering`,
without `-nullrhi`); `DreamSky.BakeSky [style path]` in the editor bakes any style's. A bake stands only for the air it
was made from: bake again after changing *Atmosphere* (until then the sky is the gradient there). It also keeps the
number of the table's layout it was baked in (*Baked Sky ▸ Layout*; which direction each texel stands for,
`DSA_SKY_LAYOUT` in `DreamAtmosphereShared.h`): a bake in any other layout than the one the sky is read with now, the
bakes from before there was a number (layout 0) among them, is not used either. There the sky is the gradient and the log
warns once, naming the bake: bake that style again. Raise the number whenever the table's coordinates change
(`DreamAtmosphere.Model.SkyTableLayout` fails until it is). The aerial
perspective is off there (it needs the GPU's tables). `r.DreamAtmosphere.ForceBakedSky 1` takes the baked sky on a
desktop GPU, to compare, for the dome and the sky cloud renderer's air alike (the light through the air to the clouds
is left out there too); `DreamSky.Atmosphere.BakedSky` checks that it lights the sky as the GPU's tables do.

## Comparing with the old sky

`r.DreamSky.PhysicalSky 0` draws and lights the sky from the style's curves alone,
`r.DreamSky.GradientBlendOverride <0..1>` sets the blend (below 0: the style's own), `r.DreamAtmosphere.AerialPerspective 0`
takes the air off the scene. What to look for, old against new: at noon a deeper blue zenith and a paler, brighter
horizon; at sunset a deep blue sky over an orange band along the horizon where the old was mauve all over; in twilight
an indigo sky over a red-orange band; the night, the overcast and the brightness of every hour the same (the style's);
in dust an ochre air; from a height, distant land bluer and paler with distance, meeting the sky at the horizon, and a
fog day's fog the weather's (height fog, the dome's haze and the clouds' copy of the fog all take the same colour and
density). With *Gradient Blend* at 1 the picture is the old one to the pixel (within a frame's noise).

## Aerial perspective

The air between the eye and the scene: every frame a froxel volume in front of the camera (32 ×
32 cells, 32 depth slices to 64 km, denser near the eye) holds the light the air scatters toward the eye from the sun and
the moon and what it lets through, from the same model and tables
(`Shaders/Private/DreamAtmosphereAerial.usf`); a full-screen pass lays it over the opaque scene by its depth, before the
depth of field. Distant land turns blue and pale and meets the sky at the horizon; at night only the moon's faint light
is in it. Past the volume a second, small one takes over: 4 far slices (*Aerial Far Slices*) out to *Sky Distance*,
evenly in ratio (about 124, 240, 465 and 900 km by default), each walked with the volume's steps, so land and sea hundreds
of kilometres off, seen from high up, take all the air in front of them and meet the sky at the horizon instead of a
darker rim; nearer than 64 km nothing changes. The sky is left alone (the far plane, and the dome beyond *Sky
Distance*, 900 km by default): the dome (1000 km off by default) carries the air already, so keep *Sky Distance* inside
it. The sky cloud renderer lays its own haze over its clouds by their depth. The world's own view extension draws it
(`FDreamAtmosphereViewExtension`, priority 10: extensions run highest first, so it comes before every pass the sky's
extension adds there, the clouds it lays over the scene from above the cloud base among them, which therefore never
take this air twice). No extension hook comes between the lighting and the translucency, where the engine's fog goes
(`PrePostProcessPass` takes the renderer's internal inputs, out of a plugin's reach), so near translucency takes the air
of what stands behind it: little, that near. The way to have it exact later: a material function for translucent
materials that reads the volume at the pixel's own depth, and the composite leaving those pixels to it. *Project Settings ▸ Dream Atmosphere ▸ Aerial Perspective*: on or off, how far, *Distance
Scale* (above 1 a game's few kilometres read as a landscape's tens), the sea level, the volume's cells and steps, the far
slices; `r.DreamAtmosphere.AerialPerspective 0` turns it off to compare, `r.DreamAtmosphere.AerialFar 0` only the far
slices. **The height fog is the weather's**: the air itself is the aerial perspective's, so a sky's base haze in the height fog would count it twice (the sky style hands its haze over
when it takes the atmosphere on). The lights it uses until the sky style drives them: *Lights* (the sun's and the full
moon's illuminance outside the air, in the scene's units; the clock's sun and moon give the directions, the moon's
phase dims it). **It follows the weather** (`FDreamAtmosphereWeather`, which a sky sets every frame): under a cloud
deck the air is lit by the deck, not the sun — the sun's and the moon's share dimmed by the style's *Overcast Light
Dimming* (and dust's *Dust Sun Dimming*), the rest given back as an even grey as bright as the clear sky's horizon
(darker under a storm, *Storm Darkening*), and the grade's weather (*Overcast Saturation*, *Overcast Exposure*, *Fog
Grey*, the dust's tint) over it as over the sky, so overcast hills turn grey and dim, not a fair day's blue. Fair
weather leaves the air exactly as it was; `r.DreamAtmosphere.AerialWeather 0` keeps it clear air whatever the weather,
to compare. `DreamAtmosphere.Gpu.AerialMatchesCpu` holds the volume and its far slices to the CPU's walk
along each cell's ray; `DreamSky.Atmosphere.AerialWeather` the weather the sky hands it.
