// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyModifier.h"
#include "DreamSkyModule.h"
#include "DreamSkyMomentVolume.h"
#include "DreamSkyMomentTestListener.h"
#include "DreamSkyPlayMoment.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldSettings.h"
#include "DreamWorldSubsystem.h"

#include "Components/DirectionalLightComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSky::MomentTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** A world with a sky at noon on midsummer's day; the clock standing still unless bRun (a day of 24 minutes). */
	struct FMomentWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamSkySubsystem* SkySubsystem = nullptr;
		ADreamSky* Sky = nullptr;
		UDreamSkyMomentTestListener* Listener = nullptr;

		explicit FMomentWorld(bool bRun = false)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!World)
			{
				return;
			}
			Clock = World->GetSubsystem<UDreamWorldSubsystem>();
			SkySubsystem = World->GetSubsystem<UDreamSkySubsystem>();
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Sky = World->SpawnActor<ADreamSky>(Params);
			FDreamWorldClockConfig Config;
			Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
			Config.bAnimate = bRun;
			Config.DayLengthMinutes = 24.0f;
			Clock->ApplyClockConfig(Config, true);
			Clock->Tick(0.016f);
			Listener = NewObject<UDreamSkyMomentTestListener>();
			Listener->AddToRoot();
			SkySubsystem->OnMoment.AddDynamic(Listener, &UDreamSkyMomentTestListener::HandleMoment);
		}
		~FMomentWorld()
		{
			if (Listener)
			{
				Listener->RemoveFromRoot();
			}
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
		bool IsValid() const { return World && Clock && SkySubsystem && Sky && Listener; }
	};

	UDreamSkyModifier* MakeModifier(const TCHAR* Name, float FadeSeconds)
	{
		UDreamSkyModifier* M = NewObject<UDreamSkyModifier>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UDreamSkyModifier::StaticClass(), Name));
		M->FadeInSeconds = FadeSeconds;
		M->FadeOutSeconds = FadeSeconds;
		M->Easing = EEasingFunc::Linear;
		return M;
	}

	FString Step(const UDreamSkyModifier* M, const TCHAR* Word)
	{
		return FString::Printf(TEXT("%s %s"), *M->GetName(), Word);
	}

	double DegreesApart(const FVector& A, const FVector& B)
	{
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A.GetSafeNormal(), B.GetSafeNormal()), -1.0, 1.0)));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyMomentHoldTest, "DreamSky.Moments.Hold", DreamSky::MomentTests::Flags)
bool FDreamSkyMomentHoldTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::MomentTests;
	FMomentWorld W;
	if (!TestTrue(TEXT("test world"), W.IsValid()))
	{
		return false;
	}
	TArray<FString>& Steps = W.Listener->Steps;

	// In over a second, two in full, out over a second, by itself; told of at each step.
	UDreamSkyModifier* Held = MakeModifier(TEXT("Held"), 1.0f);
	Held->HoldSeconds = 2.0f;
	W.SkySubsystem->AddModifier(Held);
	W.Clock->Tick(0.5f);
	TestNearlyEqual(TEXT("half way in"), W.SkySubsystem->GetModifierAlpha(Held), 0.5f, 1e-3f);
	TestEqual(TEXT("nothing told while fading in"), Steps.Num(), 0);
	W.Clock->Tick(0.6f);
	TestTrue(TEXT("told it is in"), Steps.Num() == 1 && Steps[0] == Step(Held, TEXT("In")));
	W.Clock->Tick(1.0f);
	TestNearlyEqual(TEXT("held in full"), W.SkySubsystem->GetModifierAlpha(Held), 1.0f, 1e-4f);
	TestEqual(TEXT("still nothing more"), Steps.Num(), 1);
	W.Clock->Tick(0.5f);
	TestTrue(TEXT("its hold over: told it fades out"), Steps.Num() == 2 && Steps[1] == Step(Held, TEXT("Out")));
	W.Clock->Tick(0.5f);
	TestNearlyEqual(TEXT("half way out"), W.SkySubsystem->GetModifierAlpha(Held), 0.5f, 1e-3f);
	W.Clock->Tick(0.6f);
	TestTrue(TEXT("told it ended"), Steps.Num() == 3 && Steps[2] == Step(Held, TEXT("End")));
	TestEqual(TEXT("out of the stack"), W.SkySubsystem->GetModifiers().Num(), 0);

	// No hold (the default): in until removed, told of its end all the same.
	Steps.Reset();
	UDreamSkyModifier* Kept = MakeModifier(TEXT("Kept"), 0.0f);
	W.SkySubsystem->AddModifier(Kept);
	for (int32 Index = 0; Index < 10; ++Index)
	{
		W.Clock->Tick(1.0f);
	}
	TestNearlyEqual(TEXT("still in after ten seconds"), W.SkySubsystem->GetModifierAlpha(Kept), 1.0f, 1e-4f);
	TestTrue(TEXT("told only that it is in"), Steps.Num() == 1 && Steps[0] == Step(Kept, TEXT("In")));
	W.SkySubsystem->RemoveModifier(Kept, 0.0f);
	W.Clock->Tick(0.016f);
	TestTrue(TEXT("removed: told out and ended"), Steps.Num() == 3 && Steps[1] == Step(Kept, TEXT("Out")) && Steps[2] == Step(Kept, TEXT("End")));

	// PlayMoment: a hold of its own over the modifier's.
	Steps.Reset();
	W.SkySubsystem->PlayMoment(Kept, 0.5f, 0.0f);
	W.Clock->Tick(0.1f);
	TestEqual(TEXT("played: in"), Steps.Num(), 1);
	W.Clock->Tick(0.5f);
	TestTrue(TEXT("its own hold over: out and ended at once (no fade out)"), Steps.Num() == 3 && Steps[2] == Step(Kept, TEXT("End")));

	// A snapshot keeps how long it has been held: restored, it ends when it would have.
	Steps.Reset();
	W.SkySubsystem->PlayMoment(Kept, 2.0f, 0.0f);
	W.Clock->Tick(1.0f);
	const FDreamWorldSnapshot Snapshot = W.Clock->CaptureSnapshot();
	W.SkySubsystem->ClearModifiers(0.0f);
	W.Clock->Tick(0.016f);
	Steps.Reset();
	W.Clock->ApplySnapshot(Snapshot);
	W.Clock->Tick(0.5f);
	TestEqual(TEXT("restored: held on, not told in again"), Steps.Num(), 0);
	TestNearlyEqual(TEXT("restored in full"), W.SkySubsystem->GetModifierAlpha(Kept), 1.0f, 1e-4f);
	W.Clock->Tick(0.6f);
	TestTrue(TEXT("restored: ends at its hold's end"), Steps.Num() == 2 && Steps[1] == Step(Kept, TEXT("End")));

	// Added again while fading out: a run of its own (told in again, no end).
	Steps.Reset();
	UDreamSkyModifier* Again = MakeModifier(TEXT("Again"), 1.0f);
	W.SkySubsystem->AddModifier(Again);
	W.Clock->Tick(1.1f);
	W.SkySubsystem->RemoveModifier(Again);
	W.Clock->Tick(0.5f);
	W.SkySubsystem->AddModifier(Again);
	W.Clock->Tick(0.6f);
	TestTrue(TEXT("in, out, in again; not ended"), Steps.Num() == 3 && Steps[2] == Step(Again, TEXT("In")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyMomentNodeTest, "DreamSky.Moments.PlayNode", DreamSky::MomentTests::Flags)
bool FDreamSkyMomentNodeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::MomentTests;
	FMomentWorld W;
	if (!TestTrue(TEXT("test world"), W.IsValid()))
	{
		return false;
	}
	TArray<FString>& Steps = W.Listener->Steps;
	UDreamSkyModifier* M = MakeModifier(TEXT("Node"), 0.5f);
	UDreamSkyPlayMoment* Node = UDreamSkyPlayMoment::PlayMoment(W.World, M, 1.0f);
	Node->FadedIn.AddDynamic(W.Listener, &UDreamSkyMomentTestListener::HandleNodeIn);
	Node->FadingOut.AddDynamic(W.Listener, &UDreamSkyMomentTestListener::HandleNodeOut);
	Node->Ended.AddDynamic(W.Listener, &UDreamSkyMomentTestListener::HandleNodeEnd);
	Node->Activate();
	W.Clock->Tick(0.6f);
	W.Clock->Tick(1.1f);
	W.Clock->Tick(0.6f);
	const TArray<FString> Expected = {
		Step(M, TEXT("In")), Step(M, TEXT("node In")),
		Step(M, TEXT("Out")), Step(M, TEXT("node Out")),
		Step(M, TEXT("End")), Step(M, TEXT("node End")) };
	TestEqual(TEXT("the node's pins after the sky's own steps, each once"), FString::Join(Steps, TEXT(", ")), FString::Join(Expected, TEXT(", ")));

	// Nothing to play: ended at once.
	Steps.Reset();
	UDreamSkyPlayMoment* Empty = UDreamSkyPlayMoment::PlayMoment(W.World, nullptr);
	Empty->Ended.AddDynamic(W.Listener, &UDreamSkyMomentTestListener::HandleNodeEnd);
	Empty->Activate();
	TestTrue(TEXT("no modifier: ended at once"), Steps.Num() == 1 && Steps[0].EndsWith(TEXT("node End")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyMomentSunPlaceTest, "DreamSky.Moments.SunPlace", DreamSky::MomentTests::Flags)
bool FDreamSkyMomentSunPlaceTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::MomentTests;
	FMomentWorld W;
	if (!TestTrue(TEXT("test world"), W.IsValid()))
	{
		return false;
	}
	const FDreamCelestialState ByClock = W.Clock->GetCelestial();

	// A modifier holding nothing in place: the sun where the clock has it, to the bit.
	UDreamSkyModifier* Plain = MakeModifier(TEXT("Plain"), 0.0f);
	Plain->Settings.bOverride_SunIntensity = true;
	W.SkySubsystem->AddModifier(Plain);
	W.Clock->Tick(0.016f);
	TestFalse(TEXT("no sun place: no pin"), W.Clock->GetSunPin().IsSet());
	TestTrue(TEXT("no sun place: the sun where the clock has it, to the bit"), W.Clock->GetCelestial().SunDirection == ByClock.SunDirection);
	W.SkySubsystem->ClearModifiers(0.0f);
	W.Clock->Tick(0.016f);

	// Faded in over a second: the sun slides along the great circle, its alpha of the way.
	UDreamSkyModifier* East = MakeModifier(TEXT("East"), 1.0f);
	East->Settings.bOverride_SunPlace = true;
	East->Settings.SunPlace.Azimuth = 90.0f;
	East->Settings.SunPlace.Elevation = 10.0f;
	const FVector There = FRotator(10.0f, 90.0f + W.Clock->GetCelestialSettings().NorthYaw, 0.0f).Vector();
	const double Apart = DegreesApart(ByClock.SunDirection, There);
	W.SkySubsystem->AddModifier(East);
	W.Clock->Tick(0.5f);
	// (The sun is read before the stack moves on: a tick of no time reads it at the alpha reached.)
	W.Clock->Tick(0.0f);
	TestNearlyEqual(TEXT("half way in"), W.SkySubsystem->GetModifierAlpha(East), 0.5f, 1e-3f);
	TestNearlyEqual(FString::Printf(TEXT("half way along (%.1f of %.1f degrees left)"), DegreesApart(W.Clock->GetCelestial().SunDirection, There), Apart),
		DegreesApart(W.Clock->GetCelestial().SunDirection, There), Apart * 0.5, 0.2);
	W.Clock->Tick(0.6f);
	W.Clock->Tick(0.0f);
	const FDreamCelestialState& Pinned = W.Clock->GetCelestial();
	TestNearlyEqual(TEXT("in full: its azimuth"), Pinned.SunAzimuth, 90.0f, 0.05f);
	TestNearlyEqual(TEXT("in full: its elevation"), Pinned.SunElevation, 10.0f, 0.05f);
	TestTrue(TEXT("the sky's sun light goes with it"), DegreesApart(W.SkySubsystem->GetLighting().SunLightDirection, Pinned.SunDirection) < 0.05);
	TestTrue(TEXT("the main light shines from it"), DegreesApart(-W.Sky->SunLight->GetForwardVector(), Pinned.SunDirection) < 0.5);

	// The higher priority over the lower: in full, where the higher puts it.
	UDreamSkyModifier* West = MakeModifier(TEXT("West"), 0.0f);
	West->Settings.bOverride_SunPlace = true;
	West->Settings.SunPlace.Azimuth = 270.0f;
	West->Settings.SunPlace.Elevation = 30.0f;
	West->Priority = 3;
	W.SkySubsystem->AddModifier(West);
	W.Clock->Tick(0.016f);
	W.Clock->Tick(0.0f);
	TestNearlyEqual(TEXT("the higher priority's place"), W.Clock->GetCelestial().SunAzimuth, 270.0f, 0.05f);
	W.SkySubsystem->RemoveModifier(West, 0.0f);
	W.Clock->Tick(0.016f);
	W.Clock->Tick(0.0f);
	TestNearlyEqual(TEXT("it gone: the lower's again"), W.Clock->GetCelestial().SunAzimuth, 90.0f, 0.05f);

	// Against the view: turning with it.
	UDreamSkyModifier* Ahead = MakeModifier(TEXT("Ahead"), 0.0f);
	Ahead->Settings.bOverride_SunPlace = true;
	Ahead->Settings.SunPlace.Frame = EDreamSkySunFrame::FromView;
	Ahead->Settings.SunPlace.Azimuth = 0.0f;
	Ahead->Settings.SunPlace.Elevation = 15.0f;
	Ahead->Priority = 5;
	W.SkySubsystem->AddModifier(Ahead);
	W.Clock->ReportView(FVector::ZeroVector, FRotator(0.0f, W.Clock->GetCelestialSettings().NorthYaw + 30.0f, 0.0f), true);
	W.Clock->Tick(0.016f);
	W.Clock->Tick(0.0f);
	TestNearlyEqual(TEXT("ahead of the view (30 degrees from north)"), W.Clock->GetCelestial().SunAzimuth, 30.0f, 0.05f);
	W.Clock->ReportView(FVector::ZeroVector, FRotator(0.0f, W.Clock->GetCelestialSettings().NorthYaw + 100.0f, 0.0f), true);
	W.Clock->Tick(0.0f);
	TestNearlyEqual(TEXT("turning with it (100)"), W.Clock->GetCelestial().SunAzimuth, 100.0f, 0.05f);

	// All gone: back where the clock has it, to the bit.
	W.SkySubsystem->ClearModifiers(0.0f);
	W.Clock->Tick(0.016f);
	W.Clock->Tick(0.0f);
	TestFalse(TEXT("cleared: no pin"), W.Clock->GetSunPin().IsSet());
	TestTrue(TEXT("cleared: the sun where the clock has it, to the bit"), W.Clock->GetCelestial().SunDirection == ByClock.SunDirection);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyMomentPauseTest, "DreamSky.Moments.SunPlacePausesClock", DreamSky::MomentTests::Flags)
bool FDreamSkyMomentPauseTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::MomentTests;
	FMomentWorld W(true);
	if (!TestTrue(TEXT("test world"), W.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("the clock runs"), W.Clock->IsClockRunning());

	// By default the clock runs on under a held sun.
	UDreamSkyModifier* Runs = MakeModifier(TEXT("Runs"), 0.0f);
	Runs->Settings.bOverride_SunPlace = true;
	W.SkySubsystem->AddModifier(Runs);
	float Hours = W.Clock->GetTimeOfDay();
	W.Clock->Tick(1.0f);
	TestTrue(TEXT("held sun, clock not paused: time runs on"), W.Clock->GetTimeOfDay() > Hours);
	TestFalse(TEXT("not paused by it"), W.Clock->IsPaused());
	W.SkySubsystem->ClearModifiers(0.0f);
	W.Clock->Tick(0.016f);

	// bPauseClock: the clock stands still while it is in the stack, fading out included.
	UDreamSkyModifier* Stops = MakeModifier(TEXT("Stops"), 1.0f);
	Stops->Settings.bOverride_SunPlace = true;
	Stops->bPauseClock = true;
	W.SkySubsystem->AddModifier(Stops);
	W.Clock->Tick(0.016f);
	Hours = W.Clock->GetTimeOfDay();
	TestTrue(TEXT("paused by it"), W.Clock->IsPausedBy(FName(TEXT("DreamSky.SunPlace"))));
	W.Clock->Tick(1.0f);
	W.Clock->Tick(1.0f);
	TestEqual(TEXT("time stands still"), W.Clock->GetTimeOfDay(), Hours);
	TestNearlyEqual(TEXT("and the fade went on (real seconds)"), W.SkySubsystem->GetModifierAlpha(Stops), 1.0f, 1e-4f);
	W.SkySubsystem->RemoveModifier(Stops);
	W.Clock->Tick(0.5f);
	TestTrue(TEXT("fading out: still paused"), W.Clock->IsPausedBy(FName(TEXT("DreamSky.SunPlace"))));
	W.Clock->Tick(0.6f);
	W.Clock->Tick(0.016f);
	TestFalse(TEXT("gone: the clock runs again"), W.Clock->IsPaused());
	Hours = W.Clock->GetTimeOfDay();
	W.Clock->Tick(1.0f);
	TestTrue(TEXT("and time moves"), W.Clock->GetTimeOfDay() > Hours);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyMomentStackViewTest, "DreamSky.Moments.StackView", DreamSky::MomentTests::Flags)
bool FDreamSkyMomentStackViewTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::MomentTests;
	FMomentWorld W;
	if (!TestTrue(TEXT("test world"), W.IsValid()))
	{
		return false;
	}
	UDreamSkyModifier* Played = MakeModifier(TEXT("Played"), 1.0f);
	Played->Priority = 2;
	UDreamSkyModifier* Set = MakeModifier(TEXT("Set"), 0.0f);
	UDreamSkyModifier* Weather = MakeModifier(TEXT("Weather"), 0.0f);
	Weather->Priority = 1;
	W.SkySubsystem->PlayMoment(Played, 3.0f);
	W.SkySubsystem->SetModifierAlpha(Set, 0.5f);
	W.Clock->Tick(0.5f);
	// (Held for this update by the weather: read before the next drops it.)
	W.SkySubsystem->SetDrivenModifier(Weather, 0.7f, EDreamSkyModifierSource::Weather);
	TArray<FDreamSkyModifierView> Stack = W.SkySubsystem->GetModifierStack();
	if (TestEqual(TEXT("three in the stack"), Stack.Num(), 3))
	{
		TestTrue(TEXT("in the order they go on"), Stack[0].Modifier == Set && Stack[1].Modifier == Weather && Stack[2].Modifier == Played);
		TestTrue(TEXT("set by hand: a script's, driven, at its alpha"), Stack[0].Source == EDreamSkyModifierSource::Script
			&& Stack[0].Fade == EDreamSkyModifierFade::Driven && FMath::IsNearlyEqual(Stack[0].Alpha, 0.5f, 1e-4f));
		TestTrue(TEXT("the weather's: driven, its priority, at its weight"), Stack[1].Source == EDreamSkyModifierSource::Weather
			&& Stack[1].Fade == EDreamSkyModifierFade::Driven && Stack[1].Priority == 1 && FMath::IsNearlyEqual(Stack[1].Alpha, 0.7f, 1e-4f));
		TestTrue(TEXT("played: fading in, half way, its hold"), Stack[2].Fade == EDreamSkyModifierFade::FadingIn
			&& FMath::IsNearlyEqual(Stack[2].Alpha, 0.5f, 1e-3f) && Stack[2].HoldFor == 3.0f && Stack[2].Held == 0.0f);
	}
	W.Clock->Tick(0.6f);
	Stack = W.SkySubsystem->GetModifierStack();
	const FDreamSkyModifierView* View = Stack.FindByPredicate([Played](const FDreamSkyModifierView& V) { return V.Modifier == Played; });
	if (TestNotNull(TEXT("played, still in"), View))
	{
		TestTrue(TEXT("in, held a while"), View->Fade == EDreamSkyModifierFade::In && View->Held > 0.0f && View->Held < View->HoldFor);
	}
	TestTrue(TEXT("the weather's gone, not held again"), !Stack.ContainsByPredicate([Weather](const FDreamSkyModifierView& V) { return V.Modifier == Weather; }));
	W.SkySubsystem->RemoveModifier(Played);
	Stack = W.SkySubsystem->GetModifierStack();
	View = Stack.FindByPredicate([Played](const FDreamSkyModifierView& V) { return V.Modifier == Played; });
	TestTrue(TEXT("removed: fading out"), View && View->Fade == EDreamSkyModifierFade::FadingOut);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyMomentVolumeTest, "DreamSky.Moments.Volume", DreamSky::MomentTests::Flags)
bool FDreamSkyMomentVolumeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::MomentTests;
	FMomentWorld W;
	if (!TestTrue(TEXT("test world"), W.IsValid()))
	{
		return false;
	}
	auto Find = [&W](const UDreamSkyModifier* M) -> TOptional<FDreamSkyModifierView>
	{
		for (const FDreamSkyModifierView& View : W.SkySubsystem->GetModifierStack())
		{
			if (View.Modifier == M)
			{
				return View;
			}
		}
		return {};
	};
	auto ViewAt = [&W](double X)
	{
		W.Clock->ReportView(FVector(X, 0.0, 0.0), FRotator::ZeroRotator, true);
		W.Clock->Tick(0.016f);
	};
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Following: in full inside, half way out 250 cm into its 500 cm blend, gone beyond.
	UDreamSkyModifier* Here = MakeModifier(TEXT("Here"), 0.0f);
	ADreamSkyMomentVolume* Box = W.World->SpawnActor<ADreamSkyMomentVolume>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	Box->Modifier = Here;
	Box->Extent = FVector(1000.0);
	Box->BlendDistance = 500.0f;
	ViewAt(0.0);
	TOptional<FDreamSkyModifierView> View = Find(Here);
	TestTrue(TEXT("inside: in full, held by the region"), View.IsSet() && View->Source == EDreamSkyModifierSource::Region && FMath::IsNearlyEqual(View->Alpha, 1.0f, 1e-4f));
	ViewAt(1250.0);
	View = Find(Here);
	TestTrue(FString::Printf(TEXT("250 cm out: half way (%.3f)"), View.IsSet() ? View->Alpha : -1.0f), View.IsSet() && FMath::IsNearlyEqual(View->Alpha, 0.5f, 1e-3f));
	ViewAt(2000.0);
	TestFalse(TEXT("beyond the blend: gone"), Find(Here).IsSet());
	ADreamSkyMomentVolume* Ball = W.World->SpawnActor<ADreamSkyMomentVolume>(FVector(0, 5000, 0), FRotator::ZeroRotator, Spawn);
	Ball->Shape = EDreamSkyMomentShape::Sphere;
	TestNearlyEqual(TEXT("a sphere: its radius"), Ball->DistanceOutside(FVector(0, 5000, 1500)), 500.0f, 1e-2f);

	// Once: not again after the view first leaves.
	Box->bOnce = true;
	ViewAt(0.0);
	ViewAt(3000.0);
	ViewAt(0.0);
	TestFalse(TEXT("once: not again"), Find(Here).IsSet());
	Box->Modifier = nullptr;
	W.Clock->Tick(0.016f);

	// Played on entering: it runs on as the view leaves; played again on coming back (not once).
	UDreamSkyModifier* Enter = MakeModifier(TEXT("Enter"), 0.5f);
	Enter->HoldSeconds = 0.2f;
	ADreamSkyMomentVolume* Door = W.World->SpawnActor<ADreamSkyMomentVolume>(FVector(10000, 0, 0), FRotator::ZeroRotator, Spawn);
	Door->Modifier = Enter;
	Door->Trigger = EDreamSkyMomentTrigger::PlayOnEnter;
	Door->Shape = EDreamSkyMomentShape::Sphere;
	Door->Radius = 300.0f;
	ViewAt(9000.0);
	TestFalse(TEXT("outside: not played"), Find(Enter).IsSet());
	ViewAt(10000.0);
	View = Find(Enter);
	TestTrue(TEXT("entered: played, a script's"), View.IsSet() && View->Source == EDreamSkyModifierSource::Script && View->Fade == EDreamSkyModifierFade::FadingIn);
	ViewAt(9000.0);
	TestTrue(TEXT("left: it runs on"), Find(Enter).IsSet());
	for (int32 Index = 0; Index < 100 && Find(Enter).IsSet(); ++Index)
	{
		W.Clock->Tick(0.05f);
	}
	TestFalse(TEXT("its run over"), Find(Enter).IsSet());
	ViewAt(10000.0);
	TestTrue(TEXT("back in: played again"), Find(Enter).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyMomentLookDissolveTest, "DreamSky.Moments.LookDissolve", DreamSky::MomentTests::Flags)
bool FDreamSkyMomentLookDissolveTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::MomentTests;
	using namespace DreamSky::Names;
	FMomentWorld W;
	if (!TestTrue(TEXT("test world"), W.IsValid()))
	{
		return false;
	}
	auto Parameter = [&W](FName Name)
	{
		FLinearColor Value = FLinearColor(-1.0f, -1.0f, -1.0f, -1.0f);
		const UMaterialParameterCollection* Collection = Cast<UMaterialParameterCollection>(UDreamWorldSettings::Get()->ParameterCollection.TryLoad());
		if (const UMaterialParameterCollectionInstance* Instance = Collection ? W.World->GetParameterCollectionInstance(Collection) : nullptr)
		{
			Instance->GetVectorParameterValue(Name, Value);
		}
		return Value;
	};
	auto Tick = [&W](float Seconds) { W.Clock->Tick(Seconds); };
	// (Short frames until the clouds' look changes: the frame it changes in, the dissolve starts from none of the way.)
	auto UntilClouds = [&](EDreamSkyLayerLook Look)
	{
		for (int32 Index = 0; Index < 4 && W.SkySubsystem->GetLayerLook(EDreamSkyLayer::Clouds) != Look; ++Index)
		{
			Tick(0.016f);
		}
		return W.SkySubsystem->GetLayerLook(EDreamSkyLayer::Clouds) == Look;
	};
	W.Sky->CloudLook = EDreamSkyCloudLook::Toon;
	Tick(0.016f);
	TestEqual(TEXT("nothing dissolving: all the pixels in the looks"), W.SkySubsystem->GetLayerLookMix(), 1.0f);
	TestTrue(TEXT("nothing dissolving: the same looks to draw from"), Parameter(MPC_LayerLooksFrom) == Parameter(MPC_LayerLooks));
	TestEqual(TEXT("nothing dissolving: the dome's dissolve share 1"), Parameter(MPC_LayerLooksDissolve).R, 1.0f);

	// Loading an older modifier that only set the optics must not start a dissolve, on the way in or out.
	UDreamSkyModifier* Legacy = MakeModifier(TEXT("OldOptics"), 0.0f);
	Legacy->LookDissolveSeconds = 2.0f;
	FDreamSkyLayerLookOverride& OldLook = Legacy->Settings.Looks.AddDefaulted_GetRef();
	OldLook.Layer = EDreamSkyLayer::Optics;
	OldLook.Look = EDreamSkyLayerLook::FollowSky;
	W.SkySubsystem->AddModifier(Legacy);
	Tick(0.016f);
	Tick(0.016f);
	TestEqual(TEXT("the old optics override starts no dissolve"), W.SkySubsystem->GetLayerLookMix(), 1.0f);
	TestTrue(TEXT("no moment owns the optics"), W.SkySubsystem->GetLayerLookMoment(EDreamSkyLayer::Optics).IsNone());
	TestEqual(TEXT("the asset keeps its value"), OldLook.Look, EDreamSkyLayerLook::FollowSky);
	W.SkySubsystem->RemoveModifier(Legacy);
	Tick(0.016f);
	Tick(0.016f);
	TestEqual(TEXT("removing the override starts no dissolve"), W.SkySubsystem->GetLayerLookMix(), 1.0f);

	// Paint the clouds over two seconds. The same modifier's old optics override is ignored.
	UDreamSkyModifier* Painted = MakeModifier(TEXT("Painted"), 0.0f);
	Painted->LookDissolveSeconds = 2.0f;
	FDreamSkyLayerLookOverride& Clouds = Painted->Settings.Looks.AddDefaulted_GetRef();
	Clouds.Layer = EDreamSkyLayer::Clouds;
	Clouds.Look = EDreamSkyLayerLook::Painted;
	FDreamSkyLayerLookOverride& Optics = Painted->Settings.Looks.AddDefaulted_GetRef();
	Optics.Layer = EDreamSkyLayer::Optics;
	Optics.Look = EDreamSkyLayerLook::Toon;
	W.SkySubsystem->AddModifier(Painted);
	TestTrue(TEXT("in: the clouds' new look"), UntilClouds(EDreamSkyLayerLook::Painted));
	TestEqual(TEXT("in: none of the way yet"), W.SkySubsystem->GetLayerLookMix(), 0.0f);
	Tick(0.5f);
	TestEqual(TEXT("dissolving from the style's"), W.SkySubsystem->GetLayerLookFrom(EDreamSkyLayer::Clouds), EDreamSkyLayerLook::AsStyle);
	TestNearlyEqual(TEXT("a quarter of the way after half a second of two"), W.SkySubsystem->GetLayerLookMix(), 0.25f, 1.0e-4f);
	float Mix = 0.0f;
	TestEqual(TEXT("the clouds dissolve from the sky's look"), W.Sky->GetCloudLookFrom(Mix), EDreamSkyCloudLook::Toon);
	TestNearlyEqual(TEXT("and as far"), Mix, 0.25f, 1.0e-4f);
	TestEqual(TEXT("drawn in their new"), W.Sky->GetEffectiveCloudLook(), EDreamSkyCloudLook::Painted);
	TestNearlyEqual(TEXT("the dome's share"), Parameter(MPC_LayerLooksDissolve).R, 0.25f, 1.0e-4f);
	TestEqual(TEXT("the optics stay realistic in the new look"), Parameter(MPC_LayerLooks).B, 0.0f);
	TestEqual(TEXT("and in the previous look"), Parameter(MPC_LayerLooksFrom).B, 0.0f);
	TestTrue(TEXT("the moment only sets the clouds"), W.SkySubsystem->GetLayerLookMoment(EDreamSkyLayer::Optics).IsNone()
		&& W.SkySubsystem->GetLayerLookMoment(EDreamSkyLayer::Clouds) == Painted->GetFName());
	Tick(1.0f);
	TestNearlyEqual(TEXT("three quarters"), W.SkySubsystem->GetLayerLookMix(), 0.75f, 1.0e-4f);
	Tick(1.0f);
	TestEqual(TEXT("done"), W.SkySubsystem->GetLayerLookMix(), 1.0f);
	TestEqual(TEXT("done: nothing to draw from"), W.SkySubsystem->GetLayerLookFrom(EDreamSkyLayer::Clouds), EDreamSkyLayerLook::Painted);
	TestEqual(TEXT("done: the clouds' too"), W.Sky->GetCloudLookFrom(Mix), EDreamSkyCloudLook::Painted);
	TestEqual(TEXT("done: their share 1"), Mix, 1.0f);

	// Out again: back the same.
	W.SkySubsystem->RemoveModifier(Painted);
	TestTrue(TEXT("out: the style's look"), UntilClouds(EDreamSkyLayerLook::AsStyle));
	Tick(0.5f);
	TestEqual(TEXT("out: dissolving from the modifier's"), W.SkySubsystem->GetLayerLookFrom(EDreamSkyLayer::Clouds), EDreamSkyLayerLook::Painted);
	TestNearlyEqual(TEXT("out: back the same"), W.SkySubsystem->GetLayerLookMix(), 0.25f, 1.0e-4f);
	Tick(2.0f);
	TestEqual(TEXT("out: done"), W.SkySubsystem->GetLayerLookMix(), 1.0f);

	// No dissolve time: at once, as ever.
	Painted->LookDissolveSeconds = 0.0f;
	W.SkySubsystem->AddModifier(Painted);
	TestTrue(TEXT("at once: the new look"), UntilClouds(EDreamSkyLayerLook::Painted));
	TestEqual(TEXT("at once: nothing dissolving"), W.SkySubsystem->GetLayerLookMix(), 1.0f);
	TestEqual(TEXT("at once: nothing to draw from"), W.SkySubsystem->GetLayerLookFrom(EDreamSkyLayer::Clouds), EDreamSkyLayerLook::Painted);
	return true;
}

#endif
