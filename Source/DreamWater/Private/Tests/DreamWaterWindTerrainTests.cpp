// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterWindTerrain.h"
#include "DreamWaterBody.h"
#include "DreamWaterCoastRuntime.h"
#include "DreamWaterSurface.h"
#include "DreamWindSubsystem.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterWindTerrainTest, "DreamWater.Coast.WindTerrain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamWaterWindTerrainTest::RunTest(const FString& Parameters)
{
	using DreamWater::Coast::FWindTerrain;
	FDreamWaterCoastRuntime R;
	R.Centre = FVector2D(-494000., 27000.);
	R.Span = FVector2D(12800., 9600.);
	R.N = 128;
	R.Count = R.N * R.N;
	R.Cells.SetNum(R.Count);
	// A circular island on a rectangular grid. Offset the patch far from the
	// owner's origin as on a 10 km ocean with detail only at one end.
	for (int32 I = 0; I < R.Count; ++I)
	{
		R.Cells[I].bValid = true;
		R.Cells[I].Depth = float(.6 * ((R.Point(I) - R.Centre).Size() - 650.));
	}

	const FWindTerrain Terrain(R);
	const FVector2D East(1000., 0.);
	const FVector2D LeePoint = R.Centre + FVector2D(1200., 0.);
	const FVector2D Lee = Terrain.Apply(LeePoint, East);
	const FVector2D Front = Terrain.Apply(R.Centre - FVector2D(1200., 0.), East);
	TestTrue(TEXT("an oncoming stream slows less than its wake"),
		Front.X > 850. && Front.X < East.X && Lee.X > 100. && Lee.X < .6 * Front.X);
	TestTrue(TEXT("symmetric terrain creates no lateral force on axis"), FMath::Abs(Lee.Y) < .1);
	TestTrue(TEXT("reversing wind immediately swaps the two exposures"),
		Terrain.Apply(LeePoint, -East).Equals(-Front, .1));
	TestTrue(TEXT("no wind is created from calm"), Terrain.Apply(LeePoint, FVector2D::ZeroVector).IsNearlyZero());
	TestTrue(TEXT("an unobstructed strip keeps the input"), Terrain.Apply(LeePoint + FVector2D(0., 2000.), East) == East);
	TestTrue(TEXT("the wake tapers into open water"),
		Terrain.Apply(R.Centre + FVector2D(3000., 0.), East).X > Lee.X + 100.
		&& Terrain.Apply(R.Centre + FVector2D(5700., 0.), East) == East);

	const FVector2D Right = Terrain.Apply(R.Centre + FVector2D(-700., 650.), East);
	const FVector2D Left = Terrain.Apply(R.Centre + FVector2D(-700., -650.), East);
	TestTrue(TEXT("opposing flanks split the wind without reversing it"),
		Right.Y > 100. && Left.Y < -100. && FMath::Abs(Right.Y + Left.Y) < .1 && Right.X > 0.);
	TestTrue(TEXT("flank flow turns back toward the wake"),
		Terrain.Apply(LeePoint + FVector2D(0., 650.), East).Y < -30.);

	double Jump = 0.;
	FVector2D Last = Lee;
	for (int32 Degree = 1; Degree <= 360; ++Degree)
	{
		const double A = FMath::DegreesToRadians(double(Degree));
		const FVector2D Next = Terrain.Apply(LeePoint, FVector2D(FMath::Cos(A), FMath::Sin(A)) * East.X);
		Jump = FMath::Max(Jump, (Last - Next).Size());
		Last = Next;
	}
	TestTrue(TEXT("a one-degree wind turn cannot flip the wake at a cell boundary"), Jump < 90. && Last.Equals(Lee, .1));

	R.SeaLevel = 200.f;
	R.Ocean.B = 200.f;
	TestTrue(TEXT("a drowned shoal cannot shelter air"), FWindTerrain(R).Apply(LeePoint, East) == East);
	R.SeaLevel = R.Ocean.B = 0.f;
	for (auto& C : R.Cells) { C.bValid = false; }
	TestTrue(TEXT("unknown land does not form a wall"), FWindTerrain(R).Apply(LeePoint, East) == East);
	R.Span.X = 0.;
	TestTrue(TEXT("zero-area regions leave ambient wind intact"), FWindTerrain(R).Apply(LeePoint, East) == East);
	R.Span.X = 12800.;
	R.Cells.Reset();
	TestTrue(TEXT("incomplete terrain is safe"), FWindTerrain(R).Apply(LeePoint, East) == East);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterWindBedTest, "DreamWater.Coast.WindBed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamWaterWindBedTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Wind = World->GetSubsystem<UDreamWindSubsystem>();
	if (!TestNotNull(TEXT("wind"), Wind)) { return false; }
	const FTransform Pose(FRotator(0., 90., 0.), FVector(33000., -46000., 300.));
	FDreamWindGlobalWind G;
	G.Direction = FVector::RightVector;
	G.Speed = 1000.f;
	G.GustStrength = G.TurbulenceStrength = 0.f;
	Wind->SetGlobalWind(G, 0.f);
	// A featureless world grid isolates the extra relief of the actual signed lake bed.
	Wind->PinTerrainGridForTest(Pose.GetLocation(), [](const FVector2D&) { return 0.f; });
	Wind->Tick(1.f / 60.f);
	ADreamWaterSurface* Lake = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), Pose,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("lake"), Lake) || !Lake->WaterBody || !Lake->Coast) { return false; }
	Lake->WaterBody->bHold = true;
	Lake->WaterBody->Depth = 300.f;
	Lake->WaveHeight = 0.f;
	Lake->Extent = FVector2D(3600., 2400.);
	Lake->GridSpacing = 100.f;
	auto& Coast = *Lake->Coast;
	Coast.RegionExtent = Lake->Extent;
	Coast.Resolution = 96;
	Coast.bLocalWind = Coast.bWindTerrain = true;
	auto& Bed = Lake->BedGrid;
	Bed.LocalMin = -Lake->Extent;
	Bed.LocalMax = Lake->Extent;
	Bed.Size = FIntPoint(73, 49);
	const FVector2D Island(600., -400.);
	for (int32 Y = 0; Y < Bed.Size.Y; ++Y)
	{
		for (int32 X = 0; X < Bed.Size.X; ++X)
		{
			const FVector2D Local = Bed.LocalMin + FVector2D(100. * X, 100. * Y);
			Bed.Depths.Add(float(.6 * ((Local - Island).Size() - 650.)));
		}
	}
	Lake->FinishSpawning(Pose);

	const FVector2D Behind = Island + FVector2D(1200., 0.);
	const FVector At = Pose.TransformPosition(FVector(Behind, 0.));
	const FVector Before = Pose.TransformPosition(FVector(Island - FVector2D(1200., 0.), 0.));
	float Time = 0.f;
	auto Sample = [&]()
	{
		for (int32 I = 0; I < 4; ++I)
		{
			Time += .2f;
			Coast.Advance(.2f, Time, 0.f, FVector2D(0., 1.), false);
		}
		return Lake->SampleSurfaceWind(At).Y;
	};
	const double Sheltered = Sample();
	TestTrue(TEXT("rotating the bed rotates the lee in world space"),
		Sheltered > 100. && Sheltered < 650. && Lake->SampleSurfaceWind(Before).Y > 800.);
	TestTrue(TEXT("coast and boat read the same air"),
		FMath::Abs(Coast.SampleCoast(At).Wind.Y - Sheltered) < 1.);
	Coast.bWindTerrain = false;
	TestTrue(TEXT("disabling relief restores air speed even at short wave fetch"), FMath::Abs(Sample() - G.Speed) < 5.);
	Coast.bWindTerrain = true;
	auto& Mask = Coast.Shelters.AddDefaulted_GetRef();
	Mask.Center = Behind;
	Mask.Radius = 400.f;
	Mask.Exposure = .2f;
	TestTrue(TEXT("authored shelter attenuates the locally deflected wind once"), FMath::Abs(Sample() - .2 * Sheltered) < 5.);
	Coast.Shelters.Reset();
	for (float& Depth : Bed.Depths) { Depth = 300.f; }
	TestTrue(TEXT("same-size bed edits and shelter removal clear the lee"), FMath::Abs(Sample() - G.Speed) < 5.);
	return true;
}

#endif
