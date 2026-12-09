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
	 *  toon and painted the style's gradient (a painted dome of its own is to come). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook Dome = EDreamSkyLayerLook::AsStyle;

	/** The clouds the sky cloud renderer draws. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Looks")
	EDreamSkyLayerLook Clouds = EDreamSkyLayerLook::AsStyle;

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
