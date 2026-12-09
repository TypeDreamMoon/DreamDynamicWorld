// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyLensFlare.h"
#include "DreamSkyModifier.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamSkySunSplit.h"
#include "DreamDynamicWorldModule.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldSubsystem.h"

#include "Components/DirectionalLightComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSky::SunSplitTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** A world with a sky in the afternoon on midsummer's day, the clock standing still. */
	struct FSplitWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamSkySubsystem* SkySubsystem = nullptr;
		ADreamSky* Sky = nullptr;

		FSplitWorld()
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
			Config.StartTime = FDateTime(2026, 6, 21, 15, 0, 0);
			Config.bAnimate = false;
			Clock->ApplyClockConfig(Config, true);
			Clock->Tick(0.016f);
		}
		~FSplitWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
		bool IsValid() const { return World && Clock && SkySubsystem && Sky; }

		/** On a step, then read: the stack's alpha reaches the clock a step late. */
		void Step(float Seconds = 0.016f)
		{
			Clock->Tick(Seconds);
			Clock->Tick(0.0f);
		}

		bool Parameter(FName Name, FLinearColor& Out) const
		{
			const UMaterialParameterCollection* Collection = Clock->GetParameterCollection();
			const UMaterialParameterCollectionInstance* Instance = Collection ? World->GetParameterCollectionInstance(Collection) : nullptr;
			return Instance && Instance->GetVectorParameterValue(Name, Out);
		}
	};

	UDreamSkyModifier* MakeModifier(const TCHAR* Name, float FadeSeconds = 0.0f)
	{
		UDreamSkyModifier* M = NewObject<UDreamSkyModifier>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UDreamSkyModifier::StaticClass(), Name));
		M->FadeInSeconds = FadeSeconds;
		M->FadeOutSeconds = FadeSeconds;
		M->Easing = EEasingFunc::Linear;
		M->Settings.bOverride_SunSplit = true;
		return M;
	}

	void Offset(FDreamSkySunWay& Way, float Azimuth, float Elevation)
	{
		Way.Mode = EDreamSkySunFollow::Offset;
		Way.Azimuth = Azimuth;
		Way.Elevation = Elevation;
	}

	double DegreesApart(const FVector& A, const FVector& B)
	{
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A.GetSafeNormal(), B.GetSafeNormal()), -1.0, 1.0)));
	}

	FVector Xyz(const FLinearColor& C)
	{
		return FVector(C.R, C.G, C.B);
	}

	bool Same(const FLinearColor& A, const FLinearColor& B)
	{
		return A.R == B.R && A.G == B.G && A.B == B.B && A.A == B.A;
	}

	/** Where the sun's way stands, Offset degrees from Main (its bearing and height added). */
	FVector Moved(const FVector& Main, float NorthYaw, float Azimuth, float Elevation)
	{
		using namespace DreamWorld::Celestial;
		return DirectionFromAngles(FMath::Clamp(ElevationOf(Main) + Elevation, -90.0, 90.0), AzimuthOf(Main, NorthYaw) + Azimuth, NorthYaw);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkySunSplitDefaultTest, "DreamSky.SunSplit.Default", DreamSky::SunSplitTests::Flags)
bool FDreamSkySunSplitDefaultTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunSplitTests;
	FSplitWorld W;
	if (!TestTrue(TEXT("test world"), W.IsValid()))
	{
		return false;
	}
	auto ThreeAreOne = [this, &W](const TCHAR* When)
	{
		const FDreamCelestialState& C = W.Clock->GetCelestial();
		TestTrue(FString::Printf(TEXT("%s: the picture's sun is the sun, to the bit"), When), C.SunDiskDirection == C.SunDirection && C.SunDiskElevation == C.SunElevation);
		TestTrue(FString::Printf(TEXT("%s: the air's sun is the sun, to the bit"), When), C.AirSunDirection == C.SunDirection && C.AirSunElevation == C.SunElevation);
		TestTrue(FString::Printf(TEXT("%s: the main direction is the sun, to the bit"), When), C.SunMainDirection == C.SunDirection);
		FLinearColor Sun, Disk, Air;
		if (TestTrue(FString::Printf(TEXT("%s: the collection has the three"), When), W.Parameter(DreamWorld::Names::MPC_SunDir, Sun)
			&& W.Parameter(DreamWorld::Names::MPC_SunDiskDir, Disk) && W.Parameter(DreamWorld::Names::MPC_AirSunDir, Air)))
		{
			TestTrue(FString::Printf(TEXT("%s: DDW_SunDiskDir is DDW_SunDir, to the bit"), When), Same(Disk, Sun));
			TestTrue(FString::Printf(TEXT("%s: DDW_AirSunDir is DDW_SunDir, to the bit"), When), Same(Air, Sun));
		}
		FLinearColor MainLight, AirLight;
		if (TestTrue(FString::Printf(TEXT("%s: the collection has the main light and the air's"), When), W.Parameter(DreamSky::Names::MPC_MainLight, MainLight)
			&& W.Parameter(DreamSky::Names::MPC_AirLight, AirLight)))
		{
			TestTrue(FString::Printf(TEXT("%s: DDW_AirLight is DDW_MainLight, to the bit"), When), Same(AirLight, MainLight));
		}
		const FDreamSkyLighting& L = W.SkySubsystem->GetLighting();
		TestTrue(FString::Printf(TEXT("%s: the picture's light is the main light, to the bit"), When), DreamSky::SunSplit::PictureLight(L, C) == L.MainLightDirection);
		TestTrue(FString::Printf(TEXT("%s: the air's light is the main light, to the bit"), When), DreamSky::SunSplit::AirLight(L, C) == L.MainLightDirection);
		TestTrue(FString::Printf(TEXT("%s: the picture's bearing is the sun's, to the bit"), When),
			DreamSky::SunSplit::PictureAzimuth(C, W.Clock->GetCelestialSettings().NorthYaw) == C.SunAzimuth);
	};

	// No modifier.
	const FDreamCelestialState ByClock = W.Clock->GetCelestial();
	TestFalse(TEXT("nothing splits it"), W.Clock->GetSunSplit().IsSet());
	ThreeAreOne(TEXT("no modifier"));

	// A modifier ticking the split, its three ways following.
	UDreamSkyModifier* Follows = MakeModifier(TEXT("Follows"));
	W.SkySubsystem->AddModifier(Follows);
	W.Step();
	TestFalse(TEXT("all following: nothing split"), W.Clock->GetSunSplit().IsSet());
	ThreeAreOne(TEXT("all following"));
	TestTrue(TEXT("all following: the sun where the clock has it, to the bit"), W.Clock->GetCelestial().SunDirection == ByClock.SunDirection);

	// One way split and gone again: back to the bit.
	Offset(Follows->Settings.SunSplit.Picture, 40.0f, 0.0f);
	W.Step();
	TestTrue(TEXT("split: the picture's sun apart"), DreamSky::SunSplitTests::DegreesApart(W.Clock->GetCelestial().SunDiskDirection, ByClock.SunDirection) > 10.0);
	W.SkySubsystem->ClearModifiers(0.0f);
	W.Step();
	TestFalse(TEXT("cleared: nothing split"), W.Clock->GetSunSplit().IsSet());
	ThreeAreOne(TEXT("cleared"));
	TestTrue(TEXT("cleared: the sun where the clock has it, to the bit"), W.Clock->GetCelestial().SunDirection == ByClock.SunDirection);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkySunSplitWaysTest, "DreamSky.SunSplit.Ways", DreamSky::SunSplitTests::Flags)
bool FDreamSkySunSplitWaysTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunSplitTests;
	FSplitWorld W;
	if (!TestTrue(TEXT("test world"), W.IsValid()))
	{
		return false;
	}
	const float NorthYaw = W.Clock->GetCelestialSettings().NorthYaw;
	const FVector Main = W.Clock->GetCelestial().SunDirection;

	// Each way 40 degrees its own way: every place that reads the sun reads its own way.
	UDreamSkyModifier* Apart = MakeModifier(TEXT("Apart"));
	Offset(Apart->Settings.SunSplit.Picture, 40.0f, 0.0f);
	Offset(Apart->Settings.SunSplit.SceneLight, -40.0f, 0.0f);
	Offset(Apart->Settings.SunSplit.CloudsFog, 0.0f, -40.0f);
	W.SkySubsystem->AddModifier(Apart);
	W.Step();
	W.Step();
	const FDreamCelestialState& C = W.Clock->GetCelestial();
	const FVector Picture = Moved(Main, NorthYaw, 40.0f, 0.0f);
	const FVector Scene = Moved(Main, NorthYaw, -40.0f, 0.0f);
	const FVector Air = Moved(Main, NorthYaw, 0.0f, -40.0f);
	TestTrue(TEXT("the main direction stays the clock's"), C.SunMainDirection == Main);
	TestTrue(FString::Printf(TEXT("the picture's sun 40 degrees round (%.3f off)"), DegreesApart(C.SunDiskDirection, Picture)), DegreesApart(C.SunDiskDirection, Picture) < 0.05);
	TestTrue(FString::Printf(TEXT("the scene light's 40 degrees the other way (%.3f off)"), DegreesApart(C.SunDirection, Scene)), DegreesApart(C.SunDirection, Scene) < 0.05);
	TestTrue(FString::Printf(TEXT("the air's 40 degrees down (%.3f off)"), DegreesApart(C.AirSunDirection, Air)), DegreesApart(C.AirSunDirection, Air) < 0.05);
	TestNearlyEqual(TEXT("the scene light's elevation goes with it"), C.SunElevation, float(DreamWorld::Celestial::ElevationOf(Scene)), 0.05f);
	TestNearlyEqual(TEXT("the scene light's azimuth goes with it"), C.SunAzimuth, float(DreamWorld::Celestial::AzimuthOf(Scene, NorthYaw)), 0.05f);
	TestNearlyEqual(TEXT("the picture's elevation goes with it"), C.SunDiskElevation, float(DreamWorld::Celestial::ElevationOf(Picture)), 0.05f);

	// The write points.
	FLinearColor P;
	if (TestTrue(TEXT("DDW_SunDir"), W.Parameter(DreamWorld::Names::MPC_SunDir, P)))
	{
		TestTrue(TEXT("DDW_SunDir: the scene light's"), DegreesApart(Xyz(P), Scene) < 0.05);
	}
	if (TestTrue(TEXT("DDW_SunDiskDir"), W.Parameter(DreamWorld::Names::MPC_SunDiskDir, P)))
	{
		TestTrue(TEXT("DDW_SunDiskDir: the picture's"), DegreesApart(Xyz(P), Picture) < 0.05);
		TestNearlyEqual(TEXT("DDW_SunDiskDir.a: the picture's elevation / 90"), P.A, C.SunDiskElevation / 90.0f, 1e-5f);
	}
	if (TestTrue(TEXT("DDW_AirSunDir"), W.Parameter(DreamWorld::Names::MPC_AirSunDir, P)))
	{
		TestTrue(TEXT("DDW_AirSunDir: the air's"), DegreesApart(Xyz(P), Air) < 0.05);
	}
	const FDreamSkyLighting& L = W.SkySubsystem->GetLighting();
	TestTrue(TEXT("the sky's sun light: the scene light's"), DegreesApart(L.SunLightDirection, Scene) < 0.05);
	TestTrue(TEXT("the main light: the scene light's"), DegreesApart(L.MainLightDirection, Scene) < 0.05);
	if (TestTrue(TEXT("DDW_MainLight"), W.Parameter(DreamSky::Names::MPC_MainLight, P)))
	{
		TestTrue(TEXT("DDW_MainLight: the scene light's"), DegreesApart(Xyz(P), Scene) < 0.05);
	}
	TestTrue(FString::Printf(TEXT("the sun light shines from the scene light's (%.2f off)"), DegreesApart(-W.Sky->SunLight->GetForwardVector(), Scene)),
		DegreesApart(-W.Sky->SunLight->GetForwardVector(), Scene) < 0.5);
	TestTrue(TEXT("the bows and the halos go round the picture's sun"), DegreesApart(DreamSky::SunSplit::PictureLight(L, C), Picture) < 0.05);
	TestNearlyEqual(TEXT("the Milky Way, the aurora and the meteors placed from the picture's sun"), DreamSky::SunSplit::PictureAzimuth(C, NorthYaw),
		float(DreamWorld::Celestial::AzimuthOf(Picture, NorthYaw)), 0.05f);
	// The clouds and the air: their light, and the sky's colours and the clouds' by their sun's height.
	TestTrue(TEXT("the clouds' and the fog's light: the air's sun"), DegreesApart(DreamSky::SunSplit::AirLight(L, C), Air) < 0.05);
	if (TestTrue(TEXT("DDW_AirLight"), W.Parameter(DreamSky::Names::MPC_AirLight, P)))
	{
		TestTrue(TEXT("DDW_AirLight: the air's"), DegreesApart(Xyz(P), Air) < 0.05);
		FLinearColor MainP;
		TestTrue(TEXT("DDW_AirLight.a: DDW_MainLight's strength"), W.Parameter(DreamSky::Names::MPC_MainLight, MainP) && P.A == MainP.A);
	}
	{
		const FDreamSkyLook ByAir = W.Sky->GetEffectiveStyle()->EvaluateLook(C);
		FDreamCelestialState AsScene = C;
		AsScene.AirSunElevation = C.SunElevation;
		const FDreamSkyLook ByScene = W.Sky->GetEffectiveStyle()->EvaluateLook(AsScene);
		TestTrue(TEXT("the sky's colours by the air's sun (another than the scene light's here)"), !ByAir.Zenith.Equals(ByScene.Zenith, 1e-4f));
		FDreamCelestialState AtAir = C;
		AtAir.SunElevation = C.AirSunElevation;
		const FDreamSkyLook ByAirAlone = W.Sky->GetEffectiveStyle()->EvaluateLook(AtAir);
		TestTrue(TEXT("the sky's and the clouds' colours: as for a sun at the air's height"), ByAir.Zenith == ByAirAlone.Zenith
			&& ByAir.Horizon == ByAirAlone.Horizon && ByAir.CloudLit == ByAirAlone.CloudLit && ByAir.CloudShadow == ByAirAlone.CloudShadow);
	}
	// (The lens sees the disk lifted by the air: a sun this high, by a hair.)
	TestTrue(FString::Printf(TEXT("the lens flare: the picture's sun (%.3f off)"), DegreesApart(DreamSky::LensFlare::SeenSunDirection(*W.Clock), Picture)),
		DegreesApart(DreamSky::LensFlare::SeenSunDirection(*W.Clock), Picture) < 0.5);

	// Half way in: half way round, along the great circle.
	W.SkySubsystem->ClearModifiers(0.0f);
	W.Step();
	UDreamSkyModifier* Slow = MakeModifier(TEXT("Slow"), 1.0f);
	Offset(Slow->Settings.SunSplit.Picture, 40.0f, 0.0f);
	W.SkySubsystem->AddModifier(Slow);
	W.Step(0.5f);
	TestNearlyEqual(TEXT("half way in"), W.SkySubsystem->GetModifierAlpha(Slow), 0.5f, 1e-3f);
	const double Whole = DegreesApart(Main, Picture);
	TestNearlyEqual(TEXT("half way round"), DegreesApart(W.Clock->GetCelestial().SunDiskDirection, Main), Whole * 0.5, 0.2);
	TestTrue(TEXT("half way in: the scene light the clock's, to the bit"), W.Clock->GetCelestial().SunDirection == Main);

	// A place of its own, against the view; the higher priority over the lower.
	UDreamSkyModifier* Ahead = MakeModifier(TEXT("Ahead"));
	Ahead->Settings.SunSplit.Picture.Mode = EDreamSkySunFollow::Place;
	Ahead->Settings.SunSplit.Picture.Frame = EDreamSkySunFrame::FromView;
	Ahead->Settings.SunSplit.Picture.Azimuth = 0.0f;
	Ahead->Settings.SunSplit.Picture.Elevation = 12.0f;
	Ahead->Priority = 4;
	W.SkySubsystem->AddModifier(Ahead);
	W.Clock->ReportView(FVector::ZeroVector, FRotator(0.0f, NorthYaw + 60.0f, 0.0f), true);
	W.Step(0.6f);
	W.Step();
	TestNearlyEqual(TEXT("ahead of the view (60 from north)"), DreamSky::SunSplit::PictureAzimuth(W.Clock->GetCelestial(), NorthYaw), 60.0f, 0.05f);
	TestNearlyEqual(TEXT("at its height"), W.Clock->GetCelestial().SunDiskElevation, 12.0f, 0.05f);
	TestTrue(TEXT("the others follow, to the bit"), W.Clock->GetCelestial().SunDirection == Main && W.Clock->GetCelestial().AirSunDirection == Main);

	// Over a held sun: the ways go from where it is held.
	W.SkySubsystem->ClearModifiers(0.0f);
	W.Step();
	UDreamSkyModifier* Held = MakeModifier(TEXT("Held"));
	Held->Settings.bOverride_SunPlace = true;
	Held->Settings.SunPlace.Azimuth = 200.0f;
	Held->Settings.SunPlace.Elevation = 8.0f;
	Offset(Held->Settings.SunSplit.Picture, 0.0f, 20.0f);
	W.SkySubsystem->AddModifier(Held);
	W.Step();
	W.Step();
	TestNearlyEqual(TEXT("held: the scene light where it is held"), W.Clock->GetCelestial().SunElevation, 8.0f, 0.05f);
	TestNearlyEqual(TEXT("held: the picture's 20 degrees over it"), W.Clock->GetCelestial().SunDiskElevation, 28.0f, 0.05f);
	W.SkySubsystem->ClearModifiers(0.0f);
	W.Step();
	TestTrue(TEXT("all gone: one sun again, to the bit"), W.Clock->GetCelestial().SunDiskDirection == W.Clock->GetCelestial().SunDirection
		&& W.Clock->GetCelestial().AirSunDirection == W.Clock->GetCelestial().SunDirection && W.Clock->GetCelestial().SunDirection == Main);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
