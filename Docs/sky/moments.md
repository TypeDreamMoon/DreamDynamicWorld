---
title: Sky moments
description: A sky modifier played for a while — a quest done, a memory, a boss — and the ways to start one.
---

A sky moment is a [sky modifier](modifiers.md) played for a while: it fades in, stays, and fades out by itself. A
quest done brings a rainbow for eight seconds, a memory gives the sky a toon look, a boss comes in under an eclipse
with the sun held in front of the view. Everything here is off until a modifier asks for it: a project that plays no
moment draws the sky exactly as before.

## What a moment can change

Beyond what any sky modifier changes (the lights, the exposure, the fog, the dome, the clouds; see
[modifiers](modifiers.md)), its *Settings* hold three things made for moments:

* **Directing** — effects to direct otherwise than the style does, each in a tier: *Realistic* (as the world allows
  it: the weather, the place and the day), *Enhanced* (more readily and a little stronger, but only where it could
  be), *Artistic* (the weather, the latitude and the day's draw not asked, placed and sized for the picture) or
  *Custom* (the fields as set). The sky takes each effect the modifier's share of the way to its tier
  (`GetDirected`). A rainbow in the artistic tier stands opposite the sun whatever the weather.
* **Looks** — choose *Toon*, *Realistic*, *Painted*, *FollowSky* or *AsStyle* for the dome, volumetric clouds,
  flat clouds, stars, aurora, lens flare, and sun and moon. *FollowSky* follows the sky's overall look. *AsStyle*
  uses the layer's own settings. A look changes halfway through the modifier's fade or dissolves pixel by pixel over
  its *Look Dissolve Seconds* (below). When several modifiers set one layer, the last
  one in effect that is at least half way in wins (`GetLayerLook`). [Atmospheric optics](optics.md) stay realistic
  throughout. A saved `Optics` override has no effect and cannot start or restart a dissolve.
* **Sun Place** — where to hold the sun: its bearing (clockwise from north, *Compass*, or from where the view looks,
  *FromView*, turning as it turns) and its height above the horizon. The light, the shadows and everything that reads
  the sun go with it, the modifier's share of the way. With *Pause Clock* the world's clock stands still while the
  modifier is in the stack and runs on once it has faded out.

And on the asset itself: *Priority* (the higher goes on later), *Max Alpha*, *Fade In Seconds*, *Hold Seconds* (how
long it stays in full before it fades out by itself; 0 until removed), *Fade Out Seconds*, the fade's shape, and
*Look Dissolve Seconds*.

## Starting one

| From | How | Kept in a save |
|---|---|---|
| C++ or Blueprint | `UDreamSkySubsystem::PlayMoment(Modifier, HoldSeconds, FadeInSeconds)` (below 0: the asset's own; a hold of 0 stays until `RemoveModifier`). `OnMoment` tells when it has faded in, begun to fade out, and ended. | yes |
| Blueprint, waiting | *Play Sky Moment* — an async node with *Faded In*, *Fading Out* and *Ended* pins. | yes |
| C++ or Blueprint, by hand | `AddModifier` / `RemoveModifier` / `SetModifierAlpha` ([modifiers](modifiers.md)). | yes |
| A place | `ADreamSkyMomentVolume` (box or sphere). *Follow*: in full inside, fading out over *Blend Distance* outside. *Play On Enter*: played once the view is inside, its fades and hold running whether the view stays or not. *Once*: only the first time in a play. | no (the place gives it again) |
| A cinematic | The **Sky** track in a level sequence (*+ Track ▸ Dream World*): each section holds its modifier at *Weight* times the section's easing, its priority raised by *Base Priority* (1000, plus the row) over the game's own. Scrubbing takes it where the time says. See [Sequencer](../sequencer.md). | no |
| The weather | A weather preset's *Sky Modifier*, held at that weather's weight at the view. | no |
| A condition | The sky actor's *Conditional Modifiers* (an hour window, weather values, indoors) — see [by condition](modifiers.md#by-condition). | no |

### Every day at a set hour

There is no separate scheduler: the world clock's time events start a moment as well as anything else. Register a
name for an hour, and play the moment when the clock passes it — each day, in the frame it passes:

```cpp
// Once, at begin play:
UDreamWorldSubsystem* Clock = GetWorld()->GetSubsystem<UDreamWorldSubsystem>();
Clock->RegisterTimeEvent(TEXT("EveningBell"), 18.0f);
Clock->OnTimeEvent.AddDynamic(this, &AMyBell::OnTimeEvent);

void AMyBell::OnTimeEvent(FName Name, float Hour)
{
	if (Name == TEXT("EveningBell"))
	{
		GetWorld()->GetSubsystem<UDreamSkySubsystem>()->PlayMoment(EveningMoment);
	}
}
```

In Blueprint: *Register Time Event* on the Dream World subsystem, bind *On Time Event*, and *Play Sky Moment* from it.
Registering the same name again moves it to the new hour.

## How they stack

The stack goes on lowest priority first, each modifier over the eased lighting and before a lightning flash. Every
source keeps its own entries — a script, the weather, the sky actor's conditions, a moment volume, a sequence — so
one modifier from two sources is two entries; one modifier held twice by one source goes on once, at the larger
strength. The script's entries are kept in world snapshots, mid-fade; the others are given again by what holds
them. The *Moments* page of the Dream World panel lists the stack as it stands, and a card's *why* names the moment
that directs its effect.

## The looks' dissolve

With *Look Dissolve Seconds* above 0, a layer whose look the modifier changes dissolves into the new look pixel by
pixel over that time (an ordered pattern that moves every frame, so no grid stays on screen), and back the same way
when the modifier goes. Both looks are drawn meanwhile, the clouds marching only the share of their rays each look
needs, so it costs about what the two looks cost together for that share. Measured at 1920×1080 on the test
machine, every layer at once from toon to painted, held half way: the cumulus 2.33 ms against 2.04 ms in the old
look and 2.29 ms in the new; the dome 0.22 ms against 0.19 and 0.20; the screen pass 0.11 ms against 0.10. Once the
dissolve is over the clouds draw nothing of it; the dome still carries it, with the sun's ways, at about 0.01 ms
(measured at noon: 0.172 ms against 0.161–0.163 ms before either), dissolving or not.

The lens flare is light added over the picture, so it crosses over instead: the flare in the look it comes from fades
out as the one in the new look fades in (toon and painted draw it stylized, realistic in the style's own preset), with
no pattern to show grain in its glow. Both are drawn while it lasts; at 960×540, natural to stylized held half way, the
flare pass took 0.095 ms against 0.085 ms natural and 0.062 ms stylized. A preset forced from the console
(`DreamSky.LensFlare.Preset`) holds through a dissolve.

## The sample moments

`UnrealEditor-Cmd <project> -run=DreamDynamicWorldSetup -MomentSamples` writes three to
`/DreamDynamicWorld/Showcase/Moments/`:

| Asset | What it does | Priority | Fade in / hold / out |
|---|---|---|---|
| `DSM_MomentQuestRainbow` | A rainbow in the artistic tier, whatever the weather. | 10 | 2 s / 8 s / 4 s |
| `DSM_MomentMemory` | All adjustable layers toon, the colours drawn back (saturation 0.6), dissolving in and out over 2 s. | 20 | 2 s / until removed / 2 s |
| `DSM_MomentBossEclipse` | A total eclipse, directed in full; the sun held 15° up straight ahead of the view; the clock stopped. | 30 | 4 s / until removed / 4 s |

Try one in a running game: `DreamSky.Modifier.Add /DreamDynamicWorld/Showcase/Moments/DSM_MomentQuestRainbow`.

## Console

| Command | |
|---|---|
| `DreamSky.Modifier.Add <asset path> [seconds]`, `.Remove`, `.Alpha`, `.Clear`, `.List` | The script's stack ([modifiers](modifiers.md)). |
| `DreamSky.LookDissolveSeconds <s>` | Every change of a layer's look, the style's too, dissolves over this long; -1 (default) as the modifiers ask. |
| `DreamSky.LookDissolveHold <0..1>` | Holds a dissolve under way at this share of the pixels in the new look, to look at it or measure it; -1 (default) it runs on. |
| `DreamSky.CloudRender.Look <0..2>` | The sky's own look (toon, realistic, painted) for the layers that follow it; -1 the sky actor's. |
