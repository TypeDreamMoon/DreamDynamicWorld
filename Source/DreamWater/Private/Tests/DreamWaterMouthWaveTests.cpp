// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterWaveDomain.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "DreamWaterBody.h"
#include "DreamWaterCoast.h"
#include "DreamWaterHydro.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSurface.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterMouthWaveTest, "DreamWater.Hydro.MouthPressure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamWaterMouthWaveTest::RunTest(const FString& Parameters)
{
	if (!TestNotNull(TEXT("engine"), GEngine)) { return false; }
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	// Destroying a receiving actor notifies the world's network drivers.
	// Register the isolated test world until both removals have completed.
	World->SetShouldTick(false);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	auto* River = World->SpawnActor<ADreamWaterRiver>();
	if (!TestNotNull(TEXT("river"), River) || !River->Path || !River->WaterBody) { return false; }
	River->Path->SetSplinePoints({FVector(-2100, 0, 0), FVector(2100, 0, 0)}, ESplineCoordinateSpace::Local, true);
	River->Width = 980.f;
	River->WaterBody->Depth = 160.f;
	River->WaterBody->bHold = River->bHydrodynamics = true;
	River->Rapids = River->FlowSpeed = River->WaveHeight = River->WeatherInfluence = 0.f;
	River->InletLength = River->ConfluenceLength = 600.f;
	River->RebuildSurface();

	// Trigger the same issue from the upstream and downstream ends. Keep the
	// existing pressure field alive through the entire sequence, never remesh it.
	for (int32 Sign : {-1, 1})
	{
		const FVector Anchor(Sign * 1760., 0., 0.);
		const FTransform Pose(Anchor);
		auto* Target = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), Pose);
		if (!TestNotNull(TEXT("receiver"), Target) || !Target->WaterBody || !Target->Coast) { return false; }
		Target->Extent = FVector2D(900., 1000.);
		Target->GridSpacing = 100.f;
		Target->WaveHeight = Target->WeatherInfluence = Target->FlowSpeed = 0.f;
		Target->WaterBody->Depth = 250.f;
		Target->WaterBody->bHold = true;
		Target->WaterBody->Rules.MaxRise = 60.f;
		Target->BedGrid.Size = FIntPoint(2, 2);
		Target->BedGrid.LocalMin = -Target->Extent;
		Target->BedGrid.LocalMax = Target->Extent;
		Target->BedGrid.Depths.Init(6.f, 4);
		Target->Coast->bOcean = true;
		Target->Coast->SwellHeight = Target->Coast->SandDepth = 0.f;
		Target->Coast->TideRange = 24.f;
		Target->Coast->TidePeriod = 20.f;
		Target->Coast->TidePhase = 0.f;
		Target->Coast->Resolution = 32;
		Target->Coast->RegionExtent = Target->Extent;
		Target->FinishSpawning(Pose);
		if (Sign > 0) { River->ConfluenceTarget = Target; }
		else { River->InletTarget = Target; }
		Target->SetWaveTime(5.f, true);
		const FVector2D Start(Sign * 750., 0.);
		const FVector2D Seam(Sign * 1040., 0.);
		constexpr float Dt = FDreamWaterRipples::Step;
		FDreamWaterRipples Bands[2];
		Bands[1].bLongWave = true;
		for (auto& Wave : Bands) { Wave.Impulse(Start, 64.f, 6.f, {}, {}, River); }

		auto Check = [&](const TCHAR* Label, bool bOpen)
		{
			FDreamWaterHydroSample H;
			TestEqual(Label, River->QueryHydro(FVector(Seam, 0.), H), bOpen);
			for (auto& Wave : Bands)
			{
				Wave.Advance(Dt, FVector2D::ZeroVector, River);
				const float Before = Wave.Sample(Seam).X;
				if (bOpen) { Wave.Impulse(Seam, 64.f, 7.f, {}, {}, River); }
				const float After = Wave.Sample(Seam).X;
				if (!((bOpen ? Before - After > 1.f : After == 0.f) && Wave.Origin == Start))
				{
					AddError(FString::Printf(TEXT("%s at end %d pitch %.1f open=%d pressure %.5f -> %.5f"),
						Label, Sign, Wave.Pitch(), int32(bOpen), Before, After));
				}
			}
		};
		Check(TEXT("flood tide covers the river"), false);
		Target->SetWaveTime(15.f, true);
		Check(TEXT("the same tile accepts a river impulse on the exposed shelf"), true);
		FDreamWaterState Rain;
		Rain.LevelOffset = 40.f;
		Target->WaterBody->SetState(Rain);
		Target->SetWaveTime(15.f, true);
		Check(TEXT("rain reconnects the receiver even at ebb"), false);
		Target->WaterBody->SetState(FDreamWaterState());
		Target->SetWaveTime(15.f, true);
		Check(TEXT("recession restores pressure"), true);
		Target->SetWaveTime(5.f, true);
		Check(TEXT("a returning tide closes the pressure cell"), false);
		Target->SetActorLocation(Anchor + FVector(Sign * 560., 0., 0.));
		Check(TEXT("displaced receiver reopens the same cell"), true);
		Target->SetActorLocation(Anchor);
		Check(TEXT("moving it back closes the old footprint"), false);

		// Air is a passive tracer. Keep the river flow at zero, change only
		// the receiver's speed and inspect the transport on the same grid.
		FDreamWaterWaveDomain Domain;
		constexpr int32 N = FDreamWaterRipples::Side;
		constexpr int32 I = (N / 2) * N + N / 2;
		for (int32 Direction : {1, -1})
		{
			Target->FlowSpeed = Direction * 105.f;
			Domain.Update(*River, Start, FDreamWaterRipples::Cell, Dt);
			TArray<float> Height, Previous, Air;
			Height.Init(0.f, N * N);
			Previous.Init(0.f, N * N);
			Air.Init(0.f, N * N);
			Air[I] = 1.f;
			Domain.Advance(Height, Previous, Air, false);
			TestTrue(TEXT("local current follows the receiving sheet through reversal"),
				Direction * (Air[I + 1] - Air[I - 1]) > .1f);
		}
		// In still weather no wave or tide is available to invalidate the
		// pressure tile. A brush can change a receiving bed in place.
		Target->Coast->TideRange = 0.f;
		Target->WaveHeight = 0.f;
		Target->SetWaveTime(0.f, true);
		TArray<float> Mark;
		Mark.Init(1.f, N * N);
		auto EditBed = [&](float Distance, bool bRiverWet)
		{
			Target->BedGrid.Depths.Init(Distance, 4);
			Target->RebuildSurface();
			Domain.Update(*River, Seam, FDreamWaterRipples::Cell, Dt);
			FDreamWaterWaveDomain Fresh;
			Fresh.Update(*River, Seam, FDreamWaterRipples::Cell, Dt);
			const float Stored = Domain.Read(Mark, I, FDreamWaterRipples::Cell).X;
			TestEqual(TEXT("static receiver depth changes retained mouth ownership"), Stored, bRiverWet ? 1.f : 0.f);
			TestEqual(TEXT("incremental pressure agrees with a new domain"), Stored, Fresh.Read(Mark, I, FDreamWaterRipples::Cell).X);
		};
		EditBed(24.f, false);
		EditBed(-24.f, true);
		EditBed(24.f, false);
		if (!TestTrue(TEXT("remove receiver"), Target->Destroy())) { return false; }
		Check(TEXT("removed target never leaves a closed cell behind"), true);
	}
	return true;
}

#endif
