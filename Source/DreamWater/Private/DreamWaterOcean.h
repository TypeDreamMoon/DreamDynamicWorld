// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace DreamWaterMesh { struct FGeometry; }

namespace DreamWaterOcean
{
	/** A single continuous grid. Its dense region is anchored to the shore, independent of both eyes. */
	bool BuildOcean(FVector2D Extent, float Spacing, float NearRadius, FVector2D RegionCenter, DreamWaterMesh::FGeometry& Out);
}
