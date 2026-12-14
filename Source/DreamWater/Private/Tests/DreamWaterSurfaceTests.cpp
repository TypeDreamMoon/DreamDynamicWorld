// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterSurface.h"

#include "DreamWaterBedProbe.h"
#include "DreamWaterBody.h"
#include "DreamWaterCoast.h"
#include "DreamWaterFlow.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSubsystem.h"
#include "DreamWindHlslShim.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "PhysicsEngine/BodySetup.h"
#include "PixelFormat.h"
#include "RHI.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWind::Hlsl
{
#define DWW_FN inline
#include "DreamWaterWaves.h"
#undef DWW_FN
}

namespace DreamWater::SurfaceTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	// A 90-degree turn sends local +X down world +Y. The river falls one cm every ten downstream.
	static ADreamWaterSurface* Spawn(UWorld& World, bool bRiver)
	{
		const FTransform Frame(FRotator(0, 90, 0), FVector(bRiver ? -3000 : 3000, 500, 400));
		UClass* Type = bRiver ? ADreamWaterRiver::StaticClass() : ADreamWaterSurface::StaticClass();
		ADreamWaterSurface* Water = World.SpawnActorDeferred<ADreamWaterSurface>(Type, Frame, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Water || !Water->WaterBody || !Water->SurfaceMesh)
		{
			return nullptr;
		}
		Water->Extent = FVector2D(500, 250);
		Water->GridSpacing = 50.f;
		Water->WeatherInfluence = 0.f;
		Water->FlowSpeed = 70.f;
		Water->WaveHeight = 0.f;
		Water->WaveHeading = -90.f;
		Water->WavelengthScale = 1.5f;
		Water->WaterBody->Depth = 160.f;
		Water->WaterBody->bHold = true;
		if (ADreamWaterRiver* River = Cast<ADreamWaterRiver>(Water))
		{
			if (!River->Path) { return nullptr; }
			River->Width = 400.f;
			River->Path->SetSplinePoints({ FVector(-1000, 0, 100), FVector(1000, 0, -100) },
				ESplineCoordinateSpace::Local, false);
			River->Path->SetSplinePointType(0, ESplinePointType::Linear, false);
			River->Path->SetSplinePointType(1, ESplinePointType::Linear, true);
		}
		Water->FinishSpawning(Frame);
		FDreamWaterState State;
		State.LevelOffset = 20.f;
		State.Turbidity = 0.35f;
		Water->WaterBody->SetState(State);
		Water->SetWaveTime(0.f, true);
		return Water;
	}

	static bool CanRender()
	{
		return FApp::CanEverRender() && !GUsingNullRHI;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterRippleStabilityTest, "DreamWater.Ripples.Stability", DreamWater::SurfaceTests::Flags)
bool FDreamWaterRippleStabilityTest::RunTest(const FString& Parameters)
{
	using FField = FDreamWaterRipples;
	const FVector2D Centre(125.5, -71.25);
	const FVector2D Still = FVector2D::ZeroVector;
	FField Field;
	Field.Impulse(Centre, 0.f, 10.f);
	Field.Impulse(Centre, 40.f, 0.f);
	TestFalse(TEXT("invalid impacts leave the patch dormant"), Field.Active());
	Field.Impulse(Centre, 40.f, 6.f);
	if (!TestTrue(TEXT("first impact activates the patch"), Field.Active())) { return false; }
	TestTrue(TEXT("depression and displaced rim"), Field.Sample(Centre).X < -4.f
		&& Field.Sample(Centre + FVector2D(40, 0)).X > 0.f);

	TArray<FFloat16Color> Pixels;
	Field.Encode(Pixels);
	if (!TestEqual(TEXT("one texel per lattice point"), Pixels.Num(), FField::Side * FField::Side)) { return false; }
	const int32 X = FField::Side / 2 + 1, Y = FField::Side / 2 - 1;
	const FVector2D Texel = Centre + FVector2D(1.5, -0.5) * FField::Cell;
	const FVector3f S = Field.Sample(Texel);
	const FLinearColor P = Pixels[Y * FField::Side + X].GetFloats();
	TestTrue(TEXT("signed height, both gradient axes and activity survive half precision"),
		S.Y > 0.f && S.Z < 0.f && FVector3f(P.R, P.G, P.B).Equals(S, 0.003f) && P.A > 0.f && P.A <= 1.f);

	FField Split = Field;
	TestFalse(TEXT("a fraction of a step waits"), Split.Advance(FField::Step * 0.5f, Still));
	TestTrue(TEXT("two halves complete one step"), Split.Advance(FField::Step * 0.5f, Still));
	for (int32 I = 1; I < 16; ++I) { Split.Advance(FField::Step, Still); }
	Field.Advance(16.f * FField::Step, Still);
	const FVector2D Front = Centre + FVector2D(83, 0);
	TestTrue(TEXT("the wave travels beyond the original impact"), FMath::Abs(Field.Sample(Front).X) > 0.001f);
	TestTrue(TEXT("same heights and slopes at different frame rates"),
		Field.Sample(Texel).Equals(Split.Sample(Texel), 1.e-5f) && Field.Sample(Front).Equals(Split.Sample(Front), 1.e-5f));

	for (int32 I = 0; I < 32; ++I)
	{
		Field.Impulse(Centre, 80.f, 1000.f);
		Field.Advance(FField::Step, Still);
	}
	Field.Encode(Pixels);
	bool bBounded = true;
	for (const FFloat16Color& Pixel : Pixels)
	{
		const FLinearColor Value = Pixel.GetFloats();
		bBounded &= FMath::Abs(Value.R) <= 25.f && FMath::IsFinite(Value.G) && FMath::IsFinite(Value.B)
			&& Value.A >= 0.f && Value.A <= 1.f;
	}
	TestTrue(TEXT("repeated impacts stay finite and bounded throughout the texture"), bBounded);
	for (int32 I = 0; I < 2 * FField::Lifetime; ++I) { Field.Advance(0.5f, Still); }
	TestTrue(TEXT("idle water returns to rest"), !Field.Active() && Field.Sample(Centre).IsZero());
	Field.Impulse(Centre, 40.f, -6.f);
	TestTrue(TEXT("an inverted impact starts clean"), Field.Sample(Centre).X > 4.f);
	TestTrue(TEXT("a long pause retires the patch once"), Field.Advance(2.f, Still)
		&& !Field.Active() && !Field.Advance(FField::Step, Still));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterWakeAirTest, "DreamWater.Ripples.Aeration", DreamWater::SurfaceTests::Flags)
bool FDreamWaterWakeAirTest::RunTest(const FString& Parameters)
{
	using FField = FDreamWaterRipples;
	FField Field;
	Field.Impulse(FVector2D::ZeroVector, 40.f, 4.f);
	constexpr int32 N = FField::Side;
	constexpr int32 C = (N / 2) * (N + 1);
	TArray<FFloat16Color> Pixels;
	Field.Encode(Pixels);
	auto Alpha = [&](int32 I) { return Pixels[I].GetFloats().A; };
	const float Before = Alpha(C);
	// At the broad centre the air fraction dominates the slope channel.
	const float Mixed = Before * .92f + .02f * (Alpha(C - 1) + Alpha(C + 1) + Alpha(C - N) + Alpha(C + N));
	FField Split = Field;
	Field.Advance(FField::Step, FVector2D::ZeroVector);
	Field.Encode(Pixels);
	TestTrue(TEXT("a step mixes the old neighbours before decay"), Mixed < Before && FMath::IsNearlyEqual(Alpha(C), .988f * Mixed, .001f));
	for (int32 I = 1; I < 18; ++I) { Field.Advance(FField::Step, FVector2D::ZeroVector); }
	for (int32 I = 0; I < 9; ++I) { Split.Advance(2.f * FField::Step, FVector2D::ZeroVector); }
	Field.Encode(Pixels);
	TArray<FFloat16Color> Other;
	Split.Encode(Other);
	bool bSymmetric = true;
	bool bEqual = true;
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 K = I + J * N;
			bSymmetric &= FMath::IsNearlyEqual(Alpha(K), Alpha(N - I - 1 + J * N), .001f)
				&& FMath::IsNearlyEqual(Alpha(K), Alpha(I + (N - J - 1) * N), .001f);
			bEqual &= Alpha(K) == Other[K].GetFloats().A;
		}
	}
	TestTrue(TEXT("no directional bias from in-place processing"), bSymmetric);
	TestTrue(TEXT("the same number of fixed steps gives the same air field"), bEqual);

	// Also check the footprint before diffusion, away from the lattice centre.
	// A clipped negative or positive tail would survive the fixed-step checks.
	const FVector2D Offset = FVector2D(19.25, -12.375) * FField::Cell;
	Field.Impulse(Offset, 40.f, 4.f);
	Split.Impulse(-Offset, 40.f, 4.f);
	Field.Encode(Pixels);
	Split.Encode(Other);
	bool bMirrored = true;
	for (int32 K = 0; K < N * N; ++K)
	{
		const FLinearColor A = Pixels[K].GetFloats();
		const FLinearColor B = Other[N * N - 1 - K].GetFloats();
		bMirrored &= FMath::IsNearlyEqual(A.R, B.R, .001f) && FMath::IsNearlyEqual(A.A, B.A, .001f)
			&& FMath::IsNearlyEqual(A.G, -B.G, .001f) && FMath::IsNearlyEqual(A.B, -B.B, .001f);
	}
	TestTrue(TEXT("mirrored subcell impacts have mirrored heights, gradients and entrained air"), bMirrored);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterRippleWindowTest, "DreamWater.Ripples.Window", DreamWater::SurfaceTests::Flags)
bool FDreamWaterRippleWindowTest::RunTest(const FString& Parameters)
{
	using FField = FDreamWaterRipples;
	const FVector2D First(100000123.25, -90000123.5);
	const FVector2D Probe = First + FVector2D(12.75, 5.25);
	const FVector2D Still = FVector2D::ZeroVector;
	FField Field;
	Field.Impulse(First, 38.f, 5.f);
	Field.Advance(FField::Step, Still);
	FField Control = Field;
	Field.Impulse(First + FVector2D(51.25, -49.25) * FField::Cell, 26.f, 3.f);
	TestTrue(TEXT("large-world window moves by whole cells in both directions"),
		Field.Origin.Equals(First + FVector2D(51, -49) * FField::Cell, 1.e-5));
	TestTrue(TEXT("the first wake stays put"), !Control.Sample(Probe).IsNearlyZero()
		&& Field.Sample(Probe).Equals(Control.Sample(Probe), 1.e-5f));

	const FVector2D Flow(85, -42);
	const FVector2D Travel = Flow * FField::Step;
	Control.Advance(FField::Step, Still);
	Field.Advance(FField::Step, Flow);
	TestTrue(TEXT("the previous frame moves too, preserving velocity under advection"),
		Field.Sample(Probe + Travel).Equals(Control.Sample(Probe), 1.e-5f));
	const FVector2D Far = First + FVector2D(2 * FField::Span, -3 * FField::Span);
	Field.Impulse(Far, 25.f, 3.f);
	FField Fresh;
	Fresh.Impulse(Far, 25.f, 3.f);
	TestTrue(TEXT("teleport clears the old patch"), Field.Sample(First).IsZero() && Field.Origin.Equals(Far));
	Field.Advance(FField::Step, Still);
	Fresh.Advance(FField::Step, Still);
	TestTrue(TEXT("no old velocity in a new patch"), Field.Sample(Far).Equals(Fresh.Sample(Far), 1.e-5f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterOpenWavesTest, "DreamWater.Surface.OpenWaterWaves", DreamWater::SurfaceTests::Flags)
bool FDreamWaterOpenWavesTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = DreamWater::SurfaceTests::Spawn(*World, false);
	ADreamWaterSurface* River = DreamWater::SurfaceTests::Spawn(*World, true);
	if (!TestNotNull(TEXT("sheet"), Sheet) || !TestNotNull(TEXT("river"), River)
		|| !TestNotNull(TEXT("coast"), Sheet->Coast.Get())) { return false; }

	Sheet->SetWaveTime(3.5f, true);
	Sheet->ApplyOpenWaterWaves();
	Sheet->Tick(.25f);
	TestNearlyEqual(TEXT("preset preserves phase and freeze"), Sheet->GetWaveTime(), 3.5f);
	TestTrue(TEXT("longer crests for the study grid"), Sheet->WavelengthScale * 183.f > 4.f * 85.f);
	const FVector P = Sheet->GetActorLocation() + FVector(50, 100, -50);
	float Low = UE_BIG_NUMBER, High = -UE_BIG_NUMBER;
	for (int32 I = 0; I <= 60; ++I)
	{
		const float T = 3.5f + I * .1f;
		if (I) { Sheet->SetWaveTime(T, true); }
		FDreamWaterSample Sample;
		if (!TestTrue(TEXT("open water sample"), Sheet->SampleWater(P, Sample))) { return false; }
		using namespace DreamWind::Hlsl;
		const float3 H = DWW_Swell(float2(50, 100), float4(Sheet->WaveHeight, Sheet->WavelengthScale, T, 0.f), float2(1, 0));
		TestNearlyEqual(TEXT("displacement and sample agree"), Sample.Height, 420.f + H.x, .001f);
		TestNearlyEqual(TEXT("crest tilt and sample agree"), Sample.Normal, FVector(-H.y, -H.z, 1).GetSafeNormal(), .0001f);
		Low = FMath::Min(Low, Sample.Height);
		High = FMath::Max(High, Sample.Height);
	}
	TestTrue(TEXT("visible heave over six seconds"), High - Low > 12.f);
	River->ApplyOpenWaterWaves();
	TestTrue(TEXT("spline river remains unchanged"), River->WaveHeight == 0.f && River->WavelengthScale == 1.5f);
	const float LakeHeight = Sheet->WaveHeight;
	Sheet->Coast->bOcean = true;
	Sheet->Coast->SwellLength = 4800.f;
	Sheet->ApplyOpenWaterWaves();
	TestTrue(TEXT("ocean wave groups"), Sheet->WaveHeight > LakeHeight && Sheet->Coast->SwellHeight > 50.f);
	TestEqual(TEXT("retain authored swell length"), Sheet->Coast->SwellLength, 4800.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterSurfaceSheetTest, "DreamWater.Surface.Sheet", DreamWater::SurfaceTests::Flags)
bool FDreamWaterSurfaceSheetTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = DreamWater::SurfaceTests::Spawn(*World, false);
	if (!TestNotNull(TEXT("sheet"), Sheet)) { return false; }

	const FVector Point = Sheet->GetActorLocation() + FVector(50, 100, -50);
	const FVector Dry = Sheet->GetActorLocation() + FVector(260, 0, -50);
	FDreamWaterSample At;
	if (!TestTrue(TEXT("sample a rotated sheet"), Sheet->SampleWater(Point, At))) { return false; }
	TestNearlyEqual(TEXT("rest plus one rise"), At.Height, 420.f);
	TestNearlyEqual(TEXT("positive below the water"), At.Submersion, 70.f);
	TestNearlyEqual(TEXT("rotated shore distance"), At.DistanceToBank, 200.f);
	TestNearlyEqual(TEXT("silt from the body"), At.Turbidity, 0.35f);
	TestNearlyEqual(TEXT("local current in world space"), At.Velocity, FVector(0, 70, 0));
	TestFalse(TEXT("bank is dry"), Sheet->SampleWater(Dry, At));
	TestEqual(TEXT("no stale sample on a miss"), At.Height, 0.f);
	TestFalse(TEXT("no ripple on shore"), Sheet->SplashAt(Dry));
	if (DreamWater::SurfaceTests::CanRender() || Sheet->GetProperties().bIsEnabled)
	{
		TestTrue(TEXT("eye under the sheet"), Sheet->EncompassesPoint(Point, 0.f, nullptr));
		TestFalse(TEXT("sheet volume stops at the rotated shore"), Sheet->EncompassesPoint(Dry, 0.f, nullptr));
	}

	// Feed the WPO function independently with the known world-relative XY, heading, amplitude and phase.
	Sheet->WaveHeight = 8.f;
	Sheet->SetWaveTime(1.25f, true);
	Sheet->Tick(0.25f);
	TestNearlyEqual(TEXT("frozen phase survives a tick"), Sheet->GetWaveTime(), 1.25f);
	using namespace DreamWind::Hlsl;
	const float3 Wave = DWW_Swell(float2(50, 100), float4(8.f, 1.5f, 1.25f, 0.f), float2(1, 0));
	FDreamWaterSample Frozen;
	if (!TestTrue(TEXT("frozen swell"), Sheet->SampleWater(Point, Frozen))) { return false; }
	TestNearlyEqual(TEXT("height matches WPO"), Frozen.Height, 420.f + Wave.x, 0.001f);
	TestNearlyEqual(TEXT("slopes match WPO"), Frozen.Normal, FVector(-Wave.y, -Wave.z, 1).GetSafeNormal(), 0.0001f);
	TestNearlyEqual(TEXT("frozen swell has no vertical speed"), Frozen.Velocity.Z, 0.0);
	Sheet->SetWaveTime(1.25f, false);
	Sheet->Tick(0.25f);
	TestNearlyEqual(TEXT("resume from the selected phase"), Sheet->GetWaveTime(), 1.5f);
	TestTrue(TEXT("the moving crest changes height"), Sheet->SampleWater(Point, At) && FMath::Abs(At.Height - Frozen.Height) > 0.1f);
	Sheet->SetWaveTime(1.25f, true);
	TestTrue(TEXT("scrubbing restores the same height"), Sheet->SampleWater(Point, At)
		&& FMath::IsNearlyEqual(At.Height, Frozen.Height, 0.001f));

	// A single-precision accumulator would lose every 60 Hz tick at this age.
	Sheet->SetWaveTime(524289.25f, false);
	FDreamWaterSample Old, Next;
	TestTrue(TEXT("six-day clock keeps phase"), Sheet->SampleWater(Point, Old) && FMath::IsNearlyEqual(Old.Height, Frozen.Height, 0.001f));
	Sheet->Tick(1.f / 60.f);
	TestTrue(TEXT("one more frame still moves the surface"), Sheet->SampleWater(Point, Next)
		&& FMath::Abs(Next.Height - Old.Height) > 0.002f
		&& FMath::IsNearlyEqual(Next.Height - Old.Height, float(Old.Velocity.Z / 60.0), 0.001f));
	Sheet->SetWaveTime(1024.f - 1.f / 128.f, false);
	TestTrue(TEXT("no discontinuity of the swell at clock wrap"), Sheet->SampleWater(Point, Old)
		&& FMath::IsFinite(Old.Velocity.Z) && FMath::Abs(Old.Velocity.Z) < 60.0);
	Sheet->SetWaveTime(1.25f, true);

	TestTrue(TEXT("project an airborne contact onto the sheet"), Sheet->SplashAt(Point + FVector(0, 0, 500), 40.f, 6.f));
	TestTrue(TEXT("contact adds a depression to the swell"), Sheet->SampleWater(Point, At) && At.Height < Frozen.Height - 4.f);
	Sheet->ClearRipples();
	TestTrue(TEXT("clearing wakes preserves the swell"), Sheet->SampleWater(Point, At)
		&& FMath::IsNearlyEqual(At.Height, Frozen.Height, 0.001f));
	Sheet->bInteractive = false;
	TestFalse(TEXT("the interaction switch rejects impacts"), Sheet->SplashAt(Point));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterBedScheduleTest, "DreamWater.BedProbe.Schedule", DreamWater::SurfaceTests::Flags)
bool FDreamWaterBedScheduleTest::RunTest(const FString& Parameters)
{
	using EAction = FDreamWaterBedSchedule::EAction;
	FDreamWaterBedSchedule Bed;
	const FVector First(101., -204., 80.), Far(4500., 100., 75.), Next(460., -204., 80.);
	Bed.Request(First, 100., -17.f, 0, 9);
	TestFalse(TEXT("above the crossing band needs no capture"), Bed.HasWork());
	Bed.Request(Far, 100., 25.f, 1, 10);
	Bed.Request(First, 100., 20.f, 0, 10);
	TestTrue(TEXT("first player wins entry with a texel-aligned near plane"),
		Bed.Advance(11, 1., true, true, true) == EAction::Capture && Bed.Center.Equals(FVector(100., -204., 104.)));
	Bed.Request(First, 100., 20.f, 1, 11);
	Bed.Request(Far, 100., 25.f, 0, 11);
	TestTrue(TEXT("split view cannot displace a nearby anchor"),
		Bed.Advance(12, 1.05, true, true, true) == EAction::Reuse && Bed.Center.X == 100.);
	Bed.Request(Next, 100., 20.f, 0, 12);
	TestTrue(TEXT("motion respects the rate limit"), Bed.Advance(13, 1.1, true, true, true) == EAction::Reuse);
	Bed.Request(Next, 100., 20.f, 0, 13);
	TestTrue(TEXT("movement refreshes the footprint"), Bed.Advance(14, 1.25, true, true, true) == EAction::Capture && Bed.Center.X == 460.);
	Bed.Request(Next, 112., 32.f, 0, 14);
	TestTrue(TEXT("changing water level refreshes depth"), Bed.Advance(15, 1.5, true, true, true) == EAction::Capture && Bed.Center.Z == 116.);
	Bed.Request(Next, 112., 32.f, 0, 15);
	TestTrue(TEXT("a still camera reuses lighting"), Bed.Advance(16, 3.4, true, true, true) == EAction::Reuse);
	Bed.Request(Next, 112., 32.f, 0, 16);
	TestTrue(TEXT("lighting eventually refreshes"), Bed.Advance(17, 3.55, true, true, true) == EAction::Capture);
	Bed.Request(Far, 100., 25.f, 1, 17);
	TestTrue(TEXT("camera cuts hide an out-of-range map"), Bed.Advance(18, 3.6, true, true, true) == EAction::Hide);
	TestTrue(TEXT("brief absence hides but retains the target"), Bed.Advance(19, 3.8, true, true, true) == EAction::Hide);
	TestTrue(TEXT("leaving releases the target"), Bed.Advance(20, 4.4, true, true, true) == EAction::Release && !Bed.HasWork());

	Bed.Request(First, 100., 20.f, 0, 20);
	TestTrue(TEXT("stale requests cannot restart the probe"), Bed.Advance(22, 5., true, true, true) == EAction::Release);
	for (int32 Gate = 0; Gate < 3; ++Gate)
	{
		Bed.Request(First, 100., 20.f, 0, 23);
		TestTrue(TEXT("a fresh view can restart"), Bed.Advance(24, 6., true, true, true) == EAction::Capture);
		Bed.Request(First, 100., 20.f, 0, 24);
		TestTrue(TEXT("SSR, underwater and renderer gates each release immediately"),
			Bed.Advance(25, 6.01, Gate != 0, Gate != 1, Gate != 2) == EAction::Release && !Bed.HasWork());
	}
	Bed.Request(First,100.,20.f,0,30);
	TestTrue(TEXT("movie request captures the first view"), Bed.Advance(31,8.,true,true,true,true) == EAction::Capture);
	Bed.Request(FVector(106.5,-204.,80.),100.,20.f,0,31);
	TestTrue(TEXT("sub-frame motion follows whole texels without the gameplay throttle"),
		Bed.Advance(32,8.016,true,true,true,true) == EAction::Capture && Bed.Center.Equals(FVector(108.,-204.,104.)));
	Bed.Request(FVector(106.5,-204.,80.),100.,20.f,0,32);
	TestTrue(TEXT("a moving shadow can cross a still movie view"), Bed.Advance(33,8.033,true,true,true,true) == EAction::Capture);
	TestTrue(TEXT("no movie capture without a water request"), Bed.Advance(34,8.05,true,true,true,true) == EAction::Hide);
	TestTrue(TEXT("leaving the movie view releases the targets"), Bed.Advance(35,9.,true,true,true,true) == EAction::Release);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterSunFrameTest, "DreamWater.BedProbe.SunFrame", DreamWater::SurfaceTests::Flags)
bool FDreamWaterSunFrameTest::RunTest(const FString& Parameters)
{
	const FLinearColor Day(1.f, 1.f, 1.f, 0.f);
	const FLinearColor Light(.6f, 0.f, .8f, 500.f);
	FQuat Frame;
	TestFalse(TEXT("the moon cannot enable shafts"), FDreamWaterBedProbe::SunFrame(Light, FLinearColor::White, Frame));
	TestFalse(TEXT("no horizon or dark captures"), FDreamWaterBedProbe::SunFrame(FLinearColor(1.f, 0.f, .02f, 50.f), Day, Frame)
		|| FDreamWaterBedProbe::SunFrame(FLinearColor(0.f, 0.f, 1.f, 0.f), Day, Frame));
	if (!TestTrue(TEXT("daylight basis"), FDreamWaterBedProbe::SunFrame(Light, Day, Frame))) { return false; }
	const FVector Aim(.6, 0., .8);
	TestTrue(TEXT("depth camera looks away from the sun"), Frame.GetAxisX().Equals(-Aim, 1.e-6));
	const FVector D(40., -32., -80.);
	const FVector View = Frame.UnrotateVector(D - Aim * FDreamWaterBedProbe::SunDistance);
	TestTrue(TEXT("world to depth projection agrees with shader axes"),
		View.Equals(FVector(4096. - (D | Aim), D | Frame.GetAxisY(), D | Frame.GetAxisZ()), .001));
	FQuat East, West;
	TestTrue(TEXT("no roll jump at noon"), FDreamWaterBedProbe::SunFrame(FLinearColor(.0001f, 0.f, 1.f, 5.f), Day, East)
		&& FDreamWaterBedProbe::SunFrame(FLinearColor(-.0001f, 0.f, 1.f, 5.f), Day, West)
		&& East.GetAxisY().Equals(West.GetAxisY(), .001) && East.GetAxisZ().Equals(West.GetAxisZ(), .001));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterFlowGridTest, "DreamWater.Flow.Grid", DreamWater::SurfaceTests::Flags)
bool FDreamWaterFlowGridTest::RunTest(const FString& Parameters)
{
	const FBox Bounds(FVector(-2000.), FVector(2000.));
	FDreamWaterFlowGrid Grid;
	TArray<FDreamWaterObstacle> Rocks;
	Rocks.SetNum(3);
	Rocks[0].Center.X = TNumericLimits<double>::Max();
	Rocks[1].Radius = 0.f;
	Rocks[2].Radius = TNumericLimits<float>::Max();
	TestFalse(TEXT("invalid and off-river inputs allocate no lookup"), Grid.Build(Rocks, Bounds));

	FDreamWaterObstacle Rock;
	Rock.Center = FVector2D(-123.25, 278.75);
	Rock.Radius = 25.f;
	Rocks.Add(Rock);
	Rocks.Add(Rock);
	if (!TestTrue(TEXT("one valid obstacle"), Grid.Build(Rocks, Bounds) && Grid.Mapping.A == 1.f
		&& Grid.Mapping.B > 0.f && Grid.Pixels.Num() == Grid.Cells.X * Grid.Cells.Y * 4)) { return false; }

	// Match the texture Load layout. A downstream reversal must work from the exact same four texels.
	const FVector2D Center = Rock.Center * .01, Min(Grid.Mapping.R, Grid.Mapping.G);
	for (const FVector2D& Axis : { FVector2D(1, 0), FVector2D(-1, 0), FVector2D(0, 1), FVector2D(0, -1) })
	{
		const FVector2D Cell = (Center + Axis * (5.99 * .25) - Min) * Grid.Mapping.B;
		const int32 X = FMath::FloorToInt(Cell.X), Y = FMath::FloorToInt(Cell.Y);
		if (!TestTrue(TEXT("six-radius reach in both directions"), X >= 0 && X < Grid.Cells.X && Y >= 0 && Y < Grid.Cells.Y))
		{
			return false;
		}
		const FLinearColor* Pixel = &Grid.Pixels[(Y * Grid.Cells.X + X) * 4];
		const FVector2D CellCenter = Min + FVector2D(X + .5, Y + .5) / Grid.Mapping.B;
		TestTrue(TEXT("relative offsets decode across cell boundaries in local metres"),
			(CellCenter + FVector2D(Pixel->R, Pixel->G)).Equals(Center, .0001) && Pixel->B == .25f);
		TestTrue(TEXT("duplicates consume one slot"), Pixel->A == 1.f && Pixel[1].B == 0.f && Pixel[3].A == 1.f);
	}
	TestTrue(TEXT("outside corners have no contributors"), Grid.Pixels[0] == FLinearColor::Transparent);

	Rocks.SetNum(6);
	for (int32 I = 0; I < Rocks.Num(); ++I)
	{
		Rocks[I].Center = FVector2D(I * 2., 0.);
		Rocks[I].Radius = 50.f;
	}
	FDreamWaterFlowGrid Reordered;
	if (!TestTrue(TEXT("overlapping obstacles"), Grid.Build(Rocks, Bounds))) { return false; }
	for (int32 I = 0; I < Rocks.Num() / 2; ++I) { Rocks.Swap(I, Rocks.Num() - 1 - I); }
	TestTrue(TEXT("four stable slots regardless of edit order"), Reordered.Build(Rocks, Bounds)
		&& Grid.Mapping == Reordered.Mapping && Grid.Pixels == Reordered.Pixels
		&& Grid.Pixels.ContainsByPredicate([](const FLinearColor& P) { return P.A == 4.f; }));

	Rocks.SetNum(2);
	Rocks[0].Center = FVector2D(-1000000.);
	Rocks[1].Center = FVector2D(1000000.);
	TestTrue(TEXT("large sparse rivers have a bounded texture"), Grid.Build(Rocks, FBox(FVector(-2.e6), FVector(2.e6)))
		&& Grid.Pixels.Num() * sizeof(FLinearColor) <= 1024 * 1024);
	Rocks.Reset();
	TestTrue(TEXT("clearing the river drops the old lookup"), !Grid.Build(Rocks, Bounds)
		&& Grid.Pixels.IsEmpty() && Grid.Cells == FIntPoint::ZeroValue && Grid.Mapping == FLinearColor::Transparent);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterFlowSurfaceTest, "DreamWater.Flow.Surface", DreamWater::SurfaceTests::Flags)
bool FDreamWaterFlowSurfaceTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterRiver* River = Cast<ADreamWaterRiver>(DreamWater::SurfaceTests::Spawn(*World, true));
	if (!TestNotNull(TEXT("river"), River)) { return false; }

	const FVector Point = River->GetActorLocation() + FVector(-50, 600, -60);
	FDreamWaterSample Before, After;
	if (!TestTrue(TEXT("downstream sample"), River->SampleWater(Point, Before))) { return false; }
	River->FlowObstacles.AddDefaulted_GetRef().Center = FVector2D(600, 50);
	River->RebuildSurface();
	TestTrue(TEXT("visual obstacle preserves gameplay flow at its centre"), River->SampleWater(Point, After)
		&& After.Velocity.Equals(Before.Velocity) && After.Normal.Equals(Before.Normal) && After.Height == Before.Height
		&& River->SurfaceMesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
	River->FlowSpeed *= -1.f;
	TestTrue(TEXT("reversed gameplay current is still sampled"), River->SampleWater(Point, After)
		&& After.Velocity.Equals(-Before.Velocity, .01));
	if (!DreamWater::SurfaceTests::CanRender())
	{
		auto* Top = Cast<UMaterialInstanceDynamic>(River->SurfaceMesh->GetMaterial(0));
		TestTrue(TEXT("headless river needs no grid"), !Top || Top->K2_GetVectorParameterValue(TEXT("FlowGrid")).B == 0.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterSurfaceRiverTest, "DreamWater.Surface.River", DreamWater::SurfaceTests::Flags)
bool FDreamWaterSurfaceRiverTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* River = DreamWater::SurfaceTests::Spawn(*World, true);
	if (!TestNotNull(TEXT("river"), River)) { return false; }

	const FVector Lower = River->GetActorLocation() + FVector(-50, 600, -60);
	const FVector Upper = River->GetActorLocation() + FVector(-50, -600, 30);
	const FVector Bank = River->GetActorLocation() + FVector(-201, 600, -60);
	double Base, Edge;
	FVector2D Flow;
	if (!TestTrue(TEXT("downstream rest plane"), River->QueryRestSurface(Lower, Base, Flow, Edge))) { return false; }
	TestNearlyEqual(TEXT("rest excludes the level offset"), Base, 340.0, 0.01);
	TestTrue(TEXT("river flows down world Y"), Flow.Equals(FVector2D(0, 1), 0.0001));
	TestNearlyEqual(TEXT("distance to closest bank"), Edge, 150.0, 0.01);
	FDreamWaterSample At;
	if (!TestTrue(TEXT("downstream sample"), River->SampleWater(Lower, At))) { return false; }
	TestNearlyEqual(TEXT("local level"), At.Height, 360.f, 0.01f);
	TestNearlyEqual(TEXT("inclined normal"), At.Normal, FVector(0, 0.1, 1).GetSafeNormal(), 0.001f);
	TestNearlyEqual(TEXT("current descends the slope even with frozen waves"), At.Velocity, FVector(0, 70, -7), 0.01f);
	TestTrue(TEXT("upstream sample"), River->SampleWater(Upper, At) && FMath::IsNearlyEqual(At.Height, 480.f, 0.01f));
	TestFalse(TEXT("outside the spline"), River->SampleWater(Bank, At));

	River->WaveHeight = 8.f;
	River->SetWaveTime(2.f, true);
	using namespace DreamWind::Hlsl;
	const float3 Wave = DWW_Swell(float2(-50, 600), float4(8.f, 1.5f, 2.f, 0.f), float2(1, 0));
	TestTrue(TEXT("downstream swell"), River->SampleWater(Lower, At));
	TestNearlyEqual(TEXT("WPO rides on the sloping river"), At.Height, 360.f + Wave.x, 0.01f);
	TestNearlyEqual(TEXT("normal combines the grade and the wave"), At.Normal,
		FVector(-Wave.y, 0.1 - Wave.z, 1).GetSafeNormal(), 0.001f);

	// The material clips the moving waterline; the volume must also include the near-surface transition.
	if (DreamWater::SurfaceTests::CanRender() || River->GetProperties().bIsEnabled)
	{
		float Distance = -1.f;
		TestTrue(TEXT("upstream eye inside"), River->EncompassesPoint(Upper, 0.f, &Distance) && Distance == 0.f);
		TestFalse(TEXT("same world Z clear of the downstream reach"),
			River->EncompassesPoint(FVector(Lower.X, Lower.Y, Upper.Z), 0.f, &Distance));
		TestTrue(TEXT("outside the blend range"), Distance > 0.f);
		TestTrue(TEXT("just above the moving interface"), River->EncompassesPoint(Lower + FVector(0, 0, 25), 0.f, nullptr));
		TestTrue(TEXT("just above the local bed"), River->EncompassesPoint(Lower - FVector(0, 0, 159), 0.f, nullptr));
		TestFalse(TEXT("below the local bed"), River->EncompassesPoint(Lower - FVector(0, 0, 161), 0.f, nullptr));
		TestTrue(TEXT("sphere touches the bottom"), River->EncompassesPoint(Lower - FVector(0, 0, 161), 2.f, nullptr));
		TestFalse(TEXT("bank never enables immersion"), River->EncompassesPoint(Bank, 0.f, nullptr));
		River->bUnderwater = false;
		TestFalse(TEXT("disabled volume"), River->GetProperties().bIsEnabled || River->EncompassesPoint(Lower, 0.f, nullptr));
	}
	else
	{
		AddInfo(TEXT("No immersion instance on this headless run. Only the river sampling checks ran."));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterSurfaceOverlapTest, "DreamWater.Surface.Overlap", DreamWater::SurfaceTests::Flags)
bool FDreamWaterSurfaceOverlapTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Deep = DreamWater::SurfaceTests::Spawn(*World, false);
	ADreamWaterSurface* Shallow = DreamWater::SurfaceTests::Spawn(*World, false);
	UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(World);
	if (!TestNotNull(TEXT("deep sheet"), Deep) || !TestNotNull(TEXT("shallow sheet"), Shallow)
		|| !TestNotNull(TEXT("water subsystem"), Water)) { return false; }
	if (!DreamWater::SurfaceTests::CanRender() && !Deep->GetProperties().bIsEnabled)
	{
		AddInfo(TEXT("No immersion material on this headless run. Skipping volume selection."));
		return true;
	}

	// The deep column spans Z 240..420, the shallow one 300..340.
	const FVector Origin = Deep->GetActorLocation();
	Shallow->WaterBody->Depth = 20.f;
	Shallow->SetActorLocation(Origin - FVector(0, 0, 80));
	const FVector UnderBed = Origin - FVector(0, 0, 120);
	const FVector InBoth = Origin - FVector(0, 0, 70);
	const FVector AboveShallow = Origin - FVector(0, 0, 55);
	auto Only = [Deep, Shallow](FVector Eye, ADreamWaterSurface* Expected)
	{
		float A = -1.f, B = -1.f;
		const bool bDeep = Deep->EncompassesPoint(Eye, 0.f, &A);
		const bool bShallow = Shallow->EncompassesPoint(Eye, 0.f, &B);
		return bDeep == (Expected == Deep) && bShallow == (Expected == Shallow)
			&& (bDeep ? A == 0.f : A > 0.f) && (bShallow ? B == 0.f : B > 0.f);
	};
	TestEqual(TEXT("gameplay still returns the nearer surface below its bed"), Water->FindWaterAt(UnderBed), Shallow->WaterBody.Get());
	TestTrue(TEXT("the shallow bed cannot suppress the deeper column"), Only(UnderBed, Deep));
	TestTrue(TEXT("the nearer of two wet surfaces wins"), Only(InBoth, Shallow));
	TestTrue(TEXT("a wet eye beats the dry margin of a nearer surface"), Only(AboveShallow, Deep));
	Deep->SetActorHiddenInGame(true);
	TestTrue(TEXT("five cm above the exposed sheet still sees the waterline"), Only(AboveShallow, Shallow));
	Deep->SetActorHiddenInGame(false);
	Shallow->SurfaceMesh->SetVisibility(false);
	TestTrue(TEXT("invisible water cannot take immersion"), Only(InBoth, Deep));
	Shallow->SurfaceMesh->SetVisibility(true);
	Shallow->SurfaceMesh->UnregisterComponent();
	TestTrue(TEXT("a detached surface cannot claim the eye or request a capture"),
		!Shallow->GetProperties().bIsEnabled && Only(InBoth, Deep));
	Shallow->SurfaceMesh->RegisterComponent();
	TestTrue(TEXT("registering the surface restores immersion"), Only(InBoth, Shallow));
	Shallow->bUnderwater = false;
	TestTrue(TEXT("a disabled effect cannot take immersion"), Only(InBoth, Deep));
	Shallow->bUnderwater = true;
	Shallow->SetActorLocation(Origin);
	const FVector Tie = Origin + FVector(0, 0, 10);
	TestTrue(TEXT("coincident sheets choose exactly one volume"),
		Deep->EncompassesPoint(Tie, 0.f, nullptr) != Shallow->EncompassesPoint(Tie, 0.f, nullptr));
	Water->UnregisterBody(Deep->WaterBody.Get());
	TestTrue(TEXT("immersion works without a gameplay registration"), Only(UnderBed, Deep));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterSurfaceMaterialsTest, "DreamWater.Surface.Materials", DreamWater::SurfaceTests::Flags)
bool FDreamWaterSurfaceMaterialsTest::RunTest(const FString& Parameters)
{
	if (!DreamWater::SurfaceTests::CanRender())
	{
		AddInfo(TEXT("No rendering RHI. Skipping the water material and texture bindings."));
		return true;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Water = DreamWater::SurfaceTests::Spawn(*World, true);
	if (!TestNotNull(TEXT("renderable river"), Water)) { return false; }
	Water->WaveHeading = 0.f;
	Water->WaveHeight = 8.f;
	Water->SetWaveTime(3.75f, true);
	const FPostProcessVolumeProperties Volume = Water->GetProperties();
	if (!TestTrue(TEXT("one local immersion material and its per-view lens"), Volume.bIsEnabled && !Volume.bIsUnbound
		&& Volume.Settings && Volume.Settings->WeightedBlendables.Array.Num() == 2
		&& Volume.Settings->WeightedBlendables.Array[1].Object.Get() == Water))
	{
		return false;
	}
	UMaterialInstanceDynamic* Top = Cast<UMaterialInstanceDynamic>(Water->SurfaceMesh->GetMaterial(0));
	UMaterialInstanceDynamic* Below = Cast<UMaterialInstanceDynamic>(Volume.Settings->WeightedBlendables.Array[0].Object.Get());
	if (!TestNotNull(TEXT("surface MID"), Top) || !TestNotNull(TEXT("underwater MID"), Below)) { return false; }
	// Exercise the production binding without scheduling a scene render in this test world.
	UTexture* DefaultBed = Top->K2_GetTextureParameterValue(TEXT("BedProbe"));
	TestTrue(TEXT("bed fallback is disabled"), DefaultBed && Top->K2_GetVectorParameterValue(TEXT("BedMap")).A == 0.f);
	FDreamWaterBedProbe Probe;
	Probe.Schedule.Request(FVector(20, 80, 90), 100., 10.f, 0, 1);
	Probe.Schedule.Advance(2, 1., true, true, true);
	UTexture* DefaultSun = Below->K2_GetTextureParameterValue(TEXT("SunDepth"));
	TestTrue(TEXT("sun fallback is disabled"), DefaultSun && Below->K2_GetVectorParameterValue(TEXT("SunCenter")).A == 0.f);
	const FLinearColor Map(20.f, 80.f, 104.f, 1.f / 2048.f);
	UTextureRenderTarget2D* BedImage = Probe.Bed.Acquire(*Top, false);
	TestTrue(TEXT("world-space bed map is bound only to the surface"), BedImage && Probe.Bed.Publish(*Top, *BedImage, Probe.Schedule.Center)
		&& BedImage->GetFormat() == PF_FloatRGBA && BedImage->SizeX == 512 && BedImage->SizeY == 512
		&& Top->K2_GetTextureParameterValue(TEXT("BedProbe")) == BedImage
		&& Below->K2_GetTextureParameterValue(TEXT("BedProbe")) != BedImage
		&& Top->K2_GetVectorParameterValue(TEXT("BedMap")) == Map);
	if (UE::PixelFormat::HasCapabilities(PF_R32_FLOAT, EPixelFormatCapabilities::RenderTarget | EPixelFormatCapabilities::TextureGather))
	{
		UTextureRenderTarget2D* Depth = Probe.Sun.Acquire(*Below, true);
		FQuat Rotation;
		TestTrue(TEXT("one linear sun depth texture belongs only to immersion"),
			Depth && Depth->GetFormat() == PF_R32_FLOAT && Depth->SizeX == 256 && Depth->SizeY == 256
			&& FDreamWaterBedProbe::SunFrame(FLinearColor(.6f, 0.f, .8f, 100.f), FLinearColor(1.f, 1.f, 1.f, 0.f), Rotation)
			&& Probe.PublishSun(*Below, *Depth, Rotation)
			&& Below->K2_GetTextureParameterValue(TEXT("SunDepth")) == Depth
			&& Top->K2_GetTextureParameterValue(TEXT("SunDepth")) != Depth);
		TestTrue(TEXT("immersion receives matching camera basis and anchor"),
			Below->K2_GetVectorParameterValue(TEXT("SunCenter")) == Map
			&& Below->K2_GetVectorParameterValue(TEXT("SunRight")).Equals(FLinearColor(0.f, 1.f, 0.f, 0.f))
			&& Below->K2_GetVectorParameterValue(TEXT("SunUp")).Equals(FLinearColor(.8f, 0.f, -.6f, 0.f))
			&& Below->K2_GetVectorParameterValue(TEXT("SunAim")).Equals(FLinearColor(.6f, 0.f, .8f, 4096.f)));
		Probe.Sun.SetVisible(*Below, Probe.Schedule.Center, false);
		TestTrue(TEXT("hidden sun keeps its target without affecting the bed"),
			Below->K2_GetVectorParameterValue(TEXT("SunCenter")).A == 0.f
			&& Below->K2_GetTextureParameterValue(TEXT("SunDepth")) == Depth
			&& Top->K2_GetVectorParameterValue(TEXT("BedMap")) == Map);
		Probe.Sun.SetVisible(*Below, Probe.Schedule.Center, true);
		TestTrue(TEXT("return reuses the same footprint"), Below->K2_GetVectorParameterValue(TEXT("SunCenter")) == Map
			&& Probe.Sun.Acquire(*Below, true) == Depth);
	}
	Probe.Stop(Top, Below);
	TestTrue(TEXT("stop restores the default texture and disables sampling"),
		Top->K2_GetTextureParameterValue(TEXT("BedProbe")) == DefaultBed && Top->K2_GetVectorParameterValue(TEXT("BedMap")).A == 0.f);
	TestTrue(TEXT("stop releases the sun map too"), Below->K2_GetTextureParameterValue(TEXT("SunDepth")) == DefaultSun
		&& Below->K2_GetVectorParameterValue(TEXT("SunCenter")).A == 0.f);
	TestTrue(TEXT("visible mesh evaluates WPO"), Water->SurfaceMesh->GetStaticMesh() && Water->SurfaceMesh->IsVisible()
		&& Water->SurfaceMesh->bEvaluateWorldPositionOffset);
	const UStaticMesh* Mesh = Water->SurfaceMesh->GetStaticMesh();
	TestTrue(TEXT("the visual sheet has no physical triangle cook"), Mesh && Mesh->GetBodySetup()
		&& Mesh->GetBodySetup()->bNeverNeedsCookedCollisionData
		&& Water->SurfaceMesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
	TestTrue(TEXT("surface material carries vertex displacement"), Top->GetMaterial()
		&& Top->GetMaterial()->MaterialDomain == MD_Surface && Top->GetMaterial()->IsPropertyConnected(MP_WorldPositionOffset));
	TestTrue(TEXT("immersion is a separate post process"), Below != Top && Below->GetMaterial()
		&& Below->GetMaterial()->MaterialDomain == MD_PostProcess);
	for (UMaterialInstanceDynamic* Instance : { Top, Below })
	{
		TestTrue(TEXT("above and below share the wave phase and direction"),
			Instance->K2_GetVectorParameterValue(TEXT("Wave")).Equals(FLinearColor(8.f, 1.5f, 3.75f, 0.f))
			&& Instance->K2_GetVectorParameterValue(TEXT("Axis")).Equals(FLinearColor(0.f, 1.f, 0.f, 0.f)));
	}
	Water->bSceneReflections = false;
	Water->SetWaveTime(3.75f, true);
	TestTrue(TEXT("reflection can be disabled for the interface and the mobile waterline"),
		Top->K2_GetVectorParameterValue(TEXT("Optics")).G == 0.f && Below->K2_GetVectorParameterValue(TEXT("Optics")).G == 0.f);
	Water->bSceneReflections = true;
	Water->SetWaveTime(3.75f, true);
	TestTrue(TEXT("the immersion pass receives the same reflection switch on restore"),
		Top->K2_GetVectorParameterValue(TEXT("Optics")).G == 1.f && Below->K2_GetVectorParameterValue(TEXT("Optics")).G == 1.f);
	const FVector Point = Water->GetActorLocation() + FVector(-50, 600, -60);
	TestTrue(TEXT("underwater view uses the downstream level, slope and bank distance"),
		Water->EncompassesPoint(Point, 0.f, nullptr)
		&& Below->K2_GetVectorParameterValue(TEXT("EyePlane")).Equals(FLinearColor(360.f, 0.f, -0.1f, 150.f), 0.01f));
	const FLinearColor Left = Below->K2_GetVectorParameterValue(TEXT("ClipLeft"));
	const FLinearColor Right = Below->K2_GetVectorParameterValue(TEXT("ClipRight"));
	const FLinearColor Start = Below->K2_GetVectorParameterValue(TEXT("ClipStart"));
	const FLinearColor End = Below->K2_GetVectorParameterValue(TEXT("ClipEnd"));
	// At +600 cm the rest height is 400 - 60. The 20 cm rise lifts the surface, never the bed.
	// The eye is at 340 cm and the bed at 180 cm, so the clipping clearance is 160 cm.
	double Surface = 0., Bed = 0.;
	TestTrue(TEXT("downstream water column agrees with the gameplay query"),
		Water->WaterBody->QueryHeightsAt(Point, Surface, Bed)
		&& FMath::IsNearlyEqual(Surface, 360., 0.01) && FMath::IsNearlyEqual(Bed, 180., 0.01));
	TestTrue(TEXT("local bank planes account for rotation and the sloping bed"),
		Left.Equals(FLinearColor(1, 0, 250, 160), 0.05f) && Right.Equals(FLinearColor(-1, 0, 150, 160), 0.05f));
	TestTrue(TEXT("both open ends clip the underwater optical path"),
		FMath::IsNearlyEqual(Start.B, 1600.f, 0.5f) && FMath::IsNearlyEqual(End.B, 400.f, 0.5f));
	// Move both across and upstream. The bed climbs to 280 cm. A constant depth
	// or a clearance measured against the actor origin cannot pass both checks.
	const FVector Upstream = Water->GetActorLocation() + FVector(80, -400, -85);
	TestTrue(TEXT("upstream bed height follows the local slope"),
		Water->WaterBody->QueryHeightsAt(Upstream, Surface, Bed)
		&& FMath::IsNearlyEqual(Surface, 460., 0.01) && FMath::IsNearlyEqual(Bed, 280., 0.01));
	TestTrue(TEXT("all four upstream planes clip 35 cm below the eye"),
		Water->EncompassesPoint(Upstream, 0.f, nullptr)
		&& Below->K2_GetVectorParameterValue(TEXT("ClipLeft")).Equals(FLinearColor(1, 0, 120, 35), 0.05f)
		&& Below->K2_GetVectorParameterValue(TEXT("ClipRight")).Equals(FLinearColor(-1, 0, 280, 35), 0.05f)
		&& FMath::IsNearlyEqual(Below->K2_GetVectorParameterValue(TEXT("ClipStart")).A, 35.f, 0.05f)
		&& FMath::IsNearlyEqual(Below->K2_GetVectorParameterValue(TEXT("ClipEnd")).A, 35.f, 0.05f));
	TestTrue(TEXT("disturb the visible reach"), Water->SplashAt(Point));
	Water->Tick(0.016f);
	UTexture2D* Field = Cast<UTexture2D>(Top->K2_GetTextureParameterValue(TEXT("WaveField")));
	TestTrue(TEXT("one linear wake texture for both passes"), Field && !Field->SRGB
		&& Field->GetSizeX() == FDreamWaterAtlas::Size && Field->GetSizeY() == FDreamWaterAtlas::Size
		&& Below->K2_GetTextureParameterValue(TEXT("WaveField")) == Field);
	const FLinearColor Wake(float(Point.X), float(Point.Y), 1.f / FDreamWaterRipples::Span, 1.f);
	TestTrue(TEXT("both passes address the same patch"), Top->K2_GetVectorParameterValue(TEXT("Wake")).Equals(Wake)
		&& Below->K2_GetVectorParameterValue(TEXT("Wake")).Equals(Wake));
	Water->ClearRipples();
	TestTrue(TEXT("clear immediately disables both samplers"), Top->K2_GetVectorParameterValue(TEXT("Wake")).A == 0.f
		&& Below->K2_GetVectorParameterValue(TEXT("Wake")).A == 0.f);

	UTexture* DefaultRocks = Top->K2_GetTextureParameterValue(TEXT("FlowRocks"));
	TestTrue(TEXT("default obstacle texture is disabled"), DefaultRocks && Top->K2_GetVectorParameterValue(TEXT("FlowGrid")).A == 0.f);
	ADreamWaterRiver* River = CastChecked<ADreamWaterRiver>(Water);
	River->FlowObstacles.AddDefaulted_GetRef().Center = FVector2D(600, 50);
	River->RebuildSurface();
	Top = Cast<UMaterialInstanceDynamic>(River->SurfaceMesh->GetMaterial(0));
	if (!TestNotNull(TEXT("obstructed river MID"), Top)) { return false; }
	const FLinearColor Grid = Top->K2_GetVectorParameterValue(TEXT("FlowGrid"));
	if (World->GetFeatureLevel() < ERHIFeatureLevel::SM5
		|| !UE::PixelFormat::HasCapabilities(PF_A32B32G32R32F, EPixelFormatCapabilities::Texture2D | EPixelFormatCapabilities::TextureLoad))
	{
		TestTrue(TEXT("unsupported RHI keeps the lookup off"), Grid.A == 0.f);
		return true;
	}
	UTexture2D* Rocks = Cast<UTexture2D>(Top->K2_GetTextureParameterValue(TEXT("FlowRocks")));
	TestTrue(TEXT("linear unstreamed obstacle lookup"), Grid.A == 1.f && Grid.B > 0.f && Rocks
		&& !Rocks->SRGB && Rocks->NeverStream && Rocks->Filter == TF_Nearest
		&& Rocks->GetPixelFormat() == PF_A32B32G32R32F && Rocks->GetSizeX() % 4 == 0);
	River->FlowSpeed *= -1.f;
	River->Tick(.016f);
	TestTrue(TEXT("current reversal reuses the lookup"), Top == River->SurfaceMesh->GetMaterial(0)
		&& Top->K2_GetTextureParameterValue(TEXT("FlowRocks")) == Rocks
		&& Top->K2_GetVectorParameterValue(TEXT("FlowGrid")) == Grid);
	River->FlowObstacles.Reset();
	River->RebuildSurface();
	Top = Cast<UMaterialInstanceDynamic>(River->SurfaceMesh->GetMaterial(0));
	TestTrue(TEXT("clearing obstacles removes the previous lookup"), Top && Top->K2_GetVectorParameterValue(TEXT("FlowGrid")).A == 0.f
		&& Top->K2_GetTextureParameterValue(TEXT("FlowRocks")) == DefaultRocks);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterMultipleWakeTest, "DreamWater.Ripples.Concurrent", DreamWater::SurfaceTests::Flags)
bool FDreamWaterMultipleWakeTest::RunTest(const FString& Parameters)
{
	FDreamWaterAtlas Atlas;
	TArray<FVector2D> Centres;
	for (int32 I = 0; I < Atlas.Count; ++I)
	{
		Centres.Emplace(100.0 + 8000.0 * I, -400.0 - 14000.0 * I);
		Atlas.Impulse(Centres.Last(), 40.f, 4.f);
	}
	TestTrue(TEXT("four separate active quadrants"), Atlas.Active() && Atlas.DirtyMask == 15);
	for (const FVector2D& P : Centres)
	{
		TestTrue(TEXT("one player does not erase a distant disturbance"), Atlas.Sample(P).X < -3.f);
	}
	Atlas.Tiles[1].Idle = 2.0f;
	Atlas.Impulse(FVector2D(200000, 100000), 44.f, 4.f);
	TestTrue(TEXT("the oldest patch retires at the fifth site"), Atlas.Sample(Centres[1]).IsZero()
		&& Atlas.Sample(Centres[0]).X < -3.f && Atlas.Sample(FVector2D(200000, 100000)).X < -3.f);
	FDreamWaterRipples& Tile = Atlas.Tiles[0];
	TArray<FFloat16Color> Encoded;
	Tile.Encode(Encoded);
	const int32 Centre = (Tile.Side / 2) * (Tile.Side + 1);
	const float Before = Encoded[Centre].GetFloats().A;
	Tile.Advance(0.5f, FVector2D::ZeroVector);
	Tile.Encode(Encoded);
	const float After = Encoded[Centre].GetFloats().A;
	TestTrue(TEXT("entrained air persists and dissipates"), Before > After && After > 0.1f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterDryBedTest, "DreamWater.Surface.Drawdown", DreamWater::SurfaceTests::Flags)
bool FDreamWaterDryBedTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = DreamWater::SurfaceTests::Spawn(*World, false);
	if (!TestNotNull(TEXT("sheet"), Sheet)) { return false; }
	UDreamWaterBodyComponent* Body = Sheet->WaterBody.Get();
	const TArray<UDreamWaterBodyComponent*> List{ Body };
	const FVector Centre = Sheet->GetActorLocation();
	Body->Depth = 10.f;
	FDreamWaterState State;
	State.LevelOffset = -20.f;
	Body->SetState(State);
	Sheet->Tick(1.f / 30.f);
	FDreamWaterSample At;
	TestTrue(TEXT("a dry bed keeps its geometry only"), Sheet->GetRestGeometry() && !Sheet->HasWater() && !Body->Covers(Centre)
		&& !Sheet->SplashAt(Centre) && !Sheet->SampleWater(Centre, At)
		&& !Sheet->EncompassesPoint(Centre, 0.f, nullptr) && !Sheet->SurfaceMesh->IsVisible()
		&& UDreamWaterBodyComponent::BuildFloodRecords(List, 8).IsEmpty());
	Body->bMoveOwner = true;
	State.LevelOffset = 30.f;
	Body->SetState(State);
	Sheet->Tick(1.f / 30.f);
	const TArray<FVector4f> Flood = UDreamWaterBodyComponent::BuildFloodRecords(List, 8);
	TestTrue(TEXT("the returning water lifts the owner and the footprint only once"),
		Sheet->SampleWater(Centre, At) && FMath::IsNearlyEqual(At.Height, 430.f, 0.01f)
		&& Flood.Num() == 2 && FMath::IsNearlyEqual(Flood[1].Z, At.Height, 0.01f));
	if (DreamWater::SurfaceTests::CanRender()) { TestTrue(TEXT("refilled surface is visible"), Sheet->SurfaceMesh->IsVisible()); }
	const FVector Shift(68000, -14000, 5400);
	Sheet->SplashAt(Centre, 37.f, 5.f);
	Sheet->SampleWater(Centre, At);
	const float Impact = At.Height;
	Sheet->ApplyWorldOffset(Shift, true);
	TestTrue(TEXT("rebasing preserves the wake"), Sheet->SampleWater(Centre + Shift, At)
		&& FMath::IsNearlyEqual(At.Height, Impact + float(Shift.Z), 0.01f));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
