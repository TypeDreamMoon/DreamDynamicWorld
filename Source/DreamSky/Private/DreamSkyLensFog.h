// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ScreenPass.h"

class FRDGBuilder;
class FSceneView;
class UDreamSkyStyle;
class UDreamSkySubsystem;
struct FPostProcessMaterialInputs;

namespace DreamSky::LensFog
{
	/** What the game thread decided for the frame's mist on the lens (FDreamSkyLensFog, UDreamSkySubsystem::GetLensFog). */
	struct FSettings
	{
		bool bEnabled = false;
		/** x how misted (0..1, times the style's intensity), y how far it blurs, z how far it whitens. */
		FVector4f Fog = FVector4f(0.0f, 1.0f, 0.55f, 0.0f);
		FVector4f Tint = FVector4f(1.0f, 1.0f, 1.0f, 0.0f);
	};

	/** The settings for this frame (game thread). */
	void MakeSettings(FSettings& Out, const UDreamSkyStyle& Style, const UDreamSkySubsystem& Sky);

	/** How thick the mist is drawn now: the lens's (or DreamSky.LensFog.Amount) times the style's intensity (or
	 *  DreamSky.LensFog). 0: not drawn. */
	float Strength(const UDreamSkyStyle& Style, const UDreamSkySubsystem& Sky);

	/** The mist over the finished picture (DreamSkyLensFog.usf), into the pass's output. */
	FScreenPassTexture AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FSettings& Settings);
}
