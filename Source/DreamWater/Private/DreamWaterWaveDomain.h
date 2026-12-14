// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectKey.h"

class ADreamWaterSurface;

/** Stationary world grid. The centre moves only by whole texels when a contact needs more room.
 *  Both resolutions use the same bathymetry, signed current, moving exclusions and time step. */
struct FDreamWaterWaveDomain
{
	void Update(const ADreamWaterSurface& Water, FVector2D Centre, float Pitch, float DeltaSeconds);
	bool HasBarrier(int32 X0, int32 Y0, int32 X1, int32 Y1) const;
	bool Connected(FVector2D From, int32 X, int32 Y) const;
	/** One-sided slopes at a closed face, even when its two samples are wet. */
	FVector3f Read(const TArray<float>& Height, int32 I, float Pitch) const;
	/** Keep interpolation on the same side of a barrier as the closest sample. */
	FVector2f Filter(int32 I, FVector2f Fraction) const;
	void Advance(TArray<float>& Height, TArray<float>& Previous, TArray<float>& Air, bool bLong);

private:
	struct FCell
	{
		float Level = 0.f;
		float Courant2 = 0.f;
		float Damping = 0.f;
		float Wall = 0.f;
		FVector2f Flow = FVector2f::ZeroVector;
		// The left and lower neighbours own the other two coefficients.
		FVector2f Flux = FVector2f::ZeroVector;
		float GridOffset = 0.f;
		bool bNearBank = false;
	};
	struct FMouth
	{
		FObjectKey Key;
		FTransform Pose = FTransform::Identity;
		FVector2D Extent = FVector2D::ZeroVector;
		float Reach = 0.f;
		float Depth = 0.f;
		float Stage = 0.f;
		float Flow = 0.f;
		uint32 Bed = 0;
		bool bVariable = false;

		bool Read(const ADreamWaterSurface* Target, float Length, FVector2D Centre, float Pitch, float Seconds, const FMouth& Old);
	};
	FMouth Outlet, Inlet;
	FVector2D Origin = FVector2D::ZeroVector;
	FTransform Frame = FTransform::Identity;
	TArray<FCell> Cells;
	TArray<uint8> StaticLinks;
	TArray<uint8> Links;
	float Clock = 0.f;
	float LastLevel = 0.f;
	float LastRate = 0.f;
	float LastDepth = 0.f;
	float LastPitch = 0.f;
	uint32 LastBed = 0;
	bool bMoving = false;
	bool bHadBoxes = false;

	void Transport(float* Height, float* Previous, float* Air) const;
};
