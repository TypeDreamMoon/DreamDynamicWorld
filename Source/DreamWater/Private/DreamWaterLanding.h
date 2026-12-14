// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct FDreamWaterRipples;
struct FDreamWaterCrest;

namespace DreamWater::Landing
{
	// Keep the trajectories bit-for-bit independent of view order and use the
	// same samples when a cluster strikes the surface on the game thread.
	inline float Variate(float Seed, int32 Index)
	{
		uint32 Bits = uint32(Seed * 65536.f) ^ (uint32(Index) * 0x9e3779b9u);
		Bits = (Bits ^ (Bits >> 16)) * 0x7feb352du;
		Bits = (Bits ^ (Bits >> 15)) * 0x846ca68bu;
		return float((Bits ^ (Bits >> 16)) >> 8) * (1.f / 16777216.f);
	}

	struct FReturn
	{
		FVector2f Offset = FVector2f::ZeroVector;
		float Seconds = 0.f;
		float Radius = 0.f;
		float Strength = 0.f;
	};

	bool ReturnOf(const FDreamWaterCrest& Crest, int32 Index, FReturn& Out);
	void Deposit(FDreamWaterRipples& Tile, float DeltaSeconds);
}
