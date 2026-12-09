// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamSkyDirecting.generated.h"

/**
 * How far an effect of the sky keeps to what the world allows it: as the world has it, more readily, as the picture
 * asks for it, or as set by hand. The colours stay the physical ones in every tier: the tiers decide only whether it
 * shows, where and how large and bright.
 */
UENUM(BlueprintType)
enum class EDreamSkyEffectMode : uint8
{
	/** As the world allows it: the weather, the place and the day. */
	Real UMETA(DisplayName = "Realistic"),
	/** More readily than the world allows and a little stronger, but only where it could be: the effect's own preset. */
	Enhanced,
	/** As the picture asks for it: the weather, the latitude and the day's draw not asked, placed and sized for the
	 *  picture -- still only in the hours it can be seen in. The effect's own preset. */
	Art UMETA(DisplayName = "Artistic"),
	/** The fields as they are set. */
	Custom,
};

/** What an effect's place is given against. */
UENUM(BlueprintType)
enum class EDreamSkyPlaceFrame : uint8
{
	/** Where the world puts it. */
	Physical,
	/** Against the main light: bearing from the light's (or the point opposite it, for what stands opposite it). */
	FromLight,
	/** Against the world: bearing from north. Only the moon, the aurora and the Milky Way have one; the rest read it as
	 *  FromLight. */
	Compass,
};

/** The effects a style directs (each with its own FDreamSkyDirecting). */
UENUM(BlueprintType)
enum class EDreamSkyDirected : uint8
{
	Rainbow,
	Moon,
	Aurora,
	/** The ice halos: the 22 and 46 degree halos, the sun dogs, the circumzenithal arc and the corona. */
	Halos,
	SunPillar,
	/** The meteors: their rate and the shower's radiant. */
	Meteors,
	/** The Milky Way: its wash by the moon, the city and the air, and where its core stands (the stars turned with it). */
	MilkyWay,
	/** The glory round the point away from the light, on fog or on the clouds below. */
	Glory,
	/** The iridescent colours of thin cloud near the sun. */
	Iridescence,
	/** Noctilucent clouds in the deep twilight. */
	Noctilucent,
	/** The green flash on the sun's last (or first) sliver. */
	GreenFlash,
	/** Solar and lunar eclipses: how they darken the sky and redden the moon. */
	Eclipse,
	/** The hot air's shimmer and the road mirage. */
	HeatHaze,
	/** The light pillars over lamps in the icy cold. */
	LightPillars,
	Num UMETA(Hidden),
};

/** How a directed moon shows while the sun is up (the dusk takes it over to its directing). */
UENUM(BlueprintType)
enum class EDreamSkyMoonByDay : uint8
{
	/** Not drawn while the sun is up. */
	Hidden,
	/** As large and as bright as the world's own moon while the sun is up. */
	TrueSize,
	/** As directed, day and night. */
	AsDirected,
};

/**
 * One effect's directing: its tier (Mode) and, in the Custom tier, the three kinds of change it is given -- whether the
 * world's conditions are asked (the gate), where it stands (the place) and how large and bright it is (the scale).
 * The Enhanced and Artistic tiers are the effect's presets (Preset), shown in the fields; the Realistic tier changes
 * nothing.
 */
USTRUCT(BlueprintType)
struct DREAMSKY_API FDreamSkyDirecting
{
	GENERATED_BODY()

	/** Its tier: Realistic, Enhanced or Artistic (the effect's own, shown in the fields and not edited there), or Custom
	 *  (the fields as they are set). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing")
	EDreamSkyEffectMode Mode = EDreamSkyEffectMode::Real;

	/** How much more readily the world lets it show: what the conditions allow (0..1) times this, held at 1. Above 1
	 *  (or with anything waived) the day's draw of the rarer optics (OpticsDays) is not asked. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing|Gate", meta = (EditCondition = "Mode == EDreamSkyEffectMode::Custom", ClampMin = "1", UIMax = "10"))
	float Gain = 1.0f;

	/** How far the world's conditions (the weather, the latitude, the day's draw) are not asked at all, 0 .. 1: at 1 it
	 *  shows as Presence says whatever they are. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing|Gate", meta = (EditCondition = "Mode == EDreamSkyEffectMode::Custom", ClampMin = "0", ClampMax = "1"))
	float Waive = 0.0f;

	/** How present it is where the conditions are not asked (Waive), 0 .. 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing|Gate", meta = (EditCondition = "Mode == EDreamSkyEffectMode::Custom", ClampMin = "0", ClampMax = "1"))
	float Presence = 1.0f;

	/** Whether it still keeps to the hours it can be seen in, however much is waived: what the light makes only with the
	 *  light up, a night's only in the dark. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing|Gate", meta = (EditCondition = "Mode == EDreamSkyEffectMode::Custom"))
	bool bKeepSeeable = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing|Place", meta = (EditCondition = "Mode == EDreamSkyEffectMode::Custom"))
	EDreamSkyPlaceFrame Frame = EDreamSkyPlaceFrame::Physical;

	/** Degrees clockwise, from what Frame gives (each effect says which way it reads it). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing|Place", meta = (EditCondition = "Mode == EDreamSkyEffectMode::Custom", ClampMin = "-180", ClampMax = "180"))
	float Azimuth = 0.0f;

	/** Degrees above the horizon (each effect says what of it stands there). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing|Place", meta = (EditCondition = "Mode == EDreamSkyEffectMode::Custom", ClampMin = "-90", ClampMax = "90"))
	float Elevation = 0.0f;

	/** How large it is drawn, times its own size. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing|Scale", meta = (EditCondition = "Mode == EDreamSkyEffectMode::Custom", ClampMin = "0.1", UIMax = "10"))
	float Size = 1.0f;

	/** How bright (or, for what comes and goes, how often) it is, times its own. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing|Scale", meta = (EditCondition = "Mode == EDreamSkyEffectMode::Custom", ClampMin = "0", UIMax = "4"))
	float Strength = 1.0f;

	/** How much it shows of what the world's conditions allow (Physical, 0..1): raised by Gain, then toward Presence as
	 *  far as Waive. */
	float Gate(float Physical) const;

	/** What the day's draw of the rarer optics (Drawn, FDreamSkyOpticsDays::Draw) leaves of it: all of it once the gate
	 *  is directed at all (Gain over 1, or anything waived). */
	float Today(float Drawn) const;

	/** Whether it changes nothing: the world's own gate, place and scale. */
	bool IsPhysical() const;

	/** The directing in effect for Effect: nothing changed (Realistic), the effect's preset (Enhanced, Artistic) or these
	 *  fields (Custom). */
	FDreamSkyDirecting Resolve(EDreamSkyDirected Effect) const;

	/** The fields of one of Effect's tiers (a Custom tier: nothing changed). */
	static FDreamSkyDirecting Preset(EDreamSkyDirected Effect, EDreamSkyEffectMode Mode);

	/** The tier's fields written into these, for the panel to show (a Custom tier's are left as they are). */
	void ShowPreset(EDreamSkyDirected Effect);

	/**
	 * A share of the way from A to B: the numbers along it, the place's frame and bKeepSeeable at the halfway (the
	 * place's bearing and height with the frame when the two frames differ).
	 */
	static FDreamSkyDirecting Blend(const FDreamSkyDirecting& A, const FDreamSkyDirecting& B, float Alpha);
};

/** One effect's directing, as a sky modifier sets it (FDreamSkyModifierSettings::Directing). */
USTRUCT(BlueprintType)
struct DREAMSKY_API FDreamSkyDirectingOverride
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing")
	EDreamSkyDirected Effect = EDreamSkyDirected::Rainbow;

	/** Its tier (and in the Custom tier its fields), toward which the modifier takes the style's as it fades in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Directing")
	FDreamSkyDirecting Directing;
};
