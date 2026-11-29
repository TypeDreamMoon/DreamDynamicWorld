---
title: Night sky
description: Aurora, stars, the moon, the Milky Way, eclipses, meteors and noctilucent clouds.
---

## Aurora

The dome draws the aurora as curtains of soft light over the auroral oval toward the magnetic pole
(north, or south below the equator), from a sharp, brighter lower edge some 95 km up fading out by 320 km, green
low down going to violet at the top. Where the curtains stand is drawn as thin ribbons that wander, fold and slowly
change shape (two copies of one smooth noise field drifting apart, lit where they nearly agree), stretched along the
oval and strongest where a broad field of activity is up; each view ray is walked up through the shell at fourteen
heights, so a ribbon becomes a curtain standing over it, striated with rays that reach higher than the rest. It keeps
this soft light under the toon and painted clouds too; `Aurora.bStylizedTones` (off by default) bands it into three
clean tones there instead, at `ToneStep1..3` with `ToneSoftness` and `ToneLevel1..2` (`DDW_AuroraTones`). Its
*Shape* settings (`DDW_AuroraShape`, `2`, `3`) set the ribbons' length, width and sharpness, the rays' spacing and
contrast, how fast a curtain fades upward, its lower edge and top, the edge band's brightness and the oval's width. The clouds
stand in front of it and it lights the sky light a little. It shows once the sky is dark (from
the end of the civil twilight), as present as the world's latitude makes it in the realistic celestial mode
(`Aurora.StartLatitude` to `FullLatitude`, 50 to 66 degrees by default) or as the style's
`Aurora.ArtisticPresence` says in the artistic one. The style's *Aurora* also sets its brightness, colours, speed,
and how far toward the pole the arc stands and how wide it is. A sky modifier's *Aurora* brings it anywhere (or
holds it off); `DreamSky.Modifier.Add Aurora` tries it. It costs some 0.16 ms of the base pass at 1080p while it
shows, nothing while it does not.

## Night glow and light pollution

From sunset on the night sky has a faint glow of its own (the style's
`NightGlow.Airglow`, a little stronger low down), and a city's light climbs from the horizon
(`NightGlow.LightPollution`, 0 = the wilderness; its colour, and `Climb`, how high it reaches). Weather haze spreads
it further up and brighter, and the sky cloud renderer lights the clouds' bases with it (`CloudUnderLight`): an
overcast over a city glows warm from below. A sky modifier's *Light Pollution* sets it for a place (a modifier held
by a volume over a town, say) and its *Airglow* scales the glow; `DreamSky.Modifier.Add City` tries it.

## Eclipses

In the realistic celestial mode the sky has its eclipses where the sun and the moon line up
(`Eclipse.bFromSunAndMoon`; the maths in `DreamSkyEclipse.h`). In a solar eclipse the dome draws the moon's disk over
the sun's at their true places (scaled to the drawn disks) and the sun's light goes with the covered share of its
disk. The sky, its light and the exposure hold, as the eye makes up for the failing light, until most of the disk is
gone (`Eclipse.DarkensFrom`, 80 %); toward totality they go to a deep blue twilight, the style's own with the sun
`Eclipse.TotalityTwilight` under the horizon, while the horizon all round glows orange (`Eclipse.TotalityRing`: the
far air outside the moon's shadow, still in the sun), only the brightest stars come out (`Eclipse.TotalityStars`) and
the corona shows, streamers of uneven length reaching two or three sun radii (`Eclipse.Corona`). In a lunar eclipse the earth's umbra crosses the moon at its
true place, turning it a dark copper, and the moon's light fails to `Eclipse.BloodMoonLight` of itself. A sky
modifier's *Solar Eclipse* or *Lunar Eclipse* sets one by its coverage in any mode (`DreamSky.Modifier.Add Eclipse`,
`BloodMoon`). Nothing is drawn, and nothing costs, without one.

## Stars

The style's `StarField` picks the dome's stars. *Catalogue*, the default, is the real sky's: the some 9100
stars of the Yale Bright Star Catalogue, 5th revised edition (Hoffleit & Warren, 1991), down to magnitude 6.5, each where
it stands for the clock's latitude and local sidereal time (the shared parameters' `DDW_StarPole`, the north celestial
pole in the world, and `DDW_StarEquinox`, the March equinox), each as bright as its magnitude -- `StarContrast` sets how
much brighter each magnitude is drawn (1 = 2.512 times, as in the sky; 0.8 by default keeps the faint ones in sight) --
and in its own colour from its B-V index; the style's star intensity curve and `StarTwinkle` apply as before (`StarTwinkleSpeed`, `StarSize` and, for the
stylized scatter, `StarDimmest` too, `DDW_StarLook`), and an
eclipse's totality still leaves only the brightest. *Stylized* is the scatter of stars of `StarDensity` the dome drew
before (`DreamSky.StarField 0|1` picks either whatever the style says). The stars are read from a small map, `T_DreamStarMap` (512 x 512 cells on an octahedral map of the sphere, the
brightest star nearest each), which Setup builds from the catalogue's file: `-StarCatalogue=<path>`, by default
`<project>/Saved/StarData/bsc5.dat.gz` (the gzipped file as the catalogue is distributed, e.g. by the Harvard-Smithsonian
Center for Astrophysics' Telescope Data Center or the CDS as V/50); with no file there Setup leaves the map as it is, and
a file that does not read as the catalogue (far from its 9110 records, or places and magnitudes out of their ranges) is
an error and leaves it as it is too. The catalogue's file itself is not part of the plugin; the map is.

## The moon's face

The moon's disk is drawn with NASA's colour map of the moon: `lroc_color_2k.jpg` from the CGI Moon
Kit of NASA's Scientific Visualization Studio (https://svs.gsfc.nasa.gov/4720; credit: NASA's Scientific Visualization
Studio), made from the Lunar Reconnaissance Orbiter's LROC WAC colour mosaic (Arizona State University). Each point of
the disk takes its selenographic longitude and latitude -- the near side toward the earth, the moon's north toward the
celestial pole (no libration), its east (Mare Crisium) on the right as seen from the north -- and the phase, the
earthshine, an eclipse, the weather's dimming and reddening and the disk's growing near the horizon all go on over it.
Setup bakes the map into `T_DreamMoonMap` (1024 x 512, averaged down, its bright highlands at about 1 and the maria
some 0.6 of them, block compressed with mips) from the downloaded image: `-MoonMap=<path>`, by default
`<project>/Saved/MoonSource/lroc_color_2k.jpg`; with no image there Setup leaves the map as it is (`-ForceMoonMap` bakes
it again). The image itself is not part of the plugin; the map is. The style's `MoonFace` (1) is how much of the face the
map draws; at 0 the procedural maria stand in.

## Milky Way

Behind the stars the dome draws the Milky Way on the same celestial sphere, so it turns with them and
stands where it does for the latitude, the season and the hour (low in the south on a northern summer night with its
bright centre in Sagittarius, the fainter Perseus and Auriga stretch on a winter one): a band widening and brightening
toward the centre with the bulge round it, clumped into star clouds, split by dust lanes and the Great Rift, warm white
toward the centre and cooler along the arms, and the Magellanic Clouds in the south. It is made from noise, no
photograph: Setup bakes it into `T_DreamMilkyWay` (2048 x 1024 in galactic longitude and latitude, the dust's depth in
its alpha). It shows only on a dark night -- from the sun at `ShowsBelow` (-10 degrees) to all of it by `FullBelow`
(-18) -- and the moon's light (`MoonWash`: a full moon high up leaves some 8% of it), a city's light (`CityWash`: the
dome's light pollution that leaves a third), haze, fog and cloud wash it out (the night sky's share, below);
`UDreamSkySubsystem::GetMilkyWayVisibility` says how much shows. It looks the same under every cloud look. The style's `MilkyWay` sets how bright it is
(`Intensity`, on the stars' night intensity curve), its `Contrast`, how dark its `Dust` lanes are, its `Saturation` and
`Tint`; a sky modifier's *Milky Way* scales it. It is read in the dome with the stars, one texture sample, nothing
while it does not show.

## The weather over the night sky

The weather's haze, fog and cloud hide the whole night sky by one share
(`UDreamSkyStyle::NightSkyThrough`, `UDreamSkySubsystem::GetNightSkyThrough`): the stars, the Milky Way, the aurora,
meteors and satellites and noctilucent clouds are all drawn that much fainter, the moon's disk and glow down to
`MoonThroughHaze` (0.6) of themselves at none -- a dull disk in a dust storm, over what the dome's own haze already takes.
The haze leaves `(1 - haze)` to the power `NightSkyHazeExponent` (2: a light haze of 0.3 half the sky, a dust storm's
0.95 next to none of it); the weather's fog and its cloud cover take `NightSkyFogHides` (0.9) and `NightSkyCloudHides`
(0.4) more at their thickest (the clouds themselves cover what is behind them besides). The moon's light goes with it:
what of it comes straight through the haze and the fog under an open sky (`FDreamSkyLighting::MoonShadow`) still casts
the moon's shadows; the rest is spread over the whole sky, so the moon light dims down to `MoonThroughHaze` of itself,
its source widens toward `MoonDiffuseSourceAngle` (20 degrees: the shadows blur) and its shadows fade, gone under a closed
cover or in a dust storm. Through dust the moon reddens -- its disk, its glow and its light take `MoonDustTint` as far as
the haze hides it (the dust takes the blue first); a fog's droplets leave it white.

## The earth's shadow

After sunset the low sky away from the sun lies in the earth's own shadow: a blue-grey band
along that horizon, rising to some twice the sun's depression as it sinks, and over it the pink Belt of Venus, air still
in the reddened sun; gone by some 9 degrees under. The physical sky has them of itself (the sky table's walk leaves the
air in the planet's shadow unlit), so they show whenever the grade's `GradientBlend` is 0. Over the style's own
gradient the style's `EarthShadow` draws them as far as the gradient shows: `ShadowTint` and `BeltTint` multiply the
gradient, `Height` is the shadow's top in sun depressions (2, as the physical sky's), `Strength` how strongly.

## Noctilucent clouds

In the deep twilight of high-latitude summer nights thin silver-blue clouds some 82 km up shine
low over where the sun went, lit long after it has set on the air below: the dome draws them on a shell that high,
where the sun's ray to them still clears the lower air, in bands (`BandSpacing`, 50 km) broken and wavering, with
billows across them (`BillowSpacing`, 9 km), drifting (`Drift`, 0.05 km/s), brightest toward the sun and denser toward
the horizon. In the realistic mode they come from `StartLatitude` (45) to full at `FullLatitude` (52), fading out by
`EndLatitude` (72), north or south, within `SeasonFullDays` (35) of the hemisphere's midsummer and gone by
`SeasonEndDays` (65); in the artistic mode as `ArtisticPresence` says. They show with the sun from 4 to 17 degrees
under, in full from 7 to 13 (`UDreamSkyStyle::NoctilucentTwilight`), as bright as the style's `Noctilucent.Brightness`
in the dome's measure, the same under every look; a sky modifier's *Noctilucent* brings them anywhere (the showcase's
evening has them from 17:30 to 20).

## Meteors and satellites

On a dark night the dome draws meteors: short streaks along great circles, brightest at
the head with the trail fading behind, flaring and dying out within a second -- sporadic ones from anywhere
(`SporadicPerHour`, 8), and the yearly showers by the world's date streaking away from their radiant among the stars
(the Quadrantids, Lyrids, Eta Aquariids, Perseids, Orionids, Leonids and Geminids, each at its peak date and radiant,
falling off over `WidthDays`; the rate their zenithal hourly rate times how high the radiant stands, none with it under
the horizon). `RateScale` (3) multiplies every rate -- real ones are sparse for a game -- and a sky modifier's *Meteors*
scales them again (the showcase's clear night has a storm, ten times over). Satellites the sun still lights after
dusk cross on great circles some 550 km up in about five minutes (`SatellitesPerHour`, 12), fading into the earth's
shadow partway across, as a real pass does. `Brightness`, `Color`, `TrailLength` and `SatelliteBrightness` set how they
look; they are drawn in real seconds, behind the clouds and the moon, not in the sky light.
`UDreamSkySubsystem::GetMeteorShower` says which shower is active on the date and how strong, `GetMeteorRate` how many
meteors an hour are drawn now; the style's `Meteors.Showers` is the list. `DreamSky.Meteors <scale>` scales the rates
whatever the style says (100 fills the sky to look at; -1 = the style's).
