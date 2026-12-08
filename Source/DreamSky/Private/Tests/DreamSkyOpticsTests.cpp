// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyCloudRenderer.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldSettings.h"
#include "DreamWorldSubsystem.h"

#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSky::OpticsTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/**
	 * A world with a sky, its clock at Date and Latitude (realistic), stopped. The rarer optics each show whenever the air
	 * allows them (not drawn for the day: what they need of the air is what these test).
	 */
	struct FOpticsWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamSkySubsystem* SkySubsystem = nullptr;
		ADreamSky* Sky = nullptr;
		IConsoleVariable* Days = nullptr;
		FString DaysWas;

		FOpticsWorld(const FDateTime& Date, double Latitude, double Longitude, float UtcOffset, float RunningDayMinutes = 0.0f)
		{
			Days = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.OpticsDays"));
			if (Days)
			{
				DaysWas = Days->GetString();
				Days->Set(0, ECVF_SetByCode);
			}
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
			Config.bAnimate = RunningDayMinutes > 0.0f;
			Config.DayLengthMinutes = RunningDayMinutes > 0.0f ? RunningDayMinutes : Config.DayLengthMinutes;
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
			if (Days)
			{
				Days->Set(*DaysWas, ECVF_SetByCode);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyHorizonRefractionTest, "DreamSky.Optics.HorizonRefraction", DreamSky::OpticsTests::Flags)
bool FDreamSkyHorizonRefractionTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;

	// The air's own: some half a degree on the horizon, a tenth of one at ten degrees up, next to none overhead; the disk
	// some 0.85 of its width tall on the horizon, round again high up.
	const float OnHorizon = FDreamSkyHorizonRefraction::Refraction(0.0f);
	TestTrue(FString::Printf(TEXT("about half a degree on the horizon (%.3f)"), OnHorizon), OnHorizon > 0.45f && OnHorizon < 0.52f);
	TestTrue(FString::Printf(TEXT("more just under it (%.3f)"), FDreamSkyHorizonRefraction::Refraction(-0.5f)), FDreamSkyHorizonRefraction::Refraction(-0.5f) > OnHorizon);
	TestNearlyEqual(TEXT("a tenth of a degree at ten degrees up"), FDreamSkyHorizonRefraction::Refraction(10.0f), 0.09f, 0.01f);
	TestTrue(TEXT("next to none overhead"), FDreamSkyHorizonRefraction::Refraction(80.0f) < 0.005f);
	const float Squashed = FDreamSkyHorizonRefraction::Flattening(0.0f);
	TestTrue(FString::Printf(TEXT("squashed on the horizon (%.3f)"), Squashed), Squashed > 0.8f && Squashed < 0.9f);
	TestTrue(FString::Printf(TEXT("more so as it sets (%.3f)"), FDreamSkyHorizonRefraction::Flattening(-0.5f)), FDreamSkyHorizonRefraction::Flattening(-0.5f) < Squashed);
	TestTrue(TEXT("round high up"), FDreamSkyHorizonRefraction::Flattening(30.0f) > 0.995f);
	TestTrue(TEXT("no runaway well under the horizon"), FMath::IsFinite(FDreamSkyHorizonRefraction::Refraction(-20.0f)) && FDreamSkyHorizonRefraction::Refraction(-20.0f) < 1.0f);

	// The style's: as much of it as it says, none when off.
	FDreamSkyHorizonRefraction Rules;
	TestNearlyEqual(TEXT("the air's own lift by default"), Rules.Evaluate(0.0f).X, OnHorizon, 1e-5f);
	TestNearlyEqual(TEXT("and its squash"), Rules.Evaluate(0.0f).Y, Squashed, 1e-5f);
	Rules.Lift = 2.0f;
	Rules.Squash = 2.0f;
	TestNearlyEqual(TEXT("twice the lift"), Rules.Evaluate(0.0f).X, 2.0f * OnHorizon, 1e-5f);
	TestNearlyEqual(TEXT("twice the squash"), Rules.Evaluate(0.0f).Y, 1.0f - 2.0f * (1.0f - Squashed), 1e-5f);
	Rules.bEnabled = false;
	TestTrue(TEXT("off: as it is"), Rules.Evaluate(0.0f).Equals(FVector2f(0.0f, 1.0f)));

	// A world: the setting sun's disk is told to the dome lifted and squashed; at noon, as it is.
	{
		FOpticsWorld W(FDateTime(2026, 1, 20, 16, 45, 0), 35.68, 139.69, 9.0f);
		if (!TestTrue(TEXT("winter sunset world"), W.IsValid()))
		{
			return false;
		}
		W.Clock->Tick(0.016f);
		const float Elevation = W.Clock->GetCelestial().SunElevation;
		const FLinearColor Air = W.Parameter(DreamSky::Names::MPC_DiskRefraction);
		const FVector2f Expected = W.Sky->GetEffectiveStyle()->HorizonRefraction.Evaluate(Elevation);
		TestNearlyEqual(FString::Printf(TEXT("the sun lifted (%.3f degrees at %.1f up)"), Air.R, Elevation), Air.R, Expected.X, 1e-4f);
		TestNearlyEqual(TEXT("and squashed"), Air.G, Expected.Y, 1e-4f);
		TestTrue(FString::Printf(TEXT("low enough to show it (%.1f degrees)"), Elevation), Elevation < 5.0f && Air.R > 0.15f && Air.G < 0.97f);
		W.Clock->SetTimeOfDay(12.0f);
		W.Clock->Tick(0.016f);
		const FLinearColor Noon = W.Parameter(DreamSky::Names::MPC_DiskRefraction);
		TestTrue(FString::Printf(TEXT("at noon next to nothing (%.4f, %.4f)"), Noon.R, Noon.G), Noon.R < 0.03f && Noon.G > 0.995f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyGreenFlashTest, "DreamSky.Optics.GreenFlash", DreamSky::OpticsTests::Flags)
bool FDreamSkyGreenFlashTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;

	// The style's rules: the last second or so before the upper edge is down (or the first after it shows), whatever
	// pace the sun keeps; clean air.
	const FDreamSkyGreenFlash Rules;
	TestFalse(TEXT("off by default: a project turns it on"), Rules.bEnabled);
	TestNearlyEqual(TEXT("a fifth of a second before it is gone"), Rules.Envelope(0.002f, -0.01f), 1.0f, 1e-4f);
	TestNearlyEqual(TEXT("as the first sliver shows"), Rules.Envelope(0.002f, 0.01f), 1.0f, 1e-4f);
	TestEqual(TEXT("five seconds before, not yet"), Rules.Envelope(0.05f, -0.01f), 0.0f);
	TestNearlyEqual(TEXT("the same at any pace: a fast clock's fifth of a second"), Rules.Envelope(0.2f, -1.0f), 1.0f, 1e-4f);
	TestEqual(TEXT("gone under the horizon"), Rules.Envelope(-0.01f, -0.01f), 0.0f);
	TestEqual(TEXT("a stopped clock shows none"), Rules.Envelope(0.002f, 0.0f), 0.0f);
	TestEqual(TEXT("clean air"), Rules.CleanAir(0.0f, 0.0f, 0.0f, 0.2f), 1.0f);
	TestEqual(TEXT("not in fog"), Rules.CleanAir(0.5f, 0.0f, 0.0f, 0.2f), 0.0f);
	TestEqual(TEXT("nor dust"), Rules.CleanAir(0.0f, 0.5f, 0.0f, 0.2f), 0.0f);
	TestEqual(TEXT("nor a haze"), Rules.CleanAir(0.0f, 0.0f, 0.5f, 0.2f), 0.0f);
	TestEqual(TEXT("nor under an overcast"), Rules.CleanAir(0.0f, 0.0f, 0.0f, 1.0f), 0.0f);

	// A world: a winter sunset over the sea, the clock running sixty times as fast. The flash comes once, as the sun's
	// last sliver goes, for about the style's seconds; the dome is told; and not over hills.
	auto Sunset = [](bool bSea, bool bOn, float& Peak, float& SecondsShown, float& DomePeak)
	{
		Peak = 0.0f;
		SecondsShown = 0.0f;
		DomePeak = 0.0f;
		FOpticsWorld W(FDateTime(2026, 1, 20, 16, 50, 0), 35.68, 139.69, 9.0f, 24.0f);
		if (!W.IsValid())
		{
			return false;
		}
		W.Sky->bSeaHorizon = bSea;
		// (The live style is the shared default: its switch put back after.)
		FDreamSkyGreenFlash& Live = W.Sky->GetEffectiveStyle()->GreenFlash;
		const bool bWas = Live.bEnabled;
		ON_SCOPE_EXIT { Live.bEnabled = bWas; };
		Live.bEnabled = bOn;
		FDreamWorldEnvironment Env;
		Env.bActive = true;
		Env.CloudCoverage = 0.1f;
		const float Step = 0.05f;
		for (int32 Tick = 0; Tick < 400; ++Tick)
		{
			W.Clock->SetEnvironment(Env);
			W.Clock->Tick(Step);
			const float Flash = W.SkySubsystem->GetGreenFlash();
			Peak = FMath::Max(Peak, Flash);
			SecondsShown += Flash > 0.5f ? Step : 0.0f;
			DomePeak = FMath::Max(DomePeak, W.Parameter(DreamSky::Names::MPC_GreenFlash).G);
		}
		return W.Clock->GetCelestial().SunElevation < -1.0f;
	};
	float Peak, Shown, Dome;
	if (!TestTrue(TEXT("the sun set within the run"), Sunset(true, true, Peak, Shown, Dome)))
	{
		return false;
	}
	TestTrue(FString::Printf(TEXT("a flash as the sun went over the sea (%.2f)"), Peak), Peak > 0.9f);
	TestTrue(FString::Printf(TEXT("for about a second (%.2f s)"), Shown), Shown > 0.3f && Shown < 1.5f);
	TestTrue(TEXT("the dome is told"), Dome > 0.0f);
	Sunset(false, true, Peak, Shown, Dome);
	TestEqual(TEXT("not over hills"), Peak, 0.0f);
	TestEqual(TEXT("nor drawn"), Dome, 0.0f);
	// (Off by default: none over the sea either, until a project turns it on.)
	Sunset(true, false, Peak, Shown, Dome);
	TestEqual(TEXT("the style's default: none over the sea"), Peak, 0.0f);
	TestEqual(TEXT("nor drawn"), Dome, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyMirageTest, "DreamSky.Optics.Mirage", DreamSky::OpticsTests::Flags)
bool FDreamSkyMirageTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;

	const FDreamSkyHeatHaze Rules;
	TestTrue(TEXT("the air's own: on by default"), Rules.bEnabled && Rules.Mirage > 0.0f);
	TestTrue(TEXT("only at a grazing angle"), Rules.MirageDegrees < 2.0f);
	TestTrue(TEXT("only far off"), Rules.MirageNearDistance > 20.0f && Rules.MirageFullDistance > Rules.MirageNearDistance);

	auto Air = [](FOpticsWorld& W, float Temperature, float Coverage, float Rain, float Wind)
	{
		FDreamWorldEnvironment Env;
		Env.bActive = true;
		Env.Temperature = Temperature;
		Env.CloudCoverage = Coverage;
		Env.Precipitation = Rain;
		Env.Wind = Wind;
		W.Clock->SetEnvironment(Env);
		W.Clock->Tick(0.016f);
		return W.SkySubsystem->GetMirage();
	};
	{
		FOpticsWorld W(FDateTime(2026, 7, 20, 13, 0, 0), 35.68, 139.69, 9.0f);
		if (!TestTrue(TEXT("summer noon world"), W.IsValid()))
		{
			return false;
		}
		const float Hot = Air(W, 38.0f, 0.0f, 0.0f, 0.0f);
		if (W.Clock->GetEnvironment().Temperature != 38.0f)
		{
			AddWarning(TEXT("the world's weather was set over the test's: the mirage is not checked"));
			return true;
		}
		TestTrue(FString::Printf(TEXT("a hot clear noon shows it (%.3f)"), Hot), Hot > 0.9f);
		TestEqual(TEXT("a mild day does not"), Air(W, 18.0f, 0.0f, 0.0f, 0.0f), 0.0f);
		const float Warm = Air(W, 28.0f, 0.0f, 0.0f, 0.0f);
		TestTrue(FString::Printf(TEXT("a warm sunny day already shows it, the sun heating the ground (%.3f)"), Warm), Warm > 0.5f);
		TestTrue(TEXT("nor an overcast"), Air(W, 38.0f, 1.0f, 0.0f, 0.0f) < 0.01f);
		TestTrue(TEXT("nor the rain"), Air(W, 38.0f, 0.3f, 1.0f, 0.0f) < 0.01f);
		const float Windy = Air(W, 38.0f, 0.0f, 0.0f, 1.0f);
		TestNearlyEqual(TEXT("the wind stirs the shimmer, not the hot ground's mirage"), Windy, Hot, 1e-3f);
		TestTrue(TEXT("while the shimmer drops"), W.SkySubsystem->GetHeatHaze() < 0.6f * Hot);
	}
	{
		FOpticsWorld W(FDateTime(2026, 7, 20, 23, 0, 0), 35.68, 139.69, 9.0f);
		if (TestTrue(TEXT("summer night world"), W.IsValid()))
		{
			TestEqual(TEXT("no sun, no mirage"), Air(W, 38.0f, 0.0f, 0.0f, 0.0f), 0.0f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyHaloFamilyTest, "DreamSky.Optics.Halo46AndArc", DreamSky::OpticsTests::Flags)
bool FDreamSkyHaloFamilyTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;

	// The circumzenithal arc: some 68 degrees up over a light 22 up, blue higher than red; none over a light past 32.
	const float Arc = UDreamSkyStyle::CircumzenithalArcElevation(22.0f);
	TestTrue(FString::Printf(TEXT("high over a light 22 degrees up (%.1f)"), Arc), Arc > 66.0f && Arc < 69.0f);
	TestTrue(TEXT("blue over red"), UDreamSkyStyle::CircumzenithalArcElevation(22.0f, 1.317f) > UDreamSkyStyle::CircumzenithalArcElevation(22.0f, 1.307f));
	TestTrue(TEXT("closing on the zenith as the light climbs"), UDreamSkyStyle::CircumzenithalArcElevation(30.0f) > Arc);
	TestTrue(TEXT("none over a light past 32 degrees"), UDreamSkyStyle::CircumzenithalArcElevation(33.0f) < 0.0f);
	TestTrue(TEXT("none under the horizon"), UDreamSkyStyle::CircumzenithalArcElevation(-1.0f) < 0.0f);
	TestTrue(TEXT("at its best some 22 up"), UDreamSkyStyle::CircumzenithalArcStrength(22.0f) > 0.95f);
	TestEqual(TEXT("gone by 32"), UDreamSkyStyle::CircumzenithalArcStrength(32.5f), 0.0f);
	TestTrue(TEXT("faint with the light low"), UDreamSkyStyle::CircumzenithalArcStrength(2.0f) < 0.15f);

	// A world: a summer morning with the sun some 15 to 28 degrees up under a sheet of high ice cloud draws both; without
	// the sheet, neither.
	FOpticsWorld W(FDateTime(2026, 7, 20, 6, 0, 0), 35.68, 139.69, 9.0f);
	if (!TestTrue(TEXT("summer morning world"), W.IsValid()))
	{
		return false;
	}
	float Hour = 5.5f;
	float Height = -90.0f;
	for (; Hour < 9.0f; Hour += 0.25f)
	{
		W.Clock->SetTimeOfDay(Hour);
		W.Clock->Tick(0.016f);
		Height = FMath::RadiansToDegrees(FMath::Asin(float(W.SkySubsystem->GetLighting().MainLightDirection.Z)));
		if (Height > 15.0f && Height < 28.0f)
		{
			break;
		}
	}
	if (!TestTrue(FString::Printf(TEXT("the sun some 15 to 28 degrees up (%.1f at %.2f)"), Height, Hour), Height > 15.0f && Height < 28.0f))
	{
		return false;
	}
	UDreamSkyStyle* Live = W.Sky->GetEffectiveStyle();
	const float HighCoverWas = Live->CloudHighCover;
	ON_SCOPE_EXIT { Live->CloudHighCover = HighCoverWas; };
	Live->CloudHighCover = 0.9f;
	W.Clock->Tick(0.016f);
	const FLinearColor Sheet = W.Parameter(DreamSky::Names::MPC_Halo3);
	TestNearlyEqual(FString::Printf(TEXT("a sheet of high cloud: the 46 degree halo (high cover %.2f, the 22 degree ring %.3f)"), W.SkySubsystem->GetLook().HighCover, W.Parameter(DreamSky::Names::MPC_Halo).R), Sheet.R, Live->Halos.Halo46, 1e-4f);
	TestTrue(FString::Printf(TEXT("and the circumzenithal arc (%.3f)"), Sheet.G), Sheet.G > 0.5f * Live->Halos.CircumzenithalArc);
	Live->CloudHighCover = 0.0f;
	W.Clock->Tick(0.016f);
	const FLinearColor Clear = W.Parameter(DreamSky::Names::MPC_Halo3);
	TestEqual(TEXT("no sheet: no 46"), Clear.R, 0.0f);
	TestEqual(TEXT("nor the arc"), Clear.G, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyIridescenceTest, "DreamSky.Optics.Iridescence", DreamSky::OpticsTests::Flags)
bool FDreamSkyIridescenceTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;

	const FDreamSkyIridescence Rules;
	TestTrue(TEXT("off by default (seldom seen, faint in the glare): a project turns it on"), !Rules.bEnabled && Rules.Intensity > 0.0f);
	TestTrue(TEXT("near the sun only"), Rules.Radius > 2.0f && Rules.Radius < 20.0f);
	{
		FOpticsWorld W(FDateTime(2026, 7, 20, 10, 0, 0), 35.68, 139.69, 9.0f);
		if (!TestTrue(TEXT("summer morning world"), W.IsValid()))
		{
			return false;
		}
		// (Turned on, as a project would.)
		UDreamSkyStyle* Live = W.Sky->GetEffectiveStyle();
		const bool bWas = Live->Iridescence.bEnabled;
		ON_SCOPE_EXIT { Live->Iridescence.bEnabled = bWas; };
		Live->Iridescence.bEnabled = true;
		W.Clock->Tick(0.016f);
		const FLinearColor Day = W.Parameter(DreamSky::Names::MPC_Iridescence);
		TestNearlyEqual(TEXT("the sun up: the clouds are told how strongly"), Day.R, W.Sky->GetEffectiveStyle()->Iridescence.Intensity, 1e-4f);
		TestNearlyEqual(TEXT("and how far from the sun"), Day.B, W.Sky->GetEffectiveStyle()->Iridescence.Radius, 1e-4f);
		// (The cloud renderer reads it after the funnels, as DreamSkyCloudRender.usf's P_Iridescence has it.)
		const TArray<FName>& Names = FDreamSkyCloudViewExtension::GetParameterNames();
		TestTrue(TEXT("the cloud renderer reads it at 40"), Names.Num() == FDreamSkyCloudViewExtension::NumParameters && Names.Num() >= 41 && Names[40] == DreamSky::Names::MPC_Iridescence);
		TestTrue(TEXT("and the flash's colour after it, at 41 (P_FlashColor)"), Names.Num() >= 42 && Names[41] == DreamSky::Names::MPC_FlashColor);
	}
	{
		FOpticsWorld W(FDateTime(2026, 7, 20, 23, 0, 0), 35.68, 139.69, 9.0f);
		if (TestTrue(TEXT("summer night world"), W.IsValid()))
		{
			W.Clock->Tick(0.016f);
			TestEqual(TEXT("no sun, none"), W.Parameter(DreamSky::Names::MPC_Iridescence).R, 0.0f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyAnticrepuscularTest, "DreamSky.Optics.AnticrepuscularRays", DreamSky::OpticsTests::Flags)
bool FDreamSkyAnticrepuscularTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;

	// The haze's light sent back: the shafts opposite the sun several times as bright as forward scattering alone gives,
	// those toward the sun as they were.
	// (Off by default -- faint, seldom seen -- and here at the strength a project would give it.)
	TestEqual(TEXT("off by default: a project turns it on"), FDreamSkyLightShafts().Backscatter, 0.0f);
	FDreamSkyLightShafts Shafts;
	Shafts.Backscatter = 0.3f;
	const float ForwardOnly = FDreamSkyLightShafts::ShaftPhase(-1.0f, Shafts.Anisotropy);
	TestTrue(FString::Printf(TEXT("opposite the sun several times brighter (%.3f against %.3f)"), Shafts.Phase(-1.0f), ForwardOnly), Shafts.Phase(-1.0f) > 3.0f * ForwardOnly);
	const float TowardSun = FDreamSkyLightShafts::ShaftPhase(1.0f, Shafts.Anisotropy);
	TestTrue(FString::Printf(TEXT("toward the sun as it was (%.3f against %.3f)"), Shafts.Phase(1.0f), TowardSun), FMath::Abs(Shafts.Phase(1.0f) / TowardSun - 1.0f) < 0.03f);
	TestTrue(TEXT("still brightest toward the sun"), Shafts.Phase(1.0f) > Shafts.Phase(-1.0f));
	TestTrue(TEXT("dimmest across the light"), Shafts.Phase(0.0f) < Shafts.Phase(-1.0f));
	FDreamSkyLightShafts None = Shafts;
	None.Backscatter = 0.0f;
	TestNearlyEqual(TEXT("none sent back: forward alone"), None.Phase(-1.0f), ForwardOnly, 1e-6f);
	// (The phase integrates to one over the sphere: a lobe's light, not more of it.)
	float Sum = 0.0f;
	for (int32 I = 0; I < 2000; ++I)
	{
		const float Cos = -1.0f + (float(I) + 0.5f) * (2.0f / 2000.0f);
		Sum += FDreamSkyLightShafts::ShaftPhase(Cos, -Shafts.BackAnisotropy) * 2.0f * PI * (2.0f / 2000.0f);
	}
	TestNearlyEqual(TEXT("the back lobe is a phase function"), Sum, 1.0f, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyPaintedSkySlotTest, "DreamSky.Optics.PaintedSkySlot", DreamSky::OpticsTests::Flags)
bool FDreamSkyPaintedSkySlotTest::RunTest(const FString& Parameters)
{
	// The reserved slot: empty by default (the style's own sky), and what the dome is to read once a painting is set.
	const UDreamSkyStyle* Default = GetDefault<UDreamSkyStyle>();
	TestFalse(TEXT("no painting by default"), Default->PaintedSky.IsSet());
	FVector4f Flow;
	TestEqual(TEXT("so it takes none of the sky"), Default->PaintedSky.DomeParameters(Flow).X, 0.0f);

	FDreamSkyPaintedSky Painted;
	Painted.Panorama = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture")));
	Painted.Coverage = 0.75f;
	Painted.Yaw = 190.0f;
	Painted.FlowStrength = 1.0f;
	Painted.FlowScale = 30.0f;
	TestTrue(TEXT("a painting set"), Painted.IsSet());
	const FVector4f Dome = Painted.DomeParameters(Flow);
	TestNearlyEqual(TEXT("as much of the sky as it says"), Dome.X, 0.75f, 1e-6f);
	TestNearlyEqual(TEXT("its turn unwound"), Dome.Z, FMath::DegreesToRadians(-170.0f), 1e-5f);
	TestNearlyEqual(TEXT("the flow's push in radians"), Dome.W, FMath::DegreesToRadians(1.0f), 1e-6f);
	TestNearlyEqual(TEXT("its swirls' size in radians"), Flow.Y, FMath::DegreesToRadians(30.0f), 1e-6f);
	Painted.Coverage = 0.0f;
	TestFalse(TEXT("no coverage: not set"), Painted.IsSet());
	return true;
}

// Where the style lets the rainbow show: under how high a light, through how much cloud, how soon after the rain begins.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyRainbowWindowTest, "DreamSky.Optics.RainbowWindow", DreamSky::OpticsTests::Flags)
bool FDreamSkyRainbowWindowTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::OpticsTests;
	const FDreamSkyRainbow Defaults;
	TestNearlyEqual(TEXT("it fades from the old sine (0.5)"), FMath::Sin(FMath::DegreesToRadians(Defaults.FadesAboveElevation)), 0.5f, 1.0e-6f);
	TestNearlyEqual(TEXT("it is gone at the old sine (0.67)"), FMath::Sin(FMath::DegreesToRadians(Defaults.GoneAboveElevation)), 0.67f, 1.0e-5f);
	TestTrue(TEXT("the old cloud cover and appearing"), Defaults.CloudCoverFrom == 0.55f && Defaults.CloudCoverFull == 0.95f && Defaults.AppearSeconds == 5.0f);

	// (A summer evening: the sun some 15 degrees up in the west.)
	FOpticsWorld W(FDateTime(2026, 7, 20, 17, 30, 0), 35.68, 139.69, 9.0f);
	if (!TestTrue(TEXT("summer evening world"), W.IsValid()))
	{
		return false;
	}
	UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
	W.Sky->Style = Style;
	W.Sky->RefreshOverrides();
	W.Hold(0.6f, 0.0f, 0.3f, 10.0f);
	if (W.Clock->GetEnvironment().Precipitation < 0.59f)
	{
		AddWarning(TEXT("the world's weather was set over the test's: the rainbow is not checked"));
		return true;
	}
	const float Shown = W.SkySubsystem->GetRainbow();
	TestTrue(FString::Printf(TEXT("a shower shows a bow (%.3f)"), Shown), Shown > 0.5f);

	// The light too high for this style's bow.
	Style->Rainbow.FadesAboveElevation = 5.0f;
	Style->Rainbow.GoneAboveElevation = 10.0f;
	W.Hold(0.6f, 0.0f, 0.3f, 1.0f);
	TestEqual(TEXT("gone above 10 degrees"), W.SkySubsystem->GetRainbow(), 0.0f);
	Style->Rainbow.FadesAboveElevation = 30.0f;
	Style->Rainbow.GoneAboveElevation = 42.067f;

	// A thin cover hiding the light.
	Style->Rainbow.CloudCoverFrom = 0.1f;
	Style->Rainbow.CloudCoverFull = 0.2f;
	W.Hold(0.6f, 0.0f, 0.3f, 1.0f);
	TestEqual(TEXT("hidden by a third of the sky's cloud"), W.SkySubsystem->GetRainbow(), 0.0f);
	Style->Rainbow.CloudCoverFrom = 0.55f;
	Style->Rainbow.CloudCoverFull = 0.95f;

	// Dry, then rain beginning: half a second in, the old five seconds' bow against one at once.
	auto AfterRainBegins = [&](float Seconds)
	{
		Style->Rainbow.AppearSeconds = Seconds;
		W.Hold(0.0f, 0.0f, 0.3f, 1200.0f);
		W.Hold(0.6f, 0.0f, 0.3f, 0.5f);
		return W.SkySubsystem->GetRainbow();
	};
	const float Slow = AfterRainBegins(5.0f);
	const float Quick = AfterRainBegins(0.05f);
	TestTrue(FString::Printf(TEXT("it comes up sooner (%.3f against %.3f)"), Quick, Slow), Quick > Slow + 0.1f);
	return true;
}

#endif
