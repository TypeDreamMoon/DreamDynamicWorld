// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterBody.h"
#include "DreamWaterHydro.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSurface.h"
#include "DreamWaterWaveDomain.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::PropagationTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	constexpr float Dt = FDreamWaterRipples::Step;

	static ADreamWaterSurface* MakeSheet(UWorld& World)
	{
		ADreamWaterSurface* Sheet = World.SpawnActor<ADreamWaterSurface>();
		if (!Sheet || !Sheet->WaterBody) { return nullptr; }
		Sheet->Extent = FVector2D(36000.);
		Sheet->GridSpacing = 750.f;
		Sheet->WaterBody->bHold = true;
		Sheet->WaterBody->Depth = 400.f;
		Sheet->WaveHeight = Sheet->FlowSpeed = Sheet->WeatherInfluence = 0.f;
		Sheet->bHydrodynamics = true;
		Sheet->RebuildSurface();
		return Sheet;
	}

	struct FPair
	{
		FDreamWaterAtlas Fine, Long;

		void Hit(const ADreamWaterSurface& Water, FVector2D P)
		{
			const FDreamWaterLongImpulse Low = FDreamWaterLongImpulse::Split(112.f);
			Long.bLongWave = true;
			Long.Impulse(P, Low.Radius, Low.Share * 12.f, {}, {}, &Water);
			Fine.Impulse(P, 112.f, 12.f, {}, Low, &Water);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterThinSillTest, "DreamWater.Hydro.ThinSill", DreamWater::PropagationTests::Flags)
bool FDreamWaterThinSillTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::PropagationTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = MakeSheet(*World);
	if (!TestNotNull(TEXT("water"), Sheet)) { return false; }
	Sheet->FlowSpeed = 95.f;
	for (bool bLong : {false, true})
	{
		FDreamWaterRipples Wave;
		Wave.bLongWave = bLong;
		const float P = Wave.Pitch();
		// Both neighbouring nodes are deep. Only the link sees the dry knot.
		FDreamWaterBedGrid& Bed = Sheet->BedGrid;
		Bed.LocalMin = FVector2D(2.6 * P, -3000.);
		Bed.LocalMax = FVector2D(3.4 * P, 3000.);
		Bed.Size = FIntPoint(3, 2);
		Bed.Depths = {400.f, -80.f, 400.f, 400.f, -80.f, 400.f};
		FDreamWaterHydroSample Column;
		TestTrue(TEXT("a thin dry crest halfway between two wet nodes"),
			Sheet->QueryHydro(FVector(2.5 * P, 0., 0.), Column) && Sheet->QueryHydro(FVector(3.5 * P, 0., 0.), Column)
			&& !Sheet->QueryHydro(FVector(3. * P, 0., 0.), Column));
		for (double Angle : {0., 31.})
		{
			Sheet->SetActorRotation(FRotator(0., Angle, 0.));
			FDreamWaterRipples Packet;
			Packet.bLongWave = bLong;
			Packet.Impulse(FVector2D::ZeroVector, P * 8.f, 12.f, {}, {}, Sheet);
			auto Probe = [&](double X)
			{
				return Packet.Sample(FVector2D(Sheet->GetActorForwardVector()) * (X * P));
			};
			TestTrue(TEXT("pressure is present on the near side"), Probe(1.5).X < -1.f);
			if (Angle == 0.)
			{
				TestTrue(TEXT("pressure, interpolation and gradient stay on one side"),
					Probe(3.13).IsZero() && Probe(3.5).IsZero());
			}
			float Peak = 0.f;
			for (int32 I = 0; I < 42; ++I)
			{
				Packet.Advance(Dt, FVector2D::ZeroVector, Sheet);
				Peak = FMath::Max(Peak, Probe(6.).Size());
			}
			TestTrue(TEXT("no pressure or current transport through the sill, including oblique links"), Peak < .00001f);
			Sheet->SetActorRotation(FRotator::ZeroRotator);
		}
	}
	Sheet->BedGrid = FDreamWaterBedGrid();
	AActor* Owner = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("partition"), Owner)) { return false; }
	UDreamWaterDryVolumeComponent* Partition = NewObject<UDreamWaterDryVolumeComponent>(Owner);
	Owner->SetRootComponent(Partition);
	Partition->Extent = FVector(.25, 200., 30.);
	Partition->RegisterComponent();
	FDreamWaterWaveDomain Domain;
	auto Open = [&]()
	{
		Domain.Update(*Sheet, FVector2D::ZeroVector, 30.f, Dt);
		return Domain.Connected(FVector2D(79., 79.), 80, 80);
	};
	TestFalse(TEXT("moving half-centimetre gate blocks a diagonal between cell centres"), Open());
	Owner->SetActorLocation(FVector(0., 0., -120.));
	TestTrue(TEXT("same edge reopens above a submerged compartment"), Open());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterFifthSiteTest, "DreamWater.Hydro.FifthSite", DreamWater::PropagationTests::Flags)
bool FDreamWaterFifthSiteTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::PropagationTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = MakeSheet(*World);
	if (!TestNotNull(TEXT("water"), Sheet)) { return false; }
	FPair Pair;
	static_assert(FDreamWaterAtlas::Count == 4);
	auto Site = [](int32 I) { return FVector2D(7000. * I, 0.); };
	for (int32 I = 0; I < 4; ++I) { Pair.Hit(*Sheet, Site(I)); }
	for (FDreamWaterAtlas* Atlas : {&Pair.Fine, &Pair.Long})
	{
		TestTrue(TEXT("four occupied slots"), Atlas->DirtyMask == 15 && Atlas->Sample(Site(1)).X < -.1f);
		Atlas->Tiles[1].Advance(Dt, FVector2D::ZeroVector, Sheet);
		Atlas->DirtyMask = 0;
	}
	Pair.Hit(*Sheet, Site(4));
	for (FDreamWaterAtlas* Atlas : {&Pair.Fine, &Pair.Long})
	{
		TestTrue(TEXT("a disjoint fifth impact replaces only the oldest slot in each band"),
			Atlas->DirtyMask == 2 && Atlas->Sample(Site(1)).IsZero() && Atlas->Sample(Site(4)).X < -.1f
				&& Atlas->Sample(Site(0)).X < -.1f && Atlas->Sample(Site(2)).X < -.1f && Atlas->Sample(Site(3)).X < -.1f);
		Atlas->Tiles[2].Advance(Dt, FVector2D::ZeroVector, Sheet);
	}
	const FVector3f Before = Pair.Long.Sample(Site(2));
	const FVector2D Close = Site(2) + FVector2D(1500., 0.);
	Pair.Hit(*Sheet, Close);
	TestTrue(TEXT("a fifth contact inside the overlap preserves the old long wave and its phase"),
		Before.X < -.1f && Pair.Long.Sample(Site(2)).Equals(Before, .0001f) && Pair.Long.Sample(Close).X < -.1f
			&& Pair.Fine.Sample(Site(2)).IsZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterWavePhaseTest, "DreamWater.Hydro.WavePhase", DreamWater::PropagationTests::Flags)
bool FDreamWaterWavePhaseTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::PropagationTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = MakeSheet(*World);
	if (!TestNotNull(TEXT("water"), Sheet)) { return false; }
	FPair Pair;
	Pair.Hit(*Sheet, FVector2D::ZeroVector);
	constexpr int32 Frames = 132;
	float History[3][Frames] = {};
	int32 Crest[3] = {}, Trough[3] = {};
	for (int32 I = 0; I < Frames; ++I)
	{
		Pair.Fine.Tiles[0].Advance(Dt, FVector2D::ZeroVector, Sheet);
		Pair.Long.Tiles[0].Advance(Dt, FVector2D::ZeroVector, Sheet);
		for (int32 J = 0; J < 3; ++J)
		{
			const FVector2D P(1140. + J * 60., 0.);
			const float H = Pair.Fine.Sample(P).X + Pair.Long.Sample(P).X;
			History[J][I] = H;
			if (H > History[J][Crest[J]]) { Crest[J] = I; }
			if (H < History[J][Trough[J]]) { Trough[J] = I; }
		}
	}
	for (int32 J = 0; J < 3; ++J)
	{
		const float Peak = History[J][Crest[J]];
		AddInfo(FString::Printf(TEXT("%d cm trough %d crest %d peak %.4f cm"), 1140 + J * 60, Trough[J], Crest[J], Peak));
		int32 Peaks = 0;
		for (int32 I = 1; I < Frames; ++I)
		{
			if (History[J][I] > Peak * .78f && History[J][I - 1] <= Peak * .78f) { ++Peaks; }
		}
		TestTrue(TEXT("one coherent wave train at each station"), Peaks == 1 && Peak > .07f && Trough[J] < Crest[J]);
		if (!J) { continue; }
		const float Ratio = Peak / FMath::Max(.0001f, History[J - 1][Crest[J - 1]]);
		// sqrt(980 * 400) predicts 4.31 fixed steps for 60 cm.
		TestTrue(TEXT("both phases advance through 12 metres without a jump"),
			FMath::Abs(Crest[J] - Crest[J - 1] - 4) <= 2 && FMath::Abs(Trough[J] - Trough[J - 1] - 4) <= 2
				&& Ratio > .7f && Ratio < 1.22f);
	}
	// The gradient of arrival time is normal to the wavefront. A lateral slope
	// should bend that normal towards +X, not just attenuate the whole packet.
	auto Arrival = [&](bool bSlope)
	{
		if (bSlope)
		{
			FDreamWaterBedGrid& Bed = Sheet->BedGrid;
			Bed.LocalMin = FVector2D(-150., -2800.);
			Bed.LocalMax = FVector2D(1200., 2800.);
			Bed.Size = FIntPoint(4, 2);
			Bed.Depths = {400.f, 400.f, 100.f, 100.f, 400.f, 400.f, 100.f, 100.f};
		}
		FDreamWaterRipples Wave;
		Wave.bLongWave = true;
		const FDreamWaterLongImpulse Low = FDreamWaterLongImpulse::Split(112.f);
		Wave.Impulse(FVector2D::ZeroVector, Low.Radius, 12.f * Low.Share, {}, {}, Sheet);
		const FVector2D Probes[] = {{750.,510.}, {930.,510.}, {840.,420.}, {840.,600.}};
		float Minimum[4] = {};
		int32 At[4] = {};
		for (int32 I = 0; I < Frames; ++I)
		{
			Wave.Advance(Dt, FVector2D::ZeroVector, Sheet);
			for (int32 J = 0; J < 4; ++J)
			{
				const float H = Wave.Sample(Probes[J]).X;
				if (H < Minimum[J]) { Minimum[J] = H; At[J] = I; }
			}
		}
		for (float H : Minimum) { TestTrue(TEXT("arrival has a measurable trough"), H < -.04f); }
		return FVector2D(At[1] - At[0], At[3] - At[2]);
	};
	const FVector2D Flat = Arrival(false), Slope = Arrival(true);
	AddInfo(FString::Printf(TEXT("arrival gradients flat (%g,%g) sloping (%g,%g)"), Flat.X, Flat.Y, Slope.X, Slope.Y));
	TestTrue(TEXT("slower wave turns towards the shallower shelf"),
		Flat.X > 0. && Flat.Y > 0. && Slope.X > Flat.X && Slope.Y > 0. && Slope.Y * Flat.X < .85 * Flat.Y * Slope.X);
	return true;
}

#endif
