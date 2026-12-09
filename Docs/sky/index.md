---
title: Sky
description: The sky actor, its style, the sky light and per-level overrides.
---

Module `DreamSky`. One actor, `ADreamSky`, draws the sky and drives the scene's lights; `UDreamSkySubsystem` holds the
lighting it works out and the sky modifiers. Its clouds, night sky, optical effects and modifiers each have a page of
their own: [clouds](clouds.md), [night sky](night.md), [light and optics](optics.md),
[modifiers and conditions](modifiers.md), [moments](moments.md), and the air it is made of, [atmosphere](../atmosphere.md).

## The sky actor and its style

The actor owns the lights the sky drives — the sun (the
atmosphere sun, index 0) and the moon, a sky light that captures the dome, a height fog and an unbound post
process for exposure — and a dome drawn by `M_DreamSky` (`DShader/Sky/M_DreamSky.dss`, drawing in
`Shaders/Private/DreamSkyStylized.ush`): gradient, sun and halo, moon with its phase (its lit side shaded as the
moon's dust shades it, evenly bright to the limb at the full; the terminator soft over `MoonTerminatorSoftness`; the
dark side in the earthshine, `MoonEarthshine` of the lit side near the new moon and fading to none at the full; its face
NASA's map of the moon ([the moon's face](night.md#the-moons-face)) or, as far as the style's `MoonFace` is below 1, procedural maria `MoonMaria` (0.45)
darker than its highlands, `DDW_MoonLook`), stars, high cloud and rain shafts; the cumulus are drawn by the [sky cloud renderer](clouds.md). A `UDreamSkyStyle` (default `DS_DreamSkyStylized`)
says how everything looks: colour and intensity curves keyed by the **sun's elevation** (so one style fits any day
length or latitude), the clouds, and the exposure from an EV100 curve — fixed (no eye-adaptation lag when time
jumps) or with eye adaptation held around it. An overcast dims the moon (`OvercastLightDimming`), and the sun too
where the clouds' own shadow does not reach: the sun light is left whole while the sky cloud renderer's shadow takes it
off the ground, so the same clouds do not darken it twice, but the shared parameters' main light (`DDW_MainLight`,
which materials and toon characters read without the light function) is dimmed as before. Translucent materials
lit by the engine's sun light see no light function either (forward-shaded translucency does not sample it), so
under an overcast they get the whole sun: a project's translucent material that should darken with the weather can
use an unlit or custom-lit model and light itself from `DDW_MainLight` (direction in rgb, illuminance in a, already
dimmed for the overcast) and `DDW_MainLightColor` instead.

The lighting eases while the clock runs — a toon ramp reading the main light never flickers across its
threshold — and snaps when the clock jumps. The directional lights turn only after the sun moved
`LightRotationThreshold` degrees (moving a light invalidates cached shadows); the sun is set black, not
hidden, at night, so it costs nothing and anything that asks "where is the sun" still finds it. After dark the
moon light takes over; when the moon is down a stand-in opposite the sun keeps a main light (stylized
default, `bNightLightAlwaysUp`).

## Sky light

The sky light takes its light from the dome captured in real time (`SkyLightSource`, by default),
or captured again only when the sky has changed enough (`CaptureWhenChanged`, as `bRealTimeSkyCapture` off), or --
for low end and mobile, with no capture at all -- from a cubemap: `Cubemap` a fixed one (`SkyLightCubemap`, the
engine's daylight cubemap if none) at the style's sky light intensity, or `TintedCubemap` one tinted by the sky's
ambient light and as bright as it (a plain white cube Setup makes, `T_DreamSkyWhiteCube`, if none: a neutral cubemap
takes the tint best), the ground below it the sky's ambient ground; `SkyLightCubemapScale` scales either.
`DreamSky.SkyLightSource 0..3` overrides it (a device profile or a quality setting).

Reflection captures (sphere and box) built in a level with this sky keep its sky black. With a sky light in the
scene that is not static, the engine leaves out of a capture whatever lies farther than the sky light's
`SkyDistanceThreshold` (1.5 km by default), and the dome is far beyond it; at run time the sky light fills those parts
in, so a reflection shows the sky as it should. Keep the sky's own sky light: a static one put in its place captures
only what is static, the dome left out, and its light and the reflections would then hold a black sky.

## Per level

The actor's panel shows only what is worth setting: the style, the clock, the clouds, and this
level's **overrides**, in four groups — Clouds (cover, scale, base altitude, drift, how fast they form, the hour's
effect, erosion, detail, cirrus, storm darkening, visibility, and the realistic and painted looks' extinction, glow,
base glow, painted tones, edge softness and ground shadow), Sun
and Moon (intensity, source angle, shadow distance and cascades, contact shadows, volumetric scattering, the
disks), Sky Light and Fog (intensity, fog density, falloff, opacity, start, volumetric fog) and
Exposure (mode, compensation, the eye's range and speed). Tick a setting to use it; the style stays the preset
other levels share. The components the sky drives are still in the component tree, though it rewrites most of
what they hold every frame.
