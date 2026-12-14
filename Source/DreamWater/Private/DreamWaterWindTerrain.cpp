// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterWindTerrain.h"
#include "DreamWaterCoastRuntime.h"

namespace DreamWater::Coast
{
	// Ignore ripples, low gravel and wet film. Small banks still roughen waves through fetch.
	static constexpr float MinWindRelief = 17.f;

	FWindTerrain::FWindTerrain(const FDreamWaterCoastRuntime& R)
	{
		if (R.N < 2 || int64(R.N) * R.N != R.Cells.Num() || R.Centre.ContainsNaN()
			|| R.Span.ContainsNaN() || R.Span.X < 1. || R.Span.Y < 1.) { return; }

		Centre = R.Centre;
		CellsPerCm = FVector2D(R.N / R.Span.X, R.N / R.Span.Y);
		Stride = R.N + 2;
		// Snapshot the signed bed once, not for every direction tap. Unknown columns
		// are open. A fully submerged region needs neither an allocation nor a sweep.
		for (int32 I = 0; I < R.Cells.Num(); ++I)
		{
			const FCell& C = R.Cells[I];
			if (!C.bValid) { continue; }
			const float Level = R.Pools.IsEmpty() ? R.Ocean.B : R.Level(C);
			const float Height = C.Sand - C.Depth - R.SeaLevel - Level;
			if (!FMath::IsFinite(Height) || Height <= MinWindRelief) { continue; }
			if (Relief.IsEmpty()) { Relief.SetNumZeroed(Stride * Stride); }
			Relief[(1 + I / R.N) * Stride + 1 + I % R.N] = Height;
			Peak = FMath::Max(Peak, Height);
		}
	}

	FVector2D FWindTerrain::Apply(FVector2D Point, FVector2D Incident) const
	{
		if (Incident.ContainsNaN()) { return FVector2D::ZeroVector; }
		if (Relief.IsEmpty() || Incident.IsNearlyZero() || Point.ContainsNaN()) { return Incident; }
		const FVector2D Grid = (Point - Centre) * CellsPerCm;
		if (Grid.GetAbsMax() > .5 * (Stride - 2)) { return Incident; }

		const FVector2f Start = FVector2f(Grid) + FVector2f(.5f * (Stride - 1));
		const FVector2D Direction = Incident.GetSafeNormal();
		// Turn in world space first. A rectangular estuary must not stretch the wind cone.
		const FVector2f Along(Direction * CellsPerCm);
		const FVector2f Across(FVector2D(-Direction.Y, Direction.X) * CellsPerCm);
		struct FHorizon
		{
			float Left = 0.f;
			float Middle = 0.f;
			float Right = 0.f;
		};
		FHorizon Upwind, Downwind;
		auto Probe = [&](FHorizon& Cone, FVector2f At, FVector2f Wing, float Distance)
		{
			// The lower and upper slopes soften the shadow boundary. Limit reach to
			// 48 m, leaving larger hills and distant buildings to DreamWind.
			const float Low = MinWindRelief + .04f * Distance;
			if (Low >= Peak || Distance >= 4800.f) { return; }
			const float Scale = 1.f / (118.f + .06f * Distance);
			const float Weight = 1.f - Ease(2400.f, 4800.f, Distance);
			auto Coverage = [&](FVector2f P)
			{
				if (P.X <= 0.f || P.Y <= 0.f || P.X >= Stride - 1 || P.Y >= Stride - 1) { return 0.f; }
				const int32 X = int32(P.X), Y = int32(P.Y);
				const float* A = Relief.GetData() + Y * Stride + X;
				const float* B = A + Stride;
				// Interpolate coverage, not cliff height. A very tall cliff must not
				// switch a whole cell on or off as the direction swings past a corner.
				auto Cover = [=](float H) { return FMath::Clamp((H - Low) * Scale, 0.f, 1.f); };
				const float Top = FMath::Lerp(Cover(A[0]), Cover(A[1]), P.X - X);
				const float Bottom = FMath::Lerp(Cover(B[0]), Cover(B[1]), P.X - X);
				return Weight * Ease(0.f, 1.f, FMath::Lerp(Top, Bottom, P.Y - Y));
			};
			Cone.Middle = FMath::Max(Cone.Middle, Coverage(At));
			Cone.Left = FMath::Max(Cone.Left, Coverage(At - Wing));
			Cone.Right = FMath::Max(Cone.Right, Coverage(At + Wing));
		};

		// Uniform spacing avoids repeated bands of shelter behind a narrow island.
		// Pressure builds in front of a bank over a shorter, wider cone than its wake.
		for (float D = 90.f; D < 4800.f && MinWindRelief + .04f * D < Peak; D += 180.f)
		{
			Probe(Upwind, Start - Along * D, Across * (130.f + .23f * D), D);
			Probe(Downwind, Start + Along * D, Across * (130.f + .60f * D), 3.75f * D);
		}

		// Split the oncoming stream around the shoulders; draw it back into the
		// sheltered water more gently. Symmetric banks cannot invent a crosswind.
		const float Wake = .6f * Upwind.Middle + .2f * (Upwind.Left + Upwind.Right);
		const float Speed = (1.f - .78f * Wake) * (1.f - .20f * Downwind.Middle);
		const float Turn = .46f * (Downwind.Left - Downwind.Right) + .17f * (Upwind.Right - Upwind.Left);
		return (Incident + FVector2D(-Incident.Y, Incident.X) * Turn) * Speed;
	}
}
