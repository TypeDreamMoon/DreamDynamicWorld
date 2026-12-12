// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamSkyTypes.h"
#include "DreamSkyLayerLook.generated.h"

/**
 * A layer of the sky that can be drawn in a look of its own (FDreamSkyLayerLooks): toon clouds over a realistic sky,
 * say.
 * The sky's look (ADreamSky::CloudLook, or the console's DreamSky.CloudRender.Look) is the look as a whole.
 */
UENUM(BlueprintType)
enum class EDreamSkyLayer : uint8
{
	/** The dome as seen: the physical sky, or the style's gradient. The sky light, the light and the fog keep the
	 *  style's. */
	Dome,
	/** The sky cloud renderer's clouds (ADreamSky::CloudLook). */
	Clouds,
	/** The flat clouds the dome draws (UDreamSkyStyle::FlatClouds): toon in tones, realistic and painted smooth. */
	FlatClouds,
	/** The stars: realistic the catalogue's, toon and painted the style's scatter (UDreamSkyStyle::StarField); the
	 *  Milky Way toon in flat steps, painted soft. */
	Stars,
	/** The aurora: toon and painted in tones, realistic smooth (as the style has it, in tones where its
	 *  Aurora.bStylizedTones asks them and the clouds are not realistic). */
	Aurora,
	/** The lens flare: toon and painted the stylized preset, realistic a natural one (a flare the style has none of
	 *  stays none in any look). */
	LensFlare,
	/** The sun's disk and the moon: toon hard-edged in flat tones, painted feathered and soft, realistic as ever. */
	SunMoon,
	/** Retained for older sky modifiers. Atmospheric optics always use the realistic rendering. */
	Optics UMETA(Hidden),
	Num UMETA(Hidden),
};

/** How one layer of the sky is drawn. */
UENUM(BlueprintType)
enum class EDreamSkyLayerLook : uint8
{
	/** As the style's own settings have it: the look as it was before the layers had looks of their own (the clouds: the
	 *  sky's look). */
	AsStyle,
	/** In the sky's look (ADreamSky::CloudLook, or the console's DreamSky.CloudRender.Look). */
	FollowSky,
	Toon,
	Realistic,
	Painted,
};

/**
 * Each layer's look (EDreamSkyLayer): as the style's own settings have it (the default: the sky as it was), the sky's
 * look, or one of its own. The style's (UDreamSkyStyle::Looks); a sky modifier can set a layer's otherwise
 * (FDreamSkyModifierSettings::Looks), from half way through its fade.
 */
USTRUCT(BlueprintType)
struct DREAMSKY_API FDreamSkyLayerLooks
{
	GENERATED_BODY()

	/** The dome as seen: realistic the physical sky (where the style draws it at all: a grade all gradient has none),
	 *  toon the style's gradient, painted the gradient read along a brush's strokes, washed, with the style's painted
	 *  sky over it where it has one (UDreamSkyStyle::PaintedSky). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook Dome = EDreamSkyLayerLook::AsStyle;

	/** The clouds the sky cloud renderer draws. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook Clouds = EDreamSkyLayerLook::AsStyle;

	/** The flat clouds the dome draws: toon in tones (the style's own, or as many as the clouds' bands), realistic and
	 *  painted smooth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook FlatClouds = EDreamSkyLayerLook::AsStyle;

	/** The stars: realistic the catalogue's, toon and painted the style's scatter; the Milky Way toon in three flat
	 *  steps with hard dust lanes, painted softer and grained. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook Stars = EDreamSkyLayerLook::AsStyle;

	/** The aurora: toon and painted in tones, realistic smooth, whatever the clouds' look. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook Aurora = EDreamSkyLayerLook::AsStyle;

	/** The lens flare: toon and painted the stylized preset, realistic the natural one in place of a stylized one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook LensFlare = EDreamSkyLayerLook::AsStyle;

	/** The sun's disk and the moon: toon a hard edge, flat tones, a hard terminator; painted a feathered edge, softer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook SunMoon = EDreamSkyLayerLook::AsStyle;

	/** Kept for assets and Blueprints that stored an optics look. The renderer ignores this value. */
	UPROPERTY(BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook Optics = EDreamSkyLayerLook::AsStyle;

	/** Whether a style or a modifier can change the way this layer is drawn. */
	static constexpr bool SupportsLook(EDreamSkyLayer Layer)
	{
		return Layer < EDreamSkyLayer::Num && Layer != EDreamSkyLayer::Optics;
	}

	EDreamSkyLayerLook Get(EDreamSkyLayer Layer) const;
	void Set(EDreamSkyLayer Layer, EDreamSkyLayerLook Look);

	/** The look a layer set to Look is drawn in, the sky's look being Sky; unset as the style has it (AsStyle). */
	static TOptional<EDreamSkyCloudLook> Resolve(EDreamSkyLayerLook Look, EDreamSkyCloudLook Sky);
};

/** A layer a sky modifier draws in another look. */
USTRUCT(BlueprintType)
struct DREAMSKY_API FDreamSkyLayerLookOverride
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayer Layer = EDreamSkyLayer::Clouds;

	/** Its look while the modifier is at least half way in (a look does not blend). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook Look = EDreamSkyLayerLook::AsStyle;
};
