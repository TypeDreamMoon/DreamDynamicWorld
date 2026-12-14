// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamWaterHydro.h"
#include "Math/Float16Color.h"

struct FDreamWaterObstacle;
class ADreamWaterSurface;
class ADreamWaterRiver;
class UTexture2D;
class UMaterialInstanceDynamic;

/** A static lookup for the surface shader. All encoded lengths are in the same local metres as UV3. */
struct FDreamWaterFlowGrid
{
	static constexpr int32 Slots = 4;
	static constexpr int32 MaxSide = 128;
	static constexpr int32 MaxInputs = 1024;

	FIntPoint Cells = FIntPoint::ZeroValue;
	FLinearColor Mapping = FLinearColor::Transparent; // min XY, inverse cell size, enabled
	TArray<FLinearColor> Pixels; // four adjacent RGBA32F texels per cell: centre offset XY, radius, count

	bool Build(TConstArrayView<FDreamWaterObstacle> Obstacles, const FBox& WaterBounds);
};

namespace DreamWater::Flow
{
	// Projection onto a receiving sheet. Kept only for the narrow overlaps,
	// including a second projection where both ends can reach the same cell.
	struct FProjection
	{
		FVector2D BedPoint;
		double Elevation;
		float Edge;
		float Depth;
		float Profile;
		int32 Detail = INDEX_NONE; // index of an affected footprint only
	};

	// A point can be affected by several overlapping reliefs. Keep their
	// original order and local coordinates; water depth and speed are live.
	struct FDetailProjection
	{
		FVector2D Local;
		FIntPoint Range; // first, count in the receiving sheet's detail list
	};
}

/** The low-frequency field. Exact CPU evaluation and the material's coarse raster share the same
 *  section interpolation and cylinder bins. Bins are local and survive flow reversals and rebases. */
struct FDreamWaterChannel
{
	FDreamWaterFlowGrid Bins;
	void Invalidate();
	void Prepare(const ADreamWaterSurface& Water);
	bool Evaluate(const ADreamWaterSurface& Water, FVector Position, FDreamWaterHydroSample& Column,
		bool bIgnoreCoast, double* OutBase = nullptr, float* OutCoverage = nullptr) const;
	void Rasterize(const ADreamWaterSurface& Water, TObjectPtr<UTexture2D>& Texture);
	void Bind(const ADreamWaterSurface& Water, UMaterialInstanceDynamic& Material, UTexture2D* Texture) const;
	// Includes signed grid values. A terrain tool can edit samples in place.
	static uint32 BedSignature(const ADreamWaterSurface& Sheet);
	static const ADreamWaterSurface* Receiver(const ADreamWaterSurface& Water, bool bInlet);

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FDreamWaterJunctionTest;
	friend class FDreamWaterDetailJunctionTest;
	friend class FDreamWaterOuterShoreTest;
#endif
	bool Source(const ADreamWaterSurface& Water, FVector Position, FDreamWaterHydroSample& Column,
		bool bIgnoreCoast, double* OutBase, float* OutCoverage) const;

	// Retain the unblended column, even when a high tide currently conceals it.
	// Only the two overlapping strips are revisited by the moving waterline.
	struct FMouth
	{
		int32 Index = 0;
		FVector2D XY = FVector2D::ZeroVector;
		FDreamWaterHydroSample Channel;
		float Base = 0.f;
		uint8 End = 0;
		int32 Reach[2] = {INDEX_NONE, INDEX_NONE};
	};
	struct FGuard
	{
		int32 Index = 0;
		int32 From = 0;
		uint8 End = 0;
	};
	FLinearColor Mapping = FLinearColor::Transparent;
	FIntPoint Size = FIntPoint::ZeroValue;
	TArray<FFloat16Color> Pixels;
	TArray<FLinearColor> Precise; // sparse cubic keys for sub-texel coastal features
	TArray<FMouth> Mouths;
	TArray<DreamWater::Flow::FProjection> Projections;
	TArray<DreamWater::Flow::FDetailProjection> DetailPoints;
	static void CaptureWaves(const ADreamWaterSurface& Water, FVector4f& Phase, FVector2f& Heading);
	TArray<FGuard> Guards;
	// Static outer beds reuse the hydro texture on a standalone shoreline.
	void RasterizeShore(const ADreamWaterSurface& Water, TObjectPtr<UTexture2D>& Texture);
	int32 RemotePools = 0;
	uint32 Revision = 0;
	bool bReady = false;
};
