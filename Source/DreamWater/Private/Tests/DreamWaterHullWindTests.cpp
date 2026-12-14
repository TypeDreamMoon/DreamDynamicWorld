// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterHullWind.h"

#include "Components/BoxComponent.h"
#include "DreamWaterBody.h"
#include "DreamWaterInteraction.h"
#include "DreamWaterSurface.h"
#include "DreamWindForceComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::HullWindTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHullWindTest, "DreamWater.Interaction.HullWind", DreamWater::HullWindTests::Flags)
bool FDreamWaterHullWindTest::RunTest(const FString& Parameters)
{
	using DreamWater::Interaction::FHullWind;
	using FSupport = UDreamWaterInteractionComponent::FSupport;
	auto* Sensor = NewObject<UDreamWaterInteractionComponent>();
	TestFalse(TEXT("existing floating objects keep their trim"), Sensor->bHullWind);
	Sensor->bHullWind = true;
	const FVector Beam(0., 1000., 0.);
	const FVector Origin(1.e7, -3.e7, 1200.);
	const FTransform Level(FQuat::Identity, Origin);
	FHullWind Cross;
	Cross.Add(Beam, 0., .1);
	const auto Profile = Cross.Resolve(*Sensor, Level, .2);
	auto Load = [Sensor](const FHullWind::FPressure& P, FVector Speed = FVector::ZeroVector)
	{
		return P.Force(*Sensor, Speed, 102., 1. / 30., 1.e6);
	};
	const FVector Push = Load(Profile);
	TestTrue(TEXT("10 m/s across 1.6 square metres gives 98 N"), Push.Equals(FVector(0., 9800., 0.), .01));
	TestTrue(TEXT("35 cm pressure arm heels to leeward"), ((Profile.Point - Origin) ^ Push).Equals(FVector(-343000., 0., 0.), .1));
	TestTrue(TEXT("apparent wind at the pressure centre includes angular velocity"), Load(Profile, .5 * Beam).Equals(.25 * Push, .01));
	TestTrue(TEXT("no load moving with the wind"), Load(Profile, Beam).IsZero());
	TestTrue(TEXT("overtaking the wind reverses drag"), Load(Profile, 2. * Beam).Equals(-Push, .01));
	TestTrue(TEXT("bow-on area follows hull yaw"), Load(Cross.Resolve(*Sensor, FTransform(FRotator(0., 90., 0.), Origin), .2))
		.Equals(FVector(0., 3368.75, 0.), .01));

	FHullWind Split;
	for (int32 Index = 0; Index < 4; ++Index) { Split.Add(Beam, 0., .025); }
	TestTrue(TEXT("four pontoons still carry one wind load"), Load(Split.Resolve(*Sensor, Level, .2)).Equals(Push, .01));
	FHullWind Shadow;
	Shadow.Add(Beam, 0., .025);
	Shadow.Add(FVector::ZeroVector, 0., .075);
	TestTrue(TEXT("lee water contributes real zeros"), Load(Shadow.Resolve(*Sensor, Level, .2)).Equals(Push / 16., .01));
	FHullWind Dipped;
	Dipped.Add(Beam, 35., .1);
	const auto Half = Dipped.Resolve(*Sensor, Level, .2);
	TestTrue(TEXT("covered lower half raises the pressure centre"), Load(Half).Equals(Push * .5, .01)
		&& Half.Point.Equals(Origin + FVector(0., 0., 52.5), .001));
	FHullWind Underwater;
	Underwater.Add(Beam, 90., .2);
	TestTrue(TEXT("no pressure on a sunken or dry vessel"), Load(Underwater.Resolve(*Sensor, Level, .2)).IsZero()
		&& Load(FHullWind().Resolve(*Sensor, Level, .2)).IsZero());
	TestTrue(TEXT("air drag yields to water support"), Profile.Force(*Sensor, FVector::ZeroVector, 102., 1. / 30., 150.)
		.Equals(FVector(0., 150., 0.), .01));
	TestTrue(TEXT("a hitch cannot fling a light hull past the air"), Profile.Force(*Sensor, FVector::ZeroVector, .1, 1., 1.e5)
		.Equals(FVector(0., 100., 0.), .01));

	const FVector Span(108., 38., 0.);
	FSupport Breeze;
	Breeze.Air = Push * .1;
	Breeze.Add(Profile.Point - Origin, Breeze.Air);
	Breeze.Resolve(Level, 1. / 102.);
	TestTrue(TEXT("sub-heave breeze wakes the hull"), Breeze.ChangedSince(FSupport(), Span, 980.));
	TestTrue(TEXT("falling wind frees the hull to right itself"), FSupport().ChangedSince(Breeze, Span, 980.));
	TestFalse(TEXT("steady wind allows sleep"), Breeze.ChangedSince(Breeze, Span, 980.));
	FSupport Righting;
	FDreamWaterPontoon Pontoon;
	Pontoon.Radius = 23.f;
	for (double Side : { -1., 1. })
	{
		const FVector Arm(0., Side * 38., -Side * 3.);
		const double Displaced = 2. * Pontoon.VolumeCubicMetres() * Pontoon.ImmersedFraction(-Arm.Z, -400.);
		Righting.Add(Arm, FVector(0., 0., Displaced * 1000. * 980.));
	}
	TestTrue(TEXT("as the gust passes, submerged pontoons counter the heel"), Righting.Moment.X > 0. && Breeze.Moment.X < 0.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHullWindBodyTest, "DreamWater.Interaction.HullWindBody", DreamWater::HullWindTests::Flags)
bool FDreamWaterHullWindBodyTest::RunTest(const FString& Parameters)
{
	UWorld::InitializationValues Init;
	Init.CreateNavigation(false).CreateAISystem(false).CreatePhysicsScene(true).ShouldSimulatePhysics(true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
	if (!TestNotNull(TEXT("physics world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Sheet = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), FTransform::Identity);
	auto* Vessel = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("surface"), Sheet) || !TestNotNull(TEXT("vessel"), Vessel)) { return false; }
	Sheet->Extent = FVector2D(1000., 500.);
	Sheet->GridSpacing = 200.f;
	Sheet->WaveHeight = 0.f;
	Sheet->WeatherInfluence = 0.f;
	Sheet->WaterBody->Depth = 160.f;
	Sheet->WaterBody->bHold = true;
	Sheet->FinishSpawning(FTransform::Identity);

	auto* Hull = NewObject<UBoxComponent>(Vessel);
	Vessel->SetRootComponent(Hull);
	Hull->SetMobility(EComponentMobility::Movable);
	Hull->InitBoxExtent(FVector(161., 59., 22.));
	Hull->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	Hull->SetCollisionResponseToAllChannels(ECR_Ignore);
	Hull->RegisterComponent();
	Hull->SetSimulatePhysics(true);
	Hull->SetMassOverrideInKg(NAME_None, 102.f);
	if (!TestTrue(TEXT("dynamic hull"), Hull->IsSimulatingPhysics())) { return false; }
	auto* Sensor = NewObject<UDreamWaterInteractionComponent>(Vessel);
	Sensor->SetupAttachment(Hull);
	Sensor->bBuoyancy = Sensor->bHullWind = true;
	Sensor->bRipples = false;
	// Isolate the air load even at a large initial slip.
	Sensor->HullSideArea = 0.f;
	Sensor->LinearDrag = Sensor->QuadraticDrag = 0.f;
	Sensor->Pontoons.Reset();
	for (double X : { -108., 108. })
	{
		for (double Y : { -38., 38. })
		{
			auto& Point = Sensor->Pontoons.AddDefaulted_GetRef();
			Point.Offset = FVector(X, Y, 0.);
			Point.Radius = 23.f;
		}
	}
	Sensor->RegisterComponent();
	auto Step = [Sensor]()
	{
		Sensor->TickComponent(1.f / 30.f, LEVELTICK_All, &Sensor->PrimaryComponentTick);
		return Sensor->GetHullWindForce();
	};
	Step();
	TestNearlyEqual(TEXT("four wet probes with ripples disabled"), Sensor->GetImmersion(), .5f, .001f);
	// Relative air of 10 m/s regardless of the project's default climate.
	Hull->SetPhysicsLinearVelocity(Sensor->GetHullWindVelocity() - FVector(0., 1000., 0.));
	TestTrue(TEXT("one broadside air load, reported in N"), Step().Equals(FVector(0., 98., 0.), .02));
	auto* Driver = NewObject<UDreamWindForceComponent>(Vessel);
	Driver->RegisterComponent();
	Driver->SetComponentTickEnabled(true);
	TestTrue(TEXT("a separate wind driver suppresses double loading"), Step().IsZero());
	Driver->ComponentTag = FName(TEXT("CargoOnly"));
	TestTrue(TEXT("only a driver targeting this hull takes precedence"), Step().Equals(FVector(0., 98., 0.), .02));
	Sensor->MaxAcceleration = 1.f;
	TestTrue(TEXT("saturated buoyancy leaves no allowance for wind"), Step().IsZero());
	Sensor->MaxAcceleration = 3000.f;
	Sensor->bHullWind = false;
	TestTrue(TEXT("disabling wind clears telemetry"), Step().IsZero() && Sensor->GetHullWindVelocity().IsZero());
	Sensor->bHullWind = true;
	Step();
	Sensor->ResetInteraction();
	TestTrue(TEXT("no stale force across teleport or reset"), Sensor->GetHullWindForce().IsZero() && Sensor->GetHullWindVelocity().IsZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterHullSideDragTest, "DreamWater.Interaction.HullSideDrag", DreamWater::HullWindTests::Flags)
bool FDreamWaterHullSideDragTest::RunTest(const FString& Parameters)
{
	using DreamWater::Interaction::FHullWind;
	using FSideDrag = FHullWind::FSideDrag;
	auto* Sensor = NewObject<UDreamWaterInteractionComponent>();
	const FVector Across(0., 100., 0.);
	const FVector Zero = FVector::ZeroVector;
	constexpr double Mass = 102.;
	constexpr double Wet = .5 * Mass;
	constexpr double Dt = 1. / 30.;
	auto Beam = [&]() { return FSideDrag(*Sensor, FTransform::Identity, Mass, 1000.); };
	TestTrue(TEXT("legacy hull has no extra water resistance"), Beam().Force(Across, Zero, Wet, Dt).IsZero());
	Sensor->bHullWind = true;
	const FSideDrag Side = Beam();
	const FVector Load = Side.Force(Across, Zero, Wet, Dt);
	TestTrue(TEXT("one metre per second across 0.5 square metres at Cd 1.1 gives 275 N"),
		Load.Equals(FVector(0., 27500., 0.), .01));
	TestTrue(TEXT("four points share the same load"), (4. * Side.Force(Across, Zero, .25 * Wet, Dt)).Equals(Load, .01));
	TestTrue(TEXT("quarter immersion halves the wetted area"), Side.Force(Across, Zero, .5 * Wet, Dt).Equals(.5 * Load, .01));
	TestTrue(TEXT("a reversed half-speed current quarters and reverses the force"),
		Side.Force(-.5 * Across, Zero, Wet, Dt).Equals(-.25 * Load, .01));
	TestTrue(TEXT("pure forward travel and heave are unchanged"), Side.Force(FVector(700., 0., -200.), Zero, Wet, Dt).IsZero());
	TestTrue(TEXT("drifting at the water velocity produces no drag"), Side.Force(Zero, Zero, Wet, Dt).IsZero());
	const FTransform Turned(FRotator(0., 90., 0.), FVector(1.e6, 0., 0.));
	const FSideDrag Rotated(*Sensor, Turned, Mass, 500.);
	TestTrue(TEXT("side axis follows hull yaw and force follows density"),
		Rotated.Force(FVector(100., 340., 80.), Zero, Wet, Dt).Equals(FVector(13750., 0., 0.), .01));
	const FVector Fast = 12. * Across;
	const FVector Drag = Sensor->DragForce(Fast, Wet, 2.5, .35, .6);
	const FVector Total = Drag + Side.Force(Fast, Drag, Wet, .6);
	TestTrue(TEXT("existing and extra water drag cannot reverse slip on a hitch"),
		Total.Y > Drag.Y && Total.Y * .6 <= Wet * Fast.Y + 1.e-6);
	Sensor->HullSideDragCoefficient = 0.f;
	TestTrue(TEXT("zero coefficient restores original damping"), Beam().Force(Across, Zero, Wet, Dt).IsZero());
	Sensor->HullSideDragCoefficient = 1.1f;

	// One-dimensional flat-water balance using the study hull's mass, damping and four wet probes.
	FHullWind Air;
	Air.Add(15. * Across, 0., .1);
	const auto Pressure = Air.Resolve(*Sensor, FTransform::Identity, .2);
	auto Drift = [&](int32 Hz)
	{
		const double Step = 1. / Hz;
		FVector Velocity = Zero;
		for (int32 I = 0; I < 6 * Hz; ++I)
		{
			const FVector Base = Sensor->DragForce(-Velocity, Wet, .7, .065, Step);
			const FVector Keel = Side.Force(-Velocity, Base, Wet, Step);
			const FVector Push = Pressure.Force(*Sensor, Velocity, Mass, Step, 1.e6);
			Velocity += (Base + Keel + Push) * (Step / Mass);
			Velocity *= 1. - .05 * Step;
		}
		return Velocity.Y;
	};
	const double Slow = Drift(15);
	const double FastRate = Drift(120);
	TestTrue(TEXT("15 m/s crosswind settles near 0.8 m/s at both step rates"),
		Slow > 70. && Slow < 100. && FastRate > 70. && FastRate < 100. && FMath::Abs(Slow - FastRate) < 1.);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
