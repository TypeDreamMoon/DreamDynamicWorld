// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldParameters.h"
#include "DreamWorldQuality.h"
#include "DreamWorldTestVariables.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSkyFogTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/**
	 * Sets a console variable for the test's length, then puts it back -- at the priority it was set by, so the quality
	 * levels can still set it after (a higher one would shut them out).
	 */
	struct FScopedCVar
	{
		IConsoleVariable* Var = nullptr;
		FString Old;
		EConsoleVariableFlags By = ECVF_SetByConstructor;
		FScopedCVar(const TCHAR* Name, const TCHAR* Value)
		{
			Var = IConsoleManager::Get().FindConsoleVariable(Name);
			if (Var)
			{
				Old = Var->GetString();
				By = EConsoleVariableFlags(Var->GetFlags() & ECVF_SetByMask);
				Var->Set(Value, By);
			}
		}
		~FScopedCVar()
		{
			if (Var)
			{
				Var->Set(*Old, By);
			}
		}
	};
}

// A fog weather thickens the height fog, and the engine's volumetric fog takes its extinction from that same density
// (FogDensity x VolumetricFogExtinctionScale): a lamp's or a car's light cone in a fog is drawn by the engine, as thick
// as the weather made the air.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyFogVolumetricTest, "DreamSky.Fog.WeatherThickensVolumetricFog", DreamSkyFogTests::Flags)
bool FDreamSkyFogVolumetricTest::RunTest(const FString& Parameters)
{
	const UDreamSkyStyle* Style = UDreamSkySubsystem::GetDefaultStyle();
	if (!TestNotNull(TEXT("default style"), Style))
	{
		return false;
	}
	FDreamCelestialSettings Settings;
	const double Night = DreamWorld::Celestial::FromDateTime(FDateTime(2026, 11, 21, 22, 0, 0));
	const FDreamSkyLighting Base = Style->EvaluateLighting(DreamWorld::Celestial::Evaluate(Settings, Night));

	auto Weathered = [Style, &Base](float Fog)
	{
		FDreamWorldEnvironment Env;
		Env.bActive = true;
		Env.Fog = Fog;
		FDreamSkyLighting L = Base;
		FDreamSkyLook Look;
		Style->ApplyWeather(Env, L, Look);
		return L;
	};
	const FDreamSkyLighting Clear = Weathered(0.0f);
	const FDreamSkyLighting Light = Weathered(0.3f);
	const FDreamSkyLighting Bank = Weathered(1.0f);
	TestTrue(TEXT("a clear night has some haze"), Clear.FogDensity > 0.0f);
	TestNearlyEqual(TEXT("a fog bank: the clear air's density times WeatherFogScale"), Bank.FogDensity, Clear.FogDensity * Style->WeatherFogScale, 1e-3f * Bank.FogDensity);
	// Squared: a little fog only a little thicker.
	const float LightScale = FMath::Lerp(1.0f, Style->WeatherFogScale, 0.09f);
	TestNearlyEqual(TEXT("a light fog by the square of its amount"), Light.FogDensity, Clear.FogDensity * LightScale, 1e-3f * Light.FogDensity);
	// What the engine's volumetric fog sees: extinction per cm = FogDensity / 1000; a fog bank closes within a few metres.
	const float MeanFreePath = 1000.0f / FMath::Max(Bank.FogDensity, 1e-6f);
	TestTrue(FString::Printf(TEXT("a fog bank's light goes %.0f cm (a lamp's cone reads within 10 m)"), MeanFreePath), MeanFreePath < 1000.0f);

	// The actor hands that density to its height fog, with volumetric fog on where the quality has it on.
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamSky* Sky = World->SpawnActor<ADreamSky>(Params);
	if (!TestNotNull(TEXT("sky actor"), Sky) || !TestNotNull(TEXT("its height fog"), Sky->HeightFog.Get()))
	{
		return false;
	}
	{
		DreamSkyFogTests::FScopedCVar On(TEXT("DreamSky.VolumetricFog"), TEXT("1"));
		Sky->RefreshOverrides();
		TestTrue(TEXT("volumetric fog on when asked"), Sky->HeightFog->bEnableVolumetricFog != 0);
		TestTrue(TEXT("its extinction follows the height fog's density (scale above zero)"), Sky->HeightFog->VolumetricFogExtinctionScale > 0.0f);
		Sky->ApplyLighting(Bank, *Style, true);
		TestNearlyEqual(TEXT("the height fog takes the fog bank's density"), Sky->HeightFog->FogDensity, Bank.FogDensity, 1e-3f * Bank.FogDensity);
		Sky->ApplyLighting(Clear, *Style, true);
		TestNearlyEqual(TEXT("and the clear night's again"), Sky->HeightFog->FogDensity, Clear.FogDensity, 1e-3f * FMath::Max(Clear.FogDensity, 1e-4f));
	}
	{
		DreamSkyFogTests::FScopedCVar Off(TEXT("DreamSky.VolumetricFog"), TEXT("0"));
		Sky->RefreshOverrides();
		TestTrue(TEXT("off where the quality turns it off"), Sky->HeightFog->bEnableVolumetricFog == 0);
	}
	return true;
}

// The volumetric fog by the quality levels: off at low and medium, on from high; a level set while playing takes at the
// next frame (not the next load); a project's own choice in the sky's ambient overrides wins over the level's.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyFogQualityTest, "DreamSky.Fog.VolumetricByQuality", DreamSkyFogTests::Flags)
bool FDreamSkyFogQualityTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* Setting = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.VolumetricFog"));
	const UDreamSkyStyle* Style = UDreamSkySubsystem::GetDefaultStyle();
	if (!TestNotNull(TEXT("DreamSky.VolumetricFog"), Setting) || !TestNotNull(TEXT("default style"), Style))
	{
		return false;
	}
	// (The override is put back by code: its variable then back to the priority it was found at, after.)
	DreamWorld::Tests::FScopedVariables Variables;
	Variables.Hold(TEXT("r.DreamWorld.Quality"));
	const int32 Saved = UDreamWorldQuality::GetQualityOverride();
	ON_SCOPE_EXIT
	{
		UDreamWorldQuality::SetQualityOverride(Saved);
		UDreamWorldQuality::Apply(true);
	};
	const TCHAR* Names[] = { TEXT("low"), TEXT("medium"), TEXT("high"), TEXT("epic"), TEXT("cinematic") };
	for (int32 Level = 0; Level < 5; ++Level)
	{
		UDreamWorldQuality::SetQualityOverride(Level);
		UDreamWorldQuality::Apply();
		TestEqual(*FString::Printf(TEXT("%s: volumetric fog %s"), Names[Level], Level >= 2 ? TEXT("on") : TEXT("off")), Setting->GetInt(), Level >= 2 ? 1 : 0);
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamSky* Sky = World->SpawnActor<ADreamSky>(Params);
	if (!TestNotNull(TEXT("sky actor"), Sky) || !TestNotNull(TEXT("its height fog"), Sky->HeightFog.Get()))
	{
		return false;
	}
	FDreamCelestialSettings Settings;
	const FDreamSkyLighting Night = Style->EvaluateLighting(DreamWorld::Celestial::Evaluate(Settings, DreamWorld::Celestial::FromDateTime(FDateTime(2026, 11, 21, 22, 0, 0))));
	// High, then medium while playing: the next frame's lighting takes it.
	UDreamWorldQuality::SetQualityOverride(2);
	UDreamWorldQuality::Apply();
	Sky->ApplyLighting(Night, *Style, true);
	TestTrue(TEXT("high: the sky's fog has volumetric fog"), Sky->HeightFog->bEnableVolumetricFog != 0);
	UDreamWorldQuality::SetQualityOverride(1);
	UDreamWorldQuality::Apply();
	Sky->ApplyLighting(Night, *Style, false);
	TestTrue(TEXT("medium, set while playing: off at the next frame"), Sky->HeightFog->bEnableVolumetricFog == 0);
	UDreamWorldQuality::SetQualityOverride(3);
	UDreamWorldQuality::Apply();
	Sky->ApplyLighting(Night, *Style, false);
	TestTrue(TEXT("epic, set while playing: on again"), Sky->HeightFog->bEnableVolumetricFog != 0);
	// The project's own choice wins over the level's, either way.
	Sky->AmbientOverrides.bOverride_VolumetricFog = true;
	Sky->AmbientOverrides.bVolumetricFog = false;
	Sky->RefreshOverrides();
	Sky->ApplyLighting(Night, *Style, false);
	TestTrue(TEXT("the overrides' off over epic's on"), Sky->HeightFog->bEnableVolumetricFog == 0);
	UDreamWorldQuality::SetQualityOverride(0);
	UDreamWorldQuality::Apply();
	Sky->AmbientOverrides.bVolumetricFog = true;
	Sky->RefreshOverrides();
	Sky->ApplyLighting(Night, *Style, false);
	TestTrue(TEXT("the overrides' on over low's off"), Sky->HeightFog->bEnableVolumetricFog != 0);
	return true;
}

#endif
