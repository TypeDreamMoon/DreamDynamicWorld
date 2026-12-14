// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterCoastRuntime.h"
#include "DreamWaterWindTerrain.h"
#include "DreamWaterStats.h"
#include "Async/ParallelFor.h"
#include "DreamWaterSurface.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWindSubsystem.h"
#include "Engine/World.h"

namespace DreamWater::Coast
{
	float FCell::IceCapacity() const
	{
		const float CurrentSpeed = Current.Size();
		const float Quiet = 1.f - Ease(14.f, 106.f, CurrentSpeed);
		const float Fetch = Ease(40.f, 1760.f, Bank);
		const float DepthMix = Ease(15.f, 360.f, Depth);
		const float AirMix = Unit(Wind.Size() / 1080.f);
		const float ShelterBonus = (1.f - Shelter) * .24f;
		// A channel with enough discharge never closes. Shallow lee pockets retain
		// more ice than the centre even under a uniform initial temperature history.
		return Unit(Quiet * (1.f - .38f * Fetch - .31f * DepthMix - .13f * AirMix + ShelterBonus)
			* (.84f + .16f * Runnel));
	}

	void FCell::EvolveIce(float Hours, float Air, float Snowfall, float AboveBed)
	{
		if (!bValid || AboveBed <= 0.f)
		{
			Ice = Snow = Temperature = 0.f;
			return;
		}
		// The effective surface layer has finite thermal inertia. Fast, deep or windy
		// water entrains warm water from below. Use exponential relaxation, including
		// its exact integral over the step, so a cold pulse cannot instantly seal a lake.
		const float Capacity = IceCapacity();
		const float Wash = Ease(12.f, 106.f, Current.Size());
		const float Mix = Ease(12.f, 550.f, AboveBed);
		const float WindMix = Unit(Wind.Size() / 1350.f);
		const float Tau = .48f + Mix * 3.7f + (1.f - Capacity) * 2.15f;
		const float Target = Air + Wash * 4.1f + Mix * 1.1f + WindMix * .68f;
		const float Before = Temperature;
		Temperature += (Target - Temperature) * Response(Hours, Tau);
		const float Thermal = Target * Hours + (Before - Temperature) * Tau;
		const float Cold = FMath::Max(0.f, -Thermal - .16f * Hours);
		const float Warm = FMath::Max(0.f, Thermal) + (Wash * 3.4f + WindMix * .12f) * Hours;
		// Conductive thickening slows beneath insulating ice and snow. Open leads
		// warm both surfaces of a thin sheet, while strong flow keeps them open.
		const float Growth = 0.76f * Cold * Capacity / (1.f + 1.7f * Snow);
		const float Limit = FMath::Min(100.f * Capacity, AboveBed * .92f);
		Ice = FMath::Clamp(FMath::Sqrt(Ice * Ice + Growth) - Warm * (.13f + .17f * (1.f - Capacity)), 0.f, Limit);
		Snow = Unit(Snow + Unit(Snowfall) * Hours * .22f * Ease(.2f, 2.4f, Ice) - Warm * .061f);
		if (Ice < .05f) { Snow = 0.f; }
	}

	void FPool::Exchange(const FDreamWaterTidePool& Geometry, float Sea, float Dt)
	{
		const float Sill = Safe(Geometry.Sill, -2000.f, 2000.f);
		const float Floor = Safe(Geometry.Floor, -3000.f, Sill);
		const float Excess = FMath::Max(Sea, Level) - Sill;
		Connection = Ease(0.f, 10.f, Sea - Sill);
		if (Excess > 0.f)
		{
			const float Target = FMath::Max(Sea, Sill);
			// A draining pool cannot siphon water below its own outlet. On the rising
			// tide a slight overtopping fills it more slowly than a submerged sill.
			const float Rate = .4f + .6f * Ease(0.f, 17.f, Excess);
			Level += (Target - Level) * Response(Dt * Rate, Safe(Geometry.ExchangeTime, .1f, 600.f));
		}
		Level = FMath::Max(Floor, Level);
	}
}

void FDreamWaterCoastRuntime::GrowIce(float Hours, float Air, float Snowfall)
{
	using namespace DreamWater::Coast;
	if (!FMath::IsFinite(Hours) || !FMath::IsFinite(Air) || Hours <= 0.f) { return; }
	const float Duration = FMath::Min(Hours, 48.f);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Duration * 4.f));
	const float Dt = Duration / Steps;
	const float AirC = Safe(Air, -100.f, 80.f);
	// Keep each column's thermal history in order, including long manual advances.
	const int32 Sites = Cells.Num();
	const int32 Batches = FMath::Clamp(Sites * FMath::Min(Steps, 8) / 2048, 1, 8);
	auto FreezeBatch = [this, Sites, Batches, Steps, Dt, AirC, Snowfall](int32 Batch)
	{
		const int32 End = (Batch + 1) * Sites / Batches;
		for (int32 J = Batch * Sites / Batches; J < End; ++J)
		{
			FCell& Cell = Cells[J];
			const float Depth = Cell.Depth + SeaLevel + Level(Cell);
			for (int32 I = 0; I < Steps; ++I) { Cell.EvolveIce(Dt, AirC, Snowfall, Depth); }
		}
	};
	if (Batches == 1) { FreezeBatch(0); }
	else { ParallelFor(TEXT("DreamWater.Coast.Ice"), Batches, 1, FreezeBatch); }
	bDirty = true;
}

namespace DreamWater::Coast
{
	void FWindSea::Advance(FVector2f Target, float RippleAlpha, float Build, float Decay)
	{
		// Fetch attenuates wave input only. Keep an eastbound packet alive while
		// a westbound one builds. Integrate variance, then recover amplitude.
		if (Target.ContainsNaN()) { Target = FVector2f::ZeroVector; }
		const float Scale = 1.f / FMath::Max(1000.f, Target.Size() / 1.95f);
		const FVector2f V = Target * Scale;
		Chop = FMath::Lerp(Chop, V, RippleAlpha);
		const auto Relax = [Build, Decay](float& Band, float Component)
		{
			const float Demand = Component > 0.f ? Component * Component : 0.f;
			Band += (Demand - Band) * (Demand > Band ? Build : Decay);
			if (Band < 1.e-8f) { Band = 0.f; }
		};
		Relax(Energy.R, V.X);
		Relax(Energy.G, -V.X);
		Relax(Energy.B, V.Y);
		Relax(Energy.A, -V.Y);
		Drive = FMath::Sqrt(Energy.R + Energy.G + Energy.B + Energy.A);
	}

	FLinearColor FWindSea::Gains() const
	{
		// A succession of reversals must not stack four full storm spectra.
		const float Limit = 2.05f / FMath::Max(2.05f, Drive);
		return FLinearColor(FMath::Sqrt(Energy.R), FMath::Sqrt(Energy.G),
			FMath::Sqrt(Energy.B), FMath::Sqrt(Energy.A)) * Limit;
	}
}

FVector2f FDreamWaterCoastRuntime::AirAt(const FFootprint& F) const
{
	if (!bHasWind || F.Edge <= 0.f) { return FVector2f::ZeroVector; }
	const FCell* Row = &Cells[F.Origin.X + N * F.Origin.Y];
	return FMath::Lerp(FMath::Lerp(Row[0].Wind, Row[1].Wind, F.X),
		FMath::Lerp(Row[N].Wind, Row[N + 1].Wind, F.X), F.Y);
}

void FDreamWaterCoastRuntime::SampleWindGrid(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface)
{
	using namespace DreamWater::Coast;
	const UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(Surface.GetWorld());
	const UDreamWeatherSubsystem* Weather = UDreamWeatherSubsystem::Get(Surface.GetWorld());
	const bool bWind = Wind && Wind->IsWindEnabled();
	const bool bWeather = Weather && Weather->IsActive();
	TOptional<FWindTerrain> Terrain;
	if (S.bWindTerrain) { Terrain.Emplace(*this); }
	// Query UObjects in a stable order on the game thread. Workers only read
	// the resulting velocities, the signed bed and the immutable coast layout.
	struct FIncident { FVector2D Point, Velocity; };
	TArray<FIncident> Incident;
	Incident.Reserve(WindSide * WindSide);
	const FVector Origin = Surface.GetActorLocation();
	for (int32 Y = 0; Y < WindSide; ++Y)
	{
		for (int32 X = 0; X < WindSide; ++X)
		{
			const FVector2D UV(double(X) / (WindSide - 1) - .5, double(Y) / (WindSide - 1) - .5);
			const FVector2D P = Centre + UV * Span;
			const FVector At = Origin + FVector(P, 85. + SeaLevel + Ocean.B);
			FVector2D V = FVector2D::ZeroVector;
			if (bWind)
			{
				// The analytic + terrain sample deliberately excludes view-local fluid probes.
				// A true zero in a shadow or after a wind stop is meaningful.
				V = FVector2D(Wind->SampleWindVelocity(At));
			}
			else if (bWeather)
			{
				V = Heading * (Unit(Weather->SampleWeather(At).Wind) * 1300.);
			}
			Incident.Add(FIncident{P, V});
		}
	}

	Winds.SetNum(Incident.Num());
	const int32 Batches = Terrain.IsSet() ? 5 : 1;
	auto ResolveBatch = [this, &Terrain, &Incident, Batches](int32 Batch)
	{
		const int32 End = (Batch + 1) * Incident.Num() / Batches;
		for (int32 I = Batch * Incident.Num() / Batches; I < End; ++I)
		{
			const FVector2D P = Incident[I].Point;
			FVector2D V = Incident[I].Velocity;
			if (Terrain.IsSet()) { V = Terrain->Apply(P, V); }
			if (V.ContainsNaN()) { V = FVector2D::ZeroVector; }
			const double Speed = V.Size();
			const FVector2D Upwind = Speed > 1. ? -V / Speed : FVector2D::ZeroVector;
			float Fetch = 1.f;
			if (Speed > 1.)
			{
				// Over water, fetch determines the amount of capillary roughness a gust
				// can build. Outside the simulated window continue with ambient wind.
				for (float Distance : { 160.f, 420.f, 850.f, 1510.f, 2580.f })
				{
					const int32 K = Closest(P + Upwind * Distance);
					if (K == INDEX_NONE) { break; }
					const FCell& C = Cells[K];
					if (!C.bValid || C.Depth + SeaLevel + Ocean.B <= 0.f)
					{
						Fetch = .24f + .76f * Ease(100.f, 2600.f, Distance);
						break;
					}
				}
			}
			FWindSite& Site = Winds[I];
			Site.Air = FVector2f(V * FMath::Min(1., 3500. / FMath::Max(1., Speed)));
			Site.Drive = Site.Air * Fetch;
		}
	};
	if (Batches == 1) { ResolveBatch(0); }
	else { ParallelFor(TEXT("DreamWater.Coast.WindExposure"), Batches, 1, ResolveBatch); }
}

void FDreamWaterCoastRuntime::UpdateWind(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface, float Dt)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, UpdateWind);
	using namespace DreamWater::Coast;
	if (!S.bLocalWind || N <= 0) { return; }
	// Resolve the moving front on the same clock as the coast. Never advance
	// the history on a second view, a frozen frame or a material refresh.
	WindElapsed += Dt;
	const int32 Ticks = FMath::Min(8, FMath::FloorToInt((WindElapsed + 1.e-6f) / Step));
	const bool bStart = !bHasWind;
	if (!bStart && Ticks == 0) { return; }
	const float Elapsed = Ticks * Step;
	WindElapsed = FMath::Max(0.f, WindElapsed - Elapsed);
	WindSampleAge += Elapsed;
	constexpr float SampleInterval = 2.f * Step;
	if (bStart || WindSampleAge + 1.e-6f >= SampleInterval)
	{
		SampleWindGrid(S, Surface);
		WindSampleAge = bStart ? 0.f : FMath::Max(0.f, WindSampleAge - SampleInterval * FMath::FloorToInt((WindSampleAge + 1.e-6f) / SampleInterval));
		bHasWind = true;
	}

	const float BuildTime = Safe(S.WindResponse, .05f, 60.f);
	const float Build = Response(Elapsed, BuildTime);
	const float Decay = Response(Elapsed, Safe(S.WindDecay, .05f, 120.f));
	const float Air = bStart ? 1.f : Response(Elapsed, .092f);
	const float Fine = Response(Elapsed, FMath::Clamp(BuildTime * .14f, .08f, .34f));
	const float Stride = float(WindSide - 1) / N;
	const int32 Batches = FMath::Clamp(Count / 2048, 1, 8);
	auto AdvanceBatch = [this, Batches, Stride, Air, Fine, Build, Decay](int32 Batch)
	{
		const int32 End = (Batch + 1) * Count / Batches;
		for (int32 I = Batch * Count / Batches; I < End; ++I)
		{
			FCell& C = Cells[I];
			const float U = (I % N + .5f) * Stride;
			const float V = (I / N + .5f) * Stride;
			const int32 X = int32(U), Y = int32(V);
			const FWindSite* R = &Winds[X + Y * WindSide];
			const auto Blend = [&](FVector2f FWindSite::* Value)
			{
				return FMath::Lerp(FMath::Lerp(R[0].*Value, R[1].*Value, U - X),
					FMath::Lerp(R[WindSide].*Value, R[WindSide + 1].*Value, U - X), V - Y) * C.Shelter;
			};
			C.Wind = FMath::Lerp(C.Wind, Blend(&FWindSite::Air), Air);
			C.Sea.Advance(Blend(&FWindSite::Drive), Fine, Build, Decay);
		}
	};
	if (Batches == 1) { AdvanceBatch(0); }
	else { ParallelFor(TEXT("DreamWater.Coast.WindEnergy"), Batches, 1, AdvanceBatch); }
	bDirty = true;
}
