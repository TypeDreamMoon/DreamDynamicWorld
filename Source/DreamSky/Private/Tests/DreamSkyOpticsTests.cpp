// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldSettings.h"
#include "DreamWorldSubsystem.h"

#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSky::OpticsTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** A world with a sky, its clock at Date and Latitude (realistic), stopped. */
	struct FOpticsWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamSkySubsystem* SkySubsystem = nullptr;
		ADreamSky* Sky = nullptr;

		FOpticsWorld(const FDateTime& Date, double Latitude, double Longitude, float UtcOffset)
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
			Config.Celestial.Latitude = Latitude;
			Config.Celestial.Longitude = Longitude;
			Config.Celestial.UtcOffsetHours = UtcOffset;
			Clock->ApplyClockConfig(Config, true);
			Clock->Tick(0.016f);
		}
		~FOpticsWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
		bool IsValid() const { return World && Clock && SkySubsystem && Sky; }

		/** A vector of the shared parameter collection, as this world's instance holds it. */
		FLinearColor Parameter(FName Name) const
		{
			FLinearColor Value = FLinearColor::Transparent;
			const UMaterialParameterCollection* Collection = Cast<UMaterialParameterCollection>(UDreamWorldSettings::Get()->ParameterCollection.TryLoad());
			const UMaterialParameterCollectionInstance* Instance = Collection ? World->GetParameterCollectionInstance(Collection) : nullptr;
			if (Instance)
			{
				Instance->GetVectorParameterValue(Name, Value);
			}
			return Value;
		}

		/** The weather held for Seconds (in half second ticks). */
		void Hold(float Rain, float Fog, float Coverage, float Seconds)
		{
			FDreamWorldEnvironment Env;
			Env.bActive = true;
			Env.Precipitation = Rain;
			Env.Fog = Fog;
			Env.CloudCoverage = Coverage;
			Clock->SetEnvironment(Env);
			for (float T = 0.0f; T < Seconds; T += 0.5f)
			{
				Clock->Tick(0.5f);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyFogbowTest, "DreamSky.Optics.Fogbow", DreamSky::OpticsTests::Flags)
bool FDreamSkyFogbowTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;

	// The style's rules on their own.
	const FDreamSkyRainbow Rules;
	TestEqual(TEXT("rain's own fog shows none"), Rules.FogInAir(0.25f), 0.0f);
	TestEqual(TEXT("a fog bank shows one fully"), Rules.FogInAir(0.9f), 1.0f);
	TestEqual(TEXT("rain alone: rain's drops"), Rules.Fineness(0.0f, 1.0f, 0.6f), 0.0f);
	TestEqual(TEXT("fog alone: fog's"), Rules.Fineness(1.0f, 0.0f, 0.0f), 1.0f);
	TestNearlyEqual(TEXT("a drizzle in between"), Rules.Fineness(0.0f, 0.1f, 0.05f), Rules.DrizzleFineness, 1e-4f);
	TestEqual(TEXT("nothing in the air"), Rules.Fineness(0.0f, 0.0f, 0.0f), 0.0f);

	{
		// (A summer evening: the sun some 15 degrees up in the west.)
		FOpticsWorld W(FDateTime(2026, 7, 20, 17, 30, 0), 35.68, 139.69, 9.0f);
		if (!TestTrue(TEXT("summer evening world"), W.IsValid()))
		{
			return false;
		}
		W.Hold(0.0f, 0.9f, 0.3f, 2.0f);
		if (W.Clock->GetEnvironment().Fog < 0.89f)
		{
			AddWarning(TEXT("the world's weather was set over the test's: the fogbow is not checked"));
			return true;
		}
		const float Fogbow = W.SkySubsystem->GetRainbow();
		TestTrue(FString::Printf(TEXT("a fog bank in the low sun shows a bow (%.3f)"), Fogbow), Fogbow > 0.5f);
		TestTrue(FString::Printf(TEXT("a fogbow: the finest drops (%.3f)"), W.SkySubsystem->GetRainbowFineness()), W.SkySubsystem->GetRainbowFineness() > 0.95f);
		W.Hold(0.0f, 0.9f, 1.0f, 1.0f);
		TestTrue(TEXT("not with the sun behind an overcast"), W.SkySubsystem->GetRainbow() < 0.01f);
		W.Hold(0.0f, 0.0f, 0.2f, 1.0f);
		TestTrue(TEXT("the fog gone, no bow"), W.SkySubsystem->GetRainbow() < 0.01f);

		// A shower: a rainbow's drops; a drizzle's finer.
		W.Hold(0.6f, 0.0f, 0.3f, 10.0f);
		TestTrue(FString::Printf(TEXT("a shower shows a bow (%.3f)"), W.SkySubsystem->GetRainbow()), W.SkySubsystem->GetRainbow() > 0.5f);
		TestEqual(TEXT("of rain's drops"), W.SkySubsystem->GetRainbowFineness(), 0.0f);
		W.Hold(0.05f, 0.0f, 0.3f, 600.0f);
		const float Drizzle = W.SkySubsystem->GetRainbowFineness();
		TestTrue(FString::Printf(TEXT("a drizzle's bow is finer (%.3f)"), Drizzle), Drizzle > 0.3f && Drizzle < 0.6f);
		TestTrue(FString::Printf(TEXT("and still shows (%.3f)"), W.SkySubsystem->GetRainbow()), W.SkySubsystem->GetRainbow() > 0.05f);
	}
	{
		FOpticsWorld W(FDateTime(2026, 7, 20, 12, 0, 0), 35.68, 139.69, 9.0f);
		if (TestTrue(TEXT("summer noon world"), W.IsValid()))
		{
			W.Hold(0.0f, 0.9f, 0.3f, 2.0f);
			TestEqual(TEXT("the sun too high: the fogbow is below the horizon"), W.SkySubsystem->GetRainbow(), 0.0f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyGloryTest, "DreamSky.Optics.Glory", DreamSky::OpticsTests::Flags)
bool FDreamSkyGloryTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;

	{
		// (A summer morning, the sun well up: a glory shows at any height of the light, looking down.)
		FOpticsWorld W(FDateTime(2026, 7, 20, 9, 30, 0), 35.68, 139.69, 9.0f);
		if (!TestTrue(TEXT("summer morning world"), W.IsValid()))
		{
			return false;
		}
		const UDreamSkyStyle* Style = W.Sky->GetEffectiveStyle();
		TestTrue(TEXT("the air's own light, drawn unless the project turns it off"), Style->Glory.bEnabled);
		W.Clock->ReportViewLocation(FVector(0.0, 0.0, 200.0), true);
		W.Hold(0.0f, 0.9f, 0.3f, 1.0f);
		if (W.Clock->GetEnvironment().Fog < 0.89f)
		{
			AddWarning(TEXT("the world's weather was set over the test's: the glory is not checked"));
			return true;
		}
		TestTrue(FString::Printf(TEXT("on a fog bank in the sun (%.3f)"), W.SkySubsystem->GetGloryInFog()), W.SkySubsystem->GetGloryInFog() > 0.9f);
		TestEqual(TEXT("on the ground, no clouds below"), W.SkySubsystem->GetGloryOnClouds(), 0.0f);
		W.Hold(0.0f, 0.1f, 0.3f, 1.0f);
		TestEqual(TEXT("a thin haze shows none"), W.SkySubsystem->GetGlory(), 0.0f);
		W.Hold(0.0f, 0.9f, 1.0f, 1.0f);
		TestTrue(TEXT("nor a fog under an overcast"), W.SkySubsystem->GetGlory() < 0.01f);

		// Over the clouds' base, looking down on them: the overcast below does not hide the sun from their tops.
		W.Clock->ReportViewLocation(FVector(0.0, 0.0, Style->CloudLayerHeight + 150000.0), true);
		W.Hold(0.0f, 0.0f, 0.9f, 1.0f);
		TestTrue(FString::Printf(TEXT("on a sea of clouds below (%.3f)"), W.SkySubsystem->GetGloryOnClouds()), W.SkySubsystem->GetGloryOnClouds() > 0.9f);
		W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
		TestEqual(TEXT("no clouds below, none"), W.SkySubsystem->GetGlory(), 0.0f);
	}
	{
		FOpticsWorld W(FDateTime(2026, 7, 20, 23, 0, 0), 35.68, 139.69, 9.0f);
		if (TestTrue(TEXT("summer night world"), W.IsValid()))
		{
			const UDreamSkyStyle* Style = W.Sky->GetEffectiveStyle();
			W.Clock->ReportViewLocation(FVector(0.0, 0.0, Style->CloudLayerHeight + 150000.0), true);
			W.Hold(0.0f, 0.0f, 0.9f, 1.0f);
			const bool bMoonUp = W.SkySubsystem->GetLighting().bMainLightIsMoon && W.SkySubsystem->GetLighting().MainLightDirection.Z > 0.05;
			if (!bMoonUp)
			{
				TestEqual(TEXT("no light up, no glory"), W.SkySubsystem->GetGlory(), 0.0f);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkySunPillarTest, "DreamSky.Optics.SunPillar", DreamSky::OpticsTests::Flags)
bool FDreamSkySunPillarTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;

	// The style's rules on their own: (the light's height, high cover, temperature, fog, snow, cloud cover).
	const FDreamSkySunPillar Rules;
	TestTrue(TEXT("on by default: the air's own light"), Rules.bEnabled);
	TestNearlyEqual(TEXT("a low sun in the diamond dust of a frozen clear morning"), Rules.Evaluate(2.0f, 0.0f, -30.0f, 0.0f, 0.0f, 0.0f), 1.0f, 1e-4f);
	TestNearlyEqual(TEXT("a low sun through a sheet of ice cloud, whatever the cold"), Rules.Evaluate(2.0f, 0.9f, 10.0f, 0.0f, 0.0f, 0.3f), 1.0f, 1e-4f);
	TestNearlyEqual(TEXT("a cold fog"), Rules.Evaluate(2.0f, 0.0f, -12.0f, 1.0f, 0.0f, 0.3f), 1.0f, 1e-4f);
	TestNearlyEqual(TEXT("light snow"), Rules.Evaluate(2.0f, 0.0f, -12.0f, 0.0f, 0.5f, 0.3f), 1.0f, 1e-4f);
	TestEqual(TEXT("a warm fog has no ice"), Rules.Evaluate(2.0f, 0.0f, 5.0f, 1.0f, 0.0f, 0.3f), 0.0f);
	TestEqual(TEXT("clear cold air without fog, snow or diamond dust has none"), Rules.Evaluate(2.0f, 0.0f, -8.0f, 0.0f, 0.0f, 0.0f), 0.0f);
	TestEqual(TEXT("the light too high"), Rules.Evaluate(20.0f, 0.9f, -30.0f, 1.0f, 0.0f, 0.0f), 0.0f);
	TestNearlyEqual(TEXT("it lingers just after sunset"), Rules.Evaluate(-2.0f, 0.9f, -30.0f, 1.0f, 0.0f, 0.0f), 1.0f, 1e-4f);
	TestEqual(TEXT("and is gone once the light is well down"), Rules.Evaluate(-7.0f, 0.9f, -30.0f, 1.0f, 0.0f, 0.0f), 0.0f);
	TestEqual(TEXT("a closing overcast hides the light"), Rules.Evaluate(2.0f, 0.9f, -30.0f, 1.0f, 0.0f, 1.0f), 0.0f);
	FDreamSkySunPillar Off;
	Off.bEnabled = false;
	TestEqual(TEXT("off"), Off.Evaluate(2.0f, 0.9f, -30.0f, 1.0f, 0.0f, 0.0f), 0.0f);

	// A world: a winter sunrise in a cold fog shows it, and the dome is told to draw it.
	FOpticsWorld W(FDateTime(2026, 1, 20, 7, 0, 0), 35.68, 139.69, 9.0f);
	if (!TestTrue(TEXT("winter morning world"), W.IsValid()))
	{
		return false;
	}
	FDreamWorldEnvironment Env;
	Env.bActive = true;
	Env.Temperature = -12.0f;
	Env.Fog = 0.9f;
	Env.CloudCoverage = 0.2f;
	W.Clock->SetEnvironment(Env);
	W.Clock->Tick(0.5f);
	if (W.Clock->GetEnvironment().Temperature != -12.0f)
	{
		AddWarning(TEXT("the world's weather was set over the test's: the pillar is not checked"));
		return true;
	}
	const float Elevation = FMath::RadiansToDegrees(FMath::Asin(float(W.SkySubsystem->GetLighting().MainLightDirection.Z)));
	if (!TestTrue(FString::Printf(TEXT("the sun low (%.1f degrees)"), Elevation), Elevation > -1.0f && Elevation < 3.0f))
	{
		return false;
	}
	TestTrue(FString::Printf(TEXT("a pillar over the low sun (%.3f)"), W.SkySubsystem->GetSunPillar()), W.SkySubsystem->GetSunPillar() > 0.85f);
	TestTrue(TEXT("the dome is told to draw it"), W.Parameter(DreamSky::Names::MPC_SunPillar).R > 0.0f);
	Env.Temperature = 8.0f;
	for (int32 Step = 0; Step < 20; ++Step)
	{
		W.Clock->SetEnvironment(Env);
		W.Clock->Tick(0.5f);
	}
	// (A mild fog brings no ice: what shows is the high cloud's alone, whatever cover the sky has there.)
	const float High = W.SkySubsystem->GetLook().HighCover;
	const float Light = FMath::RadiansToDegrees(FMath::Asin(float(W.SkySubsystem->GetLighting().MainLightDirection.Z)));
	const float HighOnly = W.Sky->GetEffectiveStyle()->SunPillar.Evaluate(Light, High, 8.0f, 0.0f, 0.0f, 0.2f);
	TestNearlyEqual(FString::Printf(TEXT("a mild fog adds none (%.1f C, high cover %.2f)"), W.Clock->GetEnvironment().Temperature, High),
		W.SkySubsystem->GetSunPillar(), HighOnly, 1e-3f);
	if (HighOnly <= 0.0f)
	{
		TestEqual(TEXT("nor is drawn"), W.Parameter(DreamSky::Names::MPC_SunPillar).R, 0.0f);
	}
	return true;
}

#endif
