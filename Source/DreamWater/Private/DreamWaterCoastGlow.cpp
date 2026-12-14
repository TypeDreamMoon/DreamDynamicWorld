// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterCoastRuntime.h"
#include "DreamWaterStats.h"
#include "DreamWaterSurface.h"

void UDreamWaterCoastComponent::Disturb(FVector Position, float Radius, float Strength)
{
	using namespace DreamWater::Coast;
	if (!Runtime || Position.ContainsNaN() || !FMath::IsFinite(Strength) || !FMath::IsFinite(Radius)
		|| Radius <= 0.f || FMath::Abs(Strength) < .0001f) { return; }
	const ADreamWaterSurface* Surface = Cast<ADreamWaterSurface>(GetOwner());
	if (!Surface) { return; }
	FDreamWaterCoastRuntime& R = *Runtime;
	const FVector2D P(Position - Surface->GetActorLocation());
	const int32 I = R.Closest(P);
	const FVector2D UV = R.BayUV(P);
	const bool bInBay = R.bBayActive && (UV - FVector2D(.5, .5)).SizeSquared() < .25;
	if (I == INDEX_NONE && !bInBay) { return; }
	FDreamWaterHydroSample H;
	const bool bWet = Surface->QueryHydro(Position, H);
	if (H.bDry || !H.bOwnsColumn || (!bWet && H.RestHeight + Surface->BackgroundWave(Position).X <= H.BottomHeight)) { return; }
	const float Force = Unit(FMath::Abs(Strength) / 5.f);
	if (I != INDEX_NONE)
	{
		FCell& Cell = R.Cells[I];
		if (Cell.Ice >= FMath::Max(1.f, BearingThickness)) { return; }
		// Shallow footfalls can raise silt even in fresh water. The signed contact
		// strength changes the ripple phase, never the sign of the emitted light.
		const float Shallow = 1.f - Ease(24.f, 115.f, H.RestHeight - H.BottomHeight);
		if (Shallow > 0.f)
		{
			if (!Cell.bShoreCell)
			{
				Cell.bShoreCell = true;
				Cell.Previous = H.RestHeight - float(Surface->GetActorLocation().Z);
				R.Foreshore.Add(I);
			}
			const float Soft = 1.f - Cell.Bed.Hardness;
			Cell.Sediment = FMath::Min(2.f, Cell.Sediment + Force * Soft * Shallow * .67f);
			Cell.Foam = Unit(Cell.Foam + Force * Shallow * .36f);
			R.bDirty = true;
		}
	}
	if (!bInBay) { return; }

	const float Size = Safe(Radius, 3.f, 320.f);
	const float Pulse = FMath::Sqrt(Force);
	for (int32 K = R.Flashes.Num() - 1; K >= 0; --K)
	{
		FFlash& Old = R.Flashes[K];
		if (Old.Age > .08f || (Old.At - P).SizeSquared() > FMath::Square(.32f * Size)) { continue; }
		Old.Energy = Unit(Old.Energy + (1.f - Old.Energy) * Pulse);
		Old.Radius = FMath::Max(Old.Radius, Size);
		Old.Age = 0.f;
		R.bDirty = true;
		return;
	}
	if (R.Flashes.Num() >= FDreamWaterCoastRuntime::FlashLimit)
	{
		R.Flashes.RemoveAt(0, 1, EAllowShrinking::No);
	}
	R.Flashes.Add(FFlash{ P, H.Velocity, 0.f, Pulse, Size });
	R.bDirty = true;
}

void UDreamWaterCoastComponent::ClearDisturbances()
{
	if (!Runtime) { return; }
	Runtime->Flashes.Reset();
	Runtime->Impacts.Reset();
	Runtime->bRefresh = true;
	Runtime->bDirty = true;
}

void FDreamWaterCoastRuntime::UpdateBay(const UDreamWaterCoastComponent& S, float Dt)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, UpdateBay);
	using namespace DreamWater::Coast;
	if (!bBayActive)
	{
		Flashes.Reset();
		return;
	}
	const float CellWidth = float(BaySpan / N);
	if (Colonies.Num() != Count)
	{
		// A deterministic patch of suspended plankton. A fresh contact sees the density
		// already in the water, including scattered voids in the middle of the patch.
		Colonies.SetNumUninitialized(Count);
		for (int32 I = 0; I < Count; ++I)
		{
			const FVector2D P = Bay + FVector2D((I % N + .5) / N - .5, (I / N + .5) / N - .5) * BaySpan;
			const float Large = FMath::PerlinNoise2D(P * .00177);
			const float Small = FMath::PerlinNoise2D(P * .00873);
			const float D = .58f + Large * .43f + Small * .28f;
			Colonies[I] = Unit(.15f + .85f * Ease(.17f, .86f, D));
			Pixel(5, I) = FFloat16Color(FLinearColor(Colonies[I], 0.f, 0.f, 0.f));
		}
	}
	// Two independent coordinates: a small, dense tile for the bay and a much
	// larger, coarser tile for the shoreline. No effect depends on screen pixels.
	for (int32 I = 0; I < Count; ++I)
	{
		const int32 X = I % N, Y = I / N;
		const FVector2D P = Bay + FVector2D((X + .5) / N - .5, (Y + .5) / N - .5) * BaySpan;
		const int32 K = Closest(P);
		const FVector2f Flow = K != INDEX_NONE ? Cells[K].Current + DriftAt(Cells[K]) : FVector2f::ZeroVector;
		// Bounded back-tracing with complementary weights avoids a discontinuity
		// when the texture phase wraps, without slowly diffusing the density to grey.
		const float Phase = Seconds * .125f - FMath::FloorToFloat(Seconds * .125f);
		auto Transported = [&](float T)
		{
			const float U = X - Flow.X * T * 8.f / CellWidth;
			const float V = Y - Flow.Y * T * 8.f / CellWidth;
			const int32 A = FMath::FloorToInt(U), B = FMath::FloorToInt(V);
			const int32 X0 = (A % N + N) % N, X1 = (X0 + 1) % N;
			const int32 Y0 = (B % N + N) % N, Y1 = (Y0 + 1) % N;
			const float L = FMath::Lerp(Colonies[Y0 * N + X0], Colonies[Y0 * N + X1], U - A);
			const float H = FMath::Lerp(Colonies[Y1 * N + X0], Colonies[Y1 * N + X1], U - A);
			return FMath::Lerp(L, H, V - B);
		};
		const float Density = Flow.IsNearlyZero() ? Colonies[I] : FMath::Lerp(Transported(Phase - .5f),
			Transported(Phase < .5f ? Phase : Phase - 1.f), FMath::Abs(Phase - .5f) * 2.f);
		// Blue stores only the recent moving wave edge. Sample it in the finer bay
		// grid, independently of the disturbed contacts in green and alpha.
		float Tail = 0.f;
		if (K != INDEX_NONE && Cells[K].bShoreCell)
		{
			const FFootprint F = Foot(P);
			const int32 Left = F.Origin.Y * N + F.Origin.X;
			const float A = FMath::Lerp(Cells[Left].Afterglow, Cells[Left + 1].Afterglow, F.X);
			const float B = FMath::Lerp(Cells[Left + N].Afterglow, Cells[Left + N + 1].Afterglow, F.X);
			Tail = FMath::Lerp(A, B, F.Y) * F.Edge;
		}
		Pixel(5, I) = FFloat16Color(FLinearColor(Density, 0.f, Tail, 0.f));
	}

	for (FFlash& Flash : Flashes)
	{
		Flash.Age += Dt;
		const int32 I = Closest(Flash.At);
		if (I != INDEX_NONE)
		{
			const FCell& C = Cells[I];
			const FVector2D Target = XY(C.Current + DriftAt(C) + C.Wind * .008f);
			Flash.Current = FMath::Lerp(Flash.Current, Target, double(Response(Dt, .26f)));
		}
		Flash.At += Flash.Current * Dt;
		const FVector2D UV = BayUV(Flash.At);
		const float Energy = Flash.Energy * FMath::Exp(-Flash.Age * 1.65f) * (1.f - Ease(1.9f, 2.9f, Flash.Age));
		if (Energy < .002f || (UV - FVector2D(.5, .5)).SizeSquared() >= .25)
		{
			Flash.Age = 3.f;
			continue;
		}
		const float X = float(UV.X * N - .5), Y = float(UV.Y * N - .5);
		const float Front = (.59f * Flash.Radius + 67.f * Flash.Age) / CellWidth;
		const float Band = FMath::Max(.76f, (.65f * Flash.Radius + 9.f + Flash.Age * 12.f) / CellWidth);
		const float Reach = Front + Band * 1.85f;
		const int32 Left = FMath::Max(0, FMath::FloorToInt(X - Reach));
		const int32 Right = FMath::Min(N - 1, FMath::CeilToInt(X + Reach));
		const int32 Low = FMath::Max(0, FMath::FloorToInt(Y - Reach));
		const int32 High = FMath::Min(N - 1, FMath::CeilToInt(Y + Reach));
		for (int32 Row = Low; Row <= High; ++Row)
		{
			for (int32 Column = Left; Column <= Right; ++Column)
			{
				const float D = FVector2f(Column - X, Row - Y).Size();
				const float Ring = 1.f - Ease(0.f, Band, FMath::Abs(D - Front));
				const float Core = 1.f - Ease(0.f, Band * 1.85f, D);
				const float Kick = Energy * (.74f * Ring + .62f * Core);
				if (Kick < .001f) { continue; }
				FFloat16Color& PixelData = Pixel(5, Row * N + Column);
				FLinearColor V = PixelData.GetFloats();
				V.G = Unit(V.G + (1.f - V.G) * Kick);
				V.A = FMath::Max(V.A, Core * Energy);
				PixelData = FFloat16Color(V);
			}
		}
	}
	Flashes.RemoveAll([](const FFlash& F) { return F.Age >= 2.9f; });
}
