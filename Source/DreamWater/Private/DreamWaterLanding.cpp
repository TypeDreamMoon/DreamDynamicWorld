// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterLanding.h"
#include "DreamWaterRipples.h"

namespace DreamWater::Landing
{
	bool ReturnOf(const FDreamWaterCrest& Crest, int32 Index, FReturn& Out)
	{
		if (!Crest.bReturnSpray || Crest.Gravity < 1.f || Crest.Weight < 0.025f || Index < 0 || Index >= 28) { return false; }
		const float A = Variate(Crest.Seed, Index * 4 + 10);
		const float B = Variate(Crest.Seed, Index * 4 + 11);
		const float C = Variate(Crest.Seed, Index * 4 + 12);
		const float D = Variate(Crest.Seed, Index * 4 + 13);
		const float Launch = Crest.EjectionSpeed();
		const float Flight = 2.f * Launch * (0.78f + 0.76f * A) / Crest.Gravity;
		if (Flight < 0.08f) { return false; }
		Out.Seconds = 0.046f * B + Flight;
		Out.Offset = Crest.Forward * ((B - 0.26f - 0.59f * Crest.Stern) * Launch * Flight + (D - .5f) * 1.21f * Crest.Size)
			+ Crest.Out * ((0.68f + 0.85f * C) * Launch * Flight);
		// The spray renderer fades the fan at this radius. Keep a return in
		// the safe part of its original tile so it cannot shift an old tail.
		if (Out.Offset.SizeSquared() >= FMath::Square(4.f * Crest.Size)) { return false; }
		Out.Radius = FMath::Clamp(0.58f * Crest.Size, 11.5f, 19.f);
		Out.Strength = FMath::Min(.44f, (.185f + .285f * D) * Crest.Weight);
		return true;
	}

	void Deposit(FDreamWaterRipples& Tile, float DeltaSeconds)
	{
		if (!Tile.Active() || DeltaSeconds <= 0.f || DeltaSeconds > .5f) { return; }
		// Two representative clusters, irrespective of view count. A clear
		// displacement has no hull speed, so it cannot produce grandchildren.
		constexpr float MaxOffset = FDreamWaterRipples::Span * .292f;
		const float Idle = Tile.Idle;
		for (const FDreamWaterCrest& Crest : Tile.GetCrests())
		{
			if (!Crest.bReturnSpray || Crest.Age > .87f + DeltaSeconds) { continue; }
			for (const int32 I : { 3, 19 })
			{
				FReturn Drop;
				if (!ReturnOf(Crest, I, Drop) || Drop.Seconds > Crest.Age || Drop.Seconds <= Crest.Age - DeltaSeconds) { continue; }
				const FVector2f At = Crest.Origin + Drop.Offset;
				if (FMath::Max(FMath::Abs(At.X), FMath::Abs(At.Y)) > MaxOffset) { continue; }
				FDreamWaterContact Clear;
				Clear.Radius = Drop.Radius;
				Tile.Impulse(Tile.Origin + FVector2D(At), Drop.Radius, Drop.Strength, Clear);
			}
		}
		Tile.Idle = Idle;
	}
}
