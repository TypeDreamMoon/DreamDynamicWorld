// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterCoastRuntime.h"
#include "DreamWaterStats.h"
#include "Async/ParallelFor.h"
#include "DreamWaterBody.h"
#include "DreamWaterLanding.h"
#include "DreamWaterSprayComponent.h"
#include "DreamWaterSurface.h"

namespace DreamWater::Coast
{
	// Use the same launch speed, droplet indices and local clock as the mesh.
	// Capture the wind at impact so an old return cannot change as a gust turns.
	FBlow::FBlow(int32 Index, const FCell& C, float Power, float Seed)
		: Cell(Index), FootZ(C.Previous)
	{
		const float Wall = Unit(C.Bed.PoolFace.Size());
		FVector2f Face = FMath::Lerp(C.Bed.Outward, C.Bed.PoolFace.GetSafeNormal(), Ease(.14f, .86f, Wall)).GetSafeNormal();
		if (Face.IsNearlyZero()) { Face = C.Bed.Outward; }
		const FVector2f Side(-Face.Y, Face.X);
		const float Strength = Unit(Power) * (1.f - .55f * Wall) * (1.f - .26f * C.Bed.Basin);
		Drift = C.Wind * (.032f / (1.f + .0004f * C.Wind.Size()));
		const float Sign = Landing::Variate(Seed, 31) < .5f ? -1.f : 1.f;
		for (int32 I = 0; I < 2; ++I)
		{
			const bool bFork = I != 0;
			if (bFork && Strength < .58f) { break; }
			FJet& Jet = Jets[I];
			FDreamWaterCrest& K = Jet.Crest;
			K.Seed = Landing::Variate(Seed, 41 + I);
			const float Hand = bFork ? -Sign : Sign;
			const float Angle = bFork ? .43f + .33f * K.Seed : .04f + .19f * K.Seed;
			K.Out = (Face + Side * (Angle * Hand)).GetSafeNormal();
			K.Forward = FVector2f(-K.Out.Y, K.Out.X) * -Hand;
			K.Origin = Side * (Hand * Strength * (bFork ? 19.f : 6.f)) + Face * 3.f;
			K.Weight = Strength * (bFork ? .57f : 1.f);
			K.bReturnSpray = true;
			Jet.Delay = bFork ? .063f + .079f * K.Seed : 0.f;
			Jet.Gain = bFork ? .76f * Ease(.55f, .91f, Strength) : .16f + 1.04f * Strength;
			// Keep g = 980 cm/s^2 in world time. A tall, narrow main burst is
			// followed by a lower oblique one, never a single wall of white.
			Jet.Scale = 1.16f + .48f * K.Weight;
			K.Gravity = 980.f * Jet.Scale * Jet.Scale;
			K.Speed = Jet.Scale * (365.f + 635.f * K.Weight);
			K.Size = 17.f + (42.f + 13.f * K.Seed) * K.Weight;
			Jet.Flight = 2.f * K.EjectionSpeed() * Jet.Scale / K.Gravity;

			// Find a visible cluster that reaches the surface before the sheet's
			// radial cutoff. Do this once per burst, independently of view count.
			for (int32 J = 0; J < 28; ++J)
			{
				Landing::FReturn Drop;
				if (!Landing::ReturnOf(K, (J + 3) % 28, Drop)) { continue; }
				const float Flight = Drop.Seconds * Jet.Scale;
				Jet.LandTime = Jet.Delay + Flight;
				Jet.Contact = K.Origin + Drop.Offset + Drift * (Flight * Flight);
				Jet.Deposit = .72f * Drop.Strength * Unit(Jet.Gain);
				break;
			}
		}
	}

	bool FBlow::Sheet(int32 Branch, float Fraction, float Gain, const FCell& C, FDreamWaterSheet& Out) const
	{
		const FJet& Jet = Jets[Branch];
		const float T = Age + Fraction * FDreamWaterCoastRuntime::Step - Jet.Delay;
		if (T < 0.f || Jet.Gain <= 0.f) { return false; }
		const float Tail = 1.f - Ease(Jet.Flight, Jet.Flight * 1.54f + .046f * Jet.Scale, T);
		Out.Intensity = FMath::Min(1.24f, Gain * Jet.Gain) * Tail;
		if (Out.Intensity < .01f) { return false; }
		Out.Crest = Jet.Crest;
		Out.Crest.Age = T / Jet.Scale;
		const FVector2f Offset = Jet.Crest.Origin + Drift * (T * T);
		// Track the rolling waterline between fixed steps. A receding crest
		// cannot leave a suspended white arc at its old launch height.
		const float Level = FMath::Lerp(FootZ, C.Previous, Fraction);
		Out.Foot = FVector3f(Offset.X, Offset.Y, Level + 1.3f);
		Out.WaterDepth = FMath::Max(0.f, Level + C.Depth - C.Sand);
		Out.DistanceToBank = 460.f;
		return true;
	}

	void FCell::Swash(float Dt, float Height, float Breaking, float Energy, float SandDepth)
	{
		if (Dt <= 0.f) { return; }
		const float Column = Height + Depth - Sand;
		const float Speed = FMath::Clamp((Height - Previous) / Dt, -190.f, 190.f);
		const float Soft = 1.f - Bed.Hardness;
		const float Rim = 1.f - Ease(12.f, 93.f, FMath::Abs(Column));
		const float Flooded = Ease(-.5f, 2.f, Column);
		const float Backwash = Unit(-Speed * .023f) * Rim;
		const float Forward = Unit(Speed * .019f) * Rim;
		const float Lip = 1.f - Ease(5.f, 25.f, FMath::Abs(Column - 8.f));
		const float Kick = Flooded * Unit(Breaking + Forward * (.14f + Lip * .88f)) * Energy;
		// The falling film runs toward the channel even while the next train approaches.
		// Keep this separate from the monotonic, weather-driven flood state.
		const float Target = Flooded * (Backwash * (45.f + 74.f * Soft) * (1.21f - Runnel * .53f) - 65.f * Forward);
		Return += (Target - Return) * Response(Dt, .18f + .11f * Soft);
		Wet = FMath::Max(Flooded, Wet * FMath::Exp(-Dt / (6.f + 20.f * Soft)));
		High = FMath::Max(Flooded * Height, High * FMath::Exp(-Dt / 43.f));
		// Fine bubbles settle out on the exposed lip. Deep water and rock
		// clear faster, leaving gaps between successive washes.
		const float Film = Foam * FMath::Exp(-Dt * (1.30f + .75f * Bed.Hardness + 1.45f * (1.f - Rim)));
		const float Entrained = Unit(Kick * (.12f + .71f * Lip) + Lip * Backwash * Energy * .22f * Flooded);
		Foam = Unit(Film + (1.f - Film) * Entrained * Response(Dt, .165f));
		const float Gutter = Unit((.56f - Runnel) * 1.8f + FMath::Max(0.f, -Sand) * .19f) * Soft;
		Puddle = FMath::Max(Gutter * Flooded * Rim, Puddle * FMath::Exp(-Dt / (1.7f + 6.f * Gutter)));

		// One reservoir of suspended material per cell, expressed in equivalent cm
		// of the original bed. Erosion is local and reversible. New water reworks
		// old deposits, while the quiescent fraction settles at the runnel outlet.
		const float Layer = SandDepth * Soft;
		if (Layer > .001f)
		{
			const float Forcing = (Kick * .67f + Backwash * Flooded * .49f) * Rim;
			const float Erode = FMath::Min(FMath::Max(0.f, Layer + Sand), Dt * Forcing * (1.65f + 2.4f * Gutter) * Soft);
			const float Settle = FMath::Min(FMath::Max(0.f, Layer - Sand), Sediment * Response(Dt, 1.4f + 4.f * Forcing));
			Sand = FMath::Clamp((Sand + Settle - Erode) * FMath::Exp(-Dt * (.012f + .18f * Kick)), -Layer, Layer);
			Sediment = FMath::Clamp(Sediment + Erode - Settle, 0.f, Layer * 2.f);
		}
		else
		{
			Sand = 0.f;
			Sediment *= FMath::Exp(-Dt / 1.75f);
		}
		Previous = Height;
	}
}

void FDreamWaterCoastRuntime::SetSea(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface)
{
	using namespace DreamWater::Coast;
	SeaLevel = Surface.WaterBody->GetLevelOffset();
	WaveScale = Safe(Surface.WavelengthScale, .15f, 20.f);
	WindSeaGain = Safe(S.WindSeaGain, 0.f, 1.5f);
	const float Base = Safe(Surface.WaveHeight, 0.f, 250.f);
	WaveWind = Base > .001f ? Unit((Amplitude / Base - 1.f) / .65f) : 0.f;
	// The tidal period is independent of the short 2048 second material clock.
	const double Period = Safe(S.TidePeriod, 1.f, 1.e8f);
	const double Phase = FMath::Fmod(double(Surface.GetWaveTime()), Period) * (2. * UE_DOUBLE_PI / Period)
		+ FMath::DegreesToRadians(double(Safe(S.TidePhase, -36000.f, 36000.f)));
	const float Tide = S.bOcean ? Safe(S.TideRange, 0.f, 500.f) * float(FMath::Sin(Phase)) : 0.f;
	Ocean = FLinearColor(S.bOcean ? Safe(S.SwellHeight, 0.f, 180.f) : 0.f,
		Safe(S.SwellLength, 450.f, 30000.f), Tide, S.bLocalWind ? 1.f : 0.f);
}

float FDreamWaterCoastRuntime::Level(const FCell& C) const
{
	if (!Pools.IsValidIndex(C.Bed.PoolIndex)) { return Ocean.B; }
	const FPool& Pool = Pools[C.Bed.PoolIndex];
	const float Retained = C.Bed.Basin * (Pool.Level - SeaLevel - Ocean.B);
	// The basin mask already fades on the inner slope. At ebb, carry an
	// actual draining sheet across the sill before lowering it on the sea side.
	const float Through = Pool.Lift > 0.f ? C.Bed.Outlet * FMath::Max(0.f, Pool.Lift - Retained) : 0.f;
	return Ocean.B + Retained + Through;
}

FLinearColor FDreamWaterCoastRuntime::ResponseAt(const FCell& C) const
{
	using namespace DreamWater::Coast;
	const float Join = Pools.IsValidIndex(C.Bed.PoolIndex) ? Pools[C.Bed.PoolIndex].Connection : 1.f;
	const float Pool = C.Bed.Basin * (1.f - .58f * Join);
	const float Ice = 1.f - Ease(.035f, 3.6f, C.Ice);
	const float Shelter = Ocean.A > 0.f ? .46f + .54f * Unit(C.Sea.Drive / .74f) : 1.f;
	const float Open = FMath::Lerp(C.Bed.Exposure, 1.f, Ease(650.f, 6900.f, C.Bed.Distance));
	const float WaveGain = FMath::Lerp(.27f, 1.f, Open) * Shelter * Ice;
	return FLinearColor(Open * Ice * (1.f - Pool), WaveGain * (1.f - .76f * Pool),
		Level(C) - Ocean.B, C.Bed.Hardness);
}

FLinearColor FDreamWaterCoastRuntime::BedAt(const FCell& C) const
{
	return FLinearColor(C.Depth + SeaLevel + Level(C) - C.Sand, C.Bed.Distance, C.Bed.Outward.X, C.Bed.Outward.Y);
}

FVector2f FDreamWaterCoastRuntime::SpillAt(const FCell& C) const
{
	using namespace DreamWater::Coast;
	if (C.Bed.Outlet <= 0.f || !C.bShoreCell || !Pools.IsValidIndex(C.Bed.PoolIndex)) { return FVector2f::ZeroVector; }
	const float Wet = Ease(.1f, 3.f, C.Previous + C.Depth - C.Sand) * (1.f - Ease(.04f, .9f, C.Ice));
	return Pools[C.Bed.PoolIndex].Spill * (C.Bed.Outlet * Wet);
}

FVector2f FDreamWaterCoastRuntime::DriftAt(const FCell& C) const
{
	const FVector2f Film = C.Bed.Outward * C.Return;
	if (C.Bed.Outlet <= 0.f) { return Film; }
	const FVector2f Stream = SpillAt(C);
	return Stream + Film * (1.f - .83f * DreamWater::Coast::Ease(0.f, 58.f, Stream.Size()));
}

FLinearColor FDreamWaterCoastRuntime::WindAt(const FCell& C) const
{
	const FVector2f Drift = DriftAt(C);
	return FLinearColor(C.Sea.Chop.X, C.Sea.Chop.Y, Drift.X, Drift.Y);
}

FDreamWaterCoastRuntime::FModel FDreamWaterCoastRuntime::Evaluate(FVector2D P, float Time, const FFootprint& F) const
{
	using namespace DreamWind::Hlsl;
	FLinearColor Bed(1200.f, 0.f, 0.f, 0.f);
	FLinearColor Control(1.f, 1.f, 0.f, 0.f);
	FLinearColor Skin = FLinearColor::Transparent, Breeze = FLinearColor::Transparent;
	FLinearColor Bands = FLinearColor::Transparent;
	if (F.Edge > 0.f)
	{
		Bed = Read(F, 0);
		Bed.B *= F.Edge;
		Bed.A *= F.Edge;
		Control = FMath::Lerp(Control, Read(F, 1), F.Edge);
		Skin = Read(F, 2) * F.Edge;
		Breeze = Read(F, 4);
		if (Ocean.A > 0.f) { Bands = Read(F, 6); }
	}
	float4 Params = ToHlsl(Ocean);
	Params.w *= F.Edge;
	return DWW_CoastModel(float2(float(P.X), float(P.Y)), Time, float2(float(Heading.X), float(Heading.Y)),
		Params, ToHlsl(Bed), ToHlsl(Control), ToHlsl(Skin), ToHlsl(Breeze), ToHlsl(Bands));
}

FDreamWaterCoastRuntime::FModel FDreamWaterCoastRuntime::WaveAt(int32 I, float Time) const
{
	using namespace DreamWind::Hlsl;
	const FVector2D P = Point(I);
	const FCell& C = Cells[I];
	return DWW_CoastModel(float2(float(P.X), float(P.Y)), Time, float2(float(Heading.X), float(Heading.Y)),
		ToHlsl(Ocean), ToHlsl(BedAt(C)), ToHlsl(ResponseAt(C)), float4(C.Ice, C.Snow, C.Foam, C.Sediment), ToHlsl(WindAt(C)), ToHlsl(C.Sea.Gains() * WindSeaGain));
}

void FDreamWaterCoastRuntime::UpdateShore(const UDreamWaterCoastComponent& S, float Dt, float Time)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, UpdateShore);
	using namespace DreamWater::Coast;
	auto ShortWave = [&](FVector2D At, float Factor)
	{
		using namespace DreamWind::Hlsl;
		const float4 W(Amplitude, WaveScale, Time, WaveWind);
		return Factor * DWW_Swell(float2(float(At.X), float(At.Y)), W, float2(float(Heading.X), float(Heading.Y))).x;
	};
	for (int32 I = 0; I < Pools.Num(); ++I)
	{
		FDreamWaterTidePool P = S.Pools[I];
		FPool& Pool = Pools[I];
		Pool.Spill = FVector2f::ZeroVector;
		Pool.Lift = 0.f;
		if (P.Center.ContainsNaN()) { continue; }
		const float Angle = FMath::DegreesToRadians(Safe(P.MouthHeading, -36000.f, 36000.f));
		const FVector2D Axis(FMath::Cos(Angle), FMath::Sin(Angle));
		const FVector2D Gap = P.Center + Axis * Safe(P.Radius, 20.f, 30000.f) * 1.14;
		const FVector2D Local(Frame.TransformVector(FVector(Gap, 0.)));
		const int32 Mouth = Closest(Local);
		const float Still = SeaLevel + Ocean.B;
		float Sea = Still;
		if (Mouth != INDEX_NONE)
		{
			const FCell& Lip = Cells[Mouth];
			if (!Lip.bValid || Lip.Ice >= .9f) { Pool.Connection = 0.f; continue; }
			// A buried exit can be higher than the design sill. Do not let a
			// coarse sample of a neighbouring wall or another pool raise it.
			if (Lip.Bed.PoolIndex == I && Lip.Bed.Outlet > .9f)
				P.Sill = FMath::Max(P.Sill, Lip.Sand - Lip.Depth);
			const FModel Wave = WaveAt(Mouth, Time);
			Sea += Wave.Swell.x;
			if (Amplitude > .01f) { Sea += ShortWave(Point(Mouth), Wave.WaveFactor); }
		}
		const float Before = Pool.Level;
		Pool.Exchange(P, Sea, Dt);
		if (Dt <= 0.f || Mouth == INDEX_NONE) { continue; }

		// A pressure difference without transfer cannot start a jet. Cap the
		// available head at the upstream depth above the lip, even at low sea.
		const float Sill = Safe(P.Sill, -2000.f, 2000.f);
		const float Excess = FMath::Max(Before, Sea) - Sill;
		const float Rate = (Before - Pool.Level) / Dt;
		if (Excess <= 0.f || Rate == 0.f) { continue; }
		const float Head = FMath::Min(Excess, FMath::Abs(Sea - Before));
		const float Active = Ease(.02f, .65f, FMath::Abs(Rate)) * Ease(.03f, 1.4f, Excess);
		const float Speed = FMath::Min(170.f, .78f * FMath::Sqrt(2.f * 980.f * Head));
		if (Rate > 0.f)
		{
			// Approximate critical depth at a broad sill. This changes only
			// the notch, never the ocean level or the stored volume in the pool.
			const float Crest = Sill + (Pool.Level - Sill) * (2.f / 3.f);
			Pool.Lift = Active * FMath::Max(0.f, Crest - Still);
		}
		const float Across = Ease(.05f, 2.25f, FMath::Max(Sea, Still + Pool.Lift) - Sill);
		const FVector2D Direction(Frame.TransformVector(FVector(Axis, 0.)));
		Pool.Spill = FVector2f(Direction.GetSafeNormal()) * (FMath::Sign(Rate) * Active * Speed * Across);
	}
	if (Foreshore.IsEmpty()) { return; }

	for (FBlow& Impact : Impacts)
	{
		Impact.FootZ = Cells[Impact.Cell].Previous;
		Impact.Age += Dt;
	}
	Impacts.RemoveAllSwap([](const FBlow& B) { return B.Age > 1.34f; }, EAllowShrinking::No);
	const float Layer = Safe(S.SandDepth, 0.f, 12.f);
	const float Energy = Unit((Ocean.R + Amplitude) / 18.f);
	const float Width = float(FMath::Max(1., FMath::Min(Span.X, Span.Y) / N));
	const float SeaBand = FMath::Max(85.f, (Ocean.R + Amplitude) * 3.5f);
	const float Fading = bBayActive && !bNew && Dt > 0.f ? FMath::Exp(-Dt / .31f) : 0.f;
	// Foreshore contains each cell once. WaveAt reads only this cell and the
	// already resolved pool state. Save crossing candidates in contiguous runs
	// so that the crowd test and the global launch cap keep their serial order.
	struct FHit { int32 Cell; float Impact, Lift; };
	using FHits = TArray<FHit, TInlineAllocator<8>>;
	constexpr int32 MaxBatches = 12;
	FHits Hits[MaxBatches];
	const int32 Sites = Foreshore.Num();
	const int32 Batches = FMath::Clamp(Sites / 384, 1, MaxBatches);
	const bool bCanLaunch = Dt > 0.f && Impacts.Num() < 46;
	const auto AdvanceCell = [&](int32 I, FHits& Pending)
	{
		FCell& C = Cells[I];
		C.Afterglow *= Fading;
		const float Depth = C.Depth + SeaLevel + Level(C);
		if (FMath::Abs(Depth) > SeaBand && C.Wet < .001f && C.Sediment < .001f && C.Foam < .001f && C.High < .1f) { return; }
		const FModel M = WaveAt(I, Time);
		if (bBayActive) { C.Afterglow = FMath::Max(C.Afterglow, M.Flash); }
		const FVector2D P = Point(I);
		float Height = SeaLevel + M.Level + M.Swell.x;
		if (Amplitude > .01f && FMath::Abs(Depth) < SeaBand)
		{
			Height += ShortWave(P, M.WaveFactor);
		}
		if (bNew || Dt <= 0.f) { C.Previous = Height; }
		const float Lift = (Height - C.Previous) / FMath::Max(.001f, Dt);
		C.Swash(Dt, Height, M.Breaker, Energy, Layer);
		// A wet rock can throw spray before the incoming crest overturns.
		// Detect pressure on the rising face, then leave a gap between fans.
		const float Cover = Height + C.Depth - C.Sand;
		if (C.Bed.Outlet > 0.f && Dt > 0.f && Cover > .1f)
		{
			// Thin fast water entrains more air on a steep ledge. Feed only the
			// existing short-lived film, not the breaker, spray or bay triggers.
			const float Speed = SpillAt(C).Size();
			const float Froude = Speed / FMath::Sqrt(980.f * FMath::Max(1.f, Cover));
			const float Air = Ease(13.f, 93.f, Speed) * (1.f - Ease(16.f, 62.f, Cover))
				* (.10f + .19f * Ease(.38f, 1.32f, Froude) + .14f * Ease(.03f, .48f, C.Bed.Slope));
			C.Foam += (1.f - C.Foam) * Air * Response(Dt, .18f);
		}
		const float Rim = Ease(.5f, 7.f, Cover) * (1.f - Ease(17.f, 65.f, Cover));
		const float Impact = Rim * FMath::Max(M.Breaker, M.Wash * Ease(9.f, 41.f, Lift));
		if (bCanLaunch && C.Bed.Hardness > .44f && Impact > .27f && C.PreviousBreaker <= .27f
			&& FMath::Abs(Depth) < Ocean.R * 1.48f)
		{
			Pending.Add(FHit{ I, Impact, Lift });
		}
		C.PreviousBreaker = Impact;
	};
	auto AdvanceBatch = [&](int32 Batch)
	{
		const int32 End = (Batch + 1) * Sites / Batches;
		for (int32 J = Batch * Sites / Batches; J < End; ++J) { AdvanceCell(Foreshore[J], Hits[Batch]); }
	};
	if (Batches == 1) { AdvanceBatch(0); }
	else { ParallelFor(TEXT("DreamWater.Coast.Swash"), Batches, 1, AdvanceBatch); }

	// Only the original thread launches sprays or moves material between cells.
	for (int32 Batch = 0; Batch < Batches && Impacts.Num() < 46; ++Batch)
	{
		for (const FHit& Hit : Hits[Batch])
		{
			if (Impacts.Num() >= 46) { break; }
			const int32 I = Hit.Cell;
			const FCell& C = Cells[I];
			const FVector2D P = Point(I);
			const float Lift = Hit.Lift, Impact = Hit.Impact;
			const uint32 SeedBits = uint32(I) * 2654435761u;
			const float Seed = float((SeedBits >> 13) & 1023u) / 1023.f;
			const bool bCrowded = Impacts.ContainsByPredicate([&](const FBlow& Blow)
			{
				return Blow.Age < .67f && (Point(Blow.Cell) - P).SizeSquared() < FMath::Square(164. + 41. * Seed);
			});
			if (!bCrowded && Seed < FMath::Clamp(Width * .012f, .18f, .96f))
			{
				const float Rising = Ease(9.f, 54.f, Lift);
				const float Power = Unit(C.Bed.Hardness * Energy * (.44f + .57f * Impact + .32f * Rising));
				// The trigger is fixed in space. Its split varies with the impact,
				// not with the camera, frame number or order of actor updates.
				const float Split = DreamWater::Landing::Variate(Seed, int32(27.f * Impact + 13.f * Rising));
				Impacts.Emplace(I, C, Power, Split);
			}
		}
	}
	SettleSpray(Dt);
	if (Dt <= 0.f || Layer <= 0.f) { return; }

	// A two-pass flux avoids scan-order dependence. Loose material follows the falling
	// film to the next lower wet cell and settles there after the current slows.
	for (int32 I : Foreshore)
	{
		FCell& C = Cells[I];
		if (C.Sediment < .0001f || C.Return <= .05f) { continue; }
		const int32 J = Closest(Point(I) + XY(C.Bed.Outward) * (Span / N));
		if (J == INDEX_NONE || J == I) { continue; }
		const FCell& Other = Cells[J];
		if (!Other.bShoreCell || !Other.bValid || Other.Depth < C.Depth || Other.Bed.Hardness > .91f) { continue; }
		const float Flux = C.Sediment * Unit(C.Return * Dt / Width);
		Transport[I] -= Flux;
		Transport[J] += Flux;
	}
	for (int32 I : Foreshore)
	{
		Cells[I].Sediment = FMath::Clamp(Cells[I].Sediment + Transport[I], 0.f, 2.f * Layer);
		Transport[I] = 0.f;
	}
}

void FDreamWaterCoastRuntime::SettleSpray(float Dt)
{
	using namespace DreamWater::Coast;
	if (Dt <= 0.f) { return; }
	for (FBlow& B : Impacts)
	{
		for (FJet& Jet : B.Jets)
		{
			if (Jet.LandTime <= 0.f || Jet.LandTime > B.Age) { continue; }
			Jet.LandTime = 0.f;
			const int32 J = Closest(Point(B.Cell) + XY(Jet.Contact));
			if (!Cells.IsValidIndex(J)) { continue; }
			FCell& C = Cells[J];
			if (!C.bValid || !C.bShoreCell || C.Ice > .05f || C.Previous + C.Depth - C.Sand < 2.f) { continue; }
			// A return is a little transient air, never another breaking crest.
			C.Foam += (1.f - C.Foam) * Jet.Deposit;
		}
	}
}

bool UDreamWaterCoastComponent::HasSpray() const
{
	return Runtime && !Runtime->Impacts.IsEmpty();
}

void UDreamWaterCoastComponent::AppendSpray(TArray<FDreamWaterSheet>& Sheets, float Gain, int32 Limit) const
{
	if (!Runtime || !GetOwner()) { return; }
	const ADreamWaterSurface* Surface = Cast<ADreamWaterSurface>(GetOwner());
	const float Base = Surface && Surface->WaterBody && Surface->WaterBody->bMoveOwner ? Runtime->SeaLevel : 0.f;
	const float Fraction = DreamWater::Coast::Unit(float(Runtime->Remainder) / FDreamWaterCoastRuntime::Step);
	// Reserve capacity for every primary burst before drawing the smaller sprays.
	for (int32 Branch = 0; Branch < 2; ++Branch)
	{
		for (const DreamWater::Coast::FBlow& B : Runtime->Impacts)
		{
			if (Sheets.Num() >= Limit) { return; }
			FDreamWaterSheet Sheet;
			if (!B.Sheet(Branch, Fraction, Gain, Runtime->Cells[B.Cell], Sheet)) { continue; }
			Sheet.Foot += FVector3f(FVector(Runtime->Point(B.Cell), -Base));
			Sheets.Add(Sheet);
		}
	}
}
