---
title: Light and optics
description: Light shafts, lens flare, rain and frost on the lens, heat haze, rainbows and halos.
---

## Light shafts

Under broken clouds the sky cloud renderer draws the sunlight the air below them scatters toward the
view where their shadow lets it through: shafts falling through the gaps, seen whether the sun is in view or behind
it. Each ray of the view is marched through the air under the clouds' base, reading at every step the clouds' own
shadow on the ground (the texture the sun's light function reads) up the sun's direction, so the shafts stand where
the shadows on the ground are. The style's `LightShafts` sets how bright they are drawn (`Intensity`), the haze they
show in (`Density` per km at the ground, `ScaleHeight`, how much it scatters toward the sun, `Anisotropy`), how far
along the view (`Distance`) and how much the weather's haze thickens it (`WeatherHaze`); they come in as the cover
breaks (`CoverStart` to `CoverFull`: a clear sky casts none) and go with the sun under the horizon. A sky modifier's
*Light Shafts* scales them. The march takes the same samples every frame (`DreamSky.LightShafts.Samples`, 24),
nothing builds up over frames: a cinematic frame or a cut shows them as they are. `DreamSky.LightShafts` multiplies
them (0 leaves them out); `DreamSky.LightShafts.Debug 1` shows in grey how much of the sun the air along each ray
gets. They cost 0.04 ms (measured at 1080p, `Tools/Showcase/Measure-ShowcaseGpu.ps1`), nothing under a clear sky or with the sun down.

The shafts that pass overhead meet again in the sky opposite the sun -- the anticrepuscular rays, closing on the
point straight away from it as the shafts toward the sun open from the sun. The march is the same either way (the
perspective draws them together); what shows them is the haze's light sent back: on top of the forward scattering
(`Anisotropy`) the style's `LightShafts.Backscatter` adds a lobe sent back away from the sun, `BackAnisotropy`
(0.5) how tightly: at 0.3 the shafts opposite the sun come out some seven times as bright as forward scattering alone
gives and those toward it as they were (`FDreamSkyLightShafts::Phase`). It is 0 by default -- off: even so they showed
too faintly to read in the showcase's best evening view (broken cloud in the west, the shafts overhead), and in life
they are a rare sight; a project that wants them sets it (it costs nothing more, the march is the same).

## Lens flare

With the sun in view the sky draws its lens flare over the scene after the depth of field, in one of
the style's `LensFlare.Preset`s: *Natural* (a soft glow, a faint ring and ghosts of a few colours along the line from
the sun through the middle of the view), *Anamorphic* (a long blue streak across the sun) or *Stylized* (flat hexagons
and a crisp ring, for the toon and painted looks); *None*, the default, draws none -- a lens flare is the project's
choice to turn on. It is as bright as the sun shows on screen over
`LensFlare.Threshold` (1 = white), times `Intensity`, in the sun's own colour times `Tint`: the brightness is measured
from the frame itself over the sun's disk, so clouds drifting over the sun, a wall in front of it or an eclipse weaken
it or take it away, and it fades as the sun leaves the view (or, with the lens leak on, hands over to it). Each ghost
sits at its own share of the way along that line and fades toward the rim of the picture, where the aperture cuts it;
the glass parts its colours a little, red a touch further out and larger than blue, and the halo's the same way
(`Dispersion`, 0.5; 0 none). `Ghosts` and `Halo` scale the preset's own, `HaloRadius` the halo's size. Nothing builds
up over frames. Near the horizon the flare, the glare and the leak stand on the disk where the dome draws it, lifted
and squashed by the air's refraction (`HorizonRefraction`), and the flare measures the sun over it as drawn. A sky modifier's *Lens
Flare* scales it; `DreamSky.LensFlare` multiplies it (0 = none) and `DreamSky.LensFlare.Preset` forces a preset. It
costs 0.04 ms (the natural preset, measured at 1080p), whatever draws the clouds.

## Light leaking into the lens

With the style's `LensLeak.bEnabled` (off by default: a lens effect is the project's choice) the sun's light reaches
the lens from outside the view too, as it does a real one: the side toward the sun washed pale and flat (the veil), the
flare's ghosts still in the picture along the line from where the sun stands past the edge through the middle of the
view, held there however far out it goes, and a faint arc of light curving in along the edge toward it. It follows the
angle between the sun and the view, not the picture: it comes in from `HandoverDegrees` (2) inside the view's edge,
where the lens flare hands its ghosts over to it -- the flare fades as the leak takes them, so the sun walks out of the
view without a jump -- and fades out to `FieldDegrees` (35) past the edge, the lens hood's cut-off. Off screen there is
no sun in the picture to measure, so it is as bright as the dome draws the sun's disk and its halo, over the lens flare's
`Threshold`, in the flare's `Tint`: through the clouds' transmittance toward the sun where the lens stands (the same
texture the clouds' shadow on the ground reads; the dome's flat clouds and the high cloud as the dome dims the disk
for them), and through what stands round the lens -- five traces from the view toward the sun, over `ShadeDistance`
(500 m), so stepping into a building's shadow or indoors takes it away over `ShadeSeconds` (0.15 s).
`UDreamSkySubsystem::GetLensSunReach` gives that share. `Intensity` (2) sets how bright the veil and the arc are, `Veil`, `Ghosts` and `Arc` scale each
part; the ghosts are the lens flare's own (none with its preset *None*), drawn as bright as the flare draws them.
`DreamSky.LensLeak <intensity>` draws it whatever the style says (-1 = the style's); `DreamSky.LensFlare.Debug 1`
shows, bottom left, the sun as measured on screen (red, the upper bar) against what the leak expects (green). The showcase's lens tour
While it shows, the glass parts the picture's colours a little toward its rim, red out and blue in, more on
the sun's side (`Fringe`, 0.2, faint: 1 is some 4 pixels at 1080p in the corner; `DreamSky.LensLeak.Fringe` over
it), in a pass drawn only while the leak shows at the view's angle.
(`Tools/Showcase/tour_lens.dws`, the part `lens` of `Invoke-ShowcaseTour.ps1`) walks the sun out of the view. The
leak and the dirt are drawn in the lens flare's own pass: the pass costs 0.07 ms with the sun just out of the view
and the dirt lit (measured at 1080p).

## Dirt on the lens

With the style's `LensDirt.bEnabled` (off by default) the dust and smudges on the lens light up in the sun striking it
at a slant, in the same pass: as bright as the sun over the flare's `Threshold` -- measured on screen while it is in
view, as the leak takes it past the edge -- brightest with the sun near the view's edge, `AheadShare` (0.3) of that
with it straight ahead, and gone `FieldDegrees` (45) past the edge; brighter on the side toward the sun. While the lens
is wet (`UDreamSkySubsystem::GetScreenWetness`, up to `WetFull`) the smudges give way to water marks, the rings dried
drops leave. They are drawn procedurally at `Scale`, in `Tint` over the light's colour, unless the style gives a
`Texture` (and a `WetTexture`), stretched over the view. `DreamSky.LensDirt <intensity>` draws it whatever the style
says (-1 = the style's).

## Glare from bright points

With the style's `LensGlare.bEnabled` (off by default) every bright point in the picture glares as a lens draws it:
star spikes, as the aperture's blades diffract it -- as many spikes as `Blades` (6) when they are even, twice as many
when odd -- turned `Rotation` (15) degrees from upright, `StarLength` (0.05 of the view's height) long; and a long
horizontal streak in `StreakTint`, as an anamorphic lens draws it (`Streak`, 0.3; `StreakLength`, 0.15 of the
view's width). Street lamps, headlights and lit windows at night take them, and the sun's glints by day. What glares
is the picture's own brightness over `Threshold` (4, where 1 is white on screen), soft over its `Knee` and held to
`MaxBrightness` (20, so a near lamp does not flood the picture), so nothing is placed by hand and nothing builds up over frames. It is drawn at a quarter of the
picture's resolution: the bright points are gathered there, and each spike or streak is drawn out from them in a
few passes whose taps lie further apart each time (1, 4, 16, 64 texels), so a long one costs little more than a short
one. The sun takes its own instead, drawn round its disk in the lens flare's pass at full resolution and as bright as
the flare measures it (or, past the view's edge, as the lens leak takes it): crisp spikes (`SunStar`, `SunStarLength`,
0.35 of the view's height) and fine rays of uneven brightness all round, from a ring of random values about it
(`SunRays`, 0.5); its disk is left out of the glare. `DreamSky.LensGlare <intensity>` draws it whatever the style
says (-1 = the style's). The lens tour shoots it by night and with the sun in view. It costs 0.08 ms with the
showcase's street lamps at night (measured at 1080p).

## Light pillars

On a freezing night with ice in the air near the ground -- a freezing fog, snow falling in the cold, or the diamond
dust of a clear night far below freezing, as the sun pillar's ice is told (`SunPillar`'s `ColdFrom`/`ColdFull` and
`DiamondDustFrom`/`DiamondDustFull`; its high cloud is too far up for a street lamp's) -- every bright light stands in a
column of its own light straight up, and a shorter one down: the flat crystals drifting level in the air reflect it.
Street lamps, lit windows and headlights take them, nothing placed by hand: they are drawn from the picture's bright
points as the lens glare gathers them (over its `Threshold`) in the same pass, whether or not the lens glare itself is
on, `Length` (0.18 of the view's height) up and `DownShare` (0.35) of that down, spread `Width` (0.01 of the view's
height) either side of the light -- the plates' tilts draw a pillar wider than the lamp -- in the light's own colour times
`Tint`.
It is the air's own light, so the style's `LightPillars` is on by default; it shows only in the ice, as strongly as
there is of it (`Intensity` in the thickest), and only in the dark: from the sun's setting (`DarkFrom`, 0 degrees) to
full once it is `DarkBelow` (-6) -- by day the sky outshines a lamp's pillar. The showcase's street lamps along the
set's near side stand in them on a freezing night (the lens tour's `LENS_Pillars_FreezingFog`). The sun's and the moon's own pillar is the sky's (*Sun pillar*), and
their disks are left out of these. `DreamSky.LightPillars <intensity>` draws them whatever the style says (-1 = the
style's); `DreamSky.LightPillars.Ice <0..1>` holds the ice whatever the weather says. They cost 0.04 ms over the
street lamps in a freezing fog (measured at 1080p), in the glare's passes.

## Mist on the lens

With the style's `LensFog.bEnabled` (off by default) a lens carried from the cold into warm air mists over: out of
the frost into a heated room, the whole picture goes milky and soft at once, then clears from the rim inward, along an
uneven front, as the lens warms. The lens has a temperature of its own, `UDreamSkySubsystem::GetLensTemperature`, that
follows the air round it over `WarmSeconds` (20); the mist forms over `FormSeconds` (1.5) when the air is warmer than
the lens by `FogsAbove` (4 C), full by `FullAbove` (14 C), and goes as the difference does -- so a minute or so after
stepping in from a hard frost. The air round the lens is the weather's at the view (a temperature volume's warmth in it)
and, as far as the view probe finds the view indoors, at least the room's `IndoorTemperature` (20 C). A warm lens
going out into the cold does not mist (the frost on the lens is its own). How misted it is,
`UDreamSkySubsystem::GetLensFog`, is kept whether or not it is drawn; a cinematic frame or a jump of the clock shows
the lens settled and clear. It is drawn over the finished picture after the drops and the frost, in its own pass: `Blur`
sets how far it blurs, `Whiten` how far it turns the picture toward the light round each point, in `Tint`; `Intensity`
how thick. `DreamSky.LensFog <intensity>` draws it whatever the style says (-1 = the style's) and
`DreamSky.LensFog.Amount <0..1>` holds the mist whatever the lens's temperature says. It costs 0.05 ms held at 0.8
(measured at 1080p), nothing while the lens is clear.

## Splashes on the lens

A game throws things at the lens through `UDreamLensSplashSubsystem` (*Get Dream Lens Splash* in Blueprints): mud
from a car's wheels, water from a wave or a foot in a puddle, a snowball. `Splash` lands a few splats of a kind
(*Water*, *Mud*, *Snow*) scattered round a point on the view (0..1 across and down), the first the biggest, the rest
smaller further out (`Size`, `Count`, `Spread`, `Amount`); `SplashFrom` throws them from a place in the world, as hard
as it is near the view (none past `Reach`), landing where it stands on the view (nothing from behind); `ClearLens`
wipes them over some seconds, as a wiper or a sleeve. At most 32 are on the lens at once; a new splash pushes out the
oldest. The style's `LensSplash` sets how each looks and lasts, each splat a little more or less: water bends the
picture behind it like a small lens and runs down as it dries over `WaterSeconds` (5); mud covers it, thick in the
middle and broken toward a ragged rim, lit by the light round it (`MudTint`, `MudOpacity`), and stays `MudSeconds`
(45); snow whitens and blurs it in clumps (`SnowTint`), stays `SnowSeconds` (20) in the cold and melts into water over
`SnowMeltSeconds` (3) above `MeltsAbove` (0.5 C). A lens wet with rain washes mud and snow off `RainWashes` (4) times
faster. They are events, not weather: a cinematic frame or a jump of the clock leaves them. Drawn over the finished
picture after the mist, in a pass of their own while any shows. `DreamSky.Splash water|mud|snow [x] [y] [size]
[count]` throws some, `DreamSky.Splash.Clear [seconds]` wipes them, and `DreamSky.LensSplash 0` stops new ones being
taken. Sixteen splats cost 0.05 ms (measured at 1080p), nothing while the lens is clean.

## Rain on the lens

With the style's `ScreenDroplets.bEnabled` (off by default: a lens effect is the project's
choice) rain drops gather on the camera's lens over the finished picture, after the upscale: beads in two sizes, each
bending the picture behind it like a small lens, living a while and drying off, and drops running down once the screen
is wet through. The lens gets wet while the view is out in the rain (not the snow) facing into it -- looking up catches
more than looking down, wind more still -- and dries off under a roof, indoors (the view probe) or once the rain stops,
over `WetSeconds` and `DrySeconds`; a cinematic frame or a jump of the clock shows it as it would be by then. How wet it
is, `UDreamSkySubsystem::GetScreenWetness`, is kept whether or not the drops are drawn, for a game's own use. The style
sets how many (`Intensity`), how big (`DropSize`) and how far they bend the picture (`Refraction`);
`DreamSky.ScreenDroplets <intensity>` draws them whatever the style says (-1 = the style's). They cost 0.05 ms
(measured at 1080p) while the lens is wet, nothing while it is dry.

## Frost on the lens

With the style's `ScreenFrost.bEnabled` (off by default, as the drops) frost grows on the lens
in the same pass: in from the rim, the corners first, its front feathered with crystals and a frosted pane behind it
that blurs and whitens the picture, its facets' edges and grains catching the light. It grows while the view is out in
the snow in the cold -- from `StartsBelow` (0 C) to as much as it gets at `FullBelow` (-8 C), more in the wind -- over
`FreezeSeconds`; out in the cold once the snow is over it stays, fading over `LingerSeconds`; indoors (the view probe)
or in the warm it melts over `MeltSeconds`, into drops on the lens when those are drawn. A cinematic frame or a jump
of the clock shows it as it would be by then. How frosted it is, `UDreamSkySubsystem::GetScreenFrost`, is kept whether
or not it is drawn. The style sets how thick (`Intensity`), the crystals' size (`CrystalSize`), how much it blurs
(`Blur`) and bends (`Refraction`) the picture, and its `Tint`; `DreamSky.ScreenFrost <intensity>` draws it whatever the
style says (-1 = the style's). Its pattern -- a dozen noises a pixel -- is worked out at half the picture's resolution
once a frame and read back (the glints stay at full resolution): it costs 0.10 ms in the snow (measured at 1080p; 0.20
before the pattern went to half resolution), nothing while the lens is clear.

## Heat haze

On a hot day what lies far off near the horizon wavers, rising -- not on the lens but in the air, so the
style's `HeatHaze` is on by default. It is drawn in the same pass from the scene's depth: within `BandDegrees` (2.5)
of the horizon, from `NearDistance` (50 m) out to full at `FullDistance` (400 m), and locked to the world's directions,
so it stands where it is as the view turns. How strong, `UDreamSkySubsystem::GetHeatHaze`, follows the air's
temperature from `StartsAbove` (24 C) to full at `FullAbove` (36 C), the sun's height, a clear sky and dry air; the
wind stirs it away. `Intensity` sets how far it shifts the picture (1 = some 2.5 pixels at 1080p), `Speed` how fast
it shimmers; `DreamSky.HeatHaze <intensity>` draws it whatever the style says (-1 = the style's). It costs 0.08 ms on
a hot clear day looking along the horizon (measured at 1080p, the whole frame on against off).

The same pass draws the road mirage: over hot ground seen at a grazing angle, far off, the air bends the
sky's light back up, so the ground there shows what stands over the horizon -- upside down, its lower edge ragged and
the whole of it wavering, like a sheet of water on the road. It is the picture mirrored about the horizon (what the
mirror would show off the screen is left out), within the style's `HeatHaze.MirageDegrees` (0.6) under the horizon,
from `MirageNearDistance` (80 m) to fully at `MirageFullDistance` (300 m), as much as `Mirage` (0.8) says. It is the
ground the sun heats that makes it -- dark asphalt runs far hotter than the air -- so it has its own, lower, temperatures:
from `MirageStartsAbove` (22 C) to whole by `MirageFullAbove` (31 C), a warm sunny day rather than a heat wave. It
follows the same sun, clear and dry air as the shimmer but not the wind, which stirs the air without cooling the ground
(`UDreamSkySubsystem::GetMirage`); it wavers as fast as the shimmer (`Speed`). As in life it is a thin band at a normal
lens -- some ten pixels under the horizon at 90 degrees and 1080p -- and a long lens's sight: the look walkthrough shows
it through a 12 degree one (`LOOK_SummerNoon_Mirage`). `DreamSky.Mirage <strength>` draws it
whatever the style and the weather say (-1 = the style's, as hot as it is). Forced on it adds 0.04 ms to the pass it
shares with the shimmer (measured at 1080p).

## Atmospheric optics and sky looks

Halos, sun pillars, rainbows, fogbows, glories and cloud iridescence keep their realistic appearance in every
[sky look](moments.md), including during a dissolve. High, flat and volumetric clouds all use the same continuous
bands for iridescence. The clouds themselves can still change look.

Use *Directing* to control when an effect appears, and the effect's own settings to adjust its intensity or size.
The weather, lighting, quality settings and `OpticsSaturation` still apply. Older assets keep their `Looks.Optics`
value for compatibility. The renderer ignores it and the Looks card omits it.

## Rainbow

In the same pass, the rain beyond shows a rainbow round the point straight away from the main light: the
first bow violet inside at 40.6 degrees to red outside at 42.3, a glow inside it, the second bow at 50.4 to 53.5 with
its colours turned about -- much the fainter and broader (`SecondBow`, 0.22 of the first) -- and Alexander's dark band
between the two (`AlexanderBand`, the sky there up to 0.2 darker -- as far as the bows stand out against it, so a
faint bow leaves no dark patch). It stands where there is rain to show it: in the air at the view -- as it falls, and for `LingerSeconds` (90) after -- and, with `bFollowRain` (on), wherever the weather map has rain
the view's ray itself goes through (looked for from 0.5 to 30 km out along each of its directions, only where the ray
is still under the cloud base -- the rain falls from it -- and in front of what the pixel shows, and, from a view over
the base, not behind a cloud the ray goes down through), so a shower drifting off draws its bow over its rain curtain
and up to its cloud base, only that part of the arc, while a clear horizon shows none -- nor the clear sky over a
shower far off: under a base 600 m up, the top of a bow 40 degrees up stands in rain no more than some 700 m off, so a
whole bow wants a shower close by. The light has to be
lower than 42 degrees and not behind the clouds at the view (a full overcast hides it); each distance is read a few
degrees either side too, so a shower's edge thins the bow out rather than cutting it; the rain shows it from
`NearDistance` (20 m) to fully at `FullDistance` (250 m): so mostly as a shower clears in the low sun of the morning or
the evening, and as a faint moonbow by a bright moon. It is the air's own light, so the style's `Rainbow` is on by
default; `Intensity` sets how bright, `Width` how far its colours spread, `Patchiness` how broken it is, and the style's
`OpticsSaturation` how much colour it keeps (*How much colour the optics keep*). How strongly the rain at the view shows
it is `UDreamSkySubsystem::GetRainbow` (`GetRainbowLight`, the light's share); `DreamSky.Rainbow <intensity>` draws it
whatever the style says (-1 = the style's), still only where there is rain. The showcase's `PassingShower` drifts out
over the sea in the late afternoon of its day (4 km across, over the shore's edge at four, drifting slowly east along
the line the evening bow stands on, its near edge some 200 m off the shore by a quarter to five, gone by six): the look
walkthrough's `LOOK_AfterRain` stands its whole bow before it. The rain (and the cloud cover) each way round the view
and at eight distances out is read off the weather map once a frame into a small table (64 directions by 8 distances,
a compute pass of eight groups); the bow's pixels read its eight rows. Forced on after
a shower it costs less than the whole frame on against off can tell (-0.02 ms at 1080p; 0.18 when each pixel read the
map itself; measured with a table of one row): its pass is the fogbow's below, 0.03 ms. With the table of eight rows,
over the showcase's passing shower (`Measure-ShowcaseGpu.ps1 -Only RainbowShower`), the whole screen pass the bow is
drawn in takes 0.08 ms at 1080p (median of 15 dumps; the table's own pass under 0.01).

## Fogbow

In fog the drops are too small to part the colours: the rainbow turns into a fogbow, a broad, nearly white arc a
little inside where the rainbow would stand, with a faint red outer edge, a faint bluish ring inside it and no second
bow. It is the rainbow's own drawing, in the same pass: the weather's fog shows it from `FogFrom` (0.3) to fully at
`FogFull` (0.7) -- the light low and out of the clouds, as for the rainbow -- in the fog from `FogNearDistance` (5 m)
to fully at `FogFullDistance` (60 m), so it lies over what stands in the fog as well as the sky. Where its band is
brightest (`FogRadius`, 39 degrees), how much broader than the rainbow's (`FogWidth`, 4), how white (`FogWhiteness`,
0.85, what is left being the faint red and blue edges), the inner ring (`Supernumerary`, 0.25) and how bright
(`FogIntensity`, 2, of the rainbow's `Intensity`: a fog bank is bright, its bow needs more to show) are the style's
`Rainbow`. A drizzle's drops lie in between: rain lighter than `DrizzleBelow` (0.15 of the weather's precipitation)
turns the bow paler and broader, up to `DrizzleFineness` (0.45) of the way to a fogbow. How fine the drops showing the
bow are, 0 rain to 1 fog, is `UDreamSkySubsystem::GetRainbowFineness`; `GetRainbow` counts the fog's bow too, and
`DreamSky.Rainbow` turns both. It costs 0.03 ms in a fog bank (measured at 1080p) -- the pass it shares with the
rainbow, the heat haze and the lens's drops and frost, which there only it runs -- and nothing without fog or rain in
the air.

## Glory

Looking down on fog or onto a sea of clouds with the sun behind, the point straight away from it is
ringed by the glory: a bright middle and a few small rings, red outermost in each, the light the cloud's droplets send
straight back (the Brocken spectre's rings; the shadow they ring is the game's own). It is drawn in the same pass,
round that point, only where the view meets what shows it: fog -- the weather's fog from the style's `Glory.FogFrom`
(0.3) to fully at `FogFull` (0.7), with the light reaching it as for the rainbow, and from `FogNearDistance` (5 m) to
fully at `FogFullDistance` (50 m) of it in front of what the view meets, so it shows looking down from a height into a
fog bank, not on the ground at one's feet -- or the clouds the sky cloud renderer draws below the view, once the view
is over their base (their cover there from `CloudCoverFrom` 0.1 to `CloudCoverFull` 0.4; an overcast below does not
hide the sun from their tops). Each pixel takes it as far as it is cloud, so it lies on the clouds and not in their
gaps. The cloud path needs both colour and depth from the cloud renderer. With only flat clouds the glory can still
show in fog. Its first red ring stands at
`Radius` (2 degrees; smaller drops, wider rings), its rings fade out over `Fade` (2) radii, `Intensity` sets how bright;
it shows at any height of the light, the moon's too. How strongly it can show is `UDreamSkySubsystem::GetGlory`
(`GetGloryInFog` and `GetGloryOnClouds` for each); `DreamSky.Glory <intensity>` draws it whatever the style says
(-1 = the style's). On the clouds below it costs 0.03 ms (the pass on its own, measured at 1080p); in fog, beside the
fogbow, 0.01 ms.

## The glow beside the sun

A round glow in the sky beside the sun, over the physical sky: as bright at the same angle from the sun every way. It is
on by default, lightly (the style's `SunGlow.Strength`, 0.25); at 0 it is off, and then nothing of the sky changes.
**Upgrading from a version without it on:** a style that never set it now has the glow at 0.25; set `SunGlow.Strength` to
0 to keep the sky as it was.

- `Strength`: how bright it is at its middle, of `SunHaloColor` (1 is strong; 0.25 a light touch).
- `Radius`: how far from the sun it has faded to 37% (degrees, 14).
- `Falloff`: how it fades (1 a sharp middle and a long tail, 1.5 by default, 2 a soft bell, 4 an even middle and a quick
  edge).
- `OverSunElevation`: times the strength, over the sun's height -- by default all of it from 2 to 12 degrees, less above
  that, none from 45 up and none from 6 degrees under the horizon.

Its colour is `SunHaloColor`, so **a change to that curve also changes the gradient sky's halo and how bright the lens
flare is**. The cover, an eclipse and the sky modifiers dim and tint it as they do that colour; dust dims it as it does
the sun's disk (`DustSunDimming`); the weather's haze covers it with the rest of the dome. The gradient sky has the style's
own halo instead: the glow shows as far as the physical sky does (none without a sky table). It is the sun's alone.

It lights nothing. Clouds do not take it into their own colour: the high cloud, the rain shafts and the flat clouds
show it behind them, and the sky cloud renderer's far clouds fade into it as they fade into the dome (near clouds hide it as
far as they are thick); from over the clouds, the stretch under the eye's level it fills with the sky's haze has it too, by
the true angle to the sun. The sky light sees as much of it as of the disk (`SunDiskInSkyLight`); one that captures only when
the sky changes does not capture again for a change to the glow alone.

`DreamSky.SunGlow <strength>` draws it at that strength whatever the style says, its height curve, radius and falloff the
style's (0 = none, -1 = the style's).

## The sun and the moon larger near the horizon

The disks are drawn larger as they near the horizon -- the moon
illusion, drawn: the style's `SunDiskScale` and `MoonDiskScale` are curves over each one's elevation, times
`SunDiskSize` / `MoonDiskSize` (by default half again on the horizon, as they are from some 20 degrees up), the same at
any latitude and season. Only the disk as seen grows: its glow with it (its exponent over the scale squared), an
eclipse's corona and a lunar eclipse's shadow on the moon, the moon's corona and the lens flare; the lights' source
angle, and so the shadows' softness, stays. A sky modifier's *Disk Scale* turns both toward its own.

## The sun and the moon squashed on the horizon

The air bends the light of what lies low: near the horizon the disks are drawn higher than they are --
some half a degree on the horizon, so a setting sun still shows whole once it is already under it -- and, their lower
edge lifted more than their upper, squashed, some 0.85 of their width tall on the horizon, round again a few degrees up.
The amounts are the air's own refraction by each disk's true elevation (Saemundsson's formula for the standard air,
`FDreamSkyHorizonRefraction::Refraction` and `Flattening`), as much of them as the style's `HorizonRefraction.Lift` and
`Squash` say (1, 1: the air's own; more to make it read). It goes on top of the disks drawn larger near the horizon,
and an eclipse on the sun's disk goes with it; only the disks as seen -- their light, its direction and the shadows
stay where the sun and the moon are. `DreamSky.HorizonRefraction <times>` draws it that many times the air's own
whatever the style says (0 = round, where they are; -1 = the style's). It costs the dome a few operations, nothing it
reads.

The refraction is taken at the disk's middle: a stylized sun drawn larger than the real one (some 2.4 degrees in
radius on the horizon by default) whose middle stands more than two degrees under the horizon while its top still
shows takes the refraction two degrees down (some 0.74 degrees, held there: the formula runs away below), and no
squash -- near enough for the look; a disk of the real size never meets it.

## Halos and the corona

Under a sheet of high ice cloud the dome draws the 22 degree halo round the main light (the
sun, or the moon by night), red on its sharp inner edge, running out to a whitish fade (`Radius`, `Width`), and the
sun dogs either side of it at the light's height, red toward it with a white tail outward, moving out as the light
climbs (22 degrees on the horizon, 29 at 30 degrees up) and gone past some 55 degrees; the sheet milks the sky a little
round them (`Milkiness`). In thinner cloud the moon has a corona, its bluish-white glow ringed in brown-red and blue,
the droplets' diffraction (`CoronaRadius`, the first red ring, 2.5 degrees, or two and a half times the drawn moon's
radius if that is larger). They are in the light the high cloud is lit
by, brightest in its veils, the same under every look. The style's `Halos` sets when they show by the high cloud's cover
(`HighCoverFrom` 0.45 to `HighCoverFull` 0.8 for the halos, `CoronaCoverFrom` 0.4 to `CoronaCoverFull` 0.7 for the
corona: the style's own thin cirrus, 0.35, shows neither) and how bright (`Intensity`, `SunDogs`, `Corona`); a sky
modifier's *High Cloud Cover* brings a sheet over (the showcase's clear morning has one from 8 to 9). A closing
overcast hides them.

In the same sheet the dome draws the 46 degree halo, round the light outside the 22 degree one -- fainter and
broader, red on its inner edge, its colours parted more by the crystals' 90 degree prisms (`Halo46`, 0.07; its fade
`Halo46Width`, 3 degrees) -- and the circumzenithal arc, the brightest of the halos: a short, vivid band round the
zenith over a light under some 32 degrees, red toward the light, each colour as high as the plate crystals send it (in
through the top face, out through a side: sin E = sqrt(n^2 - cos^2 h), some 68 degrees up over a light 22 up), at its
best with the light some 22 degrees up and faint with it low (`CircumzenithalArc`, 0.6; `ArcSpread`, 40 degrees of
azimuth either side of the light before it fades). Both show with the halos' cover and go with `DreamSky.SkyDetail 0`.

## Sun pillar

With ice in the cold air, a low sun draws a column of its own light straight up from its disk, and a
shorter one down: plate crystals drifting flat reflect it off their faces. The dome draws it in the light the high
cloud is lit by, as the halos, the same under every look -- the moon's too, when it is the main light. It shows with
the light lower than the style's `SunPillar.LowFrom` (12 degrees), fully under `LowFull` (5), lingering until the light
is `SetsBelow` (4 degrees) under the horizon, and with ice in the air: a sheet of high ice cloud (high cover from
`HighCoverFrom` 0.4 to `HighCoverFull` 0.75: the style's own thin cirrus, 0.35, shows none), or the cold (from `ColdFrom`
-2 C down to `ColdFull` -10 C) with fog, falling snow or, colder still (`DiamondDustFrom` -15 C to `DiamondDustFull`
-25 C), the diamond dust of a clear frozen morning. A closing overcast hides it. `Height` (7 degrees) and `Depth` (2.5)
are how far up and down it reaches before it has faded to a third, `Width` (0.8 of the disk's diameter as it is drawn, however large the style draws it) how wide,
`Intensity` (0.6, of the high cloud's lit colour) how bright. How strongly it shows is
`UDreamSkySubsystem::GetSunPillar`; `DreamSky.SunPillar <intensity>` draws it whatever the style says (-1 = the style's);
`DreamSky.SkyDetail 0` leaves it out with the halos. The column of light over a street lamp on a cold night is the
lens's (the light pillars of the screen), not this. On the dome it costs too little to measure (0.00 ms at 1080p,
the dome's draws on against off).

## Green flash

Over a sea horizon in clean air the air parts the sun's colours as it bends its light, the green image a
little above the red: the setting sun's last sliver turns green for a second or so before it is gone, and the rising
sun's first after it shows. It is off by default (the style's `GreenFlash.bEnabled`): a flash of green on the sun suits
few games, and a project that wants it turns it on. A level whose horizon is open sea (or as flat and far) says so with the sky's
`bSeaHorizon` (off by default: where hills or buildings stand on the horizon the sun goes behind them first). The flash
comes as the disk is last seen (or first): its upper edge, as it is drawn (lifted and squashed by the air, see above),
going under the horizon or -- in a style whose disk fades as it sets -- its colour going, whichever comes first, over
the style's `GreenFlash.Seconds` (1.2, seconds of the world) at the pace it moves -- fully the last third of that --
so it lasts as long whatever pace the clock keeps; a stopped clock, a jump of it or a cinematic frame shows none. Clean
air: the weather's fog and dust (or the sky's haze) under `CleanBelow` (0.1, none over `DirtyAbove` 0.3) and the cloud
cover under `CoverBelow` (0.7). The dome turns only the top of the part of the disk still showing the `Tint` (a soft,
pale blue-green), the rest keeping the disk's own red-orange: wholly green over the top 60% of `Band` (0.35) of that
part's height, the disk's colour again by 140% of it, as strongly as `Intensity` (0.6) says; both colours `Brightness` (0.15)
of the disk on the horizon -- the limb is dimmer than its middle, a colour as bright as the disk would only show white,
and by then a style may have faded its disk away. The part showing is measured down to where the dome stops drawing
the disk, some 1.15 degrees under the horizon. How far into a flash the sun is,
`UDreamSkySubsystem::GetGreenFlash`, is kept whether or not it is drawn; `DreamSky.GreenFlash <strength>` draws it
whatever the style's switch, the horizon, the air and the clock say -- on a stopped clock too, while the sun's upper edge is under a third
of a degree over the horizon (0 = none, -1 = as the sky and the style say). The dome's horizon is the view's level,
as for the disks; a view far above the sea sees its horizon lower than that.

## Iridescent clouds

Thin cloud near the sun -- its edges and veils, where the droplets are small and alike -- shines in soft
pastel bands of pink and green, the droplets' diffraction. It is off by default (`Iridescence.bEnabled`): it needs
thin cloud within some ten degrees of the sun, which a sky seldom draws, and then shows faintly in the sun's glare --
the showcase gave no view where it read; a project that wants it turns it on, and a day brings it or not
(*The rarer optics by the day*). Every cloud the sky draws shows it: the sky cloud
renderer's (on its composite), the high cloud and the flat clouds (on the dome), the same under every look. The
colour goes round the cloud's own brightness, so the cloud keeps its tone; it is strongest where the cloud is half
transparent and gone where it is solid or clear. The style's `Iridescence` sets how strongly (`Intensity`, 1.6, of the
cloud's light), how far from the sun (`Radius`, 10 degrees) and how many bands a degree (`Bands`, 0.35), the bands
broken where the droplets' size changes from patch to patch; it shows while the sun is up, not in the sky light.
`DreamSky.Iridescence <intensity>` draws it whatever the style says (-1 = the style's). It costs the cloud composite and
the dome a few operations near the sun, nothing they read.

## The rarer optics by the day

The halos, the arcs, the sun pillar, iridescent clouds and the glory do not all come whenever the air would allow them:
a day brings each or not, by its own chance, and as strongly as it draws -- the world's seed and the date decide, so the
same seed and day give the same sky. The style's `OpticsDays` holds the chances (`Halo22` 0.8, `SunDogs` 0.5, `Halo46`
0.15, `CircumzenithalArc` 0.25, `Corona` 0.7, `SunPillar` 0.5, `Iridescence` 0.3, `Glory` 0.7) and `Weakest` (0.4), the
least of its strength one shows with on a day that brings it. The air still rules: a day that brings the sun dogs shows
none without its sheet of ice cloud. `UDreamSkySubsystem::GetOpticsToday` tells what the day brings; the conditions
alone are still `GetSunPillar`, `GetGlory` and the halos' cover. `DreamSky.OpticsDays 0` shows each in full whenever the
air allows it (1 = drawn for the day, -1 = the style's), as the tests and a look at one of them want; `bEnabled` off does
the same for good.

## How much colour the optics keep

The style's `OpticsSaturation` (0.65) sets how much of their colour the sky's optics are drawn with -- the rainbow and
the fogbow, the glory, the halos and their arcs, the moon's corona, iridescent clouds, the lens flare's fringes: 1 as
their physics part the colours, lower toward each one's own grey, its light kept. Spectral colours drawn at full
strength sit over a picture rather than in it, the more so in a toon or painted look; the real ones are paler too, the
sun's disc and the sky's light mixing into them. The halos and the iridescence read it on the dome and the clouds
(`DDW_Iridescence.y`, the share of colour they give up), the rainbow and the glory in the screen pass, the flare as its
`Dispersion` times it.

## Long lenses and narrow fields of view

A scope or a long lens in a cutscene can look soft beside the same scene at a normal field of view. Looked into at 12
and 90 degrees in the showcase (summer noon, the camera 1.5 m over the road, one thing switched off a shot), none of
the sky's passes soften with the zoom:
- The lens flare, the leak, the glare and the pillars are added over the picture, not resampled. The screen pass (drops,
  frost, haze, mirage, bows) reads the picture exactly at its pixels unless something bends it. The lens's own blurs
  (frost, mist) are sized on the lens, as they should be, not by the field of view.
- The heat haze shifts the picture by a fixed number of pixels (`HeatHaze.Intensity`, some 2.5 at 1080p), but over a
  band of fixed degrees round the horizon (`BandDegrees`, 2.5). A long lens fills its frame with that band and softens
  it the way real hot air softens a long lens; the rest of the picture is untouched. Turning the haze and the mirage
  off sharpened that band and nothing else.

What softens a long lens's picture is the engine's and the content's:
- **Render resolution.** With the engine's defaults (`r.ScreenPercentage 0`, the desktop mode picking it by display
  resolution) a 1080p view renders below 1080 lines and Temporal Super Resolution brings it up. Holding it at 100% for a
  zoomed view sharpened the ground by a sixth, and a light tonemapper sharpen on top (`r.Tonemapper.Sharpen 0.8`) by
  two fifths again.
- **Grazing angles.** From eye height a long lens looks at the ground at a fraction of a degree, where texture filtering
  has run out of anisotropy and fields and roads blur along the view.
- **World-space detail.** The clouds' detail noise and the ground's textures are sized in the world; magnified seven
  times they show no more detail than they hold.

Motion blur made no difference with the camera still, and depth of field was off in every shot.

For scopes and long lenses, set while zoomed:
- `r.ScreenPercentage 100`, or the project's own upscaler at native resolution;
- `r.Tonemapper.Sharpen` 0.5 to 1;
- `r.MaxAnisotropy 16`.

A project that wants a crisp scope on a hot day can also lower the style's `HeatHaze.Intensity`, or set
`DreamSky.HeatHaze` while zoomed.

## Painted sky (reserved)

A hand-painted sky, for a look whose sky is a painting rather than the air's: the style's `PaintedSky` holds
the slot and its settings, so a project can author for it now; the dome does not read it yet, nor blend it with the
hour or the weather -- that is to come. What the slot means:

- `Panorama`: an equirectangular (latitude-longitude) texture, sRGB, +X (north) at its middle column with east to its
  right, the zenith along its top row and the horizon at `HorizonRow` (0.5: the lower half is under the horizon and
  may be left empty). `Yaw` turns it about the vertical, to set where its sun or its brightest part stands; `Tint`
  multiplies its colours.
- `Coverage`: how much of the sky it is to take over, from the style's own (0) to the painting alone (1).
- The flow stirs the paint as the clouds drift: `FlowStrength` (0.6 degrees) how far it pushes the painting about,
  `FlowSpeed` (0.3) how fast, `FlowScale` (20 degrees) how large its swirls.
- `FDreamSkyPaintedSky::DomeParameters` gives what the dome is to read (the coverage, the horizon's row, the turn, the
  flow), all zero coverage while no panorama is set.

What is planned once the dome reads it: the painting laid over the sky's gradient by its coverage, under the sun and
the moon, the stars, the halos and the clouds (which stay the sky's own); its brightness following the sky's (by the
hour), and the weather's haze over it as over the gradient. Ground reflections need nothing of their own: sphere and
box reflection captures, and the sky light, take the dome as it is drawn, so water and wet roads show the painting as
soon as the dome draws it.
