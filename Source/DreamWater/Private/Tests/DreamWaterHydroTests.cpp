// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterBody.h"
#include "DreamWaterFlow.h"
#include "DreamWaterHydro.h"
#include "DreamWaterShoreRelief.h"
#include "DreamWaterWaveDomain.h"
#include "DreamWaterMesh.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSurface.h"

#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "RHI.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::HydroTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	template<typename T>
	static T* Water(UWorld& World, FVector At = FVector::ZeroVector)
	{
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		T* Sheet = World.SpawnActor<T>(T::StaticClass(), FTransform(At), Spawn);
		if (!Sheet || !Sheet->WaterBody) { return nullptr; }
		Sheet->GridSpacing = 135.f;
		Sheet->WaterBody->bHold = true;
		Sheet->WeatherInfluence = 0.f;
		Sheet->WaveHeight = 0.f;
		Sheet->bHydrodynamics = true;
		Sheet->Extent = FVector2D(3000.);
		Sheet->WaterBody->Depth = 400.f;
		return Sheet;
	}

	static ADreamWaterRiver* River(UWorld& World)
	{
		ADreamWaterRiver* R = Water<ADreamWaterRiver>(World);
		if (!R || !R->Path) { return nullptr; }
		R->Path->SetSplinePoints({FVector(-2000, 0, 0), FVector(0, 0, 0), FVector(2000, 0, 0)}, ESplineCoordinateSpace::Local, false);
		for (int32 I = 0; I < 3; ++I) { R->Path->SetSplinePointType(I, ESplinePointType::Linear, false); }
		R->Path->UpdateSpline();
		R->FlowSpeed = 185.f;
		R->Width = 1400.f;
		R->WaterBody->Depth = 240.f;
		R->RebuildSurface();
		return R;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHydroSectionTest, "DreamWater.Hydro.Sections", DreamWater::HydroTests::Flags)
bool FDreamWaterHydroSectionTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterRiver* R = DreamWater::HydroTests::River(*World);
	if (!TestNotNull(TEXT("river"), R)) { return false; }
	R->Sections.SetNum(3);
	FDreamWaterSection& Neck = R->Sections[1];
	Neck.Width = 740.f;
	Neck.Depth = 65.f;
	Neck.Elevation = 23.f;
	Neck.SpeedScale = 1.4f;
	Neck.BankReflection = .91f;
	R->BankShoaling = .8f;
	R->Rapids = 0.f;
	R->RebuildSurface();
	FDreamWaterHydroSample Centre, Side, Between, Before;
	TestTrue(TEXT("centre"), R->QueryHydro(FVector::ZeroVector, Centre));
	TestTrue(TEXT("bed at authored key"), FMath::IsNearlyEqual(Centre.BottomHeight, -42.f, .01f));
	TestTrue(TEXT("elevation at authored key"), FMath::IsNearlyEqual(Centre.RestHeight, 23.f, .01f));
	TestTrue(TEXT("key material"), FMath::IsNearlyEqual(Centre.BankReflection, .91f, .001f));
	TestTrue(TEXT("sloping shoal"), R->QueryHydro(FVector(0, 270, 0), Side) && Side.BottomHeight > Centre.BottomHeight
		&& Side.DistanceToBank < Centre.DistanceToBank && Side.WaveSpeed < Centre.WaveSpeed);
	TestFalse(TEXT("narrow section excludes the former bank"), R->QueryHydro(FVector(0, 410, 0), Side));
	TestTrue(TEXT("width and depth follow the spline parameter"), R->QueryHydro(FVector(-1000, 0, 0), Between)
		&& FMath::IsNearlyEqual(Between.BottomHeight, -141.f, .03f));
	TestTrue(TEXT("discharge accelerates in the narrows"), R->QueryHydro(FVector(-1900, 0, 0), Before) && Centre.Velocity.X > Before.Velocity.X);
	Neck.SpeedScale = 0.f;
	R->RebuildSurface();
	TestTrue(TEXT("zero speed at a control point really stops flow"), R->QueryHydro(FVector::ZeroVector, Centre) && Centre.Velocity.IsNearlyZero());
	R->Sections.Reset();
	R->bHydrodynamics = false;
	R->BankShoaling = 0.f;
	R->RebuildSurface();
	TestTrue(TEXT("unprofiled spline keeps legacy width, flat bed and signed current"),
		R->QueryHydro(FVector(0, 410, 0), Centre) && Centre.BottomHeight == -240.f && Centre.Velocity.Equals(FVector2D(185, 0), .001));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHydroObstaclesTest, "DreamWater.Hydro.Obstacles", DreamWater::HydroTests::Flags)
bool FDreamWaterHydroObstaclesTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterRiver* R = DreamWater::HydroTests::River(*World);
	if (!TestNotNull(TEXT("river"), R)) { return false; }
	R->FlowObstacles.AddDefaulted_GetRef().Radius = 100.f;
	R->RebuildSurface();
	FDreamWaterHydroSample Front, Left, Right, Lee, Open, Reverse, Idle;
	TestTrue(TEXT("open flow"), R->QueryHydro(FVector(-810, 0, 0), Open));
	TestTrue(TEXT("stagnation head and white water"), R->QueryHydro(FVector(-120, 0, 0), Front)
		&& Front.Velocity.X < .5 * Open.Velocity.X && Front.RestHeight > 1.f && Front.Whitewater > .2f);
	TestTrue(TEXT("flow splits and accelerates"), R->QueryHydro(FVector(-75, -105, 0), Left)
		&& R->QueryHydro(FVector(-75, 105, 0), Right) && Left.Velocity.Y < 0. && Right.Velocity.Y > 0.
		&& Right.Velocity.Size() > Open.Velocity.Size());
	TestTrue(TEXT("negative velocity in the lee"), R->QueryHydro(FVector(186, 0, 0), Lee) && Lee.Velocity.X < 0.);
	TestFalse(TEXT("solid centre"), R->QueryHydro(FVector::ZeroVector, Idle));
	TestFalse(TEXT("no emitted ring inside a pier"), R->SplashAt(FVector::ZeroVector));
	FVector Branch(-245, 49, 0);
	TestTrue(TEXT("the branch follows the same lateral deflection"), R->DriftWithWater(Branch, .69f)
		&& Branch.Y > 57. && Branch.Size2D() > 100.);
	R->FlowSpeed *= -1.f;
	TestTrue(TEXT("upstream ridge switches sides"), R->QueryHydro(FVector(120, 0, 0), Reverse)
		&& Reverse.RestHeight > .8f * Front.RestHeight && Reverse.Velocity.X < 0.);
	R->FlowSpeed = 0.f;
	TestTrue(TEXT("no phantom foam or head at rest"), R->QueryHydro(FVector(-120, 0, 0), Idle)
		&& Idle.Velocity.IsNearlyZero() && Idle.Whitewater == 0.f && Idle.RestHeight == 0.f);
	R->FlowObstacles[0].Center = FVector2D(750, 0);
	R->RebuildSurface();
	TestTrue(TEXT("moving a pier invalidates the old obstruction"), R->QueryHydro(FVector::ZeroVector, Idle)
		&& !R->QueryHydro(FVector(750, 0, 0), Idle));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterRiffleTest, "DreamWater.Hydro.Riffles", DreamWater::HydroTests::Flags)
bool FDreamWaterRiffleTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterRiver* R = DreamWater::HydroTests::River(*World);
	if (!TestNotNull(TEXT("river"), R)) { return false; }
	R->Rapids = 1.23f;
	R->FlowSpeed = 366.f;
	R->WaterBody->Depth = 126.f;
	R->RebuildSurface();

	// Straight, symmetric section without obstacles. A crest must not
	// intersect the whole section at once like a single transverse bar.
	double Separation = 0., White = 0.;
	int32 Different = 0;
	for (int32 I = 0; I < 41; ++I)
	{
		const FVector P(-830. + 42. * I, -176., 0.);
		FDreamWaterHydroSample A, B, Revisit;
		if (!TestTrue(TEXT("wet section"), R->QueryHydro(P, A) && R->QueryHydro(P + FVector(0., 352., 0.), B)
			&& R->QueryHydro(P, Revisit))) { return false; }
		TestEqual(TEXT("ridges stay at the same bed coordinate"), A.RestHeight, Revisit.RestHeight);
		TestTrue(TEXT("foam respects its range"), A.Whitewater >= 0.f && A.Whitewater <= 1.f);
		const double Gap = FMath::Abs(A.RestHeight - B.RestHeight);
		if (Gap > 1.) { ++Different; }
		Separation += Gap;
		White += FMath::Abs(A.Whitewater - B.Whitewater);
	}
	AddInfo(FString::Printf(TEXT("41 sections: %d apart, mean cross-stream crest gap %.3f cm, foam %.4f"),
		Different, Separation / 41., White / 41.));
	TestTrue(TEXT("partial-width crests split and rejoin"), Different >= 22 && Separation > 82. && White > 1.);
	R->FlowSpeed = 0.f;
	FDreamWaterHydroSample Stopped;
	TestTrue(TEXT("no pressure or whitewater after the flow stops"), R->QueryHydro(FVector::ZeroVector, Stopped)
		&& Stopped.RestHeight == 0.f && Stopped.Whitewater == 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterShoreDetailTest, "DreamWater.Hydro.ShoreDetails", DreamWater::HydroTests::Flags)
bool FDreamWaterShoreDetailTest::RunTest(const FString& Parameters)
{
	TArray<FDreamWaterShoreDetail> Details;
	auto& Rock = Details.AddDefaulted_GetRef();
	Rock.Radii = FVector2D(26., 29.);
	Rock.Rise = 24.f;
	auto FlowAt = [&](double X, double Y, float Depth = 8.f, double Speed = 75.)
	{
		FDreamWaterHydroSample H;
		H.RestHeight = Depth;
		H.BottomHeight = 0.f;
		H.Velocity = FVector2D(Speed, 0.);
		DreamWater::Strand::Apply(Details, FTransform::Identity, FVector2D(X, Y), H);
		return H;
	};
	const auto Flank = FlowAt(-20., 25.);
	const auto Other = FlowAt(-20., -25.);
	TestTrue(TEXT("wash separates around the two shoulders"), Flank.Velocity.Y > 18. && Other.Velocity.Y < -18.);
	TestTrue(TEXT("backwash reverses the lee"), FlowAt(38., 0.).Velocity.X < 0. && FlowAt(-38., 0., 8.f, -75.).Velocity.X > 0.);
	TestTrue(TEXT("overtopping and still water suppress the eddy"), FlowAt(-20., 25., 95.f).Velocity.Equals(FVector2D(75., 0.))
		&& FlowAt(-20., 25., 8.f, 0.).Velocity.IsNearlyZero());
	TestEqual(TEXT("a protruding stone raises the local bed"), FlowAt(0., 0.).BottomHeight, 24.f);
	Rock.Rise = -3.f;
	TestEqual(TEXT("a hollow holds a shallow film"), FlowAt(0., 0.).BottomHeight, -3.f);
	Rock.Radii.X = 0.;
	TestEqual(TEXT("a malformed stamp is ignored"), FlowAt(0., 0.).BottomHeight, 0.f);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Sea = DreamWater::HydroTests::Water<ADreamWaterSurface>(*World);
	if (!TestNotNull(TEXT("shore"), Sea) || !Sea->Coast) { return false; }
	Sea->Coast->Shore.AddDefaulted_GetRef().Position = FVector2D(0., -1300.);
	Sea->Coast->Shore.AddDefaulted_GetRef().Position = FVector2D(0., 1300.);
	Sea->Coast->TideRange = 0.f;
	Sea->Coast->Resolution = 48;
	Sea->Coast->RegionExtent = FVector2D(1200.);
	auto& Mark = Sea->Coast->ShoreDetails.AddDefaulted_GetRef();
	Mark.Center = FVector2D(100., 0.);
	Mark.Radii = FVector2D(24.);
	Mark.Rise = 27.f;
	Sea->RebuildSurface();
	const FVector Probe(Mark.Center, 0.);
	constexpr int32 N = FDreamWaterRipples::Side;
	constexpr int32 Mid = N * (N / 2) + N / 2;
	TArray<float> Marker;
	Marker.Init(1.f, N * N);
	FDreamWaterWaveDomain Domain;
	FDreamWaterHydroSample H;
	const FVector2D Centre = Mark.Center - FVector2D(3.75);
	Domain.Update(*Sea, Centre, 7.5f, 0.f);
	TestTrue(TEXT("column and pressure grid both exclude the stone"), !Sea->QueryHydro(Probe, H)
		&& H.BottomHeight > 5.f && Domain.Read(Marker, Mid, 7.5f).X == 0.f);
	Mark.Rise = -2.5f;
	Domain.Update(*Sea, Centre, 7.5f, 0.f);
	TestTrue(TEXT("editing a small stamp updates the same stationary pressure grid"), Sea->QueryHydro(Probe, H)
		&& H.BottomHeight < -9.f && Domain.Read(Marker, Mid, 7.5f).X > .99f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHydroDryTest, "DreamWater.Hydro.DryVolume", DreamWater::HydroTests::Flags)
bool FDreamWaterHydroDryTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = DreamWater::HydroTests::Water<ADreamWaterSurface>(*World);
	UDreamWaterSubsystem* System = UDreamWaterSubsystem::Get(World);
	AActor* Boat = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("water"), Sheet) || !TestNotNull(TEXT("registry"), System) || !TestNotNull(TEXT("hull"), Boat)) { return false; }
	Sheet->RebuildSurface();
	UDreamWaterDryVolumeComponent* Cabin = NewObject<UDreamWaterDryVolumeComponent>(Boat);
	Boat->SetRootComponent(Cabin);
	Cabin->bHullInterior = true;
	Cabin->Extent = FVector(120., 37., 49.);
	Cabin->RegisterComponent();
	Boat->SetActorLocationAndRotation(FVector(0, 0, -9), FRotator(0, 90, 0));
	const FVector P(0, 90, -24);
	FDreamWaterSample H;
	double Level, Bottom;
	TestTrue(TEXT("local axes rotate with the shell"), System->IsDryAt(P) && !System->IsDryAt(FVector(90, 0, -24)));
	TestTrue(TEXT("no body, splash or camera water in cabin"), !System->FindWaterAt(P) && !Sheet->SampleWater(P, H)
		&& !Sheet->SplashAt(P) && !Sheet->EncompassesPoint(P, 0.f, nullptr));
	TestTrue(TEXT("projecting from air does not bypass the dry waterline"), !Sheet->SplashAt(P + FVector(0, 0, 300)));
	TestTrue(TEXT("own pontoon retains both probe stages"), Sheet->WaterBody->QueryHeightsAt(P, Level, Bottom, nullptr, Boat)
		&& Sheet->SampleHullWater(P, Boat, H) && H.Submersion > 20.f);
	TestFalse(TEXT("other owners have no exemption"), Sheet->SampleHullWater(P, Sheet, H));
	TestTrue(TEXT("column resumes below the cabin"), Sheet->SampleWater(P - FVector(0, 0, 80), H));
	TestFalse(TEXT("cabin does not dry out the ground"), System->IsGroundDry(P));
	Boat->SetActorLocation(FVector(440, 0, -120));
	TestTrue(TEXT("departing hull reopens old footprint immediately"), Sheet->SampleWater(P, H) && System->FindWaterAt(P) == Sheet->WaterBody.Get());
	const FVector Chamber(440, 0, -120);
	Cabin->bHullInterior = false;
	Cabin->bDrainGround = true;
	TestTrue(TEXT("fixed chamber excludes even its owner"), System->IsGroundDry(Chamber) && !Sheet->SampleHullWater(Chamber, Boat, H));
	TestTrue(TEXT("submerged chamber does not clip the surface"), Sheet->SampleWater(Chamber + FVector(0, 0, 120), H));
	// The endpoints and the midpoint of the first four-centimetre step all miss this partition.
	Cabin->Extent = FVector(.1, 40., 10.);
	Boat->SetActorLocationAndRotation(FVector(1., 0., 0.), FRotator::ZeroRotator);
	Sheet->FlowSpeed = 180.f;
	FVector Twig = FVector::ZeroVector;
	TestTrue(TEXT("swept drift stops at a narrow partition"), !Sheet->DriftWithWater(Twig, .1f) && Twig.X < .9);
	Cabin->UnregisterComponent();
	TestTrue(TEXT("unregistered exclusion is gone"), !System->IsDryAt(FVector(1., 0., 0.))
		&& Sheet->DriftWithWater(Twig, .1f) && Twig.X > 16.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHydroDryOpticsTest, "DreamWater.Hydro.DryOptics", DreamWater::HydroTests::Flags)
bool FDreamWaterHydroDryOpticsTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender() || GUsingNullRHI)
	{
		AddInfo(TEXT("No rendering RHI. Skipping the dry volume material bindings."));
		return true;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = DreamWater::HydroTests::Water<ADreamWaterSurface>(*World);
	if (!TestNotNull(TEXT("water"), Sheet)) { return false; }
	Sheet->bSceneReflections = Sheet->bLocalReflections = Sheet->bTraceRefraction = true;
	Sheet->Refraction = .61f;
	Sheet->WaterBody->bCaustics = true;
	Sheet->WaterBody->SetState(FDreamWaterState());
	Sheet->RebuildSurface();
	const FPostProcessVolumeProperties Volume = Sheet->GetProperties();
	if (!TestTrue(TEXT("active immersion pass"), Volume.bIsEnabled && Volume.Settings
		&& !Volume.Settings->WeightedBlendables.Array.IsEmpty())) { return false; }
	UMaterialInstanceDynamic* Top = Cast<UMaterialInstanceDynamic>(Sheet->SurfaceMesh->GetMaterial(0));
	UMaterialInstanceDynamic* Below = Cast<UMaterialInstanceDynamic>(Volume.Settings->WeightedBlendables.Array[0].Object.Get());
	UMaterialInstanceDynamic* Decal = Sheet->WaterBody->GetCausticsMaterial();
	if (!TestNotNull(TEXT("water surface"), Top) || !TestNotNull(TEXT("immersion"), Below)
		|| !TestNotNull(TEXT("caustics"), Decal)) { return false; }
	auto Check = [&](int32 Count)
	{
		Sheet->SetWaveTime(0.f, true);
		const FLinearColor Info = Top->K2_GetVectorParameterValue(TEXT("DryInfo"));
		TestTrue(TEXT("matching dry bounds and box count"), Info.A == float(Count)
			&& Below->K2_GetVectorParameterValue(TEXT("DryInfo")) == Info
			&& Decal->K2_GetVectorParameterValue(TEXT("DryInfo")) == Info);
		const FLinearColor Optics = Top->K2_GetVectorParameterValue(TEXT("Optics"));
		TestTrue(TEXT("reflection and traced refraction stay enabled"), Optics.R == Sheet->Refraction
			&& Optics.G == 1.f && Optics.B == 1.f && Below->K2_GetVectorParameterValue(TEXT("Optics")) == Optics);
		if (Count > 0)
		{
			UTexture2D* Rows = Cast<UTexture2D>(Top->K2_GetTextureParameterValue(TEXT("DryBoxes")));
			UTexture2D* Light = Cast<UTexture2D>(Decal->K2_GetTextureParameterValue(TEXT("DryBoxes")));
			TestTrue(TEXT("box rows bound to all optical paths"), Rows && Rows->GetSizeX() == 4 && Rows->GetSizeY() == Count
				&& Below->K2_GetTextureParameterValue(TEXT("DryBoxes")) == Rows && Light && Light->GetSizeX() == 4 && Light->GetSizeY() == Count);
		}
	};
	Check(0);
	AActor* Room = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("room"), Room)) { return false; }
	UDreamWaterDryVolumeComponent* Gallery = NewObject<UDreamWaterDryVolumeComponent>(Room);
	Room->SetRootComponent(Gallery);
	Gallery->bDrainGround = true;
	Gallery->Extent = FVector(318., 187., 252.);
	Gallery->SetRelativeLocation(FVector(700., 0., -100.));
	Gallery->RegisterComponent();
	Check(1);
	TestTrue(TEXT("the submerged eye sees the dry gallery from water only"),
		Sheet->EncompassesPoint(FVector(-500., 0., -100.), 0.f, nullptr)
		&& !Sheet->EncompassesPoint(Gallery->GetComponentLocation(), 0.f, nullptr));
	UDreamWaterDryVolumeComponent* Cabin = NewObject<UDreamWaterDryVolumeComponent>(Room);
	Cabin->SetupAttachment(Gallery);
	Cabin->bHullInterior = true;
	Cabin->bDrainGround = false;
	Cabin->Extent = FVector(120., 50., 60.);
	Cabin->SetRelativeLocationAndRotation(FVector(300., 0., 0.), FRotator(0., 30., 0.));
	Cabin->RegisterComponent();
	Check(2);
	Cabin->UnregisterComponent();
	Check(1);
	Gallery->UnregisterComponent();
	Check(0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHydroMouthTest, "DreamWater.Hydro.Confluence", DreamWater::HydroTests::Flags)
bool FDreamWaterHydroMouthTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterRiver* R = DreamWater::HydroTests::River(*World);
	ADreamWaterSurface* Lake = DreamWater::HydroTests::Water<ADreamWaterSurface>(*World, FVector(-2200, 0, 17));
	ADreamWaterSurface* Sea = DreamWater::HydroTests::Water<ADreamWaterSurface>(*World, FVector(2200, 0, -9));
	UDreamWaterSubsystem* System = UDreamWaterSubsystem::Get(World);
	if (!TestNotNull(TEXT("river"), R) || !TestNotNull(TEXT("lake"), Lake) || !TestNotNull(TEXT("sea"), Sea)
		|| !TestNotNull(TEXT("registry"), System)) { return false; }
	Lake->Extent = Sea->Extent = FVector2D(1300.);
	Sea->WaveHeight = 6.f;
	Lake->FlowSpeed = 40.f;
	FDreamWaterState State;
	State.Turbidity = .87f;
	Sea->WaterBody->SetState(State);
	Lake->RebuildSurface();
	Sea->RebuildSurface();
	Sea->SetWaveTime(19.f, true);
	R->InletTarget = Lake;
	R->ConfluenceTarget = Sea;
	R->InletLength = R->ConfluenceLength = 600.f;
	R->Rapids = 0.f;
	R->RebuildSurface();
	TestTrue(TEXT("explicit reaches preserve bidirectional contact identity"), R->WaterBody->IsConnectedTo(Lake->WaterBody)
		&& Sea->WaterBody->IsConnectedTo(R->WaterBody) && !Sea->WaterBody->IsConnectedTo(Lake->WaterBody));
	for (int32 Sign : {-1, 1})
	{
		ADreamWaterSurface* Target = Sign < 0 ? Lake : Sea;
		FDreamWaterSample Before, After, Duplicate;
		const FVector Inner(Sign * 899.9, 0., 0.), Outer(Sign * 900.1, 0., 0.);
		TestTrue(TEXT("one owner before and after the boundary"), R->SampleWater(Inner, Before) && !Target->SampleWater(Inner, Duplicate)
			&& !R->SampleWater(Outer, Duplicate) && Target->SampleWater(Outer, After));
		TestTrue(TEXT("level, waves, current and turbidity are continuous"), FMath::Abs(Before.Height - After.Height) < .1f
			&& FMath::Abs(Before.Velocity.X - After.Velocity.X) < .05 && FMath::Abs(Before.Turbidity - After.Turbidity) < .001f);
		TestTrue(TEXT("no competing body inside the overlap"), System->FindWaterAt(Outer) == Target->WaterBody.Get()
			&& System->FindWaterAt(Inner) == R->WaterBody.Get());
	}
	FDreamWaterHydroSample Mouth;
	TestTrue(TEXT("halfway from river to sea"), R->QueryHydro(FVector(600, 0, 0), Mouth)
		&& FMath::IsNearlyEqual(Mouth.Turbidity, .435f, .002f) && FMath::IsNearlyEqual(Mouth.RestHeight, -4.5f, .02f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHydroPropagationTest, "DreamWater.Hydro.Propagation", DreamWater::HydroTests::Flags)
bool FDreamWaterHydroPropagationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = DreamWater::HydroTests::Water<ADreamWaterSurface>(*World);
	if (!TestNotNull(TEXT("sheet"), Sheet)) { return false; }
	Sheet->RebuildSurface();
	const FVector2D At(0., 0.), Probe(1350., 0.);
	const FDreamWaterLongImpulse Low = FDreamWaterLongImpulse::Split(85.f);
	auto Travel = [&](float Depth, bool bWall)
	{
		Sheet->WaterBody->Depth = Depth;
		Sheet->BedGrid = FDreamWaterBedGrid();
		if (bWall)
		{
			// A dry crest spans the entire patch. Neither the pressure window, four-point
			// wave equation nor the current transport may connect the two pools.
			Sheet->BedGrid.Size = FIntPoint(5, 2);
			Sheet->BedGrid.LocalMin = FVector2D(100., -2600.);
			Sheet->BedGrid.LocalMax = FVector2D(1100., 2600.);
			Sheet->BedGrid.Depths = {Depth, Depth, -200.f, Depth, Depth, Depth, Depth, -200.f, Depth, Depth};
			Sheet->BedGrid.Reflection = .91f;
		}
		FDreamWaterRipples Wave;
		Wave.bLongWave = true;
		Wave.Impulse(At, Low.Radius, Low.Share * 12.f, {}, {}, Sheet);
		float Peak = 0.f;
		for (int32 I = 0; I < 132; ++I)
		{
			Wave.Advance(FDreamWaterRipples::Step, FVector2D::ZeroVector, Sheet);
			Peak = FMath::Max(Peak, FMath::Abs(Wave.Sample(Probe).X));
		}
		return Peak;
	};
	const float Deep = Travel(400.f, false);
	const float Shallow = Travel(31.f, false);
	const float Isolated = Travel(400.f, true);
	AddInfo(FString::Printf(TEXT("At 13.5m, first 2.93s max cm: deep=%.6f shallow=%.6f behind-wall=%.6f"), Deep, Shallow, Isolated));
	TestTrue(TEXT("long pressure reaches beyond a whole old tile"), Deep > .008f);
	TestTrue(TEXT("shallow water arrives later"), Shallow < Deep * .01f);
	TestTrue(TEXT("no wave tunnels through the dry sill"), Isolated < .00001f);
	FDreamWaterHydroSample H;
	TestFalse(TEXT("the same sill is land in gameplay"), Sheet->QueryHydro(FVector(600., 0., 0.), H));
	TestTrue(TEXT("signed heights preserve a dry bed"), FMath::IsNearlyEqual(H.BottomHeight, 200.f, .01f));
	TestFalse(TEXT("land receives no kick"), Sheet->SplashAt(FVector(600, 0, 0)));
	FDreamWaterState High;
	High.LevelOffset = 240.f;
	Sheet->WaterBody->Rules.MaxRise = 250.f;
	Sheet->WaterBody->SetState(High);
	TestTrue(TEXT("flooding can reconnect a submerged sill"), Sheet->QueryHydro(FVector(600., 0., 0.), H)
		&& FMath::IsNearlyEqual(H.RestHeight - H.BottomHeight, 40.f, .01f));
	Sheet->WaterBody->SetState(FDreamWaterState());
	Sheet->WaveHeight = 36.f;
	Sheet->BedGrid.Size = FIntPoint(2, 2);
	Sheet->BedGrid.LocalMin = FVector2D(-200.);
	Sheet->BedGrid.LocalMax = FVector2D(200.);
	Sheet->BedGrid.Depths = {-1.f, 1.f, -1.f, 1.f};
	Sheet->RebuildSurface();
	const FVector Shelf(-100., 0., 0.), ShallowEdge(100., 0., 0.);
	bool bRunUp = false, bDrawDown = false;
	for (int32 I = 0; I < 48 && !(bRunUp && bDrawDown); ++I)
	{
		Sheet->SetWaveTime(I * .25f, true);
		FDreamWaterSample Edge;
		double Level, Bottom;
		if (Sheet->BackgroundWave(Shelf).X > 1.f)
		{
			bRunUp = !Sheet->QueryHydro(Shelf, H) && H.bOwnsColumn && Sheet->SampleWater(Shelf, Edge)
				&& Sheet->WaterBody->QueryHeightsAt(Shelf, Level, Bottom) && Level > Bottom;
		}
		if (Sheet->BackgroundWave(ShallowEdge).X < -1.f)
		{
			bDrawDown = Sheet->QueryHydro(ShallowEdge, H) && !Sheet->SampleWater(ShallowEdge, Edge)
				&& !Sheet->WaterBody->QueryHeightsAt(ShallowEdge, Level, Bottom);
		}
	}
	TestTrue(TEXT("a crest reaches the shelf above mean water"), bRunUp);
	TestTrue(TEXT("a trough exposes the bed beneath mean water"), bDrawDown);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHydroStepTest, "DreamWater.Hydro.FrameStep", DreamWater::HydroTests::Flags)
bool FDreamWaterHydroStepTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Sheet = DreamWater::HydroTests::Water<ADreamWaterSurface>(*World);
	if (!TestNotNull(TEXT("sheet"), Sheet)) { return false; }
	Sheet->RebuildSurface();
	const FVector2D At(0., 0.);
	const FDreamWaterLongImpulse Low = FDreamWaterLongImpulse::Split(75.f);
	auto Excite = [&](FDreamWaterRipples& Wave)
	{
		Wave.bLongWave = true;
		Wave.Impulse(At, Low.Radius, Low.Share * 10.f, {}, {}, Sheet);
	};
	FDreamWaterRipples Fixed, Uneven, Short;
	Excite(Fixed);
	Excite(Uneven);
	Short.Impulse(At, 75.f, 10.f, {}, Low, Sheet);
	TestTrue(TEXT("pressure bands reconstruct one centre, never two full peaks"),
		FMath::IsNearlyEqual(Fixed.Sample(At).X + Short.Sample(At).X, -10.f, 1.5f));
	for (int32 I = 0; I < 30; ++I)
	{
		Fixed.Advance(1.f / 30.f, FVector2D::ZeroVector, Sheet);
		Uneven.Advance(1.f / 120.f, FVector2D::ZeroVector, Sheet);
		Uneven.Advance(3.f / 120.f, FVector2D::ZeroVector, Sheet);
	}
	float Mismatch = 0.f, Peak = 0.f;
	for (int32 X = 0; X < 1300; X += 15)
	{
		const FVector2D P(X, 0.);
		Mismatch = FMath::Max(Mismatch, FMath::Abs(Fixed.Sample(P).X - Uneven.Sample(P).X));
		Peak = FMath::Max(Peak, FMath::Abs(Fixed.Sample(P).X));
	}
	TestTrue(TEXT("same fixed solver state for equal elapsed time"), Peak > .001f && Mismatch < .0001f);
	for (int32 I = 0; I < 24; ++I) { Fixed.Advance(.25f, FVector2D::ZeroVector, Sheet); }
	TestTrue(TEXT("no contact means no persistent energy"), !Fixed.Active() || Fixed.Idle > 6.99f);
	TestTrue(TEXT("no long wake from an invalid splash"), !Sheet->SplashAt(FVector::ZeroVector, 0.f, 4.f));
	TestTrue(TEXT("impact accepted"), Sheet->SplashAt(FVector::ZeroVector, 75.f, 10.f));
	FDreamWaterSample Moving, Hull;
	TestTrue(TEXT("an optional wake cannot drive buoyancy"), Sheet->SampleWater(FVector::ZeroVector, Moving)
		&& Sheet->SampleHullWater(FVector::ZeroVector, nullptr, Hull) && Moving.Height < -5.f && FMath::Abs(Hull.Height) < .0001f);
	Sheet->ClearRipples();
	TestTrue(TEXT("clear resets both bands"), Sheet->SampleWater(FVector::ZeroVector, Moving) && FMath::Abs(Moving.Height) < .0001f);
	return true;
}

#endif
