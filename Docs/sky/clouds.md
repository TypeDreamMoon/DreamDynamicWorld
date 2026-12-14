---
title: Sky clouds
description: The sky cloud renderer, its three looks, the cloud field and tones, funnel clouds and flat clouds.
---

Module `DreamSky`. The cumulus over every sky are drawn by the sky cloud renderer; small clouds placed by hand in a level
are [cloud volumes](cloud-volumes.md).

## The cloud renderer

The clouds are drawn by the plugin's own cloud renderer (`Source/DreamSky/Private/DreamSkyCloudRenderer.*`,
`Shaders/Private/DreamSkyCloudRender.usf`): per view, right after the base pass, a compute pass marches the field at
reduced resolution (`DreamSky.CloudRender.Downsample`, 2) with the shared cloud march (`DreamCloudMarch.ush`) —
skipping clear air by the cumulonimbus' distance bound over the layer, walking no longer than a billow near a
surface (by the distance alone for the toon surface and through cumulus until a fifth of the way is covered, however
much of the layer is left: stretched to the samples left, thin fringes fell between the steps in rows of dashes), each
ray's steps offset per pixel and frame —
a second pass blends the frames before, reprojected by the
clouds' depth and the wind's drift since (`DreamSky.CloudRender.History`, 0.9; less of it the further the world's clock
ran since, `1 / (1 + game seconds / 60)`: all of it in real time, less of it as the day runs faster, none across a
jump; in the world's cinematic mode, a Movie Render Queue render and while a sequence drives the clock (its time track:
six hours in twenty seconds) none at all: every frame is drawn on its own at full resolution with twice the samples
and no per-pixel jitter, `DreamSky.CloudRender.Cinematic`, 1), and the clouds are
laid over the sky pixels behind the scene,
under the sky's height fog as the engine fogs its own clouds; they take the dome's weather haze and lightning. Three
looks (`ADreamSky.CloudLook`, or the console's `DreamSky.CloudRender.Look`): **toon** (the surface, lit once by its
normal and its shadow toward the light and painted in the style's few tones), **realistic** (the density lit by
scattering: soft) and **painted** (the density painted in the style's lit, half and shade tones by the light through
it: hard-edged, opaque, with a silver lining near the sun, an anime background's clouds). The light reaches each
sample of the realistic look through the air as the atmosphere's transmittance table has it (DreamAtmosphere, the
same air the sky is made of) once it is built, an analytic air of the same coefficients before
(`DreamSky.CloudRender.Atmosphere 0` keeps to that). The air between the clouds is the dome's own sky
(`DSky_SkyBackdrop`: the physical sky through the style's grade, its gradient as far as `GradientBlend` says). The toon
and painted clouds' lit and shade colours come from the physical sky's light too: the sun's and the moon's light
outside the air through it to the clouds' base for the lit tone, the sky's ambient light (as the sky works out
`DDW_AmbientSky` / `Equator`) for the shade -- by default kept as bright as the style's `CloudLitColor` /
`CloudShadowColor` at every moment, their colour the light's (`bCloudMatchStyleBrightness`), so a low sun reddens the
clouds by itself -- their hue steered toward the style's own colours as far as `CloudLitToStyle` / `CloudShadeToStyle`
(`PaintedCloudLitToStyle` / `PaintedCloudShadeToStyle` for the painted look) say over the sun's elevation, their
brightness kept: none at noon; as the sun goes down the shade back to the style's blue-lavender (the complement of the
warm light) and some of the sunset's saturation off the lit side (more for the painted look), still warming with the
light; at night the style's moonlit grey-blue, whatever hue the night's light has -- then times the style's
`CloudLitScale` / `CloudShadeScale` curves (white; `PaintedCloudLitScale` / `PaintedCloudShadeScale`); `bCloudColorsAbsolute` goes back to the style's
curves as they are. The realistic and painted
looks take their settings from the style (`RealisticClouds`, `PaintedClouds`, and `CloudShadowReach`, how far their
shading toward the light reaches), the level's cloud overrides over them; on the actor, `CloudSunScattering` (2.5)
brightens the sun's and the moon's scattering in them (their multiple scattering loses light: at 1 a sunlit cumulus
comes out light grey) and `CloudShadowTracingDistance` (6 km) is how far each sample looks toward the sun. A map of
the optical depth toward the sun round the view shades them and casts their shadows on the ground (a light function
the sky puts on its sun, `M_DreamCloudShadow`): they take all of the sun off the ground under every look; the style's
`StylizedCloudShadow` lowers that between broken clouds under the toon and painted ones (say 0.55: a painted
background's cloud shadows lie light and warm), rising to all of it as the cover closes (an overcast casts no sun
shadows); the `GroundShadow` override sets it for any look. A panorama of them (`RT_DreamCloudPanorama`, 512 × 128 over the upper
hemisphere and a little under the horizon -- the clouds are seen from below -- some 0.7° a texel; half its rows every
fourth frame, the whole every eighth, at what a whole 256 × 128 one cost) is what the dome shows in the sky light
capture, so the sky light and reflections see them: a still pond reflects the cumulus, not blocks of them. Seen from above the layer's base the clouds
between the view and the ground are drawn over the scene too, just before the post processing: there they cover
whatever translucency stands in front of them (rain, particles, glass). It does not draw clouds in front of nearer
scenery seen from under the layer, nor the view flying into them (cloud volumes are for clouds close by). The dome
stands 1000 km out (`DomeRadius`), beyond any terrain. `DreamSky.CloudRender.Debug 1` shows where the clouds go into
the sky pixels, `2` the rays that found no cloud, `3` how each ray took the frames before (green its history, yellow
none this frame, red its history off screen, blue this frame alone), `4` the march's per-pixel jitter held still;
`DreamSky.CloudRender.GroundShadowReference <steps>`
works the ground shadow out by an even march per texel, a reference for the sun map's ground maps. The sun maps
(the optical depth toward the sun round the view, a near and a far cascade) are redrawn a slice a frame, the
cascades taking turns (`DreamSky.CloudRender.SunMapSlices`, 6: each redrawn whole every twelfth frame; 1 a whole
cascade a frame), and whole when the view moves a texel or the light turns a quarter of a degree (on the cascade's
turn), at once on a jump of the clock, and every frame in the cinematic mode. On the showcase's cloudy view at
1280×720 (rays at half resolution) the clouds take some 0.83 ms toon and 0.97 ms realistic (the march 0.68 and 0.82 of
it, a sun map slice 0.08), `ProfileGPU` on an RTX 4070 Ti SUPER.

### Multiple scattering in the realistic clouds

The light a cloud scatters many times inside is what makes it white: `RealisticClouds.MultipleScattering` says how the
realistic look takes it (the console's `DreamSky.CloudRender.MultipleScattering` 0..3 over the style, -1 the style's).

- **Octaves** (the look before the diffuse field): the single scattering again through less of the depth toward the
  sun, a few times, brightened by the actor's `CloudSunScattering`.
- **DualExponential**: a diffuse field of two tails over the depth toward the sun -- a short one bright on the faces
  (`ShortTail`, `ShortTailFalloff`) and a long one deep into the body (`LongTail`, `LongTailFalloff`) -- each dimmed,
  more slowly, by the clouds' envelope on the same way (`ShortTailOcclusion`, `LongTailOcclusion`: the crevices between
  towers darker) and built up by the local density (`BuildUp`: a thin wisp has none of it).
- **DiffuseField**: the light deposited along the way toward the sun, which a cloud of nearly no absorption keeps,
  turned isotropic after an optical depth or so and spread back by a diffusion kernel (`FieldStrength`, `FieldFade`);
  a source counts as far as its boundary toward the sun lets light in -- less in the lee of a taller tower
  (`LeeSlope`: the rise toward the sun, height over distance, that halves it) -- and by its height over the base
  (`BaseRecovery`: light escapes down through a base).
- **Combined** (the default): the two tails, with the diffuse field's boundary and base confidence -- the bodies of
  the clouds bright and translucent, their bases and the towers' shaded sides darker. Under the moon the diffuse field
  takes this path too (nothing is deposited on the way toward the moon).

All but Octaves take the light as it is, without `CloudSunScattering`: the field carries the brightness. They read
the same three taps toward the sun as the octaves (no more samples). `DreamSky.CloudRender.MultipleScattering` is for
comparing and debugging only; the style is what a project sets. Every setting below follows the style asset live: drag
a slider and the clouds change in the next frame, through the level's overrides too.

| Setting (`RealisticClouds.`) | Used by | Turning it up | Default | Range to try |
| --- | --- | --- | --- | --- |
| `MultipleScattering` | -- | the model (Combined, DualExponential, DiffuseField, Octaves) | Combined | -- |
| `ShortTail` | Combined, DualExponential | brighter, whiter sunlit faces and edges; too far and a cloud goes one flat white | 0.9 | 0.4 -- 1.5 |
| `ShortTailFalloff` | Combined, DualExponential | the surface glow a thinner skin: more contrast | 0.06 | 0.03 -- 0.15 |
| `LongTail` | Combined, DualExponential | brighter, more translucent bodies, backlit clouds lit through; too far and the shaded side loses its shape | 0.75 | 0.3 -- 1.5 |
| `LongTailFalloff` | Combined, DualExponential | big clouds darker in their middle and away from the sun | 0.004 | 0.002 -- 0.01 |
| `ShortTailOcclusion` | Combined, DualExponential | darker crevices, clouds shaded by their neighbours | 0.02 | 0.005 -- 0.05 |
| `LongTailOcclusion` | Combined, DualExponential | clouds deep in a cloud field darker inside | 0.01 | 0.003 -- 0.03 |
| `BuildUp` | Combined, DualExponential | thin wisps glow too (down: thin edges and fragments greyer) | 0.6 | 0.3 -- 1.2 |
| `LeeSlope` | Combined, DiffuseField | the glow reaches round into towers shaded by taller ones (down: sharper, darker shaded sides) | 0.5 | 0.2 -- 1.0 |
| `BaseRecovery` | Combined, DiffuseField | darker, heavier bases, more volume (down: bright bases, flatter) | 0.4 | 0.15 -- 0.6 |
| `MultiScatterEccentricity` | all | the inner glow brighter toward the sun (backlit clouds shine through), dimmer with the sun behind | 0.5 | 0.2 -- 0.8 |
| `FieldStrength` | DiffuseField | brighter, whiter clouds | 0.8 | 0.5 -- 2.0 |
| `FieldFade` | DiffuseField | darker cores | 0.055 | 0.02 -- 0.1 |
| `MultiScatter`, `MultiScatterOcclusion` | Octaves | brighter shade; the light reaching less deep | 0.85, 0.5 | -- |

With the sun behind the camera, Combined can give cloud faces less contrast than Octaves. Try the relief comparison
below to see how much light reaches the gaps between billows.

The two tails follow CCHorizon's double exponential diffuse field; the diffuse field follows the derivation in HanPi
Volume Cloud by AshenOneArt (https://github.com/AshenOneArt/HPVolumeCloud, `Docs/PhiFwd_FromRTE.md`). No code was
taken from either.

### Light and motion in realistic clouds

On the sky style, two settings under `RealisticClouds` range from 0 to 1. For a quick comparison, hold the camera and
world clock still and change one setting at a time.

- **`DiffuseRelief`** (0.85) darkens sheltered gaps between billows. Exposed faces catch sky light and a little light
  reflected by nearby sunlit cloud. Look up under a storm to see the folds in the low cloud base and the shade they
  cast on the mist just below. This changes the lighting without changing cloud density.
- **`BillowMotion`** (0.75) carries upper billows farther along the wind than the base. As the clock runs, they roll
  and lift. With `CloudDetail` enabled, the wind also draws nearby edges out into fine wisps. This detail fades
  between 3 and 15 km. At 0 the original erosion pattern remains and the whole cloud can still drift.

`DreamSky.CloudRender.Relief` and `DreamSky.CloudRender.Motion` override these values for previews. Try 0 and 1
for each. Use `-1` to follow the style again. These settings apply to the realistic sky clouds. For a single cloud
you can place and carve, see [cloud volumes](cloud-volumes.md).

### Inspect a cloud

Use the main perspective view and wait for the visible cloud layer to finish switching to **Realistic**. A layer override can
take precedence over `DreamSky.CloudRender.Look 1`. The inspection stays out of scene captures, reflections
and the lighting panorama.

Try this at a backlit edge. The left half shows the inspection and the right half keeps the full rendering.

```text
DreamSky.CloudRender.Look 1
DreamSky.CloudRender.Compare 0.5
DreamSky.CloudRender.Inspect 4
```

| `DreamSky.CloudRender.Inspect` | Left side |
| --- | --- |
| 1 | Direct light with single scattering |
| 2 | Visibility of the sun. Brighter areas let more direct light through |
| 3 | Density along the remaining ray, from blue through cyan to orange as density rises |
| 4 | Normal shading with `DiffuseRelief` disabled. Both sides keep the same motion |

Modes 1–3 show the clouds before the rain curtain and weather haze. In mode 3, `DreamSky.CloudRender.Section 2`
cuts away the first 2 km along each view ray. Adjust the distance from 0 to 250 km to look inside the cloud.
`DreamSky.CloudRender.Compare` sets the fraction of each view used for inspection, from 0 to 1.

`DreamSky.CloudRender.Inspect 0` closes the comparison. To reset all the preview controls above, run these lines.

```text
DreamSky.CloudRender.Inspect 0
DreamSky.CloudRender.Compare 0.5
DreamSky.CloudRender.Section 0
DreamSky.CloudRender.Relief -1
DreamSky.CloudRender.Motion -1
DreamSky.CloudRender.Look -1
```

### Showers and the region's cover

Whether clouds close into a deck goes by the cover over the region round them as well as their own: the weather map
holds, in its fourth channel, the cover averaged over the point and a ring of eight points some 8 km off, but no less
than the third highest of the ring (`DWX_RegionalCover`; `UDreamWeatherSubsystem::SampleRegionalCover` on the CPU),
and the clouds close by no more than a little over it (`DWX_DeckCover`). A shower drifting through a clear sky -- a
weather zone of high cover up to some 6 km across, the ring all round it clear -- stands as a cluster of towering
cumulus, not a slab with flat walls; an overcast over the whole region closes as before, and so does the edge of a wide
zone, where half the ring stands in the zone: it closes into the zone's deck rather than rising into a ring of towers
round it.

`CloudShowerTowers` (1, on by default; 0 to 1) makes such a shower a cluster of towers of their own heights: its formation changes a
third as fast with height, so each cell stands whole from its base to its top, and its tops go from about half to a
little over the full height of its type by how strong its cell is. At 0 the cells merge up the cluster into one round
heap the shape of the shower's patch. It reaches only where the cover stands well over the region's (some 0.2 and more);
even weather, sheets, decks and storms are the same whatever it is. `DreamSky.ShowerTowers` forces it.

### Where the clouds' edges stray to

Each point of the clouds reads the weather map a little off from where it stands, wandering slowly across the sky and with
height, so the edge of a weather zone or a painting comes out ragged in the clouds instead of along the shape drawn.
`CloudEdgeWander` (km, 1) is how far at most, each way. The wandering changes more slowly than the place it is added to,
however far it goes and whatever `CloudScale` is, so an edge does not fold into hooks and rings. At 0 the edge stands
exactly where it is drawn, which shows as straight walls; **this is not how the clouds looked before this setting**, and no
value brings that back. From about 1.5 up an edge may push out a horn, and the larger the value, the further a shower's
cloud may stand off its rain.

Heaps painted before this setting come out **smaller** now: over 400 heaps, each one dab of a 1.2 km brush at a strength
of 0.8, the clouds cover 39% less in all, 45% less painted *Convective*. Paint them again with a larger radius or more
strokes where they should cover more.

### The steep edge of a sheet

From a clear sky into a closed sheet the cover passes through every cloud type between, the towering cumulus among them.
Where a pale sheet closes within a couple of kilometres -- the edge of a painted bank -- they stood round it as a wall
some twice as high as the sheet. `CloudSheetEdge` (1; 0 to 1) keeps the clouds there as low as the sheet; at 0 the wall
stands. It looks for a steep change of the cover and, 1.5 km further in, a sheet that is closed as the deck closes, by
the region's cover too, so a shower and a small heap keep their towers. A sheet under a storm's darkness keeps its
towers as well, and a wide, gentle edge stays as it is: the clouds round the edge of a large pale weather zone stand
somewhat higher than the ones in its middle.

## The cloud field

The field (`Shaders/Private/DreamSkyCloudShape.ush`, from the 3D noise `T_DreamCloudNoise` that Setup generates) is
built the way UDS's volumetric clouds are. The weather map's cover picks the cloud type at each point: small
fair-weather cumulus, towering cumulus, stratocumulus, an overcast deck. A low-frequency formation of Worley cells,
cut at a threshold that falls as the cover rises, says where cloud may stand — whole clouds of every size, crowded in
places and sparse in others — and the type's vertical profile tapers it with height: small cumulus keep to the
lowest few hundred metres above the base (`CloudLayerHeight`, 0.6 km), towering cumulus climb the 4 km layer
narrowing and leaning downwind, an overcast fills it, its base lifted here and there; a breaking overcast cracks
along ragged, wandering lines. Billows erode it (`CloudErosion`; erosion only, it never adds cloud) — Worley swellings
gathered into clumps of every size, not equal balls — most on small clouds, hardly on an overcast's underside, and a
finer octave frays the edges near the view (`CloudDetail`). The clouds grow and fall apart as they drift
(`CloudFormationSpeed`: at 1 a cloud builds and dissolves over some 20 game minutes, 0 holds every shape), following
the world clock, so a given moment always shows the same clouds. Fair-weather cumulus follow the hour
(`CloudDiurnal`): fewer and flat in the morning, building into the tall cumulus of the mid-afternoon, sinking and
fraying toward evening -- by the sun, not the clock: as it sinks under `CloudEveningFrom` (20 degrees) in the afternoon
they thin toward `CloudEveningGrowth` (0.45 of the day's growth) by sunset, fewer and flatter, the sky round a low sun
left open, a winter's early sunset as well as a summer's late one. Pressed down as the sun sinks they are pieced
together from slices of the formation that do not line up, their tops off their bases, and fray more than the day's;
`CloudEveningCoherence` (1, on by default; 0 to 1) stands each whole from its base to its top instead (its formation changing a third
as fast with height) and wears it no more than the day's. It does nothing in the morning, at midday or with the sun
over `CloudEveningFrom`, fades in from noon to 14:00 and out from 20:00 to midnight; `DreamSky.EveningCoherence`
forces it. Under storm darkness the strongest cells climb out of the deck into cumulonimbus, up to 10 km, and
spread into anvils there. Each lives `StormCellLife` game minutes (60; 0 keeps them fully grown), each at its own
point of it: a narrow domed tower climbs out of the deck, flattens as it nears the tropopause and spreads its anvil
downwind, holds, then its column erodes away under the anvil, which thins and goes, and another grows in its place
(`DreamSky.StormCellStage 0..1` holds every one at a point of its life, to look at it). `CloudTowerBillow` (1, on by default; 0 to 1) heaps
a tower's side in turrets that change as it climbs, its tiers a third as deep; at 0 it bulges in a few deep tiers with
ribs running up its whole height, a smooth vase from afar. Only the storms' towers change; `DreamSky.TowerBillow` forces it. `CloudDeckRelief` (1, on by default; 0 to 1) heaves a
stratocumulus deck's top in swells some 7 km across, its cells taller and the top some 300 m higher over them, the top between
them where it was (only raised, never lowered, so an overcast seen from below is no paler); at 0 its cells are all one size, a snowfield from above. Its base, rain decks and storms stay as
they are; `DreamSky.DeckRelief` forces it. The storm's base hangs low in
broken rolls with ragged scud beneath; rain hangs
under a distant storm in grey curtains. The air between veils far clouds in
the sky's own colour behind them, thicker low down (`CloudVisibility`, `CloudHazeHeight`): a tower's base sinks into
the horizon while its top stays clear. Above it all lie thin cirrus streaks along the wind (`CloudHighCover`,
`CloudHighAltitude`). The toon clouds take the colour of the sky around them (`CloudSkyTint`: warm low in a sunset,
deep blue overhead) and catch the sun's glow beside it. The sun's halo spreads along the horizon while the sun is
low. When the sky light captures the dome it sees no stars and only `SunDiskInSkyLight` of the sun disk, so the
captured light has no hot spot.

## Cloud tones

The toon and painted looks' tones are the style's to set, none fixed in the shaders. The toon look
(`ToonClouds`): the steps from the shade through the half tone to the lit tone by the light on a billow -- `Bands`, as
many as wanted, each where it changes, how softly and to which tone, or a free `ToneCurve` in their place -- the half
tone (`HalfToneMix`, `HalfToneTint`), an underside's own steps and deepest shade (`UndersideBands`,
`UndersideDeepTint`), how the light on a billow is reckoned (`KeyFacing`, `KeyUp`, `KeyHeight`, `KeyHeightPivot`,
`KeyLow`, `KeyRange`), the silver lining (`RimPower`, `RimStrength`, `RimFocus`) and how dark a storm leaves the lit side; its `Advanced` group has the rest -- how deep a cloud toward the light casts
its shade, the shade's own light (base, facing up, thin, high), the low sun's colour, an underside's glow, a deck's
sunlit top, where the silver lining comes on, how much of a storm's darkening the tops keep, how far clouds sink into
the sky's colour, and the size and tearing of the cracks in a thinning deck.
The painted look (`PaintedClouds`) adds its half tone, the light's falloff into a cloud, its rim, its shade at the base
and the least a base keeps, and in its advanced settings the low sun's colour, the sky's in the shade, the key at a
cloud's base, a deck's soft gradient, a storm's darkening and the base floor's reach, and `DeckTopRelief` (1): a deck's
top seen from above takes the light by the slope of its swells toward it, from the shade up to the lit tone (at 0 it
is one flat half tone, as it was); a sky modifier's *Painted
Clouds* blends to another set of all of these, as *Toon Clouds* does for the toon look. The defaults are the looks as they were. A sky modifier's *Toon Clouds* brings another set
of toon tones and blends to it as it fades in (the ramps sampled and mixed). The level's style overrides go over all of
it as over the rest of the style. The renderer takes them with its own parameters; no shared parameter, no texture.

## Clouds clearing round the sun and the moon

With the sun low the clouds round it thin out, its disk and the glow
about it showing through, and the moon's likewise: each ray's cloud is eaten back from its edges and its volume
thinned as near the light as `CloudClearing.Radius` (14 degrees) and `Exponent` (2, a soft bell) say, so the clouds
shrink and fade toward the light rather than a hole opening -- for the toon, realistic and painted clouds, the high
cloud and the flat clouds alike (the light's own shading and the shadows are left as they are). How strongly is a
curve over the light's elevation, `SunStrength` and `MoonStrength` (by default plain with the light low, almost none
overhead); a sky modifier's *Cloud Clearing* turns all four toward its own. `DreamSky.CloudClearing <scale>` scales it
whatever the style says (0 to compare; -1 = the style's).

## Funnel clouds

A tornado's funnel hangs from the cloud base, drawn by the sky cloud renderer into the clouds' own
shape (`DSky_Funnels`), so the toon, realistic and painted looks each draw it their way. Round it the cloud base
itself sinks (`DSky_FunnelSink`: the clouds' shape read that much higher) -- the **wall cloud**, some three funnel
radii across, a quarter of the way to the ground, its sides sloping gently and torn a little at their edge, and the
storm's **rain-free base**, four times as wide, a little -- so the wall cloud is the base's own underside, rising into
it with no top of its own; both are darkened smoothly by where they are (the wall cloud the more the lower it hangs,
as dark as the base round it where it meets it), from the underside well up into the cloud. The **funnel** grows out
of the wall cloud, narrowing toward the ground as far down as the tornado's strength takes it (0.5 half way, 1 on the
ground), with its own profile (from its size: a wide cone tapering all the way, or a rope widening only near the base),
three lobes twisting with height and turning with it, broad streaks up its wall, leaning with the wind aloft and
wavering a little; at its top it flares out and thins softly into the base, as dark as the wall cloud there. Once it
touches down a low tumbling ring of **dust** stands at its foot. As it dies it **ropes out**, not drawn back up into
the cloud: by its `Decay` (0..1) the funnel stays down to the ground and thins to a rope, a fifth as wide at the base
and nearly as narrow all the way down, swaying in a longer curve and leaning up to three times as far with the wind
aloft, while its wall cloud, the darkened base and the dust fade; at some 0.8 a gap opens low on the rope and widens,
and what is left thins out and goes (`DSky_FunnelRope`, `DSky_FunnelBreak`). The funnel and its dust are dark: grey to dark grey
under the storm's shade, the foot darkest, the side toward the light only a little lighter -- the realistic look
lights them by the sky as a cloud's base is, the painted look in its shade tone, the toon in its undersides' deep
shade -- and not veiled as far clouds (the rain still hides one far off). Whatever makes a
whirlwind registers it with the world clock, `UDreamWorldSubsystem::SetVortex` (an `FDreamWorldVortex`: where it stands
on the ground, the funnel's radius at the base, its strength, spin, wall speed, lean, when it formed and how far it has
roped out; `bFunnel` false for a dust devil, which has none), updates it every frame and removes it (`RemoveVortex`);
the four nearest the view are drawn (`DreamSkyFunnels.h` packs them into `DDW_Funnel0..3`, `DDW_FunnelShape0..3` and
`DDW_FunnelDecay`). `ADreamWindVortex` ropes a tornado out over the last quarter of its life, as its strength falls
(`FDreamVortexPlan::DecayAt`; placed by hand, its `Decay`), and registers its wall's speed whole (the funnel's turn is
reckoned from it, so a speed falling with the strength turned it backwards). How far a funnel has turned is
reckoned from when it formed, in real seconds at the clock's rate, so a jump in time, a loaded snapshot or a second
picture of the same moment shows it the same. The march reaches down below the base only as deep as a funnel's shapes
stand there: to its root within three radii of the axis (the funnel and its dust), a quarter of the way down within
six (the wall cloud), just under the base out to its widest reach (the base lowered round it) -- reaching down to the
root all the way out, a view within a couple of kilometres walked every ray fine from the ground up. It steps finely
near the column and through its flared top. A funnel on screen costs the march some 0.85 ms realistic and 0.73 ms toon
touching down a kilometre off, 0.62 and 0.52 ms two kilometres off (the showcase's overcast view, 1280×720, against
no funnel). The realistic and painted looks give the column its own extinction (some
six optical depths across, however narrow), and the history weighs less on the column (it turns and moves within
seconds), not on the base round it. `DreamWorld.Vortex Id X Y Z Radius Strength [Spin] [LeanX]
[LeanY] [Speed] [Decay]` registers one by hand (Id 0 a new one), `DreamWorld.Vortex.Remove Id` removes it;
`Tools/Showcase/tour_funnel.dws` (`-Parts funnel`) shows one forming, touching down, moving off, roping out and
breaking. Only the cloud renderer draws them (not the dome alone).

### Known limitations of the funnels

Realistic, seen from a few kilometres, the wall cloud and the funnel's top are a
dark wedge hanging under the base line: its top is where the lighter base in front hides it, not an outline of its
own. Realistic, close by, the far lit cloud base just behind a funnel's top can show a few fine vertical streaks (the
rays through the top's fine steps have fewer samples left for the cloud beyond). Toon, the wall cloud is a paler
lowered cloud body (the toon surface lit from the side), not much darker than the base. Painted, close by, the
funnel's flared top still shows a faint cap edge.

## Platforms

The renderer needs Shader Model 5 (the desktop renderer, deferred or forward). Under the mobile renderer, and in the
editor's mobile preview, the sky is drawn without its cumulus — the sky itself, the high cloud and the rain shafts as
ever — and the log and the editor say so once. `DreamSky.CloudRender.Enable 0` leaves them out the same way: set it in
a device profile to have no clouds on a platform.

## Flat clouds

Where the renderer does not draw, the dome draws flat clouds instead (`DreamSky.Clouds.Flat`, -1): a
cheap sheet at the cloud base from the weather map's cover and darkness -- a few clouds, then many, then an overcast,
dark under a storm, a storm zone showing from afar -- shaped by three octaves of the cloud noise drifting with the
wind, lit through at the thin edges and shaded in the middles in the style's cloud colours, the side toward the sun
brighter, veiled by the air far off; and the sun takes a light function (`M_DreamFlatCloudShadow`) that casts the same
sheet on the ground. Nothing is marched: a few texture reads a sky pixel. `DreamSky.Clouds.Flat 1` draws them instead
of the renderer (for a low quality setting or a device profile), `0` never (no clouds where the renderer does not
draw, as before). The style's `FlatClouds` sets their `Opacity`, `Tones` (0 smooth; 2 to 4 flat tones, as the toon
look's), `Scale` and `ShadowStrength`, or turns them off; `ADreamSky::DrawsFlatClouds` says whether they are drawn.

Off the weather map there is no map to read: the clouds out there take the region's weather, the global weather with
the clouds' thresholds and none of the zones or painted clouds (`DDW_WeatherFar`, written by the weather while it runs),
so a storm or a shower over the view does not ring the map's edge with thick cloud. The renderer's clouds, the dome's
rain curtains and the flat clouds and their shadow all read it; while the weather is not running, the view's own. It
costs nothing measurable (the dome with the flat clouds at 1080p: 0.120 ms under the storm against 0.123–0.125 ms
before, 0.144 ms against 0.145 ms at a summer noon; measured).

## Levels saved with the older clouds

The sky cloud renderer now draws every sky's clouds: the dome's own toon
clouds and the engine's volumetric cloud layer are gone, and with them `ADreamSky.Clouds`, `DreamSky.Clouds`,
`VolumetricCloudMaterial`, `DreamSky.CloudMaterial`, `VolumetricLayerThickness`, `VolumetricTracingDistance`,
`VolumetricSampleCountScale`, `VolumetricBaseSkyOcclusion`, `VolumetricShadowResolution`, `VolumetricShadowSamples`,
`bVolumetricHalfResTracing`, the `VolumetricClouds` and `CloudsBelow` components, `M_DreamVolumetricCloud`,
`M_DreamVolumetricCloud_Painted` and `M_DreamSkyBelow`. A level saved before is read once as it loads, and the log says
so: toon clouds become the toon look; volumetric clouds the realistic or the painted look, after the material they had.
A material of the level's own becomes the look its name suggests (painted if "Paint" is in it), with a warning that its
values were not carried over: set them in the style's `RealisticClouds` or `PaintedClouds` (or the level's cloud
overrides). The painted material's `EngineLight` (how much of the engine's own lighting showed under its tones) has no
counterpart: the renderer lights the painted clouds by its own march alone. `VolumetricSunScattering` and
`VolumetricShadowTracingDistance` are now `CloudSunScattering` and `CloudShadowTracingDistance`, and a saved value is
read into them; the materials' `ShadowReach` is the style's `CloudShadowReach` (60 km). The sun override
`CloudShadowStrength` and the style's `CloudShadowExposureLift` went with the engine's clouds: a level that adds an
engine cloud layer of its own sets its shadow on the sun light itself. Save the level once to keep it in the new form. Console lines or device profiles that set `DreamSky.Clouds` or `DreamSky.CloudMaterial` do nothing
any more.
