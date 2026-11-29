// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ScreenPass.h"

class FRDGBuilder;
class FSceneView;
class UDreamLensSplashSubsystem;
class UDreamSkyStyle;
struct FPostProcessMaterialInputs;

namespace DreamSky::LensSplash
{
	constexpr int32 MaxSplats = 32;

	/** What the game thread handed over of the splats on the lens (UDreamLensSplashSubsystem) and their look (FDreamSkyLensSplash). */
	struct FSettings
	{
		bool bEnabled = false;
		int32 Count = 0;
		/** Each: xy where (0..1 across and down the view), z radius (a share of the view's height), w kind (EDreamLensSplash). */
		FVector4f Splats[MaxSplats];
		/** Each: x how thick it shows (0..1), y its seed. */
		FVector4f SplatLooks[MaxSplats];
		/** x how far water bends the picture, y mud's opacity. */
		FVector4f Look = FVector4f(1.0f, 0.9f, 0.0f, 0.0f);
		FVector4f MudTint = FVector4f(0.2f, 0.15f, 0.1f, 0.0f);
		FVector4f SnowTint = FVector4f(1.0f, 1.0f, 1.0f, 0.0f);
	};

	/** The settings for this frame (game thread); Splashes may be null. */
	void MakeSettings(FSettings& Out, const UDreamSkyStyle& Style, const UDreamLensSplashSubsystem* Splashes);

	/** The splats over the finished picture (DreamSkyLensSplash.usf), into the pass's output. */
	FScreenPassTexture AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FSettings& Settings);
}
