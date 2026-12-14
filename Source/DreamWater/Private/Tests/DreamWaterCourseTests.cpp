// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterBody.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSurface.h"
#include "DreamWeather.h"
#include "DreamWorldSubsystem.h"

#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::CourseTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	// Three 20 m legs, each dropping a metre. Both straight ends lie well inside the course's bounding box.
	static ADreamWaterRiver* SpawnCourse(UWorld& World)
	{
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FTransform Frame(FRotator(0, 30, 0), FVector(5000, -3000, 500));
		ADreamWaterRiver* River = World.SpawnActor<ADreamWaterRiver>(ADreamWaterRiver::StaticClass(), Frame, Spawn);
		if (!River || !River->WaterBody || !River->Path)
		{
			return nullptr;
		}
		const TArray<FVector> Points = { FVector(-2400, -600, 180), FVector(-400, -600, 80),
			FVector(1200, 600, -20), FVector(3200, 600, -120) };
		River->Path->SetClosedLoop(false, false);
		River->Path->SetSplinePoints(Points, ESplineCoordinateSpace::Local, false);
		for (int32 I = 0; I < Points.Num(); ++I)
		{
			River->Path->SetSplinePointType(I, ESplinePointType::Linear, false);
		}
		River->Path->UpdateSpline();
		River->Width = 360.0f;
		River->GridSpacing = 100.0f;
		River->RebuildSurface();
		UDreamWaterBodyComponent* Body = River->WaterBody;
		Body->Depth = 180.0f;
		Body->bHold = true;
		FDreamWaterState State;
		State.LevelOffset = 30.0f;
		State.Turbidity = 0.35f;
		Body->SetState(State);
		return River;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterCourseQueryTest, "DreamWater.Course.Query", DreamWater::CourseTests::Flags)
bool FDreamWaterCourseQueryTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(World);
	ADreamWaterRiver* River = DreamWater::CourseTests::SpawnCourse(*World);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("water"), Water) || !TestNotNull(TEXT("river"), River))
	{
		return false;
	}
	UDreamWaterBodyComponent* Body = River->WaterBody;
	const FTransform Frame = River->GetActorTransform();
	const FVector Upper = Frame.TransformPosition(FVector(-1400, -600, 155));
	const FVector Lower = Frame.TransformPosition(FVector(2200, 600, -65));
	const FVector Bank = Frame.TransformPosition(FVector(-1400, 500, -80));
	TestTrue(TEXT("both reaches covered"), Body->Covers(Upper) && Body->Covers(Lower));
	TestFalse(TEXT("the inside of the bend is land"), Body->Covers(Bank));
	TestNull(TEXT("no water on the bank"), Water->FindWaterAt(Bank));
	FDreamWorldWaterAt At;
	TestFalse(TEXT("the world also rejects the bank"), Clock->QueryWater(Bank, At));
	if (TestTrue(TEXT("lower reach"), Clock->QueryWater(Lower, At)))
	{
		TestNearlyEqual(TEXT("local surface with one rise"), At.SurfaceHeight, 460.0f, 0.05f);
		TestNearlyEqual(TEXT("bed stays at rest minus depth"), At.BottomHeight, 250.0f, 0.05f);
		TestNearlyEqual(TEXT("under the downstream water"), At.Depth, 25.0f, 0.05f);
		TestNearlyEqual(TEXT("river turbidity"), At.Turbidity, 0.35f, 0.001f);
		TestNearlyEqual(TEXT("river offset"), At.LevelOffset, 30.0f, 0.01f);
	}
	const FVector Above = Lower + FVector(0, 0, 200);
	TestTrue(TEXT("above still identifies the reach"), Clock->QueryWater(Above, At));
	TestEqual(TEXT("no depth above the surface"), At.Depth, 0.0f);
	TestEqual(TEXT("no depth below the local bed"), Body->GetDepthBelowSurface(Lower - FVector(0, 0, 200)), 0.0f);

	// On the same owner, an independent rectangular body sits nearer the root height than the upstream water.
	UDreamWaterBodyComponent* Pond = NewObject<UDreamWaterBodyComponent>(River, TEXT("IndependentPond"));
	Pond->SetupAttachment(Body);
	Pond->SetRelativeLocation(FVector(-1400, -600, 120));
	Pond->Extent = FVector2D(100, 100);
	Pond->bCaustics = false;
	Pond->bHold = true;
	Pond->RegisterComponent();
	TestTrue(TEXT("the second component has its own footprint"), Pond->Covers(Upper) && !Pond->Covers(Lower));
	TestEqual(TEXT("nearest surface uses upstream Z"), Water->FindWaterAt(Upper), Body);
	TestEqual(TEXT("closer to the pond"), Water->FindWaterAt(Upper - FVector(0, 0, 35)), Pond);
	if (TestTrue(TEXT("upper reach"), Clock->QueryWater(Upper, At)))
	{
		TestNearlyEqual(TEXT("upstream surface"), At.SurfaceHeight, 660.0f, 0.05f);
		TestNearlyEqual(TEXT("upstream depth"), At.Depth, 5.0f, 0.05f);
	}

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (!TestNotNull(TEXT("weather drives the view"), World->SpawnActor<ADreamWeather>(Spawn)))
	{
		return false;
	}
	FDreamWorldClockConfig Config;
	Config.bAnimate = false;
	Clock->ApplyClockConfig(Config, true);
	Clock->ReportView(Lower, FRotator::ZeroRotator, true);
	Clock->Tick(0.016f);
	const FDreamViewWater View = Water->GetViewWater();
	TestEqual(TEXT("camera inside the river"), View.Body.Get(), Body);
	TestNearlyEqual(TEXT("camera local surface"), View.SurfaceHeight, 460.0f, 0.05f);
	TestNearlyEqual(TEXT("camera local depth"), View.Depth, 25.0f, 0.05f);
	Clock->ReportView(Bank, FRotator::ZeroRotator, true);
	Clock->Tick(0.016f);
	TestNull(TEXT("camera leaves the river at the bank"), Water->GetViewWater().Body.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterCourseFloodTest, "DreamWater.Course.Flood", DreamWater::CourseTests::Flags)
bool FDreamWaterCourseFloodTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterRiver* River = DreamWater::CourseTests::SpawnCourse(*World);
	if (!TestNotNull(TEXT("river"), River))
	{
		return false;
	}
	UDreamWaterBodyComponent* Body = River->WaterBody;
	const TArray<UDreamWaterBodyComponent*> Bodies = { Body };
	const TArray<FVector4f> Reaches = UDreamWaterBodyComponent::BuildFloodRecords(Bodies, 8);
	if (!TestTrue(TEXT("bounded subdivision"), Reaches.Num() >= 4 && Reaches.Num() <= 16 && Reaches.Num() % 2 == 0))
	{
		return false;
	}
	float Lowest = Reaches[1].Z, Highest = Lowest;
	for (int32 I = 0; I < Reaches.Num(); I += 2)
	{
		const FVector4f& A = Reaches[I];
		const FVector4f& B = Reaches[I + 1];
		Lowest = FMath::Min(Lowest, B.Z);
		Highest = FMath::Max(Highest, B.Z);
		for (double X : { -0.999, 0.0, 0.999 })
		{
			for (double Y : { -0.999, 0.0, 0.999 })
			{
				const FVector P(A.X + X * B.X * A.Z - Y * B.Y * A.W, A.Y + X * B.X * A.W + Y * B.Y * A.Z, B.Z);
				double Surface, Bottom;
				TestTrue(TEXT("the flood footprint stays in the river and below its waterline"),
					Body->QueryHeightsAt(P, Surface, Bottom) && B.Z <= Surface + 0.01);
			}
		}
	}
	TestTrue(TEXT("flood heights follow the slope"), Highest - Lowest > 100.0f);
	FDreamWaterState Raised = Body->GetState();
	Raised.LevelOffset += 17.0f;
	Raised.Turbidity = 0.8f;
	Body->SetState(Raised);
	const TArray<FVector4f> Higher = UDreamWaterBodyComponent::BuildFloodRecords(Bodies, 8);
	if (TestEqual(TEXT("same subdivision"), Higher.Num(), Reaches.Num()))
	{
		TestNearlyEqual(TEXT("cached reaches follow level"), Higher[1].Z, Reaches[1].Z + 17.0f, 0.01f);
		TestNearlyEqual(TEXT("cached reaches follow turbidity"), Higher[1].W, 0.8f, 0.001f);
	}
	River->Width = 160.0f;
	River->RebuildSurface();
	const TArray<FVector4f> Narrow = UDreamWaterBodyComponent::BuildFloodRecords(Bodies, 8);
	TestTrue(TEXT("narrower river still has a footprint"), Narrow.Num() >= 2);
	for (int32 I = 1; I < Narrow.Num(); I += 2)
	{
		TestTrue(TEXT("no stale wide reach after a rebuild"), Narrow[I].Y <= 80.01f);
	}

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWaterSurface* Sheet = World->SpawnActor<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(),
		FTransform(FRotator(0, 45, 0), FVector(-8000, 0, 250)), Spawn);
	if (!TestNotNull(TEXT("sheet"), Sheet) || !Sheet->WaterBody)
	{
		return false;
	}
	Sheet->Extent = FVector2D(800, 250);
	Sheet->RebuildSurface();
	TestTrue(TEXT("rotated sheet inside"), Sheet->WaterBody->Covers(Sheet->GetActorTransform().TransformPosition(FVector(700, 0, 900))));
	TestFalse(TEXT("rotated sheet outside"), Sheet->WaterBody->Covers(Sheet->GetActorTransform().TransformPosition(FVector(0, 300, 200))));
	UDreamWaterBodyComponent* Pond = NewObject<UDreamWaterBodyComponent>(River, TEXT("OrdinaryPond"));
	Pond->SetupAttachment(Body);
	Pond->Extent = FVector2D(111, 222);
	Pond->bCaustics = false;
	Pond->RegisterComponent();
	const TArray<UDreamWaterBodyComponent*> Mixed = { Body, Sheet->WaterBody.Get(), Pond };
	TestTrue(TEXT("zero budget"), UDreamWaterBodyComponent::BuildFloodRecords(Mixed, 0).IsEmpty());
	const TArray<FVector4f> Limited = UDreamWaterBodyComponent::BuildFloodRecords(Mixed, 2);
	if (TestEqual(TEXT("two records"), Limited.Num(), 4))
	{
		TestEqual(TEXT("existing rectangle first"), Limited[1].X, 111.0f);
		TestNearlyEqual(TEXT("sheet before river"), Limited[3].Z, 250.0f, 0.05f);
		TestNearlyEqual(TEXT("sheet half length"), Limited[3].X, 800.0f, 0.05f);
		TestNearlyEqual(TEXT("sheet half width"), Limited[3].Y, 250.0f, 0.05f);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
