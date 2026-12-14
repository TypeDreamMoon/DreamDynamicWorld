// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamWaterCoast.h"

class ADreamWaterSurface;
struct FDreamWaterHydroSample;

// Refine only the thin run-up strip. This pass is shared by column
// queries and the parallel pressure solve, with no camera-dependent data.
namespace DreamWater::Strand
{
	// A mouth can retain the geometric reach (first, count) for later
	// tides. It must include dry, still and temporarily submerged marks.
	void Apply(TConstArrayView<FDreamWaterShoreDetail> Details, const FTransform& Frame,
		FVector2D Local, FDreamWaterHydroSample& Column, FIntPoint* OutRange = nullptr);

	// A lobe gives up and takes back water as a single front runs past.
	// Its history samples the incident wave only, never its own ripples.
	struct FContacts
	{
		struct FTrace
		{
			float Fraction = 0.f;
			float Pending = 0.f;
			float Delay = 0.f;
			uint32 Shape = 0;
			bool bPrimed = false;
		};
		TArray<FTrace> Traces;
		float Elapsed = 0.f;
		void Advance(ADreamWaterSurface& Surface, float DeltaSeconds);
	};
}
