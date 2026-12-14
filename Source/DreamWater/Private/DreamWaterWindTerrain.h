// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct FDreamWaterCoastRuntime;

namespace DreamWater::Coast
{
	/** One wind update's exposed bed, independent of the cameras and the wind direction. */
	class FWindTerrain
	{
	public:
		explicit FWindTerrain(const FDreamWaterCoastRuntime& Runtime);

		/**
		 * Bend the incident wind (cm/s) around exposed banks and into their wake.
		 * Point is in world XY cm relative to the surface origin, like Runtime.Point().
		 * The input includes DreamWind's terrain response. Authored masks apply separately.
		 */
		FVector2D Apply(FVector2D Point, FVector2D Incident) const;

	private:
		// Cell centres occupy [1, N]. A zero border lets the last cell fade to open air.
		TArray<float> Relief;
		FVector2D Centre = FVector2D::ZeroVector;
		FVector2D CellsPerCm = FVector2D::ZeroVector;
		int32 Stride = 0;
		float Peak = 0.f;
	};
}
