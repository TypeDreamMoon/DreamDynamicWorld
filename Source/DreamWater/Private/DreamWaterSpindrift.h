// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamWaterSprayComponent.h"

class ADreamWaterSurface;

namespace DreamWater::Spindrift
{
	constexpr float Lifetime = .88f;

	/** A droplet under gravity and linear air drag. Positions are relative to the launch point. */
	struct FFlight
	{
		FVector3f Offset;
		FVector3f Velocity;
	};

	FFlight Flight(FVector2f Air, FVector3f Launch, float Seconds, float Response);
	float Envelope(float Age);
}

/** One visual field per water body, shared by every local view. Never feeds gameplay or the contact solver. */
struct FDreamWaterSpindrift
{
	static constexpr int32 Limit = 32;
	void Append(const ADreamWaterSurface& Water, TArray<FDreamWaterSheet>& Sheets, float Gain);
	void Reset();
	int32 Num() const { return Jets.Num(); }
	uint32 Emitted() const { return LaunchCount; }

private:
	friend class FDreamWaterSpindriftTest;
	bool Advance(double Now);
	bool Launch(const ADreamWaterSurface& Water, FVector At, FVector2f Air, float Seed);

	TArray<FDreamWaterSheet> Jets;
	TOptional<double> Previous;
	double Residual = 0.;
	uint32 Batch = 0;
	uint32 LaunchCount = 0;
};
