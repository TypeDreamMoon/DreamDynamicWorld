// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterWaveDomain.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "DreamWaterBody.h"
#include "DreamWaterCoast.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSurface.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterShorePressureTest, "DreamWater.Hydro.ShorePressure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamWaterShorePressureTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	const FTransform Pose(FRotator(0., 32., 0.), FVector(2100., -3400., 365.), FVector(1.25, .86, 1.));
	auto* Sea = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), Pose);
	if (!TestNotNull(TEXT("sea"), Sea) || !Sea->Coast || !Sea->WaterBody) { return false; }
	Sea->WaterBody->bHold = true;
	Sea->WaterBody->Depth = 350.f;
	Sea->WeatherInfluence = 0.f;
	Sea->FlowSpeed = 83.f;
	Sea->Extent = FVector2D(5400., 5400.);
	Sea->GridSpacing = 120.f;
	auto& Coast = *Sea->Coast;
	Coast.bOcean = true;
	Coast.Resolution = 48;
	Coast.RegionExtent = FVector2D(1000., 1000.);
	Coast.TidePeriod = 20.f;
	Coast.TidePhase = 0.f;
	Coast.TideRange = 24.f;
	Coast.Shore.AddDefaulted_GetRef().Position = FVector2D(-165., -1350.);
	Coast.Shore.AddDefaulted_GetRef().Position = FVector2D(165., 1350.);
	Coast.Shore.Last().Hardness = .91f;
	auto& Pool = Coast.Pools.AddDefaulted_GetRef();
	Pool.Center = FVector2D(-305., 205.);
	Pool.Radius = 151.f;
	Sea->FinishSpawning(Pose);

	constexpr int32 N = FDreamWaterRipples::Side;
	constexpr int32 Middle = N * (N / 2) + N / 2;
	TArray<float> Marker;
	Marker.Init(1.f, N * N);
	for (int32 Variant = 0; Variant < 4; ++Variant)
	{
		const bool bLong = (Variant & 1) != 0;
		Sea->SetActorTransform(Pose);
		if (Variant == 2)
		{
			Coast.Shore.Reset();
			Coast.Pools.Reset();
			auto& Grid = Sea->BedGrid;
			Grid.Size = FIntPoint(17, 17);
			Grid.LocalMax = FVector2D(940., 870.);
			Grid.LocalMin = -Grid.LocalMax;
			Grid.Reflection = .71f;
			// The wide patch extends beyond the signed bed on all sides.
			for (int32 Y = 0; Y < Grid.Size.Y; ++Y)
			{
				for (int32 X = 0; X < Grid.Size.X; ++X)
				{
					Grid.Depths.Add(7.3f + 5.1f * (X - 8) + 1.33f * (Y - 8));
				}
			}
			Sea->RebuildSurface();
		}
		Sea->FlowSpeed = 83.f;
		const float Pitch = FDreamWaterRipples::Cell * (bLong ? 4.f : 1.f);
		FDreamWaterWaveDomain Patch, Reference;
		auto Compare = [&](const TCHAR* Label, FVector2D Centre, float Dt)
		{
			Patch.Update(*Sea, Centre, Pitch, Dt);
			// Self links are rejected by Receiver. A non-null target requires
			// the ordinary hydraulic query but leaves the physical column intact.
			Sea->ConfluenceTarget = Sea;
			Reference.Update(*Sea, Centre, Pitch, Dt);
			Sea->ConfluenceTarget = nullptr;
			TArray<float> H, P, A;
			H.Init(0.f, N * N);
			P.Init(0.f, N * N);
			A.Init(0.f, N * N);
			for (int32 Y = 1; Y < N - 1; ++Y)
			{
				for (int32 X = 1; X < N - 1; ++X)
				{
					const int32 I = Y * N + X;
					H[I] = float(I % 37 - 18) * .125f;
					P[I] = float(I % 23 - 11) * .0625f;
					A[I] = float(I % 17) * .03125f;
				}
			}
			TArray<float> RH = H, RP = P, RA = A;
			for (int32 Step = 0; Step < 2; ++Step)
			{
				Patch.Advance(H, P, A, bLong);
				Reference.Advance(RH, RP, RA, bLong);
				if (H != RH || P != RP || A != RA)
				{
					AddError(FString::Printf(TEXT("%s: pressure or advection mismatch, pitch %.1f, step %d"), Label, Pitch, Step));
					return;
				}
			}
		};

		const FVector2D Origin(Pose.GetLocation());
		Sea->SetWaveTime(5.f, true);
		Compare(Variant < 2 ? TEXT("rotated shelf and pool at flood") : TEXT("signed bed at flood"), Origin, .5f);
		TestEqual(TEXT("the centre is submerged at flood"), Patch.Read(Marker, Middle, Pitch).X, 1.f);
		Sea->SetWaveTime(15.f, true);
		Compare(TEXT("hold the same sample between tide ticks"), Origin, .25f);
		TestEqual(TEXT("no early refresh"), Patch.Read(Marker, Middle, Pitch).X, 1.f);
		Compare(TEXT("ebb"), Origin, .25f);
		TestEqual(TEXT("the exposed centre no longer carries pressure"), Patch.Read(Marker, Middle, Pitch).X, 0.f);
		Compare(TEXT("diagonal slide"), Origin + FVector2D(3., -2.) * Pitch, .01f);
		Sea->FlowSpeed = -67.f;
		Sea->SetActorLocation(Pose.GetLocation() + FVector(750000., -1000000., 120.));
		Sea->SetWaveTime(2.f, false);
		Sea->Tick(1.f / 15.f);
		const FVector2D Moved(Sea->GetActorLocation());
		Compare(TEXT("translated shelf and reversing current"), Moved, .01f);
		Compare(TEXT("partially covered tile"), Moved + FVector2D(5690., 3690.), .5f);
		Sea->SetActorRotation(FRotator(8., 32., -3.));
		Compare(TEXT("tilted sheet"), Moved, .5f);
		if (Variant == 3)
		{
			Coast.bOcean = false;
			Sea->SetActorTransform(Pose);
			Sea->RebuildSurface();
			Compare(TEXT("inland lake without a tide"), Origin, .5f);
			Sea->WaterBody->bMoveOwner = false;
			Sea->WaterBody->Rules.MaxRise = 50.f;
			Sea->WaterBody->SetState(FDreamWaterState());
			auto& Bed = Sea->BedGrid;
			Bed.Depths.Init(6.f, Bed.Size.X * Bed.Size.Y);
			Patch.Update(*Sea, Origin, Pitch, .01f);
			TestEqual(TEXT("wet signed bed before brush"), Patch.Read(Marker, Middle, Pitch).X, 1.f);
			Bed.Depths.Init(-1.f, Bed.Size.X * Bed.Size.Y);
			Patch.Update(*Sea, Origin, Pitch, .01f);
			TestEqual(TEXT("stationary tile picks up an in-place bed change"), Patch.Read(Marker, Middle, Pitch).X, 0.f);

			// No individual level step exceeds the deadband. Sliding must not
			// forget the accumulated rise of cells carried over from the old patch.
			for (int32 Slide = 1; Slide <= 4; ++Slide)
			{
				FDreamWaterState Rising;
				Rising.LevelOffset = .5f * Slide;
				Sea->WaterBody->SetState(Rising);
				Patch.Update(*Sea, Origin + FVector2D(Slide * Pitch, 0.), Pitch, .01f);
			}
			TestEqual(TEXT("slow flood reaches the retained centre after four shifts"),
				Patch.Read(Marker, Middle, Pitch).X, 1.f);
		}
	}
	return true;
}

#endif
