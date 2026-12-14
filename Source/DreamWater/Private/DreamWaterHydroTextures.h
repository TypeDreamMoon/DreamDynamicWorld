// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/Float16Color.h"

class ADreamWaterSurface;
class UDreamWaterSubsystem;
class UTexture2D;

namespace DreamWater::Hydro
{
	// Game thread only. A new transient texture is initialized before publication. Subsequent uploads
	// retain an owned copy of the affected rectangle until the render thread has consumed it.
	bool Upload(TObjectPtr<UTexture2D>& Texture, FIntPoint Size, TConstArrayView<FFloat16Color> Values,
		const FIntRect* Dirty = nullptr);

	bool UploadPrecise(TObjectPtr<UTexture2D>& Texture, FIntPoint Size, TConstArrayView<FLinearColor> Values);

	struct FDryMap
	{
		FLinearColor Info = FLinearColor::Transparent;
		TArray<FLinearColor> Pixels;
		void Update(const ADreamWaterSurface& Sheet, TObjectPtr<UTexture2D>& Boxes);
		void Update(const UDreamWaterSubsystem* Water, const FBox& World, TObjectPtr<UTexture2D>& Boxes);
	};
}
