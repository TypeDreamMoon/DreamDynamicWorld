---
title: Surface materials and glass
description: Material functions for props, terrain, toon surfaces and window and vehicle glass.
---

## Materials

One node at the end of a material's attributes (Material Attributes in and out):

| Function | For | What the weather does |
| :-- | :-- | :-- |
| `MF_DreamSurfaceWeather` | props, buildings | wet: a porous surface darkens and a hard one turns glossier, down to a roughness of 0.2–0.35 (blurred highlights and reflections, never a mirror); metal does not darken; puddles where it lies low on what faces up (dark, mirror-smooth, flat); snow on what faces up first, steep slopes last, thinning out softly over metres; dust under the snow; the cold under the snow: a glaze darkens a surface as water does and turns it glossy with a cold tint, a frozen puddle is milky, flat and cracked, frost whitens a surface with matte, sparkling crystals without hiding it (most on what faces up), rime builds into fine white feathers on what faces up and on rounded edges and corners (where a mesh's smoothed normal bends away from its flat facets), little on a broad upright face; frost breaks up in fine clumps as it thins; in the sun a crystal turned toward the eye takes a colour of its fire (dispersion, below); hail under the snow: scattered icy white stones some one to two centimetres across on what faces up, each a small dome catching the light, few on standing water; heaped up, a white cover (far off the stones blend into the share they cover, no sparkling) |
| `MF_DreamSurfaceWeatherTerrain` | ground | the same, and the snow stands up off the ground: World Position Offset by default, or Displacement with the *Nanite Tessellation* switch (set the displacement magnitude to *Max Snow Depth*); the wind's capture sees the lifted snow, so the depth asks the cover from the top of the deepest snow and a full cover stands *Max Snow Depth* high, not shaded by itself |
| `MF_DreamSurfaceWeatherToon` | toon surfaces | colour bands shift instead of darkening: the block's value drops a little and its saturation rises, the roughness drops (a toon material reads it as a wider highlight band); the roughness never drops below 0.4, so a lit toon material keeps the engine's reflections blurred; hard-edged puddles with a cheap sky reflection and a bright rim; hard-edged snow with an irregular edge, and dust; a glaze shifts the block toward a pale ice tint and widens the highlight band, a frozen puddle is a hard-edged pale block with crack lines, frost and rime a hard-edged white-blue cover with sparse glint dots, a dot turned toward the sun and the eye taking a colour of its fire in hard levels; hail hard-edged white stones with a shaded crescent each, heaped up a hard-edged white cover |
| `MF_DreamGlassRain` | window glass, vehicle glass | drops gather on the pane while it rains on it and come and go; now and then one runs down a wandering path, leaving a thin trail and a few beads and wiping the drops it passes; after the rain the sitting drops stay while the pane is wet and go as it dries; a flat pane (a skylight) gets sitting drops only, and snow; on a vehicle's glass the air pushes the drops along and the wipers sweep them away (below); with its *Glass Dispersion* switch on the drops bend what is seen through them and split it into colours |
| `MF_DreamSurfaceSample` | your own | wet, water, snow, dust and exposure at a world position, and the ice, frost, rime and frozen water, and the hail |
| `MF_DreamWaterRipples` | your own water | rain ripples on a tangent-space normal (a pond, a fountain), as many as the rain at the view brings |
| `MF_DreamDispersion` | clear ice, glass, crystal (translucent) | what lies behind it seen bent through it and split into colours at its edges and bevels (below) |

## Snow prints

Pass the ground's material attributes through `MF_DreamSurfaceWeatherTerrain` and connect the complete result,
including World Position Offset and Pixel Depth Offset. The demo uses the default path for coarse geometry.
It lifts the snow layer and traces a depression through it, up to *Print Depth* (6 cm), leaving at least 18% of
the local layer. *Print Occlusion* shades the walls. *Print Pixel Depth Scale* limits the extra depth written to
the buffer to 1 mm to avoid deep self-shadow on coarse meshes. *Snow Grain* controls the clumps, crystals and rim.
Set it to 0 for a smooth finish.

For vertices spaced more closely than a footprint, enable *Dense Snow Prints* to lower them directly.
On a Nanite mesh with tessellation enabled use *Nanite Tessellation*, displacement magnitude *Max Snow Depth*
and centre 0. Those routes bypass the additional pixel depth. Collision remains unchanged.
See [Footprints](interaction.md#footprints) for the foot component and distance settings.

## Tuning the look

What the weather does to a surface is set in the editor, per material instance: every shift,
edge and colour the weather functions apply is a material parameter, its default the look described above. Put the
values a set of materials shares in a parent instance and let the materials inherit them.

| Group | Parameters (defaults) |
| :-- | :-- |
| *Weather Look* (realistic, terrain) | wet: `WetValueHard` 0.85 and `WetValuePorous` 0.4 (how much colour a wet hard / porous surface keeps), `WetRoughHard` 0.2 and `WetRoughPorous` 0.35 (the roughness it goes down to); water: `PuddleValue` 0.35, `PuddleRoughness` 0.02, `RippleStrength` 0.35, `WaveStrength` 0.6; snow: `SnowColor`, `SnowRoughness` 0.6, `SnowCoverGain` 1 (above 1 a thin fall covers sooner), `PrintDarken` 0.12; dust: `DustColor`, `DustAmount` 0.85, `DustRoughness` 0.95; cold: `IceTint`, `IceRoughness` 0.06, `IceValue` 0.8 (how much colour a glazed surface keeps), `FrozenPuddleColor`, `FrozenPuddleRoughness` 0.15, `FrostColor`, `FrostRoughness` 0.75, `FrostCoverGain` 1, `FrostGlints` 0.5 (how much frost sparkles), `RimeBrightness` 1.04, `FrostAmount` 0.5 and `RimeAmount` 0.9 (how far a full frost / rime whitens a surface: a frost lets it show through); hail: `HailColor`, `HailRoughness` 0.35, `HailCoverGain` 1 (above 1 a few stones whiten sooner), `HailBumps` 0.6 (how far the stones tilt the normal); the crystals' fire: `CrystalIor` 1.31, `CrystalDispersion` 0.012 (the spread between red's and blue's index; 0 none), `CrystalFire` 1 (how far a crystal takes its fire's tint) |
| *Toon Weather Look* | wet: `ToonWetValueDrop` 0.18, `ToonWetSaturationBoost` 0.35, `ToonWetRoughnessScale` 0.35 (the highlight band's widening); edges: `ToonEdgeWidth` 0.05 (half the width of every hard edge: 0 a cut line), `ToonRoughnessFloor` 0.4; water: `ToonPuddleThreshold` 0.5 (lower, wider puddles), `ToonPuddleValue` 0.45, `ToonPuddleSkyReflection` 0.55, `ToonPuddleRoughness` 0.05, `ToonPuddleRimWidth` 0.2, `ToonPuddleRimColor`, `ToonRippleBrightness` 0.18, `ToonWaveThreshold` 0.15, `ToonWaveBrightness` 0.2; snow: `ToonSnowThreshold` 0.5, `ToonSnowColor`, `ToonSnowRoughness` 0.7, `ToonPrintThreshold` 0.5; dust: `ToonDustThreshold` 0.4, `ToonDustColor`, `ToonDustAmount` 0.8, `ToonDustRoughness` 0.95; cold: `ToonIceThreshold` 0.5, `ToonIceTint`, `ToonIceTintAmount` 0.35, `ToonIceRoughnessScale` 0.25, `ToonFrozenPuddleThreshold` 0.5, `ToonFrozenPuddleColor`, `ToonCrackBrightness` 0.15, `ToonFrostThreshold` 0.45, `ToonFrostColor`, `ToonFrostRoughness` 0.8, `ToonFrostCoverGain` 1, `ToonGlintBrightness` 0.25, `ToonFrostAmount` 0.5, `ToonRimeAmount` 0.9; hail: `ToonHailThreshold` 0.5, `ToonHailColor`, `ToonHailRoughness` 0.6, `ToonHailCoverGain` 1, `ToonHailShade` 0.12 (the stones' shaded crescent); the glint dots' fire: `ToonCrystalIor` 1.31, `ToonCrystalDispersion` 0.012, `ToonCrystalFire` 1, `ToonFireBands` 2 (each channel of a dot's colour one of Bands + 1 levels; 0 smooth) |

Where the weather lies (the wet film, the puddles' hollows, the snow's cover and edge pattern) stays the shared
formula, so a CPU query and every material agree on it; the parameters change how it looks there.
`DreamWorld.SurfaceLook.Parameters` checks that the demo materials carry every parameter with its default.

## Rain on it

While it rains (at the view, `DDW_Weather0`; not under cover) the puddles ripple — rings spreading
from where drops land, more cells ringing the harder it rains, every ring with the same rhythm so a temporal filter
does not shimmer on it — and a surface not soaked yet shows short-lived wet spots where the drops land. Both are in
the material functions (no decals); the toon function draws them as hard-edged rings and dots. They stop with the
rain. Cost: some 0.03 ms of base pass at 1080p in the rain on the test level.

## Hard and soft surfaces

The weather functions take an optional **Softness** input: 0 a hard surface (stone,
paving, wood, metal), 1 soft ground (soil, grass). Wet, soft ground mostly darkens and barely turns glossy (it drinks
the water), and its puddles are faint; the demo terrain is soft. **Where the water stands**: in small hollows of
*Project Settings ▸ Dream Surface ▸ Water ▸ Puddle Scale* (1.5 m by default) on flat ground, and in the ground's own
dips — where it lies below its surroundings within *Low Radius* (3 m), judged from the wind's terrain heights: the
runtime terrain map's where it has swept the ground, the baked map's elsewhere (`DSF_GroundLow`; the cover map's third
channel). So the puddles follow the level's real valleys and hollows wherever either map reaches; where neither does,
the small hollows only. A contact's puddle (`SampleContact`) judges the dips by the same rule. Roofs over the cover map come from the wind's runtime
terrain map where it runs (the baked heights elsewhere). Walls, boxes and posts beside a point do not count as its
surroundings. **Where snow thins out** — a zone's border, a light fall, a thaw — it breaks up over metres to tens of
metres along a large pattern (`DSF_SnowEdge`), what faces up keeping it longest; the functions read the snow at four
points 5 m around a pixel along an offset that wanders by up to 10 m (`DSM_SnowSoft`), so a zone's border fades over
metres along an irregular line rather than the maps' texels (`SampleSurface` reads the point itself). The toon
function keeps that edge hard but irregular. The level heights take every surface's top, so small props would roof
the ground beside them: mark props, posts and windows pass-through for the wind (`UDreamWindPassThroughComponent` or
its tag) before baking.

They read the maps and the cover (`/DreamDynamicWorld/Surface/...`) and the shared collection only. The hollow pattern
puddles gather in and snow thins at (`DSF_Hollow`, `DSF_PuddleDepth`, `DSF_SnowEdge`) and the covers are in the shared
header, so a CPU query can tell whether a point stands in a puddle (`SampleContact` takes a hard surface). Their HLSL is one file, `Shaders/Private/DreamSurfaceMaterial.ush`, included by
each function's custom nodes (no function calls another). Demo materials: `M_DreamSurfaceDemo`, `M_DreamSurfaceToonDemo`
(a minimal cel look whose highlight band follows the roughness), `M_DreamSurfaceTerrainDemo`, `M_DreamGlassDemo`.

## Rain on glass

`MF_DreamGlassRain` finds the pane's own axes from its geometric normal (across it horizontally, up
it), so it works on any pane at any angle without UVs. The drops bend the normal (their refraction and highlights),
smooth the roughness and make the pane a little less clear (opacity). They take the rain landing on the pane (none
under cover, as the ground) and the wetness the surface maps hold there, so a pane under eaves stays dry and the drops
outlast the rain as long as the ground's film does. The drops are a pure function of the place and time
(`DSF_GlassRain` in the shared header; `DreamSurface.GlassRain` checks it on the CPU): no texture, no render target.
A translucent glass material wants per-pixel lighting (*Surface ForwardShading*) for the drops' highlights to show.
Snow lies on a pane that faces up enough (a skylight, a windscreen), none on an upright one.

## Vehicle glass

With its **Vehicle Glass** input at 1, `MF_DreamGlassRain` reads the drops in the glass mesh's own
frame (at its scale, so an unevenly scaled pane keeps round drops), so they stay put on a car's windows as it moves,
and:

- the air pushes the water along (`DSF_GlassFlow`): it drags a drop once it blows at some 4 m/s over the pane, holds
  one against gravity on an upright pane at 15 m/s (on a raked windscreen sooner), so at speed the runners go up the
  windscreen and the sitting drops streak and slide; on a side window the wind drives them across;
- a pane facing the way the car goes catches more rain (`DSF_GlassRainGain`: four times as much head-on at 97 km/h);
- the wipers sweep their arcs clear (`DSF_WiperSince`, `DSF_WiperClear`: the blade swings out and back, easing at the
  ends; behind it the rain lays the drops again within some three seconds in a downpour, more slowly in a drizzle, and
  a thin film shows right behind the blade); where they have swept the snow is gone, and the heater melts it.

A **Dream Surface Vehicle Glass** component (`UDreamSurfaceVehicleGlassComponent`) on the vehicle tells its glass —
the owner's primitives tagged `DreamGlass`, or all of them — how fast it moves (its velocity, or how far it moved, plus
*Extra Velocity*: a parked car shown as if it drove), whether the wipers run (`SetWipers`, *Wiper Period*) and the
*Heater*, through custom primitive data 24..30 (the velocity in each mesh's own frame; seconds per swing, 0 parked; the
time they started; the heater). Where the wipers are on the pane is the material's (group *Vehicle Glass*: `WiperPivot`,
`WiperPivot2` — a pivot in the mesh's frame and the blade's length, 0 none — and `WiperAngles`, from and to, degrees in
the pane: 0 across it, 90 up it); `GlassSnowColor` is the snow's. `M_DreamVehicleGlassDemo` and its instance
`MI_DreamVehicleGlassDemo` (made by the Setup, two wipers on the demo windscreen) show it; the showcase level has two
cars south of the set, one parked and one shown at 60 km/h with its wipers running (the tours' *Car* and *CarGlass*
views). `DreamSurface.VehicleGlass` checks the flow, the rain's gain, the wipers and what the component writes.

## Dispersion

Ice, glass, water and crystal bend blue light more than red, so an edge seen through them, or a crystal's sparkle,
splits into colours. It is drawn with a refractive index (green's) and a **spread**, how far blue's lies above red's
(some 0.005 for ice and water, 0.008 for window glass, 0.044 for diamond). The defaults are a little above ice's, a
faint fringe you find when you look for it; a spread of 0 turns the colour off. All of it runs on a stock engine: no
ray tracing, no engine change. The optics are the shared header's (`DSF_DispersionIors`, `DSF_Refract`,
`DSF_ThroughOffset`, `DSF_Spectral*`, `DSF_CrystalFire`), checked on the CPU by `DreamSurface.Dispersion.*`.

**Samples of the spectrum.** Where the view through ice or glass splits, the scene is read once a sample of the
spectrum, where that sample's ray lands: three samples (red, green and blue, each read whole into its own channel) at
the low and medium quality levels, five at high, seven at epic and cinematic, each then a wavelength between red and
blue whose read is shared out between the channels by its weight, so a fringe runs through the colours of a rainbow
instead of three separate edges (`DSF_SpectralWeight`; every channel's weights sum to one, so what nothing bends shows
as it is). `DreamSurface.Dispersion.Samples` (3, 5 or 7) holds it, set by `r.DreamWorld.Quality` with the weather's
particles (sg.EffectsQuality when it follows the engine), and goes to the materials in the shared collection
(`DDW_SurfaceOptics.x`). The reads happen only where they are needed: a pixel whose view is bent by less than a tenth of
a pixel (a dry patch of a pane, the middle of a face seen head-on) shows the scene straight behind it and reads nothing
more; one whose colours part by less than half a pixel reads once.

**Clear ice, glass, crystal** (`MF_DreamDispersion`, at the end of a translucent material). What lies behind the piece
is seen bent at its surface, each sample by its own index, as far as `DispersionDepth` behind it: the background shifts
toward the surface's normal and at edges and bevels splits into fringes, blue furthest. The piece is then drawn whole
(opacity 1) over that view, its colour and specular scaled by its opacity and the view in its emissive at one minus
it: what the piece at its opacity over the bent view would show, with no negative emissive (a lit material may not
have one). Parameters (group *Dispersion*): `DispersionIor` 1.31, `DispersionSpread` 0.01, `DispersionDepth` 100 cm,
and for the toon look `DispersionToonBands` 0 (the fringes in hard steps, up to this many a side; 0 smooth) and
`DispersionToonStep` 0.04. The material must be translucent (it reads the scene colour; an opaque one does not
compile) and should not also use the engine's Refraction input. What shows through is the scene as drawn, its fog
included, and the piece takes the fog once more over it: nothing near, a little more haze through ice far off. The
demo `M_DreamIceDemo` (pale blue-green, clear, lit per pixel) and its instance `MI_DreamIceToonDemo` (two steps, made
by the Setup) stand in the showcase: icicles on a bar and a block at its foot on the near side of the square, a toon
block in the toon group (the cold tour's *Ice* and *IceToon* views).

**Window and vehicle glass** (`MF_DreamGlassRain`'s *Glass Dispersion* static switch, off by default). Each drop on
the pane is a small lens: what lies behind bends through it by its slope times n − 1, each sample by its own index,
and splits into colour at its rim; a dry flat pane shows nothing (its faces are parallel). On, the pane is drawn over
the drops' bent view as above, so the glass must be translucent; off, nothing of it is compiled, and an opaque glass
keeps working. Parameters (group *Glass Dispersion*): `DropIor` 1.33, `DropDispersion` 0.01, `DropRefraction` 40 cm
(how far behind the pane what the drops show lies), `GlassToonBands` 0, `GlassToonStep` 0.04.
`MI_DreamGlassDispersionDemo` (made by the Setup) turns it on for the showcase's window in the open (the schedule
tour's *Rain_Window* view).

**Frost and rime** (`MF_DreamSurfaceWeather`, `...Terrain`, `...Toon`). They hide what lies behind them, so their fire
is drawn from their own geometry: a crystal (a small point at the middle of one crystal in five; a toon glint dot) has two
facets of its own, sunlight enters by one, is reflected off the face it sits on and leaves by the other, each channel
its own way (`DSF_CrystalExit`). A crystal whose beam reaches the eye takes the colour its prism sends there, so the sparkles
change colour as the eye moves; two facets that are mirror images, or a flat crystal, send white. Only under the sun
(`DDW_SunDir`; none once it has set). The tint goes into the crystal's colour rather than into a light of its own, so
where the geometry lines up a crystal in shadow keeps its tint as well (as a faint colour, lit by the sky). The toon
function colours its glint dots so, each channel set to one of `ToonFireBands` + 1 levels. The cold tour's *Fire* view
looks at sunlit frost. Parameters: in *Tuning the look* above.

The realistic frost's crystals (`DSM_FrostCrystal`) are irregular polygons some centimetre across, each point taking the
nearest of a jittered set of crystal centres in the face's own plane (four looked at), not a grid of squares. Each
crystal tilts the normal its own way for its glint (`DSM_Glints`); most lie nearly flat and a few stand steeply (the
tilt's size the cube of a random number), so sunlit frost is an even white with sparkles in it rather than tiles of
unequal brightness, and where the crystals shrink under a pixel the tilts fade to a fifth (no shimmer far off). The
glints and the fire share the crystals: the fire's points sit at the middle of their crystal.

## Caustics from glass and ice

Sunlight through a glass, an icicle, a block of ice or a crystal ball lands under it bent and focused into bright
lines and a small patch of rainbow. A **Dream Caustic Caster** (`UDreamCausticCasterComponent`) on the piece's actor
makes its static meshes (those tagged `DreamCaustics`, or all of them) throw them; `UDreamSurfaceCausticsSubsystem`
draws the few nearest the view the sun reaches (*Project Settings ▸ Dream Surface ▸ Glass Caustics*: *Caustic Max
Casters* 4, *Caustic Max Distance* 30 m, the sun some degrees up). No ray tracing, no engine change. For each, two small
pictures from the sun's way, square to it (*Caustic Resolution* 256 a side, over *Caustic Footprint* 3 times the
piece's width at the least, wider by *Caustic Reach* 0.6 per cm the scene under it lies from it along the sun's way —
found by a trace against collision when the pictures are taken — up to *Caustic Max Width* 12 m: a low sun's bent light
lands far off): the piece's faces (a proxy of its meshes only the capture sees, `M_DreamCausticNormal`; the capture
takes its world normal from the G-buffer, 10 bits a channel, into half floats) and the scene under it without it (its
depth along the sun's way). Compute passes (`DreamSurfaceCaustics.usf`): the normals smoothed over some eight texels,
only over the face a texel is on and what curves on from it (not across a block's edges); then every texel of the piece
sends its share of the light from 3 x 3 points, the normal at each read between the smoothed texels', once a sample of
the spectrum — 3, 5 or 7 by the quality level, as the ice's dispersion, every wavelength from the same points — each
bent by its own refractive index on the way in and out (`DSF_LensExit`: in by the face the picture shows, out by its
mirror image across the plane square to the sun, a piece about as round on its far side as its near one) to where it
meets the scene below, and adds it there into the channels by its weight; a last pass turns the sums into how much
sunlight lands on each texel against none bent, softened over its neighbours without blurring across the light's
edges further than a texel (so an edge drawn in the texels' steps, as a piece's outline is, comes out smooth), the colours kept only round where the light is focused (more than 1.2 times the sunlight nearby) and falling
back into white where it is spread thin. So a glass ball throws one bright spot, its fringe coloured, in an even
dimmer shade, and a block of ice a sharp-edged window of light, without the contour lines and ripples that 8-bit
normals and one ray a texel left (an oil-film look). A decal along
the sun's way (`M_DreamGlassCaustics`, emissive only, like the water's) throws that on the scene, only where the point
is the scene the map was made on (not on the piece itself, nor on what stands between). The pictures are taken again
when the piece moves, the sun turns a quarter of a degree, or every *Caustic Refresh Seconds* (1). The caster's own
settings: `Ior` 1.5, `Spread` 0.02 (blue's index over red's), `Transmission` 0.9, `Strength` 1, and `bCastShadow`: a
hidden opaque proxy casts the piece's shadow (a translucent piece casts none of its own), so the light lands in shade;
its meshes stop taking decals. The showcase's ice block and a glass ball on a white plinth beside it are casters (the
forced tour's *GlassCaustics* views at noon). `DreamSurface.Caustics.*` checks the light's path through a piece, which
casters are drawn, and that worlds with casters made and destroyed leave no captures, pictures or decals behind. The
light on a surface is taken as on one of *Caustic Surface Albedo* 0.3 (a decal cannot read the surface's own colour;
0.3 is a middling ground, as it physically is), and as the sun goes low it weakens with the sun's height (as the
sunlight on level ground does): on a white plinth in the late afternoon it reads as a faint patch in the shade. Set the
albedo higher and the caustics on pale surfaces are brighter, in a low sun's light too.
