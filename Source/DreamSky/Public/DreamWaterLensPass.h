// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FRDGBuilder;
class FSceneView;
struct FPostProcessMaterialInputs;
struct FScreenPassTexture;

namespace DreamSky::WaterLens
{
	// Copied into the view, never shared between eyes or retained as a world-wide splash.
	struct FFilm
	{
		static FName GetFName()
		{
			static const FName Name(TEXT("DreamWater.ExitFilm"));
			return Name;
		}

		FVector4f Film; // 0..4 phase, amount, projected gravity across the lens, seed
		FVector4f Plane; // same near-plane test as the light shafts
		int32 Quality;
	};

	// Global shader types register with the other lens effects during PostConfigInit.
	DREAMSKY_API FScreenPassTexture Draw(FRDGBuilder& GraphBuilder, const FSceneView& View,
		const FPostProcessMaterialInputs& Inputs, FFilm Settings);
}
