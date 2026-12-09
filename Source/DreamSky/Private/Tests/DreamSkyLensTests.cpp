// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyLensFlare.h"
#include "DreamSkyLensShim.h"
#include "DreamSkyLensGlare.h"
#include "DreamSkyLensFog.h"
#include "DreamSkyLensSplash.h"
#include "DreamSkyLensSplashPass.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSky::LensTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** A world with a sky at noon on midsummer's day in Tokyo (the sun high in the south), its clock stopped. */
	struct FLensWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamSkySubsystem* SkySubsystem = nullptr;
		ADreamSky* Sky = nullptr;

		FLensWorld(const FDateTime& Date = FDateTime(2026, 6, 21, 12, 0, 0))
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
			Config.StartTime = Date;
			Config.bAnimate = false;
			Config.Celestial.Mode = EDreamCelestialMode::Realistic;
			Config.Celestial.Latitude = 35.68;
			Config.Celestial.Longitude = 139.69;
			Config.Celestial.UtcOffsetHours = 9.0f;
			Clock->ApplyClockConfig(Config, true);
			Clock->Tick(0.016f);
		}
		~FLensWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
		bool IsValid() const { return World && Clock && SkySubsystem && Sky; }
	};

	/** Sets a console variable for the test's length. */
	struct FScopedConsole
	{
		IConsoleVariable* Variable = nullptr;
		FString Was;
		FScopedConsole(const TCHAR* Name, float Value)
		{
			Variable = IConsoleManager::Get().FindConsoleVariable(Name);
			if (Variable)
			{
				Was = Variable->GetString();
				Variable->Set(Value, ECVF_SetByCode);
			}
		}
		~FScopedConsole()
		{
			if (Variable)
			{
				Variable->Set(*Was, ECVF_SetByCode);
			}
		}
	};

	/** A 90 degree (horizontal) lens on a 16:9 view, looking along +X with the sun Yaw degrees to its right, Pitch up. */
	DreamSky::LensFlare::FLeakGeometry Look(float Yaw, float Pitch, float FieldDeg = 35.0f, float HandoverDeg = 2.0f)
	{
		const float Aspect = 16.0f / 9.0f;
		const float ProjX = 1.0f;
		const float ProjY = Aspect;
		const FVector3f Sun = FVector3f(FRotator3f(Pitch, Yaw, 0.0f).Vector());
		return DreamSky::LensFlare::EvaluateLeak(Sun, FVector3f(1, 0, 0), FVector3f(0, 1, 0), FVector3f(0, 0, 1), ProjX, ProjY, Aspect,
			FMath::DegreesToRadians(0.27f), FMath::DegreesToRadians(FieldDeg), FMath::DegreesToRadians(HandoverDeg), FMath::DegreesToRadians(45.0f), 0.3f);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensLeakDefaultsTest, "DreamSky.LensLeak.Defaults", DreamSky::LensTests::Flags)
bool FDreamSkyLensLeakDefaultsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	FLensWorld W;
	if (!TestTrue(TEXT("noon world"), W.IsValid()))
	{
		return false;
	}
	const UDreamSkyStyle* Style = W.Sky->GetEffectiveStyle();
	TestTrue(TEXT("the leak is a lens effect: off unless the project turns it on"), !Style->LensLeak.bEnabled);
	TestTrue(TEXT("and so is the dirt"), !Style->LensDirt.bEnabled);
	TestEqual(TEXT("turned on, the leak is drawn at twice the flare's scale"), Style->LensLeak.Intensity, 2.0f);
	TestEqual(TEXT("the dirt at its own"), Style->LensDirt.Intensity, 1.0f);
	TestEqual(TEXT("nothing traced while neither is drawn"), W.SkySubsystem->GetLensSunReach(), 1.0f);
	DreamSky::LensFlare::FSettings Settings;
	DreamSky::LensFlare::MakeSettings(Settings, *Style, *W.SkySubsystem, *W.Clock);
	TestEqual(TEXT("no leak drawn"), Settings.Leak.X, 0.0f);
	TestEqual(TEXT("no dirt drawn"), Settings.Dirt.X, 0.0f);
	TestEqual(TEXT("with the flare's preset None nothing is drawn at all"), Settings.bEnabled, Style->LensFlare.Preset != EDreamSkyLensFlarePreset::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensLeakHandoverTest, "DreamSky.LensLeak.Handover", DreamSky::LensTests::Flags)
bool FDreamSkyLensLeakHandoverTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	using DreamSky::LensFlare::FLeakGeometry;

	const FLeakGeometry Ahead = Look(0.0f, 0.0f);
	TestTrue(FString::Printf(TEXT("straight ahead the sun is well inside (%.3f rad)"), Ahead.Outside), Ahead.Outside < -0.5f);
	TestEqual(TEXT("and the flare has it all"), Ahead.Handover, 0.0f);
	TestEqual(TEXT("no ghosts of the leak"), Ahead.Ghosts, 0.0f);
	TestEqual(TEXT("no veil"), Ahead.Veil, 0.0f);
	TestEqual(TEXT("no arc"), Ahead.Arc, 0.0f);
	TestNearlyEqual(TEXT("the dirt at its share for the sun ahead"), Ahead.Dirt, 0.3f, 1e-3f);

	// The view's edge at 45 degrees to the right: the sun swept across it in steps of 0.02 degrees.
	const FLeakGeometry AtEdge = Look(45.0f, 0.0f);
	TestNearlyEqual(TEXT("at 45 degrees right the sun stands on the edge"), AtEdge.Outside, 0.0f, 1e-3f);
	TestNearlyEqual(TEXT("there the edge is the view's right middle"), AtEdge.Edge.X, 16.0f / 9.0f, 1e-3f);
	float MaxStep = 0.0f;
	float MaxShareStep = 0.0f;
	float MaxDirtStep = 0.0f;
	FLeakGeometry Last = Look(40.0f, 0.0f);
	bool bGhostsInView = true;
	for (float Yaw = 40.02f; Yaw <= 60.0f; Yaw += 0.02f)
	{
		const FLeakGeometry Now = Look(Yaw, 0.0f);
		MaxStep = FMath::Max(MaxStep, FMath::Abs(Now.Handover - Last.Handover));
		// What draws the ghosts: the flare's share (1 - handover) and the leak's (its ghosts' weight).
		const float Share = (1.0f - Now.Handover) + Now.Ghosts;
		const float LastShare = (1.0f - Last.Handover) + Last.Ghosts;
		MaxShareStep = FMath::Max(MaxShareStep, FMath::Abs(Share - LastShare));
		MaxDirtStep = FMath::Max(MaxDirtStep, FMath::Abs(Now.Dirt - Last.Dirt));
		bGhostsInView &= FMath::Abs(Now.GhostSun.X) <= 16.0f / 9.0f + 1e-3f && FMath::Abs(Now.GhostSun.Y) <= 1.0f + 1e-3f;
		Last = Now;
	}
	TestTrue(FString::Printf(TEXT("the flare hands over to the leak without a jump (largest step %.4f)"), MaxStep), MaxStep < 0.02f);
	TestTrue(FString::Printf(TEXT("the ghosts' brightness, flare's and leak's together, without a jump (%.4f)"), MaxShareStep), MaxShareStep < 0.02f);
	TestTrue(FString::Printf(TEXT("nor the dirt's light (%.4f)"), MaxDirtStep), MaxDirtStep < 0.02f);
	TestTrue(TEXT("the ghosts are held in view while the sun is out of it"), bGhostsInView);
	const FLeakGeometry Before = Look(42.0f, 0.0f);
	TestTrue(FString::Printf(TEXT("3 degrees inside the edge the flare still has it (%.3f)"), Before.Handover), Before.Handover == 0.0f);
	const FLeakGeometry Over = Look(44.7f, 0.0f);
	TestTrue(FString::Printf(TEXT("with the disk about to touch the edge the leak has it (%.3f)"), Over.Handover), Over.Handover > 0.99f);
	TestTrue(TEXT("in view the ghosts start from the sun itself"), Before.GhostSun.Equals(Before.Sun, 1e-4f));
	const FLeakGeometry Out = Look(55.0f, 0.0f);
	TestTrue(TEXT("out of view, the ghosts are held on the edge"), FMath::IsNearlyEqual(Out.GhostSun.X, 16.0f / 9.0f, 1e-3f) && Out.Sun.X > Out.GhostSun.X);
	TestTrue(FString::Printf(TEXT("10 degrees out: veil (%.3f), ghosts (%.3f) and arc (%.3f)"), Out.Veil, Out.Ghosts, Out.Arc), Out.Veil > 0.5f && Out.Ghosts > 0.5f && Out.Arc > 0.5f);
	TestTrue(TEXT("toward the sun, on its side"), Out.Direction.X > 0.99f);
	const FLeakGeometry Hooded = Look(45.0f + 36.0f, 0.0f);
	TestTrue(TEXT("past the field the hood cuts it off"), Hooded.Veil == 0.0f && Hooded.Ghosts == 0.0f && Hooded.Arc == 0.0f);

	// Every way round: the ghosts stay in view, behind the view and above it too, and nothing is left behind the camera.
	bool bAllInView = true;
	for (float Yaw = -180.0f; Yaw < 180.0f; Yaw += 7.5f)
	{
		for (float Pitch = -80.0f; Pitch <= 80.0f; Pitch += 10.0f)
		{
			const FLeakGeometry G = Look(Yaw, Pitch);
			bAllInView &= FMath::Abs(G.GhostSun.X) <= 16.0f / 9.0f + 1e-3f && FMath::Abs(G.GhostSun.Y) <= 1.0f + 1e-3f;
		}
	}
	TestTrue(TEXT("the ghosts are held in view whichever way the sun is"), bAllInView);
	const FLeakGeometry Behind = Look(180.0f, 0.0f);
	TestTrue(TEXT("with the sun behind there is nothing"), Behind.Veil == 0.0f && Behind.Ghosts == 0.0f && Behind.Dirt == 0.0f);
	const FLeakGeometry Above = Look(0.0f, 40.0f);
	TestTrue(FString::Printf(TEXT("above the view's top (vertical half angle 29.4) the sun leaks in from the top (%.3f, %.3f)"), Above.Direction.X, Above.Direction.Y),
		Above.Direction.Y < -0.99f && Above.Outside > 0.15f && Above.Veil > 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensLeakShadeTest, "DreamSky.LensLeak.Shade", DreamSky::LensTests::Flags)
bool FDreamSkyLensLeakShadeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	FLensWorld W;
	if (!TestTrue(TEXT("noon world"), W.IsValid()))
	{
		return false;
	}
	const FScopedConsole Leak(TEXT("DreamSky.LensLeak"), 1.0f);
	const FVector Sun = W.Clock->GetCelestial().SunDirection.GetSafeNormal();
	if (!TestTrue(FString::Printf(TEXT("the sun is up (%.2f)"), Sun.Z), Sun.Z > 0.5))
	{
		return false;
	}
	const FVector Lens(0.0, 0.0, 200.0);
	W.Clock->ReportView(Lens, FRotator(0.0, 0.0, 0.0), true);
	W.Clock->SetCinematicModeOverride(true);
	W.Clock->Tick(0.016f);
	TestNearlyEqual(TEXT("out in the open the sun reaches the lens"), W.SkySubsystem->GetLensSunReach(), 1.0f, 1e-4f);
	const UDreamSkyStyle* Style = W.Sky->GetEffectiveStyle();
	DreamSky::LensFlare::FSettings Open;
	DreamSky::LensFlare::MakeSettings(Open, *Style, *W.SkySubsystem, *W.Clock);
	TestTrue(TEXT("the leak is drawn"), Open.bEnabled && Open.Leak.X > 0.0f);
	const FDreamSkyLensFlare& Flare = Style->LensFlare;
	TestTrue(TEXT("the flare's ghosts, halo and dispersion come from the style (its colour as saturated as the sky's optics)"),
		Open.Look.Equals(FVector4f(Flare.Ghosts, Flare.Halo, Flare.HaloRadius, Flare.Dispersion * Style->OpticsSaturation), 1e-5f));
	const float OpenSun = Open.LeakSun.X + Open.LeakSun.Y + Open.LeakSun.Z;
	TestTrue(FString::Printf(TEXT("as bright as the dome draws the sun (%.3f)"), OpenSun), OpenSun > 0.0f);

	// A wall toward the sun, 10 m off: the lens stands in its shadow.
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStaticMeshActor* Wall = W.World->SpawnActor<AStaticMeshActor>(Lens + Sun * 1000.0, FRotator::ZeroRotator, Params);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestTrue(TEXT("a wall"), Wall && Cube))
	{
		W.Clock->SetCinematicModeOverride(false);
		return false;
	}
	Wall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Wall->GetStaticMeshComponent()->SetStaticMesh(Cube);
	Wall->SetActorScale3D(FVector(8.0));
	Wall->GetStaticMeshComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Wall->GetStaticMeshComponent()->SetCollisionResponseToAllChannels(ECR_Block);
	W.Clock->Tick(0.016f);
	TestNearlyEqual(TEXT("in the wall's shadow none of the sun reaches it"), W.SkySubsystem->GetLensSunReach(), 0.0f, 1e-4f);
	DreamSky::LensFlare::FSettings Shaded;
	DreamSky::LensFlare::MakeSettings(Shaded, *Style, *W.SkySubsystem, *W.Clock);
	TestEqual(TEXT("and the leak has no sun to draw"), Shaded.LeakSun.X + Shaded.LeakSun.Y + Shaded.LeakSun.Z, 0.0f);

	// Stepped out of it: outside a cinematic frame the lens comes out of the shadow over the style's ShadeSeconds.
	W.Clock->SetCinematicModeOverride(false);
	W.Clock->ReportView(Lens + FVector(0.0, 0.0, -5000.0) + FVector(Sun.Y, -Sun.X, 0.0).GetSafeNormal() * 3000.0, FRotator::ZeroRotator, true);
	W.Clock->Tick(0.016f);
	const float Early = W.SkySubsystem->GetLensSunReach();
	for (int32 Step = 0; Step < 60; ++Step)
	{
		W.Clock->Tick(0.016f);
	}
	const float Late = W.SkySubsystem->GetLensSunReach();
	TestTrue(FString::Printf(TEXT("out of the shadow it eases back (%.3f, then %.3f)"), Early, Late), Early > 0.0f && Early < 0.5f && Late > 0.95f);
	Wall->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensDirtTest, "DreamSky.LensDirt", DreamSky::LensTests::Flags)
bool FDreamSkyLensDirtTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	FLensWorld W;
	if (!TestTrue(TEXT("noon world"), W.IsValid()))
	{
		return false;
	}
	const FScopedConsole Dirt(TEXT("DreamSky.LensDirt"), 1.0f);
	W.Clock->ReportView(FVector(0.0, 0.0, 200.0), FRotator::ZeroRotator, true);
	W.Clock->Tick(0.016f);
	const UDreamSkyStyle* Style = W.Sky->GetEffectiveStyle();
	DreamSky::LensFlare::FSettings Dry;
	DreamSky::LensFlare::MakeSettings(Dry, *Style, *W.SkySubsystem, *W.Clock);
	TestTrue(TEXT("the dirt is drawn, without the leak"), Dry.bEnabled && Dry.Dirt.X > 0.0f && Dry.Leak.X == 0.0f);
	TestEqual(TEXT("a dry lens shows its smudges"), Dry.Dirt.W, 0.0f);
	TestEqual(TEXT("drawn procedurally with no texture in the style"), Dry.DirtTint.W, 0.0f);
	FDreamWorldEnvironment Env;
	Env.bActive = true;
	Env.Precipitation = 1.0f;
	W.Clock->SetEnvironment(Env);
	W.Clock->SetCinematicModeOverride(true);
	W.Clock->Tick(0.016f);
	W.Clock->SetCinematicModeOverride(false);
	if (W.Clock->GetEnvironment().Precipitation < 0.99f)
	{
		AddWarning(TEXT("the world's weather was set over the test's: the water marks are not checked"));
		return true;
	}
	DreamSky::LensFlare::FSettings Wet;
	DreamSky::LensFlare::MakeSettings(Wet, *Style, *W.SkySubsystem, *W.Clock);
	TestTrue(FString::Printf(TEXT("in the rain, on a wet lens, water marks take over (%.3f at wetness %.3f)"), Wet.Dirt.W, W.SkySubsystem->GetScreenWetness()),
		Wet.Dirt.W > 0.9f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensGlareTest, "DreamSky.LensGlare", DreamSky::LensTests::Flags)
bool FDreamSkyLensGlareTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	TestEqual(TEXT("six blades, six spikes"), DreamSky::LensGlare::SpikeCount(6), 6);
	TestEqual(TEXT("eight blades, eight spikes"), DreamSky::LensGlare::SpikeCount(8), 8);
	TestEqual(TEXT("five blades, ten spikes (an odd aperture's opposite blades' spikes do not fall on each other)"), DreamSky::LensGlare::SpikeCount(5), 10);
	TestEqual(TEXT("seven blades, fourteen"), DreamSky::LensGlare::SpikeCount(7), 14);
	TestEqual(TEXT("held to 4..8 blades"), DreamSky::LensGlare::SpikeCount(2), 4);

	// A streak falls off smoothly all the way out: every texel reached once, none brighter than the one before it, each
	// what one long blur would give it (no steps every few texels, no bumps where a pass's reach ends).
	for (const float Length : { 0.5f, 3.0f, 20.0f, 60.0f, 96.0f, 240.0f, 600.0f })
	{
		const int32 Reach = FMath::Min(FMath::CeilToInt(6.0f * Length), 4095);
		float Worst = 0.0f;
		int32 Rises = 0;
		for (int32 X = 1; X <= Reach; ++X)
		{
			const float Was = DreamSky::LensGlare::StreakResponse(Length, X - 1);
			const float Is = DreamSky::LensGlare::StreakResponse(Length, X);
			Rises += Is > Was * (1.0f + 1.0e-5f) ? 1 : 0;
			const float Want = FMath::Exp(-float(X) * DreamSky::LensGlare::StreakFalloff(Length));
			Worst = FMath::Max(Worst, FMath::Abs(Is - Want) / FMath::Max(Want, 1.0e-30f));
		}
		TestEqual(*FString::Printf(TEXT("streak %.1f texels: no texel brighter than the one before it, out to %d"), Length, Reach), Rises, 0);
		TestTrue(*FString::Printf(TEXT("streak %.1f texels: each texel as one long blur would give it (most off %.2g)"), Length, Worst), Worst < 1.0e-3f);
		TestTrue(*FString::Printf(TEXT("streak %.1f texels: at most four passes"), Length), DreamSky::LensGlare::StreakSteps(Length).Num() <= 4);
	}

	FLensWorld W;
	if (!TestTrue(TEXT("noon world"), W.IsValid()))
	{
		return false;
	}
	const UDreamSkyStyle* Style = W.Sky->GetEffectiveStyle();
	const FDreamSkyLensGlare& G = Style->LensGlare;
	TestTrue(TEXT("glare is a lens effect: off unless the project turns it on"), !G.bEnabled);
	{
		DreamSky::LensGlare::FSettings Off;
		DreamSky::LensGlare::MakeSettings(Off, *Style, *W.SkySubsystem, *W.Clock);
		TestFalse(TEXT("nothing drawn by default"), Off.bEnabled);
		DreamSky::LensFlare::FSettings Flare;
		DreamSky::LensFlare::MakeSettings(Flare, *Style, *W.SkySubsystem, *W.Clock);
		TestEqual(TEXT("nor the sun's spikes"), Flare.SunStar.X + Flare.SunStar.Y, 0.0f);
	}
	const FScopedConsole Glare(TEXT("DreamSky.LensGlare"), 1.0f);
	DreamSky::LensGlare::FSettings On;
	DreamSky::LensGlare::MakeSettings(On, *Style, *W.SkySubsystem, *W.Clock);
	TestTrue(TEXT("turned on, the spikes and the streak are drawn"), On.bEnabled && On.Star.X > 0.0f && On.Streak.X > 0.0f);
	TestEqual(TEXT("a line through each point for each pair of spikes"), On.Star.W, float(DreamSky::LensGlare::SpikeCount(G.Blades) / 2));
	TestNearlyEqual(TEXT("over the style's threshold"), On.Threshold.X, G.Threshold, 1e-5f);
	TestTrue(TEXT("the knee no wider than the threshold"), On.Threshold.Y <= FMath::Max(G.Threshold, 1e-3f) + 1e-5f);
	TestTrue(TEXT("the sun's disk left out of them, as it draws its own"), On.SunMask.W > 0.0f);
	DreamSky::LensFlare::FSettings Flare;
	DreamSky::LensFlare::MakeSettings(Flare, *Style, *W.SkySubsystem, *W.Clock);
	TestTrue(TEXT("the sun's own spikes and rays, in the flare's pass even with its preset None"), Flare.bEnabled && Flare.SunStar.X > 0.0f && Flare.SunStar.Y > 0.0f);
	TestEqual(TEXT("as many as the aperture draws"), Flare.SunStar.W, float(DreamSky::LensGlare::SpikeCount(G.Blades)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensSeenSunTest, "DreamSky.LensFlare.SeenSun", DreamSky::LensTests::Flags)
bool FDreamSkyLensSeenSunTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;

	// The lift itself: higher by so many degrees, the same way round.
	const FVector Horizon(0.6, 0.8, 0.0);
	const FVector Lifted = DreamSky::LensFlare::LiftDirection(Horizon, 0.5f);
	TestNearlyEqual(TEXT("half a degree up"), float(FMath::RadiansToDegrees(FMath::Asin(Lifted.Z))), 0.5f, 1e-4f);
	TestNearlyEqual(TEXT("the same way round"), float(FMath::Atan2(Lifted.Y, Lifted.X)), float(FMath::Atan2(0.8, 0.6)), 1e-5f);
	TestNearlyEqual(TEXT("still a direction"), float(Lifted.Size()), 1.0f, 1e-5f);
	TestTrue(TEXT("no lift: as it is"), DreamSky::LensFlare::LiftDirection(Horizon, 0.0f).Equals(Horizon, 1e-9));

	// A winter sunset: the flare, the glare and the leak stand on the disk where the dome draws it.
	FLensWorld W(FDateTime(2026, 1, 20, 16, 45, 0));
	if (!TestTrue(TEXT("winter sunset world"), W.IsValid()))
	{
		return false;
	}
	W.Clock->Tick(0.016f);
	const FVector Sun = W.Clock->GetCelestial().SunDirection.GetSafeNormal();
	FLinearColor Air(0.0f, 1.0f, 0.0f, 1.0f);
	const UMaterialParameterCollection* Collection = W.Clock->GetParameterCollection();
	const UMaterialParameterCollectionInstance* Instance = Collection ? W.World->GetParameterCollectionInstance(Collection) : nullptr;
	const bool bHasParameter = Instance && Instance->GetVectorParameterValue(DreamSky::Names::MPC_DiskRefraction, Air);
	float Squash = 0.0f;
	const FVector Seen = DreamSky::LensFlare::SeenSunDirection(*W.Clock, &Squash);
	if (!bHasParameter)
	{
		AddInfo(TEXT("the shared parameters carry no DDW_DiskRefraction yet (made before it): the sun is not lifted"));
		TestTrue(TEXT("then as it is"), Seen.Equals(Sun, 1e-6) && Squash == 1.0f);
		return true;
	}
	const FVector2f Expected = W.Sky->GetEffectiveStyle()->HorizonRefraction.Evaluate(W.Clock->GetCelestial().SunElevation);
	const float Up = float(FMath::RadiansToDegrees(FMath::Asin(Seen.Z) - FMath::Asin(Sun.Z)));
	TestNearlyEqual(FString::Printf(TEXT("lifted as the dome draws it (%.3f degrees)"), Up), Up, Expected.X, 1e-3f);
	TestNearlyEqual(TEXT("and measured over the disk as squashed"), Squash, FMath::Clamp(Expected.Y, 0.2f, 1.0f), 1e-4f);
	const FScopedConsole Leak(TEXT("DreamSky.LensLeak"), 1.0f);
	const FScopedConsole Glare(TEXT("DreamSky.LensGlare"), 1.0f);
	DreamSky::LensFlare::FSettings Flare;
	DreamSky::LensFlare::MakeSettings(Flare, *W.Sky->GetEffectiveStyle(), *W.SkySubsystem, *W.Clock);
	TestTrue(TEXT("the flare's sun is the seen one"), FVector(Flare.SunDirection.X, Flare.SunDirection.Y, Flare.SunDirection.Z).Equals(Seen, 1e-5));
	DreamSky::LensGlare::FSettings Spikes;
	DreamSky::LensGlare::MakeSettings(Spikes, *W.Sky->GetEffectiveStyle(), *W.SkySubsystem, *W.Clock);
	TestTrue(TEXT("and the disk the glare leaves out"), FVector(Spikes.SunMask.X, Spikes.SunMask.Y, Spikes.SunMask.Z).Equals(Seen, 1e-5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLightPillarsTest, "DreamSky.LightPillars", DreamSky::LensTests::Flags)
bool FDreamSkyLightPillarsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	FLensWorld W(FDateTime(2026, 1, 20, 22, 0, 0));
	if (!TestTrue(TEXT("winter night world"), W.IsValid()))
	{
		return false;
	}
	const UDreamSkyStyle* Style = W.Sky->GetEffectiveStyle();
	TestTrue(TEXT("the air's own light: on by default"), Style->LightPillars.bEnabled);
	TestEqual(TEXT("with no weather, no ice and no pillars"), DreamSky::LensGlare::PillarStrength(*Style, *W.Clock), 0.0f);
	{
		DreamSky::LensGlare::FSettings None;
		DreamSky::LensGlare::MakeSettings(None, *Style, *W.SkySubsystem, *W.Clock);
		TestFalse(TEXT("so nothing is drawn (the lens glare being off)"), None.bEnabled);
	}
	auto Weather = [&W](float Temperature, float Fog, float Snow)
	{
		FDreamWorldEnvironment Env;
		Env.bActive = true;
		Env.Temperature = Temperature;
		Env.Fog = Fog;
		Env.Precipitation = Snow;
		Env.SnowRatio = 1.0f;
		W.Clock->SetEnvironment(Env);
		W.Clock->Tick(0.016f);
	};
	Weather(-12.0f, 1.0f, 0.0f);
	if (!W.Clock->GetEnvironment().bActive || W.Clock->GetEnvironment().Temperature != -12.0f)
	{
		AddWarning(TEXT("the world's weather was set over the test's: the pillars are not checked"));
		return true;
	}
	const float FreezingFog = DreamSky::LensGlare::IceNearGround(*Style, *W.Clock);
	TestTrue(FString::Printf(TEXT("a freezing fog is full of ice (%.3f)"), FreezingFog), FreezingFog > 0.95f);
	DreamSky::LensGlare::FSettings Cold;
	DreamSky::LensGlare::MakeSettings(Cold, *Style, *W.SkySubsystem, *W.Clock);
	TestTrue(TEXT("the lamps stand in pillars, the lens glare off or not"), Cold.bEnabled && Cold.Pillar.X > 0.9f * Style->LightPillars.Intensity);
	TestEqual(TEXT("and only pillars: no spikes, no streak"), Cold.Star.X + Cold.Streak.X, 0.0f);
	TestTrue(TEXT("shorter down than up"), Cold.Pillar.Z < 1.0f);
	TestTrue(TEXT("the sun's disk left out of them (its pillar is the sky's)"), Cold.SunMask.W > 0.0f);
	Weather(5.0f, 1.0f, 0.0f);
	TestEqual(TEXT("a fog in the warm holds no ice"), DreamSky::LensGlare::IceNearGround(*Style, *W.Clock), 0.0f);
	Weather(-4.0f, 0.0f, 0.0f);
	TestTrue(FString::Printf(TEXT("a little frost on a clear night: not enough (%.3f)"), DreamSky::LensGlare::IceNearGround(*Style, *W.Clock)),
		DreamSky::LensGlare::IceNearGround(*Style, *W.Clock) < 0.05f);
	Weather(-28.0f, 0.0f, 0.0f);
	TestTrue(TEXT("a frozen clear night's diamond dust is"), DreamSky::LensGlare::IceNearGround(*Style, *W.Clock) > 0.95f);
	Weather(-12.0f, 0.0f, 0.6f);
	TestTrue(TEXT("and so is falling snow in the cold"), DreamSky::LensGlare::IceNearGround(*Style, *W.Clock) > 0.95f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensFogTest, "DreamSky.LensFog", DreamSky::LensTests::Flags)
bool FDreamSkyLensFogTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	FLensWorld W(FDateTime(2026, 1, 20, 12, 0, 0));
	if (!TestTrue(TEXT("winter world"), W.IsValid()))
	{
		return false;
	}
	const UDreamSkyStyle* Style = W.Sky->GetEffectiveStyle();
	const FDreamSkyLensFog& F = Style->LensFog;
	TestTrue(TEXT("a lens effect: off unless the project turns it on"), !F.bEnabled);
	TestNearlyEqual(TEXT("indoors the air is the room's"), F.AirAtLens(-12.0f, 1.0f), F.IndoorTemperature, 1e-5f);
	TestNearlyEqual(TEXT("out in the open the weather's"), F.AirAtLens(-12.0f, 0.0f), -12.0f, 1e-5f);
	TestNearlyEqual(TEXT("and a hot day's indoors too (no cooling)"), F.AirAtLens(32.0f, 1.0f), 32.0f, 1e-5f);
	TestEqual(TEXT("with no weather the lens is clear"), W.SkySubsystem->GetLensFog(), 0.0f);

	auto Air = [&W](float Temperature)
	{
		FDreamWorldEnvironment Env;
		Env.bActive = true;
		Env.Temperature = Temperature;
		W.Clock->SetEnvironment(Env);
	};
	auto Run = [&W](float Seconds)
	{
		for (float T = 0.0f; T < Seconds; T += 0.25f)
		{
			W.Clock->Tick(0.25f);
		}
	};
	// Out in the frost a while: the lens takes its cold.
	Air(-12.0f);
	Run(5.0f);
	if (!W.Clock->GetEnvironment().bActive || W.Clock->GetEnvironment().Temperature != -12.0f)
	{
		AddWarning(TEXT("the world's weather was set over the test's: the lens is not checked"));
		return true;
	}
	TestNearlyEqual(TEXT("the lens as cold as the frost"), W.SkySubsystem->GetLensTemperature(), -12.0f, 0.1f);
	TestEqual(TEXT("and clear"), W.SkySubsystem->GetLensFog(), 0.0f);
	// Into a heated house (its temperature volume warms the air at the view).
	Air(20.0f);
	Run(3.0f);
	const float Misted = W.SkySubsystem->GetLensFog();
	TestTrue(FString::Printf(TEXT("in the warm the cold lens mists over at once (%.3f)"), Misted), Misted > 0.8f);
	const FScopedConsole Drawn(TEXT("DreamSky.LensFog"), 1.0f);
	DreamSky::LensFog::FSettings Settings;
	DreamSky::LensFog::MakeSettings(Settings, *Style, *W.SkySubsystem);
	TestTrue(TEXT("and it is drawn so"), Settings.bEnabled && FMath::IsNearlyEqual(Settings.Fog.X, Misted, 1e-4f));
	Run(25.0f);
	const float Clearing = W.SkySubsystem->GetLensFog();
	TestTrue(FString::Printf(TEXT("as the lens warms it clears little by little (%.3f)"), Clearing), Clearing > 0.0f && Clearing < Misted);
	Run(60.0f);
	TestEqual(TEXT("warmed through, it is clear"), W.SkySubsystem->GetLensFog(), 0.0f);
	// Back out into the frost: a warm lens in the cold does not mist.
	Air(-12.0f);
	Run(10.0f);
	TestEqual(TEXT("a warm lens in the cold stays clear"), W.SkySubsystem->GetLensFog(), 0.0f);
	// A cinematic frame: the lens has long taken the air's temperature.
	Air(20.0f);
	W.Clock->SetCinematicModeOverride(true);
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("a cinematic frame shows the lens settled, clear"), W.SkySubsystem->GetLensFog(), 0.0f);
	W.Clock->SetCinematicModeOverride(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensSplashTest, "DreamSky.LensSplash", DreamSky::LensTests::Flags)
bool FDreamSkyLensSplashTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	FLensWorld W;
	UDreamLensSplashSubsystem* Lens = W.World ? W.World->GetSubsystem<UDreamLensSplashSubsystem>() : nullptr;
	if (!TestTrue(TEXT("a world with the lens's splashes"), W.IsValid() && Lens))
	{
		return false;
	}
	const FDreamSkyLensSplash& Style = W.Sky->GetEffectiveStyle()->LensSplash;
	TestEqual(TEXT("a clean lens"), Lens->GetSplatCount(), 0);
	{
		DreamSky::LensSplash::FSettings None;
		DreamSky::LensSplash::MakeSettings(None, *W.Sky->GetEffectiveStyle(), Lens);
		TestFalse(TEXT("nothing drawn on a clean lens"), None.bEnabled);
	}

	// Mud from a wheel: the splats land round where it was thrown.
	Lens->Splash(EDreamLensSplash::Mud, FVector2D(0.3, 0.6), 1.0f, 6, 0.15f);
	TestEqual(TEXT("as many splats as thrown"), Lens->GetSplatCount(), 6);
	bool bNear = true;
	for (const FDreamLensSplat& S : Lens->GetSplats())
	{
		bNear &= FVector2f::Distance(S.Where, FVector2f(0.3f, 0.6f)) < 0.2f && S.Kind == EDreamLensSplash::Mud && S.GetShown() > 0.5f;
	}
	TestTrue(TEXT("round where it was thrown, thick"), bNear);
	DreamSky::LensSplash::FSettings Muddy;
	DreamSky::LensSplash::MakeSettings(Muddy, *W.Sky->GetEffectiveStyle(), Lens);
	TestTrue(TEXT("and drawn"), Muddy.bEnabled && Muddy.Count == 6 && FMath::IsNearlyEqual(Muddy.Splats[0].W, float(uint8(EDreamLensSplash::Mud))));
	auto Run = [Lens](float Seconds, float Temperature, float Wetness)
	{
		for (float T = 0.0f; T < Seconds; T += 0.1f)
		{
			Lens->Advance(0.1f, Temperature, Wetness);
		}
	};
	Run(10.0f, 10.0f, 0.0f);
	TestEqual(TEXT("mud stays a while on a dry lens"), Lens->GetSplatCount(), 6);
	Run(Style.MudSeconds * 0.4f, 10.0f, 1.0f);
	TestEqual(TEXT("the rain washes it off well before its time"), Lens->GetSplatCount(), 0);

	// Water runs down and dries.
	Lens->Splash(EDreamLensSplash::Water, FVector2D(0.5, 0.3), 1.0f, 1);
	const float Start = Lens->GetSplats()[0].Where.Y;
	Run(1.0f, 10.0f, 0.0f);
	TestTrue(TEXT("water runs down"), Lens->GetSplatCount() == 1 && Lens->GetSplats()[0].Where.Y > Start);
	Run(Style.WaterSeconds * 1.4f, 10.0f, 0.0f);
	TestEqual(TEXT("and dries"), Lens->GetSplatCount(), 0);

	// Snow: stays in the cold, melts into water in the warm.
	Lens->Splash(EDreamLensSplash::Snow, FVector2D(0.5, 0.5), 1.0f, 3);
	Run(5.0f, -5.0f, 0.0f);
	TestTrue(TEXT("snow stays snow in the cold"), Lens->GetSplatCount() == 3 && Lens->GetSplats()[0].Kind == EDreamLensSplash::Snow);
	Run(Style.SnowMeltSeconds + 0.5f, 5.0f, 0.0f);
	TestTrue(TEXT("and melts into water in the warm"), Lens->GetSplatCount() == 3 && Lens->GetSplats()[0].Kind == EDreamLensSplash::Water);

	// A wipe.
	Lens->ClearLens(0.3f);
	Run(0.5f, 5.0f, 0.0f);
	TestEqual(TEXT("a wipe clears it over its seconds"), Lens->GetSplatCount(), 0);
	Lens->Splash(EDreamLensSplash::Mud, FVector2D(0.5, 0.5), 1.0f, 4);
	Lens->ClearLens(0.0f);
	TestEqual(TEXT("or at once"), Lens->GetSplatCount(), 0);

	// No more than the lens holds: a new splash pushes out the oldest.
	for (int32 Index = 0; Index < 10; ++Index)
	{
		Lens->Splash(EDreamLensSplash::Water, FVector2D(0.5, 0.5), 1.0f, 5);
	}
	TestEqual(TEXT("at most so many at once"), Lens->GetSplatCount(), UDreamLensSplashSubsystem::MaxSplats);

	// Turned off at the console: nothing taken.
	Lens->ClearLens(0.0f);
	{
		const FScopedConsole Off(TEXT("DreamSky.LensSplash"), 0.0f);
		Lens->Splash(EDreamLensSplash::Mud, FVector2D(0.5, 0.5), 1.0f, 4);
		TestEqual(TEXT("off: no splash taken"), Lens->GetSplatCount(), 0);
	}
	// From the world with no view to land on: nothing behind or far off.
	Lens->SplashFrom(EDreamLensSplash::Water, FVector(1.0e6, 0.0, 0.0), 600.0f, 1.0f);
	TestEqual(TEXT("nothing from far off"), Lens->GetSplatCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensLeakFringeTest, "DreamSky.LensLeak.Fringe", DreamSky::LensTests::Flags)
bool FDreamSkyLensLeakFringeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	FLensWorld W;
	if (!TestTrue(TEXT("noon world"), W.IsValid()))
	{
		return false;
	}
	const FDreamSkyLensLeak& L = W.Sky->GetEffectiveStyle()->LensLeak;
	TestTrue(FString::Printf(TEXT("faint by default (%.2f)"), L.Fringe), L.Fringe > 0.0f && L.Fringe <= 0.3f);
	const FScopedConsole Leak(TEXT("DreamSky.LensLeak"), 1.0f);
	DreamSky::LensFlare::FSettings Settings;
	DreamSky::LensFlare::MakeSettings(Settings, *W.Sky->GetEffectiveStyle(), *W.SkySubsystem, *W.Clock);
	TestNearlyEqual(TEXT("handed to the pass with the leak"), Settings.LeakField.W, L.Fringe, 1e-5f);
	{
		const FScopedConsole Strong(TEXT("DreamSky.LensLeak.Fringe"), 2.0f);
		DreamSky::LensFlare::MakeSettings(Settings, *W.Sky->GetEffectiveStyle(), *W.SkySubsystem, *W.Clock);
		TestNearlyEqual(TEXT("the console over it"), Settings.LeakField.W, 2.0f, 1e-5f);
	}
	// Only while the leak shows: none with the sun ahead or past the field (the pass is not drawn then).
	TestEqual(TEXT("no fringe with the sun ahead"), Look(0.0f, 0.0f).Veil, 0.0f);
	TestTrue(TEXT("some with the sun just past the edge"), Look(52.0f, 0.0f).Veil > 0.5f);
	TestEqual(TEXT("none past the hood's field"), Look(45.0f + 36.0f, 0.0f).Veil, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyOpticsDaysTest, "DreamSky.OpticsDays", DreamSky::LensTests::Flags)
bool FDreamSkyOpticsDaysTest::RunTest(const FString& Parameters)
{
	using EWhich = FDreamSkyOpticsDays::EWhich;
	const FDreamSkyOpticsDays Days;
	// The same seed and day, the same sky; over a long while each shows about as often as its chance says, as strongly as
	// Weakest..1, and not all of them on the same days.
	TestEqual(TEXT("the same seed and day draw the same"), Days.Draw(7, 20000, EWhich::SunDogs), Days.Draw(7, 20000, EWhich::SunDogs));
	int32 Shown[int32(EWhich::Num)] = {};
	int32 AllAtOnce = 0, SeedsDiffer = 0;
	float Weakest = 1.0f, Strongest = 0.0f;
	const int32 Span = 4000;
	for (int32 Day = 0; Day < Span; ++Day)
	{
		bool bAll = true;
		for (int32 Which = 0; Which < int32(EWhich::Num); ++Which)
		{
			const float Strength = Days.Draw(7, 20000 + Day, EWhich(Which));
			bAll &= Strength > 0.0f;
			if (Strength > 0.0f)
			{
				++Shown[Which];
				Weakest = FMath::Min(Weakest, Strength);
				Strongest = FMath::Max(Strongest, Strength);
			}
		}
		AllAtOnce += bAll ? 1 : 0;
		SeedsDiffer += (Days.Draw(7, 20000 + Day, EWhich::Halo22) > 0.0f) != (Days.Draw(8, 20000 + Day, EWhich::Halo22) > 0.0f) ? 1 : 0;
	}
	for (int32 Which = 0; Which < int32(EWhich::Num); ++Which)
	{
		const float Share = float(Shown[Which]) / Span;
		TestTrue(FString::Printf(TEXT("optic %d shows on %.3f of the days, its chance %.2f"), Which, Share, Days.ChanceOf(EWhich(Which))),
			FMath::Abs(Share - Days.ChanceOf(EWhich(Which))) < 0.04f);
	}
	TestTrue(FString::Printf(TEXT("as strongly as Weakest..1 (%.3f..%.3f)"), Weakest, Strongest), Weakest >= Days.Weakest - 1e-4f && Strongest <= 1.0f && Strongest > 0.9f);
	TestTrue(FString::Printf(TEXT("the whole set together only rarely (%d of %d days)"), AllAtOnce, Span), AllAtOnce < Span / 50);
	TestTrue(FString::Printf(TEXT("another seed, other days (%d differ)"), SeedsDiffer), SeedsDiffer > Span / 10);
	FDreamSkyOpticsDays Off;
	Off.bEnabled = false;
	TestEqual(TEXT("the draw off: each in full"), Off.Draw(7, 20000, EWhich::Halo46), 1.0f);
	return true;
}

namespace DreamSky::LensSameSettings
{
	/** Console variables held at the test's values, each as it was found once it goes (its value and who had set it). */
	class FHeldVariables
	{
	public:
		~FHeldVariables()
		{
			for (const FHeld& H : Held)
			{
				if (H.SetBy != ECVF_SetByConsole)
				{
					H.Variable->Unset(ECVF_SetByConsole);
				}
				if (H.Variable->GetString() != H.Value)
				{
					H.Variable->Set(*H.Value, ECVF_SetByConsole);
				}
			}
		}

		bool Set(const TCHAR* Name, int32 Value)
		{
			IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name);
			if (!V)
			{
				return false;
			}
			if (!Held.ContainsByPredicate([V](const FHeld& H) { return H.Variable == V; }))
			{
				Held.Add({ V, V->GetString(), EConsoleVariableFlags(V->GetFlags() & ECVF_SetByMask) });
			}
			V->Set(Value, ECVF_SetByConsole);
			return V->GetInt() == Value;
		}

	private:
		struct FHeld
		{
			IConsoleVariable* Variable = nullptr;
			FString Value;
			EConsoleVariableFlags SetBy = ECVF_SetByConstructor;
		};
		TArray<FHeld> Held;
	};

	/** The bits of a float. */
	FString Bits(float V)
	{
		uint32 U = 0;
		FMemory::Memcpy(&U, &V, sizeof(U));
		return FString::Printf(TEXT("%08x"), U);
	}

	FString Bits(const FVector4f& V)
	{
		return FString::Printf(TEXT("%s %s %s %s"), *Bits(V.X), *Bits(V.Y), *Bits(V.Z), *Bits(V.W));
	}

	/** Every field of the settings, to the bit (the textures: whether there is one). */
	FString Fields(const DreamSky::LensFlare::FSettings& S)
	{
		return FString::Printf(TEXT("enabled %d sun %s squash %s flare %s tint %s look %s sunstar %s sunstarshape %s leak %s leakfield %s leaksun %s dirt %s dirttint %s textures %d %d %d shadow %s base %s debug %d"),
			S.bEnabled ? 1 : 0, *Bits(S.SunDirection), *Bits(S.SunSquash), *Bits(S.Flare), *Bits(S.Tint), *Bits(S.Look), *Bits(S.SunStar), *Bits(S.SunStarShape),
			*Bits(S.Leak), *Bits(S.LeakField), *Bits(S.LeakSun), *Bits(S.Dirt), *Bits(S.DirtTint), S.DirtTexture ? 1 : 0, S.WetTexture ? 1 : 0,
			S.CloudShadow ? 1 : 0, *Bits(S.CloudShadowPlacement), *Bits(S.CloudBase), S.Debug);
	}

	const TCHAR* const PresetNames[4] = { TEXT("None"), TEXT("Natural"), TEXT("Anamorphic"), TEXT("Stylized") };
	const TCHAR* const ParamNames[4] = { TEXT("Default"), TEXT("Dispersion0"), TEXT("Dispersion16"), TEXT("Others") };

	/** The style's flare as DreamQA.Lens.Same's pictures set it (keep the two the same). */
	void Edit(UDreamSkyStyle& S, int32 Preset, int32 Param, bool bLeak)
	{
		S.LensFlare.Preset = EDreamSkyLensFlarePreset(Preset);
		S.LensLeak.bEnabled = bLeak;
		switch (Param)
		{
		case 1:
			S.LensFlare.Dispersion = 0.0f;
			break;
		case 2:
			S.LensFlare.Dispersion = 1.6f;
			S.OpticsSaturation = 1.0f;
			break;
		case 3:
			S.LensFlare.Ghosts = 1.7f;
			S.LensFlare.Halo = 0.6f;
			S.LensFlare.HaloRadius = 1.4f;
			S.LensFlare.Intensity = 1.6f;
			S.LensFlare.Threshold = 0.6f;
			S.LensFlare.Tint = FLinearColor(1.0f, 0.85f, 0.7f);
			break;
		default:
			break;
		}
	}
}

/**
 * For DreamQA.Lens.Same (DreamWorldEditor's render checks): what the game thread decides for the flare in this module's
 * noon world, for each of the pictures' settings (settings.txt), and where the lens sees the sun for the cameras the trial
 * kept (leak.txt, from -DreamQALensSameSetup=<setup.txt>): those are private to this module. It writes to the folder
 * -DreamQALensSameOut=<folder>, as the pictures do.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQALensSameSettingsTest, "DreamQA.Lens.Same.Settings", DreamSky::LensTests::Flags)
bool FDreamQALensSameSettingsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::LensTests;
	using namespace DreamSky::LensSameSettings;
	FString Out;
	FString SetupFile;
	TArray<FString> Setup;
	if (!FParse::Value(FCommandLine::Get(), TEXT("DreamQALensSameOut="), Out) || Out.IsEmpty())
	{
		AddError(TEXT("Give the folder for what it writes: -DreamQALensSameOut=<folder>."));
		return true;
	}
	if (!FParse::Value(FCommandLine::Get(), TEXT("DreamQALensSameSetup="), SetupFile) || !FFileHelper::LoadFileToStringArray(Setup, *SetupFile))
	{
		AddError(TEXT("Give the cameras the trial kept: -DreamQALensSameSetup=<setup.txt>."));
		return true;
	}
	const FString SettingsFile = FPaths::Combine(Out, TEXT("settings.txt"));
	const FString LeakFile = FPaths::Combine(Out, TEXT("leak.txt"));
	if (IFileManager::Get().FileExists(*SettingsFile) || IFileManager::Get().FileExists(*LeakFile))
	{
		AddError(FString::Printf(TEXT("%s has settings.txt or leak.txt already: give a new folder."), *Out));
		return true;
	}

	FLensWorld W;
	if (!TestTrue(TEXT("noon world"), W.IsValid()))
	{
		return true;
	}
	UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
	const FDreamSkyLensFlare Flare = Style->LensFlare;
	const FDreamSkyLensLeak Leak = Style->LensLeak;
	const float OpticsSaturation = Style->OpticsSaturation;
	FHeldVariables Variables;
	const TPair<const TCHAR*, int32> Neutral[] = {
		{ TEXT("DreamSky.LensFlare"), 1 },
		{ TEXT("DreamSky.LensFlare.Preset"), -1 },
		{ TEXT("DreamSky.LensFlare.Debug"), 0 },
		{ TEXT("DreamSky.LensLeak"), -1 },
		{ TEXT("DreamSky.LensLeak.Fringe"), -1 },
		{ TEXT("DreamSky.LensDirt"), -1 },
		{ TEXT("DreamSky.LensGlare"), -1 },
		{ TEXT("DreamSky.LightPillars"), -1 },
		{ TEXT("DreamSky.LightPillars.Ice"), -1 },
	};

	TArray<FString> Lines;
	const FVector Sun = DreamSky::LensFlare::SeenSunDirection(*W.Clock);
	Lines.Add(FString::Printf(TEXT("world sun %s %s %s disk %s"), *Bits(float(Sun.X)), *Bits(float(Sun.Y)), *Bits(float(Sun.Z)), *Bits(W.SkySubsystem->GetLook().SunDiskScale)));
	// Name, the style's preset and parameters, the console's preset (-1: the style's) and whether the flare is drawn.
	auto Record = [&](const FString& Name, int32 Preset, int32 Param, int32 Forced, int32 FlareOn)
	{
		for (int32 bLeak = 0; bLeak < 2; ++bLeak)
		{
			for (const TPair<const TCHAR*, int32>& V : Neutral)
			{
				const int32 Value = FCString::Strcmp(V.Key, TEXT("DreamSky.LensFlare.Preset")) == 0 ? Forced
					: FCString::Strcmp(V.Key, TEXT("DreamSky.LensFlare")) == 0 ? FlareOn : V.Value;
				if (!Variables.Set(V.Key, Value))
				{
					AddError(FString::Printf(TEXT("%s: %s not set"), *Name, V.Key));
				}
			}
			Style->LensFlare = Flare;
			Style->LensLeak = Leak;
			Style->OpticsSaturation = OpticsSaturation;
			Style->LensDirt.bEnabled = false;
			Style->LensGlare.bEnabled = false;
			Style->LightPillars.bEnabled = false;
			Edit(*Style, Preset, Param, bLeak != 0);
			DreamSky::LensFlare::FSettings S;
			DreamSky::LensFlare::MakeSettings(S, *Style, *W.SkySubsystem, *W.Clock);
			Lines.Add(FString::Printf(TEXT("%s/%s\t%s"), *Name, bLeak ? TEXT("Leak") : TEXT("NoLeak"), *Fields(S)));
		}
	};
	for (int32 Preset = 0; Preset < 4; ++Preset)
	{
		for (int32 Param = 0; Param < 4; ++Param)
		{
			Record(FString::Printf(TEXT("A/%s/%s"), PresetNames[Preset], ParamNames[Param]), Preset, Param, -1, 1);
		}
	}
	for (int32 Forced = 1; Forced <= 4; ++Forced)
	{
		Record(FString::Printf(TEXT("B/%d"), Forced), 0, 0, Forced, 1);
	}
	Record(TEXT("Z"), 1, 0, -1, 0);
	FFileHelper::SaveStringArrayToFile(Lines, *SettingsFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

	// Where the lens sees the sun for each camera kept, against where the editor's test worked it out.
	TArray<FString> Leaks;
	int32 Cameras = 0;
	for (const FString& Line : Setup)
	{
		TArray<FString> F;
		Line.ParseIntoArrayWS(F);
		if (F.Num() == 0 || F[0] != TEXT("leak"))
		{
			continue;
		}
		if (!TestEqual(FString::Printf(TEXT("a leak line of 15 fields: %s"), *Line), F.Num(), 15))
		{
			continue;
		}
		++Cameras;
		auto At = [&F](int32 i) { return FCString::Atod(*F[i]); };
		const DreamSky::LensFlare::FLeakGeometry G = DreamSky::LensFlare::EvaluateLeak(FVector3f(At(3), At(4), At(5)), FVector3f(1, 0, 0), FVector3f(0, 1, 0),
			FVector3f(0, 0, 1), float(At(6)), float(At(7)), float(At(8)), float(At(9)), float(At(10)), float(At(11)), float(At(12)), float(At(13)));
		const double OutsideDeg = FMath::RadiansToDegrees(double(G.Outside));
		const double EditorDeg = At(14);
		const FString Where = F[1] + TEXT("/") + F[2];
		Leaks.Add(FString::Printf(TEXT("%s\toutside %.6f (editor %.6f) handover %.6f ghosts %.6f veil %.6f arc %.6f dirt %.6f\t%s %s %s %s %s %s"), *Where, OutsideDeg, EditorDeg,
			G.Handover, G.Ghosts, G.Veil, G.Arc, G.Dirt, *Bits(G.Outside), *Bits(G.Handover), *Bits(G.Ghosts), *Bits(G.Veil), *Bits(G.Arc), *Bits(G.Dirt)));
		TestTrue(FString::Printf(TEXT("%s: the editor's test puts the sun where the lens sees it (%.6f, %.6f degrees off the edge; under 0.01 apart wanted)"), *Where, OutsideDeg, EditorDeg),
			FMath::Abs(OutsideDeg - EditorDeg) < 0.01);
		if (F[1] == TEXT("P3"))
		{
			TestTrue(FString::Printf(TEXT("%s: in the handover (%.6f; 0.1 to 0.9 wanted)"), *Where, G.Handover), G.Handover >= 0.1f && G.Handover <= 0.9f);
		}
	}
	TestEqual(TEXT("cameras in the setup"), Cameras, 10);
	FFileHelper::SaveStringArrayToFile(Leaks, *LeakFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	return true;
}

namespace DreamSky::LensReadTests
{
	/** How far (texels) a bilinear read at Pixel reaches past the rect [Min, Max): 0 when it takes only texels inside. */
	float Overreach(DreamWind::Hlsl::float2 Pixel, DreamWind::Hlsl::float2 Min, DreamWind::Hlsl::float2 Max)
	{
		const float Low = FMath::Max(Min.x - (Pixel.x - 0.5f), Min.y - (Pixel.y - 0.5f));
		const float High = FMath::Max((Pixel.x + 0.5f) - Max.x, (Pixel.y + 0.5f) - Max.y);
		return FMath::Max(FMath::Max(Low, High), 0.0f);
	}
}

// The lens passes (FringePS, MeasureCS) read the picture only inside the rect its pass wrote, never the texels past it in
// a larger texture: the render resolution's rect rounded up to the texture (1400 x 788 in 1400 x 792 at a 1080p window's
// default resolution), a view on the right half of a shared texture. The reads as the passes once made them (Pixel and
// Pixel +- Shift, as is) reach past the rect in each case: the checks that they do keep the cases at the edges.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLensReadsInsideTest, "DreamSky.LensFlare.ReadsInsideView", DreamSky::LensTests::Flags)
bool FDreamSkyLensReadsInsideTest::RunTest(const FString& Parameters)
{
	using DreamWind::Hlsl::float2;
	using DreamSky::LensReadTests::Overreach;
	struct FRect { const TCHAR* Name; float2 Min; float2 Max; };
	const FRect Rects[] = {
		{ TEXT("1400 x 788 in a 1400 x 792 texture"), float2(0.0f, 0.0f), float2(1400.0f, 788.0f) },
		{ TEXT("the right half of a shared 1920 x 1080"), float2(960.0f, 0.0f), float2(1920.0f, 1080.0f) },
		{ TEXT("50 percent of 1920 x 1080 in a full-size texture"), float2(0.0f, 0.0f), float2(960.0f, 540.0f) },
	};
	for (const FRect& R : Rects)
	{
		const float2 Size = R.Max - R.Min;
		// Every pixel round the rect's rim, with the fringe's shift outward from the middle: faint (the default, under a
		// texel in the corners) and strong (some 40 pixels).
		float OldWorst = 0.0f;
		float NewWorst = 0.0f;
		int32 Pixels = 0;
		for (const float Strength : { 0.2f, 10.0f })
		{
			for (int32 Side = 0; Side < 4; ++Side)
			{
				const int32 Count = Side < 2 ? int32(Size.x) : int32(Size.y);
				for (int32 I = 0; I < Count; ++I)
				{
					const float2 Pixel = Side == 0 ? float2(R.Min.x + I + 0.5f, R.Min.y + 0.5f)
						: Side == 1 ? float2(R.Min.x + I + 0.5f, R.Max.y - 0.5f)
						: Side == 2 ? float2(R.Min.x + 0.5f, R.Min.y + I + 0.5f)
						: float2(R.Max.x - 0.5f, R.Min.y + I + 0.5f);
					// (FringePS's shift: from the middle, some 4 pixels at Fringe 1 in the corner at 1080p.)
					const float2 Q = (Pixel - (R.Min + Size * 0.5f)) / (Size.y * 0.5f);
					const float Aspect = Size.x / Size.y;
					const float2 Shift = Q / FMath::Sqrt(Aspect * Aspect + 1.0f) * Strength * 4.0f * (Size.y / 1080.0f);
					const DreamWind::Hlsl::FDSL_FringeReads Reads = DreamWind::Hlsl::DSL_FringeReads(Pixel, Shift, R.Min, R.Max);
					NewWorst = FMath::Max(NewWorst, FMath::Max(Overreach(Reads.Red, R.Min, R.Max),
						FMath::Max(Overreach(Reads.Green, R.Min, R.Max), Overreach(Reads.Blue, R.Min, R.Max))));
					OldWorst = FMath::Max(OldWorst, FMath::Max(Overreach(Pixel - Shift, R.Min, R.Max), Overreach(Pixel + Shift, R.Min, R.Max)));
					++Pixels;
				}
			}
		}
		TestTrue(FString::Printf(TEXT("%s: the cases reach the rim (as read before, %.2f texels past it)"), R.Name, OldWorst), OldWorst > 0.25f);
		TestEqual(FString::Printf(TEXT("%s: the fringe's reads stay inside the rect (%d pixels round it)"), R.Name, Pixels), NewWorst, 0.0f);

		// The sun's measure: points on the disk anywhere inside the rect, its last texels too.
		float OldMeasure = 0.0f;
		float NewMeasure = 0.0f;
		for (const float2 P : { R.Min + float2(0.1f, 0.1f), R.Max - float2(0.1f, 0.1f), float2(R.Min.x + 0.2f, R.Max.y - 0.3f), R.Min + Size * 0.5f })
		{
			OldMeasure = FMath::Max(OldMeasure, Overreach(P, R.Min, R.Max));
			NewMeasure = FMath::Max(NewMeasure, Overreach(DreamWind::Hlsl::DSL_InsideRect(P, R.Min, R.Max), R.Min, R.Max));
		}
		TestTrue(FString::Printf(TEXT("%s: the sun's measure reached past the rim (%.2f)"), R.Name, OldMeasure), OldMeasure > 0.25f);
		TestEqual(FString::Printf(TEXT("%s: the sun's measure reads inside the rect"), R.Name), NewMeasure, 0.0f);
		// (Inside, away from the rim, a read stays where it is.)
		const float2 Middle = R.Min + Size * 0.5f + float2(0.5f, 0.5f);
		const float2 Kept = DreamWind::Hlsl::DSL_InsideRect(Middle, R.Min, R.Max);
		TestTrue(FString::Printf(TEXT("%s: a read inside is left as it is"), R.Name), Kept.x == Middle.x && Kept.y == Middle.y);
	}
	return true;
}

#endif
