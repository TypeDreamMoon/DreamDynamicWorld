#pragma once

#include "CoreMinimal.h"
#include "DreamSkyDirecting.h"

/** What the sky asks before it shows a directed effect: each a share 0..1 it lets through (FDreamSkyWhy). */
enum class EDreamSkyWhy : uint8
{
	/** Its own switch (bEnabled), or a strength of 0. */
	Switch,
	/** A console variable sets it (0: off). */
	Forced,
	/** The sky's detail level (DreamSky.SkyDetail) leaves it out. */
	Quality,
	/** The day's draw of the rarer optics (OpticsDays). */
	Today,
	/** Its hours: the light up for what the light makes, the dark for the night's. */
	Hours,
	/** The rainbow's centre, opposite the light, too far under the horizon: the light stands too high. */
	LightHigh,
	/** The sun pillar's light not low enough (or set too far). */
	LightNotLow,
	/** No rain or fog in the air at the view. */
	Rain,
	/** The clouds before the light. */
	CloudsOnLight,
	/** No sheet of high cloud. */
	HighCloud,
	/** No ice in the air: no high cloud, nor cold fog or snow. */
	Ice,
	/** A closing overcast hides the light. */
	Overcast,
	/** The place: the latitude (or the aurora's ArtisticPresence), or a modifier's look. */
	Presence,
	/** The haze and the cloud hiding the night sky. */
	NightThrough,
	/** The moon's light washing it out. */
	Moonlight,
	/** A city's light washing it out. */
	CityLight,
	/** The night sky's own brightness in the look now (its stars, its intensity): the day's sky over it. */
	SkyBright,
	/** Under the horizon. */
	BelowHorizon,
	/** By day, as the style's MoonByDay says. */
	MoonByDay,
	/** The moon's phase: little of it lit. */
	Phase,
	/** No fog to show it on (the glory). */
	Fog,
	/** No clouds below, or the view not over their base (the glory). */
	CloudsBelow,
	/** The air not clean enough (the green flash). */
	CleanAir,
	/** No sea horizon on the sky (the green flash: ADreamSky::bSeaHorizon). */
	SeaHorizon,
	/** Not the moment the sun's last or first sliver shows (the green flash; none while the clock stands still). */
	SunsetWindow,
	/** No eclipse now: when one comes stays the sun's and the moon's (or a sky modifier's); no tier makes one. */
	EclipseNow,
	/** Too little of the sun covered to darken the sky, or of the moon in the umbra to turn it copper. */
	Covered,
	/** Not near totality: the corona and the stars come only then. */
	Totality,
	/** The air not hot enough (the shimmer). */
	AirHeat,
	/** The ground not hot enough (the road mirage). */
	GroundHeat,
	/** Cloud or rain: the heat's shimmer wants clear dry air. */
	ClearDry,
	/** The sun not high enough to heat the air and the ground. */
	SunHigh,
	/** No ice near the ground: no cold fog or snow in the cold (the light pillars). */
	GroundIce,
	Num
};

/**
 * Why a directed effect shows as much as it does now: the shares the sky's update let it through, as that update
 * reckoned them (UDreamSkySubsystem::GetWhy) -- not a second reckoning. A share it did not ask stays 1.
 */
struct FDreamSkyWhy
{
	/** How much of it shows, 0..1 (before its own strength). */
	float Shown = 0.0f;
	/** Whether the sky's update has written it. */
	bool bKnown = false;
	/** Whether a sky modifier directs it now. */
	bool bModified = false;
	/** Whether the sky shows it for a preview (UDreamSkySubsystem::SetPreview). */
	bool bPreview = false;
	/** The moment (a sky modifier) that directs it now, the one on top where several do; none while none does. */
	FName Moment;
	/** How far that moment has faded in, 0..1. */
	float MomentAlpha = 0.0f;
	/** Whether that moment waives the world's conditions for it: it shows whatever they are, as far as it has faded in. */
	bool bMomentShows = false;
	/** Whether that moment puts it in another tier (MomentTier) than the style's. */
	bool bMomentTier = false;
	EDreamSkyEffectMode MomentTier = EDreamSkyEffectMode::Real;
	/** Whether, for the rainbow, the rain is asked along the weather map as well (the shader's), not only at the view. */
	bool bRainOnMap = false;
	/** Whether, for the iridescence, the thin cloud near the sun it needs is still to be found (the shader's). */
	bool bThinCloudInShader = false;
	/** Whether, for the light pillars, the bright lights they stand over are still to be found (the glare pass's). */
	bool bLightsInShader = false;
	float Shares[int32(EDreamSkyWhy::Num)];

	FDreamSkyWhy() { Begin(); bKnown = false; }

	/** Starts this update's: all let through. */
	void Begin()
	{
		bKnown = true;
		bRainOnMap = false;
		bThinCloudInShader = false;
		bLightsInShader = false;
		Shown = 0.0f;
		for (float& Share : Shares)
		{
			Share = 1.0f;
		}
	}
	void Set(EDreamSkyWhy Why, float Share) { Shares[int32(Why)] = FMath::Clamp(Share, 0.0f, 1.0f); }
	float Get(EDreamSkyWhy Why) const { return Shares[int32(Why)]; }
};
