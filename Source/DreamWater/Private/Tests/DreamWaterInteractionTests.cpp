// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterInteraction.h"

#include "DreamWaterBody.h"
#include "DreamWaterSurface.h"
#include "DreamWaterSubsystem.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::InteractionTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterPontoonTest, "DreamWater.Interaction.Pontoons", DreamWater::InteractionTests::Flags)
bool FDreamWaterPontoonTest::RunTest(const FString& Parameters)
{
	FDreamWaterPontoon Point;
	Point.Radius = 50.0f;
	TestTrue(TEXT("one metre across, in cubic metres"), FMath::IsNearlyEqual(Point.VolumeCubicMetres(), UE_DOUBLE_PI / 6.0, 1.e-9));
	TestTrue(TEXT("above, half, full"), Point.ImmersedFraction(-50.0, -500.0) == 0.0
		&& Point.ImmersedFraction(0.0, -500.0) == 0.5 && Point.ImmersedFraction(50.0, -500.0) == 1.0);
	TestTrue(TEXT("two caps, excluding the material under the bed"), Point.ImmersedFraction(25.0, -25.0) == 0.6875);
	TestTrue(TEXT("a thin film cannot support the hull"), Point.ImmersedFraction(0.0, -1.0) < 0.016);
	TestTrue(TEXT("below the bed and dry column"), Point.ImmersedFraction(300.0, 60.0) == 0.0
		&& Point.ImmersedFraction(-5.0, 5.0) == 0.0);
	Point.Radius = 0.0f;
	TestTrue(TEXT("ignore a bad point"), Point.VolumeCubicMetres() == 0.0 && Point.ImmersedFraction(0.0, -1.0) == 0.0);

	using FWater = UDreamWaterInteractionComponent;
	const FVector Flow(200, 0, 0);
	const FVector Quadratic = FWater::DragForce(Flow, 20.0, 0.0, 0.5, 0.25);
	TestTrue(TEXT("quadratic resistance uses metres and produces kg cm/s squared"), Quadratic.Equals(FVector(3200, 0, 0), 0.001));
	const FVector Linear = FWater::DragForce(-Flow, 20.0, 2.0, 0.0, 0.25);
	TestTrue(TEXT("linear resistance opposes motion"), (Linear | Flow) < 0.0);
	TestTrue(TEXT("no resistance at the current's velocity"), FWater::DragForce(FVector::ZeroVector, 15.0, 2.5, 0.35, 0.1).IsZero());
	const FVector LongStep = FWater::DragForce(Flow, 20.0, 15.0, 10.0, 0.5);
	TestTrue(TEXT("drag never launches a point past the current on a hitch"), LongStep.X > 0.0 && LongStep.X * 0.5 <= 20.0 * Flow.X);
	TestTrue(TEXT("a hull's damping budget is shared"), (2.0 * FWater::DragForce(Flow, 10.0, 0.0, 0.5, 0.25)).Equals(Quadratic, 0.001));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterSupportTest, "DreamWater.Interaction.Support", DreamWater::InteractionTests::Flags)
bool FDreamWaterSupportTest::RunTest(const FString& Parameters)
{
	using FSupport = UDreamWaterInteractionComponent::FSupport;
	const FVector HalfSpan(108.0, 38.0, 0.0);
	const FTransform Frame(FRotator(0.0, 61.0, 0.0), FVector(1.e6, -2.e6, 700.0));
	auto Load = [&](double Side, double End, double Limit = 1.0)
	{
		FSupport Result;
		for (double X : { -1.0, 1.0 })
		{
			for (double Y : { -1.0, 1.0 })
			{
				const FVector Arm = Frame.TransformVector(FVector(X, Y, 0.0) * HalfSpan);
				Result.Add(Arm, FVector(0.0, 0.0, 100.0 * (245.0 + Y * Side + X * End)));
			}
		}
		Result.Resolve(Frame, Limit / 100.0);
		return Result;
	};
	const FSupport Calm = Load(0.0, 0.0);
	const FSupport Roll = Load(24.0, 0.0);
	TestTrue(TEXT("same lift when one side gains buoyancy and the other loses it"), Calm.Linear.Equals(Roll.Linear, 0.001));
	TestTrue(TEXT("roll wakes even a long narrow boat turned across world axes"), Roll.ChangedSince(Calm, HalfSpan, 980.0));
	TestTrue(TEXT("pitch wakes without a heave"), Load(0.0, -24.0).ChangedSince(Calm, HalfSpan, 980.0));
	TestFalse(TEXT("a steady couple does not keep waking the hull"), Roll.ChangedSince(Roll, HalfSpan, 980.0));
	TestFalse(TEXT("ignore small surface noise"), Load(3.0, -4.0).ChangedSince(Calm, HalfSpan, 980.0));
	TestFalse(TEXT("force limiter applies equally to the moment"), Load(24.0, 0.0, 0.5).ChangedSince(Load(0.0, 0.0, 0.5), HalfSpan, 980.0));
	TestTrue(TEXT("a falling tide still wakes the hull"), FSupport().ChangedSince(Calm, HalfSpan, 980.0));
	TestFalse(TEXT("a single central point has no lever arm"), Calm.ChangedSince(Calm, FVector::ZeroVector, 980.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterContactTest, "DreamWater.Interaction.Contact", DreamWater::InteractionTests::Flags)
bool FDreamWaterContactTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("game world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Water = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("water surface"), Water))
	{
		return false;
	}
	Water->Extent = FVector2D(1000, 500);
	Water->GridSpacing = 200.0f;
	Water->WaveHeight = 0.0f;
	Water->WeatherInfluence = 0.0f;
	Water->WaterBody->Depth = 160.0f;
	Water->WaterBody->bHold = true;
	Water->FinishSpawning(FTransform::Identity);
	Water->SetWaveTime(0.0f, true);

	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("moving object"), Actor))
	{
		return false;
	}
	UDreamWaterInteractionComponent* Contact = NewObject<UDreamWaterInteractionComponent>(Actor);
	Actor->SetRootComponent(Contact);
	Contact->RegisterComponent();
	TestTrue(TEXT("one visual point and no physics by default"), Contact->Pontoons.Num() == 1 && Contact->bRipples && !Contact->bBuoyancy);
	auto Move = [&](double X, double Z)
	{
		Contact->SetWorldLocation(FVector(X, 0, Z));
		Contact->TickComponent(0.1f, LEVELTICK_All, &Contact->PrimaryComponentTick);
	};
	Move(0, 80);
	TestFalse(TEXT("dry"), Contact->IsInWater());
	Move(0, 0);
	TestNearlyEqual(TEXT("half immersed on contact"), Contact->GetImmersion(), 0.5f, 0.001f);
	TestEqual(TEXT("one entry"), Contact->GetSplashCount(), 1);
	FDreamWaterSample Sample;
	TestTrue(TEXT("the actual ripple field moved"), Water->SampleWater(FVector::ZeroVector, Sample) && Sample.Height < -0.1f);
	Move(0, 0);
	TestEqual(TEXT("the wave itself makes no more impacts"), Contact->GetSplashCount(), 1);
	Move(60, 0);
	TestEqual(TEXT("a wake across still water"), Contact->GetSplashCount(), 2);
	Move(1400, 0);
	TestFalse(TEXT("left the footprint"), Contact->IsInWater());
	Water->ClearRipples();
	Move(0, 0);
	TestEqual(TEXT("no teleport streak"), Contact->GetSplashCount(), 2);

	Contact->SetWorldLocation(FVector(-60, 0, 0), false, nullptr, ETeleportType::TeleportPhysics);
	Contact->TickComponent(0.1f, LEVELTICK_All, &Contact->PrimaryComponentTick);
	TestEqual(TEXT("an explicitly teleported short step has no wake"), Contact->GetSplashCount(), 2);
	Contact->SetWorldLocation(FVector::ZeroVector, false, nullptr, ETeleportType::TeleportPhysics);
	Contact->TickComponent(0.1f, LEVELTICK_All, &Contact->PrimaryComponentTick);
	Water->FlowSpeed = 200.0f;
	Move(20, 0);
	Move(40, 0);
	TestEqual(TEXT("drifting with the current"), Contact->GetSplashCount(), 2);
	Move(40, 0);
	Move(40, 0);
	TestEqual(TEXT("a stationary post in the current"), Contact->GetSplashCount(), 3);
	Water->FlowSpeed = 0.0f;
	Water->ClearRipples();
	Move(40, -80);
	TestEqual(TEXT("fully under"), Contact->GetImmersion(), 1.0f);
	Move(160, -80);
	TestEqual(TEXT("a submerged object makes no surface wake"), Contact->GetSplashCount(), 3);
	Move(160, -240);
	TestFalse(TEXT("below the bed"), Contact->IsInWater());

	Water->WaterBody->Depth = 1.0f;
	Contact->ResetInteraction();
	Move(0, 0);
	TestTrue(TEXT("the real bed limits immersion in a centimetre of water"), Contact->GetImmersion() > 0.0f && Contact->GetImmersion() < 0.04f);
	TestEqual(TEXT("placement does not count as an entry"), Contact->GetSplashCount(), 0);

	Water->WaterBody->Depth = 160.0f;
	Contact->ResetInteraction();
	Contact->Pontoons.SetNum(12);
	for (int32 I = 0; I < 12; ++I)
	{
		Contact->Pontoons[I].Offset = FVector(I * 100 - 350, 0, I < 8 ? 0 : 400);
	}
	Move(0, 80);
	Move(0, 0);
	TestNearlyEqual(TEXT("only eight points, all sampled before any new waves"), Contact->GetImmersion(), 0.5f, 0.001f);
	TestEqual(TEXT("simultaneous disturbance budget"), Contact->GetSplashCount(), 4);

	// A fast four-point hull travels farther than one wake interval each frame at 30 Hz.
	// Its wake is outside the hull and consecutive disturbances overlap in the actual field.
	Water->ClearRipples();
	Contact->ResetInteraction();
	Contact->Pontoons.SetNum(4);
	Contact->WakeSpacing = 18.0f;
	Contact->SplashStrength = 6.0f;
	for (int32 I = 0; I < 4; ++I)
	{
		Contact->Pontoons[I].Offset = FVector(I < 2 ? -108.0 : 108.0, I % 2 ? 38.0 : -38.0, 0.0);
		Contact->Pontoons[I].Radius = 23.0f;
	}
	auto RunHull = [&](double X)
	{
		Contact->SetWorldLocation(FVector(X, 0.0, 0.0));
		Contact->TickComponent(1.0f / 30.0f, LEVELTICK_All, &Contact->PrimaryComponentTick);
	};
	RunHull(0.0);
	RunHull(20.0);
	TestEqual(TEXT("both sides at bow and stern"), Contact->GetSplashCount(), 4);
	for (double Side : { -1.0, 1.0 })
	{
		TestTrue(TEXT("stern wave outside the hull"), Water->SampleWater(FVector(-114.0, Side * 60.0, 0.0), Sample) && Sample.Height < -1.0f);
		TestTrue(TEXT("stern pressure is not centred on the buoyancy probe"),
			Water->SampleWater(FVector(-88.0, Side * 38.0, 0.0), Sample) && Sample.Height > -0.5f);
	}
	RunHull(40.0);
	TestEqual(TEXT("full speed does not skip every other frame"), Contact->GetSplashCount(), 8);
	TestTrue(TEXT("no gap midway between stern impulses"),
		Water->SampleWater(FVector(-105.0, 60.0, 0.0), Sample) && Sample.Height < -1.0f);
	RunHull(40.0);
	TestEqual(TEXT("the boat's own wake cannot emit another ripple"), Contact->GetSplashCount(), 8);
	Contact->Deactivate();
	TestFalse(TEXT("deactivation forgets contact"), Contact->IsInWater());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterContactOverlapTest, "DreamWater.Interaction.OverlappingColumns", DreamWater::InteractionTests::Flags)
bool FDreamWaterContactOverlapTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("game world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(World);
	AActor* Site = World->SpawnActor<AActor>();
	AActor* Hull = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("subsystem"), Water) || !TestNotNull(TEXT("site"), Site) || !TestNotNull(TEXT("hull"), Hull))
	{
		return false;
	}
	auto AddBody = [Site](double Z)
	{
		UDreamWaterBodyComponent* Body = NewObject<UDreamWaterBodyComponent>(Site);
		if (!Site->GetRootComponent()) { Site->SetRootComponent(Body); }
		else { Body->SetupAttachment(Site->GetRootComponent()); }
		Body->bCaustics = false;
		Body->Depth = 200.f;
		Body->SetRelativeLocation(FVector(0, 0, Z));
		Body->RegisterComponent();
		return Body;
	};
	UDreamWaterBodyComponent* Low = AddBody(0);
	UDreamWaterBodyComponent* High = AddBody(100);
	UDreamWaterInteractionComponent* Contact = NewObject<UDreamWaterInteractionComponent>(Hull);
	Hull->SetRootComponent(Contact);
	Contact->Pontoons[0].Radius = 25.f;
	Contact->RegisterComponent();
	auto At = [Contact](double Z)
	{
		Contact->SetWorldLocation(FVector(0, 0, Z));
		Contact->TickComponent(0.1f, LEVELTICK_All, &Contact->PrimaryComponentTick);
		return Contact->GetImmersion();
	};
	TestEqual(TEXT("public query keeps the closest level"), Water->FindWaterAt(FVector(0, 0, 30)), Low);
	TestEqual(TEXT("fully wet despite a nearer dry surface"), At(30), 1.f);
	TestEqual(TEXT("a touching nearer surface still wins without summing the overlap"), At(0), 0.5f);
	Low->Depth = 10.f;
	TestEqual(TEXT("a nearer bed above the sphere cannot mask the second column"), At(-40), 1.f);
	TestEqual(TEXT("both columns dry"), At(150), 0.f);
	High->UnregisterComponent();
	TestEqual(TEXT("the removed column no longer supports the hull"), At(30), 0.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
