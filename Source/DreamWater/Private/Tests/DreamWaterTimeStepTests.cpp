// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterRipples.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "DreamWaterBody.h"
#include "DreamWaterHydro.h"
#include "DreamWaterSurface.h"
#include "DreamWaterWaveDomain.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

namespace DreamWater::TimeStepTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	using FWave = FDreamWaterRipples;

	static ADreamWaterSurface* MakeSheet(UWorld& World)
	{
		ADreamWaterSurface* Sheet = World.SpawnActor<ADreamWaterSurface>();
		if (!Sheet || !Sheet->WaterBody) { return nullptr; }
		Sheet->Extent = FVector2D(4000.);
		Sheet->GridSpacing = 250.f;
		Sheet->WaterBody->bHold = true;
		Sheet->WaterBody->Depth = 300.f;
		Sheet->WaveHeight = Sheet->WeatherInfluence = Sheet->FlowSpeed = 0.f;
		Sheet->bHydrodynamics = true;
		Sheet->RebuildSurface();
		return Sheet;
	}

	static void OneSecond(int32 Hz, TFunctionRef<void(float)> Tick)
	{
		if (Hz > 0)
		{
			for (int32 I = 0; I < Hz; ++I) { Tick(1.f / Hz); }
			return;
		}
		for (int32 I = 0; I < 10; ++I)
		{
			Tick(1.f / 25.f);
			Tick(1.f / 20.f);
			Tick(1.f / 100.f);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterCadenceTest, "DreamWater.Hydro.Cadence", DreamWater::TimeStepTests::Flags)
bool FDreamWaterCadenceTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::TimeStepTests;
	// Continuous input keeps a tile alive across many ordinary wake lifetimes.
	for (int32 Hz : {15, 24, 30, 45, 50, 60, 72, 100, 120, 144, 240, 0})
	{
		int32 Steps = 0;
		double Residual = 0.;
		for (int32 Second = 1; Second <= 180; ++Second)
		{
			OneSecond(Hz, [&](float Dt) { Steps += FWave::ConsumeSteps(Dt, Residual); });
			if (Steps != 45 * Second || !(FMath::Abs(Residual) < 1.e-9))
			{
				AddError(FString::Printf(TEXT("rate=%d second=%d ticks=%d residual=%.12g"), Hz, Second, Steps, Residual));
				return false;
			}
		}
	}
	for (const float Measured : {1.f / 60.f - 2.e-8f, 1.f / 60.f + 2.e-8f, FWave::Step - 5.e-7f})
	{
		// A true clock offset, even smaller than the tolerance, must still accumulate.
		int32 Steps = 0;
		double Residual = 0.;
		for (int32 I = 0; I < 36000; ++I) { Steps += FWave::ConsumeSteps(Measured, Residual); }
		TestTrue(TEXT("measured time retained without snapping or discarding debt"),
			FMath::Abs(Steps * FWave::ClockStep + Residual - double(Measured) * 36000.) < 1.e-9
			&& Residual >= -1.01e-6 && Residual < FWave::ClockStep);
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = MakeSheet(*World);
	if (!TestNotNull(TEXT("water"), Sheet)) { return false; }
	// Compare the real fields, including the transverse gradient, on a slope
	// with one flow reversal. No moving contact or spray adds energy here.
	Sheet->BedGrid.Size = FIntPoint(2, 2);
	Sheet->BedGrid.LocalMin = FVector2D(-2600.);
	Sheet->BedGrid.LocalMax = FVector2D(2600.);
	Sheet->BedGrid.Depths = {300.f, 100.f, 230.f, 60.f};
	const FDreamWaterLongImpulse Low = FDreamWaterLongImpulse::Split(105.f);
	TArray<FVector3f> Reference;
	float Largest = 0.f;
	for (const int32 Hz : {45, 15, 50, 144, 0})
	{
		FWave Bands[2];
		Sheet->FlowSpeed = 72.f;
		Bands[1].bLongWave = true;
		Bands[0].Impulse(FVector2D::ZeroVector, 105.f, 9.f, {}, Low, Sheet);
		Bands[1].Impulse(FVector2D::ZeroVector, Low.Radius, Low.Share * 9.f, {}, {}, Sheet);
		int32 Index = 0;
		for (int32 Second = 0; Second < 2; ++Second)
		{
			if (Second) { Sheet->FlowSpeed = -57.f; }
			OneSecond(Hz, [&](float Dt)
			{
				for (FWave& Wave : Bands) { Wave.Advance(Dt, FVector2D::ZeroVector, Sheet); }
			});
			for (const FWave& Wave : Bands)
			{
				float Peak = 0.f;
				for (int32 Y = -64; Y <= 64; Y += 4)
				{
					for (int32 X = -64; X <= 64; X += 4)
					{
						const FVector3f H = Wave.Sample(FVector2D(X, Y) * Wave.Pitch());
						if (H.ContainsNaN()) { AddError(TEXT("non-finite wake sample")); return false; }
						Peak = FMath::Max(Peak, FMath::Abs(H.X));
						if (Hz == 45) { Reference.Add(H); }
						else { Largest = FMath::Max(Largest, (Reference[Index] - H).GetAbsMax()); }
						++Index;
					}
				}
				TestTrue(TEXT("a real travelling wave remains in each band"), Peak > .0001f);
			}
		}
	}
	AddInfo(FString::Printf(TEXT("12 cadences x 180 s, 8100 ticks each. Dual-band reversal max difference %.8g"), Largest));
	TestTrue(TEXT("fixed and variable frame times give the same height and gradients"), Largest < 1.e-5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterEnergyBalanceTest, "DreamWater.Hydro.EnergyBalance", DreamWater::TimeStepTests::Flags)
bool FDreamWaterEnergyBalanceTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::TimeStepTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = MakeSheet(*World);
	if (!TestNotNull(TEXT("water"), Sheet)) { return false; }
	constexpr int32 N = FWave::Side;
	for (const bool bLong : {false, true})
	{
		FWave Tile;
		Tile.bLongWave = bLong;
		const float Pitch = Tile.Pitch();
		// A smooth shelf with no flow, coast mask or clamped Courant number.
		const float Deep = bLong ? 310.f : 29.f;
		const float Shallow = bLong ? 90.f : 12.f;
		Sheet->BedGrid.Size = FIntPoint(2, 2);
		Sheet->BedGrid.LocalMin = FVector2D(-.5 * N * Pitch);
		Sheet->BedGrid.LocalMax = -Sheet->BedGrid.LocalMin;
		Sheet->BedGrid.Depths = {Deep, Shallow, Deep, Shallow};
		FDreamWaterWaveDomain Domain;
		Domain.Update(*Sheet, FVector2D::ZeroVector, Pitch, 0.f);
		TArray<float> H, P, Air;
		H.Init(0.f, N * N);
		P.Init(0.f, N * N);
		Air.Init(0.f, N * N);
		for (int32 Y = -4; Y <= 4; ++Y)
		{
			for (int32 X = -4; X <= 4; ++X)
			{
				const int32 I = (Y + N / 2) * N + X + N / 2;
				H[I] = 2.f * FMath::Exp(-.4f * (X * X + Y * Y));
				P[I] = .78f * H[I];
			}
		}
		// Discrete leapfrog energy. Kinetic energy uses the difference of time
		// levels, potential energy uses both levels on each shared face. Looking
		// only at peak height confuses conversion between the two with a gain.
		// The compact packet cannot reach the outer sponge in these 45 steps.
		constexpr double M = 1. / double(.9998f);
		double C2[N], Mass[N];
		for (int32 X = 0; X < N; ++X)
		{
			const double Depth = Deep + (Shallow - Deep) * ((X + .5) / N);
			C2[X] = 980. * Depth * FMath::Square(double(FWave::Step) / Pitch);
			const double Drag = (bLong ? .994 : .961) - .06 * (1. - FMath::SmoothStep(2., 74., Depth));
			Mass[X] = .5 * (M + Drag);
		}
		auto Energy = [&]()
		{
			double E = 0.;
			for (int32 Y = 1; Y < N - 1; ++Y)
			{
				for (int32 X = 1; X < N - 1; ++X)
				{
					const int32 I = Y * N + X;
					const double CX = 2. * C2[X] * C2[X + 1] / (C2[X] + C2[X + 1]);
					E += Mass[X] * FMath::Square(double(H[I]) - P[I]) + (M - 1.) * H[I] * P[I]
						+ CX * (H[I + 1] - H[I]) * (P[I + 1] - P[I])
						+ C2[X] * (H[I + N] - H[I]) * (P[I + N] - P[I]);
				}
			}
			return E;
		};
		const double Initial = Energy();
		double Previous = Initial;
		for (int32 I = 1; I <= 45; ++I)
		{
			Domain.Advance(H, P, Air, bLong);
			const double Now = Energy();
			if (!(Now > 0. && Now <= Previous * 1.00001))
			{
				AddError(FString::Printf(TEXT("pitch %.1f step %d energy %.9g -> %.9g"), Pitch, I, Previous, Now));
				return false;
			}
			Previous = Now;
		}
		AddInfo(FString::Printf(TEXT("pitch %.1f cm, energy after 45 free steps %.6f of initial"), Pitch, Previous / Initial));
		TestTrue(TEXT("the unforced wave decays while the patch is still alive"), Previous < .95 * Initial);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterDepthArrivalTest, "DreamWater.Hydro.DepthArrival", DreamWater::TimeStepTests::Flags)
bool FDreamWaterDepthArrivalTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::TimeStepTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = MakeSheet(*World);
	if (!TestNotNull(TEXT("water"), Sheet)) { return false; }
	// The thin-shelf control checks that the shallows are quiet while the
	// deep front arrives. Here both packets must actually reach the buoy.
	const FDreamWaterLongImpulse Low = FDreamWaterLongImpulse::Split(112.f);
	const FVector2D Buoy(1350., 0.);
	int32 DeepArrival = 0;
	for (const float Depth : {400.f, 100.f})
	{
		Sheet->WaterBody->Depth = Depth;
		FWave Packet;
		Packet.bLongWave = true;
		Packet.Impulse(FVector2D::ZeroVector, Low.Radius, Low.Share * 12.f, {}, {}, Sheet);
		int32 Arrival = 0, Trough = 0, Crest = 0;
		float Min = 0.f, Max = 0.f;
		for (int32 Tick = 1; Tick <= 225; ++Tick)
		{
			Packet.Advance(FWave::Step, FVector2D::ZeroVector, Sheet);
			const float H = Packet.Sample(Buoy).X;
			if (!Arrival && H < -.025f) { Arrival = Tick; }
			if (H < Min) { Trough = Tick; Min = H; }
			if (H > Max) { Crest = Tick; Max = H; }
		}
		AddInfo(FString::Printf(TEXT("13.5 m in %.0f cm depth: arrival %d (%.3f s), trough %d %.4f cm, crest %d %.4f cm"),
			Depth, Arrival, Arrival * FWave::ClockStep, Trough, Min, Crest, Max));
		TestTrue(TEXT("both fronts are followed by a measurable trough and crest"),
			Arrival > 0 && Arrival < Trough && Trough < Crest && Min < -.08f && Max > .08f);
		const double Distance = FMath::Sqrt(980. * Depth) * Arrival * FWave::ClockStep;
		TestTrue(TEXT("arrival agrees with shallow water speed within one source radius"),
			FMath::Abs(Distance - Buoy.X) < Low.Radius);
		if (Depth == 400.f) { DeepArrival = Arrival; }
		else
		{
			TestTrue(TEXT("quarter depth doubles travel time within three solver ticks"),
				Arrival > DeepArrival && FMath::Abs(Arrival - 2 * DeepArrival) <= 3);
		}
	}
	return true;
}

#endif
