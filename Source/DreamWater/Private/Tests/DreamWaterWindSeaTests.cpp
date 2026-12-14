// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterCoastRuntime.h"
#include "DreamWaterBody.h"
#include "DreamWaterSurface.h"
#include "DreamWindSourceComponent.h"
#include "DreamWindSubsystem.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::WindSeaTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterWindMemory, "DreamWater.WindSea.Memory", DreamWater::WindSeaTests::Flags)
bool FDreamWaterWindMemory::RunTest(const FString& Parameters)
{
	using namespace DreamWater::Coast;
	TestEqual(TEXT("daylight wind includes the last plane"), FDreamWaterCoastRuntime::UploadPlanes(true, false), 7);
	TestEqual(TEXT("night wind includes both fields"), FDreamWaterCoastRuntime::UploadPlanes(true, true), 7);
	TestEqual(TEXT("night bay without wind"), FDreamWaterCoastRuntime::UploadPlanes(false, true), 6);
	TestEqual(TEXT("no optional fields"), FDreamWaterCoastRuntime::UploadPlanes(false, false), 5);
	FWindSea Sea;
	const auto Force = [](FWindSea& S, FVector2f V, float T)
	{
		S.Advance(V, Response(T, .22f), Response(T, 1.6f), Response(T, 3.6f));
	};
	const FVector2f East(1300.f, 0.f);
	Force(Sea, East, .24f);
	TestTrue(TEXT("short waves get a head start"), Sea.Chop.X > .8f && Sea.Gains().R < .55f);
	Force(Sea, East, 3.76f);
	FWindSea Fine;
	for (int32 I = 0; I < 60; ++I) { Force(Fine, East, 1.f / 15.f); }
	TestNearlyEqual(TEXT("subdivision preserves accumulated variance"), Fine.Energy.R, Sea.Energy.R, .00001f);
	const auto Before = Sea.Gains();
	Force(Sea, -East, .7f);
	const auto After = Sea.Gains();
	TestTrue(TEXT("opposing crests coexist after a turn"), After.R > 1.f && After.R < Before.R && After.G > .65f
		&& After.B == 0.f && After.A == 0.f && Sea.Chop.X < -.9f);
	Force(Sea, FVector2f::ZeroVector, 1.5f);
	TestTrue(TEXT("ripples fade first"), Sea.Chop.Size() < .005f && Sea.Gains().R > .75f && Sea.Gains().G > .50f);
	Force(Sea, FVector2f::ZeroVector, 100.f);
	TestTrue(TEXT("eventual calm"), Sea.Drive < .0001f);
	for (int32 I = 0; I < 160; ++I)
	{
		Force(Sea, FVector2f(FMath::Cos(I * .9f), FMath::Sin(I * .9f)) * 7000.f, .12f);
		const auto A = Sea.Gains();
		if (A.R*A.R + A.G*A.G + A.B*A.B + A.A*A.A > 2.051f * 2.051f) { AddError(TEXT("wind variance unbounded")); break; }
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterWindGeometry, "DreamWater.WindSea.Displacement", DreamWater::WindSeaTests::Flags)
bool FDreamWaterWindGeometry::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	const auto Sample = [](float X, float Y, float Seconds, float Gain = 1.f, float Depth = 300.f)
	{
		return DWW_CoastModel(float2(X, Y), Seconds, float2(1.f, 0.f), float4(0.f, 0.f, 0.f, 1.f),
			float4(Depth, 4200.f + X, 1.f, 0.f), float4(1.f, Gain, 0.f, 0.f), float4(0.f), float4(0.f),
			float4(1.28f, .79f, .51f, .43f));
	};
	float Limit = 0.f;
	for (int32 I = 0; I < 41; ++I)
	{
		const float T = I * .17f;
		const auto C = Sample(70.f, -83.f, T);
		Limit = FMath::Max(Limit, FMath::Abs(C.Swell.x));
		TestNearlyEqual(TEXT("crest displacement gradient X"), C.Swell.y,
			Sample(70.5f, -83.f, T).Swell.x - Sample(69.5f, -83.f, T).Swell.x, .00015f);
		TestNearlyEqual(TEXT("crest displacement gradient Y"), C.Swell.z,
			Sample(70.f, -82.5f, T).Swell.x - Sample(70.f, -83.5f, T).Swell.x, .00015f);
		TestEqual(TEXT("no fresh caps in a lull"), C.Breaker, 0.f);
	}
	TestTrue(TEXT("visible heave with no base wave"), Limit > 5.f);
	TestNearlyEqual(TEXT("wrapped coast time"), Sample(0.f, 1.f, -1024.f).Swell.x, Sample(0.f, 1.f, 1024.f).Swell.x, .016f);
	TestEqual(TEXT("no displacement through solid ice"), Sample(70.f, -83.f, .2f, 0.f).Swell.x, 0.f);
	TestEqual(TEXT("dry bed blocks the new swell"), Sample(70.f, -83.f, .2f, 1.f, -50.f).Swell.x, 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterGustFront, "DreamWater.WindSea.TravellingFront", DreamWater::WindSeaTests::Flags)
bool FDreamWaterGustFront::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Wind = UDreamWindSubsystem::Get(World);
	if (!TestNotNull(TEXT("wind"), Wind)) { return false; }
	Wind->LockWind(TEXT("WaterTest"), FVector::ForwardVector, 0.f);
	Wind->Tick(0.f);
	const FTransform Pose(FVector(1720., 650., 250.));
	auto* W = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), Pose,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("surface"), W)) { return false; }
	W->WaterBody->bHold = true;
	W->WaterBody->Depth = 520.f;
	W->WaveHeight = W->WeatherInfluence = 0.f;
	W->GridSpacing = 50.f;
	W->Extent = FVector2D(2600., 2600.);
	W->Coast->Resolution = 48;
	W->Coast->RegionExtent = W->Extent;
	W->Coast->bLocalWind = true;
	W->FinishSpawning(Pose);
	W->SetWaveTime(0.f, false);
	const FVector A = Pose.GetLocation() - FVector(800., 0., 0.);
	const FVector B = Pose.GetLocation() + FVector(800., 0., 0.);
	const FVector2D Start = FVector2D(A) - FVector2D(800., 0.);
	TestFalse(TEXT("ignore a stationary path"), W->SweepWind(Start, Start, 1750.f, 740.f, 4.f));
	TestTrue(TEXT("launch moving wind"), W->SweepWind(Start, Start + FVector2D(3200., 0.), 1750.f, 740.f, 4.f));
	const auto Step = [&](int32 Frames)
	{
		for (int32 I = 0; I < Frames; ++I)
		{
			Wind->Tick(1.f / 30.f);
			W->Tick(1.f / 30.f);
		}
	};
	const auto* Gust = W->FindComponentByClass<UDreamWindSourceComponent>();
	TestTrue(TEXT("registered gust participates before the world's first tick"), Gust && Gust->IsRegistered() && Gust->IsActive());
	Step(34);
	const float AirA = float(W->SampleSurfaceWind(A).X);
	const float AirB = float(W->SampleSurfaceWind(B).X);
	AddInfo(FString::Printf(TEXT("front t=1.13 A=%.2f B=%.2f cm/s"), AirA, AirB));
	TestTrue(TEXT("upwind gauge leads"), AirA > 850.f && AirB < 10.f);
	const auto Held = W->Coast->SampleCoast(A);
	W->SetWaveTime(W->GetWaveTime(), true);
	Step(8);
	TestTrue(TEXT("freeze stops gusts and wave memory"), W->Coast->SampleCoast(A).WindSea == Held.WindSea
		&& FMath::IsNearlyEqual(float(W->SampleSurfaceWind(A).X), AirA));
	W->SetWaveTime(W->GetWaveTime(), false);
	Step(60);
	AddInfo(FString::Printf(TEXT("front t=3.13 A=%.2f B=%.2f cm/s"), W->SampleSurfaceWind(A).X, W->SampleSurfaceWind(B).X));
	TestTrue(TEXT("front has travelled"), W->SampleSurfaceWind(B).X > 850. && W->SampleSurfaceWind(A).Size() < 10.);
	const auto Wake = W->Coast->SampleCoast(A);
	TestTrue(TEXT("open water keeps the passing wave"), Wake.WindSea.X > .25 && Wake.WindSea.Y < .001);
	TestTrue(TEXT("gameplay samples the same displacement"), W->BackgroundWave(A).Equals(Wake.Swell, .001f));
	Step(55);
	TestNull(TEXT("wind component expires"), W->FindComponentByClass<UDreamWindSourceComponent>());
	TestTrue(TEXT("front leaves no moving air"), W->SampleSurfaceWind(B).Size() < 10.);
	W->Coast->bLocalWind = false;
	Step(1);
	TestTrue(TEXT("disable drops all wind bands"), W->Coast->SampleCoast(A).WindSea == FVector4(0., 0., 0., 0.));
	return true;
}

#endif