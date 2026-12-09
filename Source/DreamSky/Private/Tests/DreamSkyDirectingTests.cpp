// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyCloudRenderer.h"
#include "DreamSkyDirecting.h"
#include "DreamSkyLayerLook.h"
#include "DreamSkyLensFlare.h"
#include "DreamSkyLensGlare.h"
#include "DreamSkyModifier.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldSettings.h"
#include "DreamWorldSubsystem.h"

#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "RHI.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSky::DirectingTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** A world with a sky of the test's own style, its clock stopped at Date at 35.7 N, 139.7 E (realistic), the
	 *  day's draw off. */
	struct FDirectingWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamSkySubsystem* SkySubsystem = nullptr;
		ADreamSky* Sky = nullptr;
		UDreamSkyStyle* Style = nullptr;
		IConsoleVariable* Days = nullptr;
		FString DaysWas;

		explicit FDirectingWorld(const FDateTime& Date)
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
			if (Sky)
			{
				Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
				Sky->Style = Style;
			}
			FDreamWorldClockConfig Config;
			Config.StartTime = Date;
			Config.bAnimate = false;
			Config.Celestial.Mode = EDreamCelestialMode::Realistic;
			Config.Celestial.Latitude = 35.68;
			Config.Celestial.Longitude = 139.69;
			Config.Celestial.UtcOffsetHours = 9.0f;
			if (Clock)
			{
				Clock->ApplyClockConfig(Config, true);
				Clock->Tick(0.016f);
			}
		}
		~FDirectingWorld()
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
		bool IsValid() const { return World && Clock && SkySubsystem && Sky && Style && Sky->GetEffectiveStyle() == Style; }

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingTiersTest, "DreamSky.Directing.Tiers", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingTiersTest::RunTest(const FString& Parameters)
{
	for (int32 Index = 0; Index < int32(EDreamSkyDirected::Num); ++Index)
	{
		const EDreamSkyDirected Effect = EDreamSkyDirected(Index);
		const FDreamSkyDirecting Real = FDreamSkyDirecting().Resolve(Effect);
		TestTrue(FString::Printf(TEXT("effect %d: the realistic tier changes nothing"), Index), Real.IsPhysical());
		for (float X : { 0.0f, 0.03f, 0.25f, 0.5f, 0.9f, 1.0f })
		{
			TestEqual(FString::Printf(TEXT("effect %d: the realistic gate is the world's (%.2f)"), Index, X), Real.Gate(X), X);
		}
		TestFalse(FString::Printf(TEXT("effect %d: the artistic tier changes something"), Index),
			FDreamSkyDirecting::Preset(Effect, EDreamSkyEffectMode::Art).IsPhysical());
		TestFalse(FString::Printf(TEXT("effect %d: the enhanced tier changes something"), Index),
			FDreamSkyDirecting::Preset(Effect, EDreamSkyEffectMode::Enhanced).IsPhysical());
	}

	// The rainbow's tiers: enhanced still needs some rain, artistic none.
	const FDreamSkyDirecting Enhanced = FDreamSkyDirecting::Preset(EDreamSkyDirected::Rainbow, EDreamSkyEffectMode::Enhanced);
	TestEqual(TEXT("enhanced: no rain, no bow"), Enhanced.Gate(0.0f), 0.0f);
	TestNearlyEqual(TEXT("enhanced: a light shower as a heavier one"), Enhanced.Gate(0.1f), 0.3f, 1e-5f);
	TestEqual(TEXT("enhanced: held at 1"), Enhanced.Gate(0.6f), 1.0f);
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::Rainbow, EDreamSkyEffectMode::Art);
	TestEqual(TEXT("artistic: on a clear day"), Art.Gate(0.0f), 1.0f);
	TestTrue(TEXT("artistic: still only with the light up"), Art.bKeepSeeable);

	// Custom: the fields as they are; the other tiers show their presets in them.
	FDreamSkyDirecting Custom;
	Custom.Mode = EDreamSkyEffectMode::Custom;
	Custom.Waive = 0.5f;
	Custom.Presence = 0.8f;
	Custom.Size = 2.0f;
	const FDreamSkyDirecting Resolved = Custom.Resolve(EDreamSkyDirected::Rainbow);
	TestEqual(TEXT("custom: its own size"), Resolved.Size, 2.0f);
	TestNearlyEqual(TEXT("custom: half waived toward its presence"), Resolved.Gate(0.2f), 0.5f, 1e-5f);
	FDreamSkyDirecting Shown;
	Shown.Mode = EDreamSkyEffectMode::Art;
	Shown.ShowPreset(EDreamSkyDirected::Moon);
	TestEqual(TEXT("an artistic tier shows its preset"), Shown.Size, FDreamSkyDirecting::Preset(EDreamSkyDirected::Moon, EDreamSkyEffectMode::Art).Size);
	Custom.ShowPreset(EDreamSkyDirected::Moon);
	TestEqual(TEXT("a custom tier's fields stay"), Custom.Size, 2.0f);

	// Blending (a modifier fading in): the numbers along the way, the frame at the halfway.
	const FDreamSkyDirecting Real;
	const FDreamSkyDirecting Quarter = FDreamSkyDirecting::Blend(Real, Art, 0.25f);
	TestNearlyEqual(TEXT("a quarter of the waive"), Quarter.Waive, 0.25f, 1e-5f);
	TestTrue(TEXT("before the halfway, the world's place"), Quarter.Frame == EDreamSkyPlaceFrame::Physical);
	const FDreamSkyDirecting ThreeQuarters = FDreamSkyDirecting::Blend(Real, Art, 0.75f);
	TestTrue(TEXT("past it, the directed place"), ThreeQuarters.Frame == EDreamSkyPlaceFrame::FromLight);
	TestEqual(TEXT("and its height"), ThreeQuarters.Elevation, Art.Elevation);
	TestTrue(TEXT("none of the way: as it was"), FDreamSkyDirecting::Blend(Real, Art, 0.0f).IsPhysical());

	// The bow's centre: the world's, turned as a bearing turns, held up.
	const FVector Away = FVector(1.0, 0.0, -0.8).GetSafeNormal();
	TestEqual(TEXT("the world's place: the point away from the light"), FDreamSkyRainbow::Centre(Away, Real), Away);
	const FVector Held = FDreamSkyRainbow::Centre(Away, Art);
	TestNearlyEqual(TEXT("held at -10 degrees"), Held.Z, FMath::Sin(FMath::DegreesToRadians(-10.0)), 1e-6);
	TestTrue(TEXT("its bearing kept"), Held.X > 0.9 && FMath::Abs(Held.Y) < 1e-6);
	FDreamSkyDirecting Turned = Art;
	Turned.Azimuth = 90.0f;
	const FVector East = FDreamSkyRainbow::Centre(Away, Turned);
	TestTrue(TEXT("turned a quarter, north to east (+x to +y)"), East.Y > 0.9 && FMath::Abs(East.X) < 1e-6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingRainbowTest, "DreamSky.Directing.Rainbow", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingRainbowTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	// (A clear summer noon: the sun far too high for a bow.)
	FDirectingWorld W(FDateTime(2026, 7, 13, 12, 0, 0));
	if (!TestTrue(TEXT("summer noon world"), W.IsValid()))
	{
		return false;
	}
	W.Hold(0.0f, 0.0f, 0.2f, 2.0f);
	if (W.Clock->GetEnvironment().Precipitation > 0.0f)
	{
		AddWarning(TEXT("the world's weather was set over the test's: the bow is not checked"));
		return true;
	}
	TestEqual(TEXT("realistic: no bow at a clear noon"), W.SkySubsystem->GetRainbow(), 0.0f);
	W.Style->Rainbow.Directing.Mode = EDreamSkyEffectMode::Enhanced;
	W.Hold(0.0f, 0.0f, 0.2f, 1.0f);
	TestEqual(TEXT("enhanced: still none without rain"), W.SkySubsystem->GetRainbow(), 0.0f);
	W.Style->Rainbow.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Hold(0.0f, 0.0f, 0.2f, 1.0f);
	const float Art = W.SkySubsystem->GetRainbow();
	TestTrue(FString::Printf(TEXT("artistic: a bow on a clear noon (%.3f)"), Art), Art > 0.9f);
	W.Hold(0.0f, 0.0f, 1.0f, 1.0f);
	TestTrue(FString::Printf(TEXT("artistic: the overcast not asked either (%.3f)"), W.SkySubsystem->GetRainbow()), W.SkySubsystem->GetRainbow() > 0.9f);

	// Back to the realistic tier, then a modifier directing it artistically as far as it has faded in.
	W.Style->Rainbow.Directing.Mode = EDreamSkyEffectMode::Real;
	W.Hold(0.0f, 0.0f, 0.2f, 1.0f);
	TestEqual(TEXT("realistic again: none"), W.SkySubsystem->GetRainbow(), 0.0f);
	UDreamSkyModifier* Picture = NewObject<UDreamSkyModifier>(GetTransientPackage());
	FDreamSkyDirectingOverride& Over = Picture->Settings.Directing.AddDefaulted_GetRef();
	Over.Effect = EDreamSkyDirected::Rainbow;
	Over.Directing.Mode = EDreamSkyEffectMode::Art;
	W.SkySubsystem->AddModifier(Picture, 0.0f);
	W.Hold(0.0f, 0.0f, 0.2f, 1.0f);
	TestTrue(TEXT("the modifier's tier in effect"), W.SkySubsystem->GetDirected(EDreamSkyDirected::Rainbow).Mode == EDreamSkyEffectMode::Art);
	TestTrue(FString::Printf(TEXT("the modifier's bow (%.3f)"), W.SkySubsystem->GetRainbow()), W.SkySubsystem->GetRainbow() > 0.9f);
	W.SkySubsystem->RemoveModifier(Picture, 0.0f);
	W.Hold(0.0f, 0.0f, 0.2f, 1.0f);
	TestTrue(TEXT("the modifier gone: the style's tier"), W.SkySubsystem->GetDirected(EDreamSkyDirected::Rainbow).Mode == EDreamSkyEffectMode::Real);
	TestEqual(TEXT("and no bow"), W.SkySubsystem->GetRainbow(), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingMoonTest, "DreamSky.Directing.Moon", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingMoonTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;

	// The pin on its own: opposite a sun as far below as it stands above, a full moon.
	{
		FDreamCelestialState State;
		State.SunDirection = DreamWorld::Celestial::DirectionFromAngles(-25.0, 300.0, 0.0);
		State.SunElevation = -25.0f;
		State.SunAzimuth = 300.0f;
		FDreamMoonPin Pin;
		Pin.Frame = FDreamMoonPin::EFrame::FromSun;
		Pin.Azimuth = 180.0f;
		Pin.Elevation = 25.0f;
		DreamWorld::Celestial::PinMoon(State, Pin, 0.0);
		TestNearlyEqual(TEXT("opposite the sun's bearing"), State.MoonAzimuth, 120.0f, 1e-3f);
		TestNearlyEqual(TEXT("25 degrees up"), State.MoonElevation, 25.0f, 1e-3f);
		TestNearlyEqual(TEXT("full"), State.MoonPhase, 0.5f, 1e-3f);
		TestNearlyEqual(TEXT("all lit"), State.MoonIllumination, 1.0f, 1e-4f);
		// (Some 40 degrees east of a setting sun -- a lower bearing --: a waxing crescent.)
		State.SunDirection = DreamWorld::Celestial::DirectionFromAngles(-2.0, 290.0, 0.0);
		State.SunElevation = -2.0f;
		State.SunAzimuth = 290.0f;
		Pin.Azimuth = -40.0f;
		Pin.Elevation = 10.0f;
		DreamWorld::Celestial::PinMoon(State, Pin, 0.0);
		TestTrue(FString::Printf(TEXT("waxing (%.3f)"), State.MoonPhase), State.MoonPhase > 0.05f && State.MoonPhase < 0.25f);
		Pin.Azimuth = 40.0f;
		DreamWorld::Celestial::PinMoon(State, Pin, 0.0);
		TestTrue(FString::Printf(TEXT("west of it, waning (%.3f)"), State.MoonPhase), State.MoonPhase > 0.75f && State.MoonPhase < 0.95f);
	}

	// (A winter night: the date's moon somewhere; the style takes it.)
	FDirectingWorld W(FDateTime(2026, 1, 20, 21, 0, 0));
	if (!TestTrue(TEXT("winter night world"), W.IsValid()))
	{
		return false;
	}
	W.Clock->Tick(0.0f);
	const FDreamCelestialState Dated = W.Clock->GetCelestial();
	const float DatedScale = W.SkySubsystem->GetLook().MoonDiskScale;
	TestFalse(TEXT("realistic: the moon held nowhere"), W.Clock->GetMoonPin().IsSet());

	W.Style->MoonDirecting.Mode = EDreamSkyEffectMode::Art;
	W.Clock->Tick(0.0f);
	const FDreamCelestialState& Held = W.Clock->GetCelestial();
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::Moon, EDreamSkyEffectMode::Art);
	TestNearlyEqual(TEXT("artistic: at its height"), Held.MoonElevation, Art.Elevation, 1e-3f);
	TestNearlyEqual(TEXT("opposite the sun's bearing"), FMath::Abs(FMath::FindDeltaAngleDegrees(Held.SunAzimuth, Held.MoonAzimuth)), 180.0f, 1e-2f);
	TestTrue(FString::Printf(TEXT("all but full (%.3f)"), Held.MoonPhase), FMath::Abs(Held.MoonPhase - 0.5f) < 0.1f);
	TestNearlyEqual(TEXT("its disk six times as large as there"), W.SkySubsystem->GetLook().MoonDiskScale, Art.Size * W.Style->EvaluateLook(Held).MoonDiskScale, 1e-4f);
	TestEqual(TEXT("no eclipse of the date's"), W.SkySubsystem->GetLook().LunarEclipse, 0.0f);
	TestTrue(TEXT("the moonlight from where it stands"), W.SkySubsystem->GetLighting().bMainLightIsMoon
		? W.SkySubsystem->GetLighting().MainLightDirection.Equals(Held.MoonDirection, 1e-3) : true);

	// Placed by the compass.
	W.Style->MoonDirecting.Mode = EDreamSkyEffectMode::Custom;
	W.Style->MoonDirecting.Frame = EDreamSkyPlaceFrame::Compass;
	W.Style->MoonDirecting.Azimuth = 90.0f;
	W.Style->MoonDirecting.Elevation = 30.0f;
	W.Style->MoonDirecting.Size = 1.0f;
	W.Clock->Tick(0.0f);
	TestNearlyEqual(TEXT("custom: due east"), W.Clock->GetCelestial().MoonAzimuth, 90.0f, 1e-3f);
	TestNearlyEqual(TEXT("30 degrees up"), W.Clock->GetCelestial().MoonElevation, 30.0f, 1e-3f);

	// Let go: the date's moon again, exactly.
	W.Style->MoonDirecting.Mode = EDreamSkyEffectMode::Real;
	W.Clock->Tick(0.0f);
	TestFalse(TEXT("realistic again: held nowhere"), W.Clock->GetMoonPin().IsSet());
	TestEqual(TEXT("the date's moon"), W.Clock->GetCelestial().MoonDirection, Dated.MoonDirection);
	TestEqual(TEXT("the date's phase"), W.Clock->GetCelestial().MoonPhase, Dated.MoonPhase);
	TestEqual(TEXT("the date's disk"), W.SkySubsystem->GetLook().MoonDiskScale, DatedScale);

	// By day: as large as the world's moon (the default), as directed, or not at all; the dusk takes it over.
	TestEqual(TEXT("no dusk with the sun up"), UDreamSkyStyle::MoonDusk(3.0f), 0.0f);
	TestEqual(TEXT("all dusk six degrees down"), UDreamSkyStyle::MoonDusk(-6.0f), 1.0f);
	const float Between = UDreamSkyStyle::MoonDusk(-2.0f);
	TestTrue(FString::Printf(TEXT("in between at the sunset (%.3f)"), Between), Between > 0.1f && Between < 0.9f);
	TestTrue(TEXT("the default: true size by day"), W.Style->MoonByDay == EDreamSkyMoonByDay::TrueSize);
	{
		FDirectingWorld Day(FDateTime(2026, 1, 3, 12, 0, 0));
		if (TestTrue(TEXT("winter noon world"), Day.IsValid()))
		{
			Day.Style->MoonDirecting.Mode = EDreamSkyEffectMode::Art;
			Day.Clock->Tick(0.0f);
			const FDreamCelestialState& Noon = Day.Clock->GetCelestial();
			const float TrueScale = Day.Style->EvaluateLook(Noon).MoonDiskScale;
			TestNearlyEqual(TEXT("true size at noon"), Day.SkySubsystem->GetLook().MoonDiskScale, TrueScale, 1e-4f);
			TestNearlyEqual(TEXT("still where it is directed"), Noon.MoonElevation, Art.Elevation, 1e-3f);
			Day.Style->MoonByDay = EDreamSkyMoonByDay::AsDirected;
			Day.Clock->Tick(0.0f);
			TestNearlyEqual(TEXT("as directed: six times"), Day.SkySubsystem->GetLook().MoonDiskScale, Art.Size * TrueScale, 1e-3f);
			Day.Style->MoonByDay = EDreamSkyMoonByDay::Hidden;
			Day.Clock->Tick(0.0f);
			TestTrue(TEXT("hidden: no disk"), Day.SkySubsystem->GetLook().MoonDisk.Equals(FLinearColor(0.0f, 0.0f, 0.0f, Day.SkySubsystem->GetLook().MoonDisk.A)));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingAuroraTest, "DreamSky.Directing.Aurora", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingAuroraTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using namespace DreamSky::Names;
	// (A clear winter night far from the pole: no aurora in the world.)
	FDirectingWorld W(FDateTime(2026, 1, 20, 23, 0, 0));
	if (!TestTrue(TEXT("winter night world"), W.IsValid()))
	{
		return false;
	}
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("realistic: none this far south"), W.Parameter(MPC_Aurora).R, 0.0f);
	W.Style->Aurora.Directing.Mode = EDreamSkyEffectMode::Enhanced;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("enhanced: still none where none would be"), W.Parameter(MPC_Aurora).R, 0.0f);
	W.Style->Aurora.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("artistic: present"), W.SkySubsystem->GetLook().Aurora, 1.0f);
	TestTrue(FString::Printf(TEXT("artistic: drawn (%.4f)"), W.Parameter(MPC_Aurora).R), FMath::Abs(W.Parameter(MPC_Aurora).R) > 0.0f);
	const FLinearColor North = W.Parameter(MPC_Aurora);
	TestTrue(TEXT("toward the pole, north"), North.B > 0.99f);

	// Placed by the compass: due east, its lower edge 30 degrees up.
	W.Style->Aurora.Directing.Mode = EDreamSkyEffectMode::Custom;
	W.Style->Aurora.Directing.Frame = EDreamSkyPlaceFrame::Compass;
	W.Style->Aurora.Directing.Azimuth = 90.0f;
	W.Style->Aurora.Directing.Elevation = 30.0f;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	const FLinearColor East = W.Parameter(MPC_Aurora);
	TestTrue(FString::Printf(TEXT("toward the east (%.3f, %.3f)"), East.B, East.A), East.A > 0.99f && FMath::Abs(East.B) < 1e-3f);
	TestNearlyEqual(TEXT("as far off as 30 degrees puts the lower edge"), W.Parameter(MPC_AuroraLow).A,
		W.Style->Aurora.LowerEdge / FMath::Tan(FMath::DegreesToRadians(30.0f)), 1e-2f);

	// Not by day, kept seeable.
	FDirectingWorld Day(FDateTime(2026, 1, 20, 12, 0, 0));
	if (TestTrue(TEXT("winter noon world"), Day.IsValid()))
	{
		Day.Style->Aurora.Directing.Mode = EDreamSkyEffectMode::Art;
		Day.Hold(0.0f, 0.0f, 0.0f, 1.0f);
		TestEqual(TEXT("artistic: not by day"), Day.Parameter(MPC_Aurora).R, 0.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingIceTest, "DreamSky.Directing.Ice", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingIceTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using namespace DreamSky::Names;

	// The pillar's rules on their own: a low sun in warm, clear air.
	const FDreamSkySunPillar Pillar;
	const FDreamSkyDirecting Real;
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::SunPillar, EDreamSkyEffectMode::Art);
	const FDreamSkyDirecting Enhanced = FDreamSkyDirecting::Preset(EDreamSkyDirected::SunPillar, EDreamSkyEffectMode::Enhanced);
	TestEqual(TEXT("realistic: no ice, no pillar"), Pillar.Evaluate(2.0f, 0.0f, 15.0f, 0.0f, 0.0f, 0.2f, &Real), 0.0f);
	TestEqual(TEXT("as with no directing"), Pillar.Evaluate(2.0f, 0.3f, -12.0f, 0.4f, 0.0f, 0.2f, &Real), Pillar.Evaluate(2.0f, 0.3f, -12.0f, 0.4f, 0.0f, 0.2f));
	TestEqual(TEXT("enhanced: still none without ice"), Pillar.Evaluate(2.0f, 0.0f, 15.0f, 0.0f, 0.0f, 0.2f, &Enhanced), 0.0f);
	TestTrue(TEXT("artistic: a pillar in the warm air"), Pillar.Evaluate(2.0f, 0.0f, 15.0f, 0.0f, 0.0f, 0.2f, &Art) > 0.5f);
	TestEqual(TEXT("artistic: not over a high sun"), Pillar.Evaluate(40.0f, 0.0f, 15.0f, 0.0f, 0.0f, 0.2f, &Art), 0.0f);

	// The halos in a clear sky (no high cloud): none, until directed.
	FDirectingWorld W(FDateTime(2026, 7, 13, 12, 0, 0));
	if (!TestTrue(TEXT("summer noon world"), W.IsValid()))
	{
		return false;
	}
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("realistic: no halo in a clear sky"), W.Parameter(MPC_Halo).R, 0.0f);
	W.Style->Halos.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	const float Halo = W.Parameter(MPC_Halo).R;
	TestNearlyEqual(TEXT("artistic: the 22 degree halo, brighter"), Halo, W.Style->Halos.Intensity * FDreamSkyDirecting::Preset(EDreamSkyDirected::Halos, EDreamSkyEffectMode::Art).Strength, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingMeteorsTest, "DreamSky.Directing.Meteors", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingMeteorsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using namespace DreamSky::Names;
	// (A clear night in March: no shower on the calendar.)
	FDirectingWorld W(FDateTime(2026, 3, 10, 23, 0, 0));
	if (!TestTrue(TEXT("March night world"), W.IsValid()))
	{
		return false;
	}
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	const FLinearColor Real = W.Parameter(MPC_Meteors);
	TestTrue(FString::Printf(TEXT("realistic: sporadic ones (%.3f)"), Real.R), Real.R > 0.0f);
	TestEqual(TEXT("realistic: no shower"), Real.G, 0.0f);
	const float Trail = W.Parameter(MPC_MeteorLook).A;

	W.Style->Meteors.Directing.Mode = EDreamSkyEffectMode::Enhanced;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestNearlyEqual(TEXT("enhanced: twice as many"), W.Parameter(MPC_Meteors).R, 2.0f * Real.R, 1e-4f);
	TestEqual(TEXT("enhanced: still no shower"), W.Parameter(MPC_Meteors).G, 0.0f);

	W.Style->Meteors.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::Meteors, EDreamSkyEffectMode::Art);
	const FLinearColor Shower = W.Parameter(MPC_Meteors);
	TestNearlyEqual(TEXT("artistic: thrice as many sporadic ones"), Shower.R, Art.Strength * Real.R, 1e-4f);
	TestTrue(FString::Printf(TEXT("artistic: a shower (%.3f)"), Shower.G), Shower.G > 0.0f);
	TestNearlyEqual(TEXT("its radiant 50 degrees up"), W.Parameter(MPC_MeteorRadiant).B, FMath::Sin(FMath::DegreesToRadians(Art.Elevation)), 1e-3f);
	TestNearlyEqual(TEXT("their trails longer"), W.Parameter(MPC_MeteorLook).A, Trail * Art.Size, 1e-4f);
	W.Hold(0.0f, 0.0f, 1.0f, 1.0f);
	TestNearlyEqual(TEXT("artistic: as many under an overcast"), W.Parameter(MPC_Meteors).R, Shower.R, 1e-4f);

	FDirectingWorld Day(FDateTime(2026, 3, 10, 12, 0, 0));
	if (TestTrue(TEXT("March noon world"), Day.IsValid()))
	{
		Day.Style->Meteors.Directing.Mode = EDreamSkyEffectMode::Art;
		Day.Hold(0.0f, 0.0f, 0.0f, 1.0f);
		TestEqual(TEXT("artistic: none by day"), Day.Parameter(MPC_Meteors).R + Day.Parameter(MPC_Meteors).G, 0.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingMilkyWayTest, "DreamSky.Directing.MilkyWay", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingMilkyWayTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using namespace DreamSky::Names;
	// (A full moon high on a winter night: the Milky Way washed out.)
	FDirectingWorld W(FDateTime(2026, 1, 3, 23, 0, 0));
	if (!TestTrue(TEXT("full moon night world"), W.IsValid()))
	{
		return false;
	}
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	const float Real = W.SkySubsystem->GetMilkyWayVisibility();
	const FLinearColor Pole = W.Parameter(MPC_StarPole);
	const FLinearColor Equinox = W.Parameter(MPC_StarEquinox);
	TestTrue(FString::Printf(TEXT("realistic: washed out by the moon (%.3f)"), Real), Real < 0.3f);
	W.Style->MilkyWay.Directing.Mode = EDreamSkyEffectMode::Enhanced;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	const float Enhanced = W.SkySubsystem->GetMilkyWayVisibility();
	TestTrue(FString::Printf(TEXT("enhanced: half as washed out (%.3f, %.3f)"), Enhanced, Real), Enhanced > 1.9f * Real && Enhanced <= 1.0f);
	TestTrue(TEXT("enhanced: the stars where they are"), W.Parameter(MPC_StarPole).Equals(Pole, 1e-6f));

	W.Style->MilkyWay.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestTrue(FString::Printf(TEXT("artistic: not washed out (%.3f)"), W.SkySubsystem->GetMilkyWayVisibility()), W.SkySubsystem->GetMilkyWayVisibility() > 0.99f);
	// (Its core where it is directed: the turned sphere's core, by the stars' own frame.)
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::MilkyWay, EDreamSkyEffectMode::Art);
	const FLinearColor P = W.Parameter(MPC_StarPole);
	const FLinearColor E = W.Parameter(MPC_StarEquinox);
	const FVector Z(P.R, P.G, P.B);
	const FVector X = (FVector(E.R, E.G, E.B) - Z * FVector::DotProduct(FVector(E.R, E.G, E.B), Z)).GetSafeNormal();
	const FVector Y = FVector::CrossProduct(X, Z);
	const double Ra = FMath::DegreesToRadians(266.405);
	const double Dec = FMath::DegreesToRadians(-28.936);
	const FVector Core = FMath::Cos(Dec) * (FMath::Cos(Ra) * X + FMath::Sin(Ra) * Y) + FMath::Sin(Dec) * Z;
	const FDreamCelestialState& Sky = W.Clock->GetCelestial();
	const FVector Toward = DreamWorld::Celestial::DirectionFromAngles(Art.Elevation, Sky.SunAzimuth + Art.Azimuth, W.Clock->GetCelestialSettings().NorthYaw);
	TestTrue(FString::Printf(TEXT("its core 40 degrees up, aside from the sun's bearing (%.4f)"), FVector::DotProduct(Core, Toward)), FVector::DotProduct(Core, Toward) > 0.9999);
	TestNearlyEqual(TEXT("the sphere only turned"), FVector(P.R, P.G, P.B).Size(), 1.0, 1e-4);

	W.Style->MilkyWay.Directing.Mode = EDreamSkyEffectMode::Real;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestTrue(TEXT("realistic again: the stars back"), W.Parameter(MPC_StarPole) == Pole && W.Parameter(MPC_StarEquinox) == Equinox);
	TestEqual(TEXT("and as washed out"), W.SkySubsystem->GetMilkyWayVisibility(), Real);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingGloryTest, "DreamSky.Directing.Glory", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingGloryTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	// (The day's draw: asked in the realistic tier only.)
	TestEqual(TEXT("realistic: the day's draw"), FDreamSkyDirecting::Preset(EDreamSkyDirected::Glory, EDreamSkyEffectMode::Real).Today(0.0f), 0.0f);
	TestEqual(TEXT("enhanced: any day"), FDreamSkyDirecting::Preset(EDreamSkyDirected::Glory, EDreamSkyEffectMode::Enhanced).Today(0.0f), 1.0f);
	TestEqual(TEXT("artistic: any day"), FDreamSkyDirecting::Preset(EDreamSkyDirected::Glory, EDreamSkyEffectMode::Art).Today(0.0f), 1.0f);

	// A summer noon in a thin fog: a little of a glory, twice as much enhanced; in clear air only in the artistic tier.
	FDirectingWorld W(FDateTime(2026, 7, 13, 12, 0, 0));
	if (!TestTrue(TEXT("summer noon world"), W.IsValid()))
	{
		return false;
	}
	W.Hold(0.0f, 0.4f, 0.0f, 1.0f);
	const float Real = W.SkySubsystem->GetGloryInFog();
	TestTrue(FString::Printf(TEXT("realistic: a little in a thin fog (%.3f)"), Real), Real > 0.05f && Real < 0.5f);
	W.Style->Glory.Directing.Mode = EDreamSkyEffectMode::Enhanced;
	W.Hold(0.0f, 0.4f, 0.0f, 1.0f);
	TestTrue(FString::Printf(TEXT("enhanced: at least twice as much (%.3f)"), W.SkySubsystem->GetGloryInFog()), W.SkySubsystem->GetGloryInFog() >= 1.999f * Real);
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("enhanced: none in clear air"), W.SkySubsystem->GetGloryInFog(), 0.0f);
	W.Style->Glory.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("artistic: in full in clear air"), W.SkySubsystem->GetGloryInFog(), 1.0f);
	W.Style->Glory.Directing.Mode = EDreamSkyEffectMode::Real;
	W.Hold(0.0f, 0.4f, 0.0f, 1.0f);
	TestEqual(TEXT("realistic again: as it was"), W.SkySubsystem->GetGloryInFog(), Real);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingIridescenceTest, "DreamSky.Directing.Iridescence", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingIridescenceTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using namespace DreamSky::Names;
	FDirectingWorld W(FDateTime(2026, 7, 13, 12, 0, 0));
	if (!TestTrue(TEXT("summer noon world"), W.IsValid()))
	{
		return false;
	}
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("off by default: none"), W.Parameter(MPC_Iridescence).R, 0.0f);
	W.Style->Iridescence.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("off by default: none in the artistic tier either"), W.Parameter(MPC_Iridescence).R, 0.0f);
	W.Style->Iridescence.Directing.Mode = EDreamSkyEffectMode::Real;
	W.Style->Iridescence.bEnabled = true;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	const FLinearColor Real = W.Parameter(MPC_Iridescence);
	TestTrue(FString::Printf(TEXT("on: the dome is told (%.3f)"), Real.R), Real.R > 0.0f);
	W.Style->Iridescence.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::Iridescence, EDreamSkyEffectMode::Art);
	TestNearlyEqual(TEXT("artistic: brighter"), W.Parameter(MPC_Iridescence).R, Real.R * Art.Strength, 1e-4f);
	TestNearlyEqual(TEXT("artistic: further from the sun"), W.Parameter(MPC_Iridescence).B, Real.B * Art.Size, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingNoctilucentTest, "DreamSky.Directing.Noctilucent", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingNoctilucentTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using namespace DreamSky::Names;
	// (A summer evening's deep twilight, too far south for them.)
	FDirectingWorld W(FDateTime(2026, 7, 13, 20, 0, 0));
	if (!TestTrue(TEXT("summer twilight world"), W.IsValid()))
	{
		return false;
	}
	const float Sun = W.Clock->GetCelestial().SunElevation;
	TestTrue(FString::Printf(TEXT("in the deep twilight (sun %.1f)"), Sun), Sun < -7.0f && Sun > -13.0f);
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("realistic: none this far south"), W.Parameter(MPC_Noctilucent).R, 0.0f);
	W.Style->Noctilucent.Directing.Mode = EDreamSkyEffectMode::Enhanced;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("enhanced: still none where none would be"), W.Parameter(MPC_Noctilucent).R, 0.0f);
	W.Style->Noctilucent.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("artistic: present"), W.SkySubsystem->GetLook().Noctilucent, 1.0f);
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::Noctilucent, EDreamSkyEffectMode::Art);
	TestNearlyEqual(TEXT("artistic: drawn, brighter"), W.Parameter(MPC_Noctilucent).R,
		W.Style->Noctilucent.Brightness * Art.Strength * UDreamSkyStyle::NoctilucentTwilight(Sun), 1e-5f);

	FDirectingWorld Night(FDateTime(2026, 7, 13, 23, 30, 0));
	if (TestTrue(TEXT("summer midnight world"), Night.IsValid()))
	{
		Night.Style->Noctilucent.Directing.Mode = EDreamSkyEffectMode::Art;
		Night.Hold(0.0f, 0.0f, 0.0f, 1.0f);
		TestEqual(TEXT("artistic: not out of the twilight"), Night.Parameter(MPC_Noctilucent).R, 0.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingGreenFlashTest, "DreamSky.Directing.GreenFlash", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingGreenFlashTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using namespace DreamSky::Names;
	// (A winter sunset run at a day an hour as twenty-four minutes: the flash's peak, and its band's depth drawn.)
	auto Sunset = [](EDreamSkyEffectMode Mode, bool bSea, float Dust, float& Peak, float& Band)
	{
		Peak = 0.0f;
		Band = 0.0f;
		FDirectingWorld W(FDateTime(2026, 1, 20, 16, 50, 0));
		if (!W.IsValid())
		{
			return false;
		}
		FDreamWorldClockConfig Config;
		Config.StartTime = FDateTime(2026, 1, 20, 16, 50, 0);
		Config.bAnimate = true;
		Config.DayLengthMinutes = 24.0f;
		Config.Celestial.Mode = EDreamCelestialMode::Realistic;
		Config.Celestial.Latitude = 35.68;
		Config.Celestial.Longitude = 139.69;
		Config.Celestial.UtcOffsetHours = 9.0f;
		W.Clock->ApplyClockConfig(Config, true);
		W.Sky->bSeaHorizon = bSea;
		W.Style->GreenFlash.bEnabled = true;
		W.Style->GreenFlash.Directing.Mode = Mode;
		FDreamWorldEnvironment Env;
		Env.bActive = true;
		Env.CloudCoverage = 0.1f;
		Env.Dust = Dust;
		for (int32 Tick = 0; Tick < 400; ++Tick)
		{
			W.Clock->SetEnvironment(Env);
			W.Clock->Tick(0.05f);
			if (W.SkySubsystem->GetGreenFlash() > Peak)
			{
				Peak = W.SkySubsystem->GetGreenFlash();
				Band = W.Parameter(MPC_GreenFlash).A;
			}
		}
		return W.Clock->GetCelestial().SunElevation < -1.0f;
	};
	float Peak = 0.0f, Band = 0.0f, Hazy = 0.0f, HazyBand = 0.0f;
	if (!TestTrue(TEXT("the sun set within the run"), Sunset(EDreamSkyEffectMode::Real, true, 0.0f, Peak, Band)))
	{
		return false;
	}
	TestTrue(FString::Printf(TEXT("realistic: over the sea in clean air (%.2f)"), Peak), Peak > 0.9f);
	const float RealBand = Band;
	Sunset(EDreamSkyEffectMode::Real, false, 0.0f, Peak, Band);
	TestEqual(TEXT("realistic: not over hills"), Peak, 0.0f);
	// (Dust enough to weaken it: the first of a few amounts that leaves some of it.)
	float Dust = 0.0f;
	FString Tried;
	for (const float Each : { 0.02f, 0.04f, 0.06f, 0.08f, 0.1f, 0.12f, 0.15f, 0.2f })
	{
		Sunset(EDreamSkyEffectMode::Real, true, Each, Hazy, HazyBand);
		Tried += FString::Printf(TEXT(" %.2f:%.2f"), Each, Hazy);
		if (Hazy > 0.05f && Hazy < 0.45f)
		{
			Dust = Each;
			break;
		}
	}
	if (TestTrue(FString::Printf(TEXT("realistic: weaker in some dusty air (dust:peak%s)"), *Tried), Dust > 0.0f))
	{
		Sunset(EDreamSkyEffectMode::Enhanced, true, Dust, Peak, Band);
		TestTrue(FString::Printf(TEXT("enhanced: stronger in that air (%.2f, %.2f)"), Peak, Hazy), Peak > 1.5f * Hazy);
	}
	Sunset(EDreamSkyEffectMode::Art, false, 0.6f, Peak, Band);
	TestTrue(FString::Printf(TEXT("artistic: over hills, in dusty air (%.2f)"), Peak), Peak > 0.9f);
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::GreenFlash, EDreamSkyEffectMode::Art);
	TestNearlyEqual(TEXT("artistic: a deeper band"), Band, FMath::Min(RealBand * Art.Size, 1.0f), 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingEclipseTest, "DreamSky.Directing.Eclipse", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingEclipseTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using namespace DreamSky::Names;
	const FDreamSkyDirecting Enhanced = FDreamSkyDirecting::Preset(EDreamSkyDirected::Eclipse, EDreamSkyEffectMode::Enhanced);
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::Eclipse, EDreamSkyEffectMode::Art);
	TestTrue(TEXT("no tier makes an eclipse"), Enhanced.Waive == 0.0f && Art.Waive == 0.0f);

	// A scripted solar eclipse at noon, nine tenths covered: the sky half way to its totality; enhanced all the way.
	{
		FDirectingWorld W(FDateTime(2026, 6, 21, 12, 0, 0));
		if (!TestTrue(TEXT("noon world"), W.IsValid()))
		{
			return false;
		}
		const FLinearColor Ring(W.Style->Eclipse.TotalityRing.R, W.Style->Eclipse.TotalityRing.G, W.Style->Eclipse.TotalityRing.B, 1.0f);
		UDreamSkyModifier* Eclipse = NewObject<UDreamSkyModifier>(GetTransientPackage());
		Eclipse->Settings.bOverride_SolarEclipse = true;
		Eclipse->Settings.SolarEclipse = 0.9f;
		W.SkySubsystem->SetModifierAlpha(Eclipse, 1.0f);
		W.Clock->Tick(0.016f);
		const FLinearColor RealHorizon = W.SkySubsystem->GetLook().Horizon;
		TestFalse(TEXT("realistic: not yet the ring"), RealHorizon.Equals(Ring, 1e-3f));
		TestEqual(TEXT("realistic: no stars yet"), W.Parameter(MPC_Stars).R < 0.99f, true);
		W.Style->Eclipse.Directing.Mode = EDreamSkyEffectMode::Enhanced;
		W.Clock->Tick(0.016f);
		TestTrue(TEXT("enhanced: the ring already"), W.SkySubsystem->GetLook().Horizon.Equals(Ring, 1e-4f));
		TestNearlyEqual(TEXT("enhanced: more stars out"), W.Parameter(MPC_Stars).A,
			1.0f - FMath::Min(W.Style->Eclipse.TotalityStars * Enhanced.Strength, 1.0f), 1e-4f);
		W.Style->Eclipse.Directing.Mode = EDreamSkyEffectMode::Real;
		Eclipse->Settings.SolarEclipse = 1.0f;
		W.Clock->Tick(0.016f);
		const float Corona = W.Parameter(MPC_Eclipse).A;
		TestTrue(FString::Printf(TEXT("realistic: the corona at totality (%.4f)"), Corona), Corona > 0.0f);
		W.Style->Eclipse.Directing.Mode = EDreamSkyEffectMode::Art;
		W.Clock->Tick(0.016f);
		TestNearlyEqual(TEXT("artistic: a brighter corona"), W.Parameter(MPC_Eclipse).A, Corona * Art.Strength, 1e-5f);
		TestEqual(TEXT("the moon on the sun as it was"), W.Parameter(MPC_Eclipse).R, 1.0f);
		W.Style->Eclipse.Directing.Mode = EDreamSkyEffectMode::Real;
		W.Clock->Tick(0.016f);
		TestEqual(TEXT("realistic again: as it was"), W.Parameter(MPC_Eclipse).A, Corona);
		W.SkySubsystem->SetModifierAlpha(Eclipse, 0.0f);
	}

	// The moon half in the umbra (a modifier's, the date's own eclipses off): its light half gone; enhanced, all of it.
	{
		FDirectingWorld W(FDateTime(2026, 3, 3, 20, 33, 0));
		if (!TestTrue(TEXT("night world"), W.IsValid()))
		{
			return false;
		}
		W.Style->Eclipse.bFromSunAndMoon = false;
		W.Clock->Tick(0.016f);
		const float Moon = W.SkySubsystem->GetLighting().MoonIlluminance;
		if (!TestTrue(FString::Printf(TEXT("the moon up and lighting (%.4f)"), Moon), Moon > 0.0f))
		{
			return false;
		}
		UDreamSkyModifier* Lunar = NewObject<UDreamSkyModifier>(GetTransientPackage());
		Lunar->Settings.bOverride_LunarEclipse = true;
		Lunar->Settings.LunarEclipse = 0.5f;
		W.SkySubsystem->SetModifierAlpha(Lunar, 1.0f);
		W.Clock->Tick(0.016f);
		const float Blood = FMath::Clamp(W.Style->Eclipse.BloodMoonLight, 0.0f, 1.0f);
		TestNearlyEqual(TEXT("realistic: half way to the copper"), W.SkySubsystem->GetLighting().MoonIlluminance,
			Moon * FMath::Lerp(1.0f, Blood, 0.5f), 1e-3f * Moon);
		const float Umbra = W.Parameter(MPC_LunarEclipse).R;
		W.Style->Eclipse.Directing.Mode = EDreamSkyEffectMode::Enhanced;
		W.Clock->Tick(0.016f);
		TestNearlyEqual(TEXT("enhanced: all the way"), W.SkySubsystem->GetLighting().MoonIlluminance, Moon * Blood, 1e-3f * Moon);
		TestEqual(TEXT("the umbra on the disk where it was"), W.Parameter(MPC_LunarEclipse).R, Umbra);
		W.SkySubsystem->SetModifierAlpha(Lunar, 0.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingHeatHazeTest, "DreamSky.Directing.HeatHaze", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingHeatHazeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	FDirectingWorld W(FDateTime(2026, 7, 20, 13, 0, 0));
	if (!TestTrue(TEXT("summer noon world"), W.IsValid()))
	{
		return false;
	}
	auto Air = [&W](float Temperature, float Coverage)
	{
		FDreamWorldEnvironment Env;
		Env.bActive = true;
		Env.Temperature = Temperature;
		Env.CloudCoverage = Coverage;
		W.Clock->SetEnvironment(Env);
		W.Clock->Tick(0.016f);
		return W.SkySubsystem->GetHeatHaze();
	};
	const float Real = Air(30.0f, 0.0f);
	if (W.Clock->GetEnvironment().Temperature != 30.0f)
	{
		AddWarning(TEXT("the world's weather was set over the test's: the heat haze is not checked"));
		return true;
	}
	TestTrue(FString::Printf(TEXT("realistic: some shimmer on a warm day (%.3f)"), Real), Real > 0.3f && Real < 0.7f);
	TestEqual(TEXT("realistic: none on a mild day"), Air(15.0f, 0.0f), 0.0f);
	TestEqual(TEXT("realistic: no mirage on a mild day"), W.SkySubsystem->GetMirage(), 0.0f);
	W.Style->HeatHaze.Directing.Mode = EDreamSkyEffectMode::Enhanced;
	const float Enhanced = Air(30.0f, 0.0f);
	TestTrue(FString::Printf(TEXT("enhanced: in full on the warm day (%.3f)"), Enhanced), Enhanced > 0.999f);
	TestEqual(TEXT("enhanced: still none on a mild day"), Air(15.0f, 0.0f), 0.0f);
	W.Style->HeatHaze.Directing.Mode = EDreamSkyEffectMode::Art;
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::HeatHaze, EDreamSkyEffectMode::Art);
	TestNearlyEqual(TEXT("artistic: on a mild sunny day"), Air(15.0f, 0.0f), Art.Presence, 1e-4f);
	TestNearlyEqual(TEXT("artistic: the mirage too"), W.SkySubsystem->GetMirage(), Art.Presence, 1e-4f);
	TestTrue(TEXT("artistic: not under an overcast"), Air(15.0f, 1.0f) < 0.01f);
	W.Style->HeatHaze.Directing.Mode = EDreamSkyEffectMode::Real;
	TestEqual(TEXT("realistic again: as it was"), Air(30.0f, 0.0f), Real);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDirectingLightPillarsTest, "DreamSky.Directing.LightPillars", DreamSky::DirectingTests::Flags)
bool FDreamSkyDirectingLightPillarsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	IConsoleVariable* Ice = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.LightPillars.Ice"));
	if (!TestNotNull(TEXT("the ice console variable"), Ice))
	{
		return false;
	}
	const FString IceWas = Ice->GetString();
	FDirectingWorld W(FDateTime(2026, 1, 20, 23, 0, 0));
	if (!TestTrue(TEXT("winter night world"), W.IsValid()))
	{
		Ice->Set(*IceWas, ECVF_SetByCode);
		return false;
	}
	auto Pillars = [&W](EDreamSkyEffectMode Mode)
	{
		const FDreamSkyDirecting D = FDreamSkyDirecting::Preset(EDreamSkyDirected::LightPillars, Mode);
		return DreamSky::LensGlare::PillarStrength(*W.Style, *W.Clock, &D);
	};
	const float Intensity = W.Style->LightPillars.Intensity;
	Ice->Set(0.4f, ECVF_SetByCode);
	TestNearlyEqual(TEXT("realistic: as the ice has them"), Pillars(EDreamSkyEffectMode::Real), Intensity * 0.4f, 1e-4f);
	TestEqual(TEXT("realistic: as with no directing"), Pillars(EDreamSkyEffectMode::Real), DreamSky::LensGlare::PillarStrength(*W.Style, *W.Clock));
	const FDreamSkyDirecting Enhanced = FDreamSkyDirecting::Preset(EDreamSkyDirected::LightPillars, EDreamSkyEffectMode::Enhanced);
	TestNearlyEqual(TEXT("enhanced: in thinner ice, brighter"), Pillars(EDreamSkyEffectMode::Enhanced), Intensity * Enhanced.Strength * 0.8f, 1e-4f);
	Ice->Set(0.0f, ECVF_SetByCode);
	TestEqual(TEXT("realistic: none with no ice"), Pillars(EDreamSkyEffectMode::Real), 0.0f);
	TestEqual(TEXT("enhanced: none with no ice"), Pillars(EDreamSkyEffectMode::Enhanced), 0.0f);
	const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected::LightPillars, EDreamSkyEffectMode::Art);
	TestNearlyEqual(TEXT("artistic: on any night"), Pillars(EDreamSkyEffectMode::Art), Intensity * Art.Strength * Art.Presence, 1e-4f);
	W.Clock->SetDateTime(FDateTime(2026, 1, 20, 12, 0, 0));
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("artistic: not by day"), Pillars(EDreamSkyEffectMode::Art), 0.0f);
	W.Style->LightPillars.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("the style's tier in effect"), W.SkySubsystem->GetDirected(EDreamSkyDirected::LightPillars).Size, Art.Size);
	Ice->Set(*IceWas, ECVF_SetByCode);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLooksResolveTest, "DreamSky.Looks.Resolve", DreamSky::DirectingTests::Flags)
bool FDreamSkyLooksResolveTest::RunTest(const FString& Parameters)
{
	const FDreamSkyLayerLooks Defaults;
	for (int32 Index = 0; Index < int32(EDreamSkyLayer::Num); ++Index)
	{
		TestEqual(FString::Printf(TEXT("layer %d: as the style by default"), Index), Defaults.Get(EDreamSkyLayer(Index)), EDreamSkyLayerLook::AsStyle);
	}
	TestFalse(TEXT("as the style: nothing set"), FDreamSkyLayerLooks::Resolve(EDreamSkyLayerLook::AsStyle, EDreamSkyCloudLook::Painted).IsSet());
	TestEqual(TEXT("the sky's"), FDreamSkyLayerLooks::Resolve(EDreamSkyLayerLook::FollowSky, EDreamSkyCloudLook::Painted).Get(EDreamSkyCloudLook::Toon),
		EDreamSkyCloudLook::Painted);
	TestEqual(TEXT("its own"), FDreamSkyLayerLooks::Resolve(EDreamSkyLayerLook::Realistic, EDreamSkyCloudLook::Painted).Get(EDreamSkyCloudLook::Toon),
		EDreamSkyCloudLook::Realistic);
	FDreamSkyLayerLooks Set;
	for (int32 Index = 0; Index < int32(EDreamSkyLayer::Num); ++Index)
	{
		Set.Set(EDreamSkyLayer(Index), EDreamSkyLayerLook::Painted);
		TestEqual(FString::Printf(TEXT("layer %d: set"), Index), Set.Get(EDreamSkyLayer(Index)), EDreamSkyLayerLook::Painted);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLooksCloudsTest, "DreamSky.Looks.Clouds", DreamSky::DirectingTests::Flags)
bool FDreamSkyLooksCloudsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	IConsoleVariable* Console = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.CloudRender.Look"));
	const FString ConsoleWas = Console ? Console->GetString() : FString();
	if (Console)
	{
		Console->Set(-1, ECVF_SetByCode);
	}
	FDirectingWorld W(FDateTime(2026, 7, 13, 12, 0, 0));
	if (!TestTrue(TEXT("summer noon world"), W.IsValid()))
	{
		return false;
	}
	W.Sky->CloudLook = EDreamSkyCloudLook::Toon;
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("as the style: the sky's look"), W.Sky->GetEffectiveCloudLook(), EDreamSkyCloudLook::Toon);
	W.Style->Looks.Clouds = EDreamSkyLayerLook::Realistic;
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("their own look"), W.Sky->GetEffectiveCloudLook(), EDreamSkyCloudLook::Realistic);
	TestEqual(TEXT("the sky's look as a whole as it was"), W.Sky->GetSkyLook(), EDreamSkyCloudLook::Toon);
	W.Style->Looks.Clouds = EDreamSkyLayerLook::FollowSky;
	W.Sky->CloudLook = EDreamSkyCloudLook::Painted;
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("following the sky's"), W.Sky->GetEffectiveCloudLook(), EDreamSkyCloudLook::Painted);

	// A modifier's look: from half way in (its alpha as set taking a tick to tell).
	W.Style->Looks.Clouds = EDreamSkyLayerLook::AsStyle;
	W.Sky->CloudLook = EDreamSkyCloudLook::Toon;
	UDreamSkyModifier* Modifier = NewObject<UDreamSkyModifier>(GetTransientPackage());
	FDreamSkyLayerLookOverride Over;
	Over.Layer = EDreamSkyLayer::Clouds;
	Over.Look = EDreamSkyLayerLook::Painted;
	Modifier->Settings.Looks.Add(Over);
	W.SkySubsystem->SetModifierAlpha(Modifier, 0.4f);
	W.Clock->Tick(0.016f);
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("a modifier under half way: the style's"), W.Sky->GetEffectiveCloudLook(), EDreamSkyCloudLook::Toon);
	W.SkySubsystem->SetModifierAlpha(Modifier, 0.6f);
	W.Clock->Tick(0.016f);
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("over half way: the modifier's"), W.Sky->GetEffectiveCloudLook(), EDreamSkyCloudLook::Painted);
	TestEqual(TEXT("the layer's look told"), W.SkySubsystem->GetLayerLook(EDreamSkyLayer::Clouds), EDreamSkyLayerLook::Painted);
	W.SkySubsystem->SetModifierAlpha(Modifier, 0.0f);
	W.Clock->Tick(0.016f);
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("gone: the style's again"), W.Sky->GetEffectiveCloudLook(), EDreamSkyCloudLook::Toon);
	if (Console)
	{
		Console->Set(*ConsoleWas, ECVF_SetByCode);
	}
	return true;
}

// The flat clouds, the stars, the aurora and the lens flare each in a look of their own; as the style, as they were.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLooksCloudLightTest, "DreamSky.Looks.CloudLight", DreamSky::DirectingTests::Flags)
bool FDreamSkyLooksCloudLightTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	FDirectingWorld W(FDateTime(2026, 7, 13, 12, 0, 0));
	if (!TestTrue(TEXT("summer noon world"), W.IsValid()))
	{
		return false;
	}
	// (A shadow the stylized looks draw lighter than the realistic one, so that a look's would show. Without a renderer
	// there is no shadow to compare: its checks are left out.)
	W.Style->StylizedCloudShadow = 0.4f;
	const bool bRenders = FApp::CanEverRender() && !GUsingNullRHI;
	if (!bRenders)
	{
		AddInfo(TEXT("No renderer (-nullrhi): the clouds draw no shadow, so its checks are left out."));
	}
	// What the sky light and the ground get of the clouds: the look they are lit by, the parameters they are drawn with
	// (both looks' packed, the panorama's and the clouds' as seen share them), their shadow.
	struct FLight
	{
		EDreamSkyCloudLook Look = EDreamSkyCloudLook::Realistic;
		TArray<FVector4f> Packed;
		FVector4f Shadow = FVector4f::Zero();
	};
	auto Read = [&W]()
	{
		W.Hold(0.0f, 0.0f, 0.5f, 1.0f);
		W.Sky->UpdateCloudShadow(FVector::ZeroVector);
		FLight Light;
		Light.Look = W.Sky->GetLightingCloudLook();
		FDreamSkyCloudLookParameters Parameters;
		W.Sky->GetCloudLookParameters(Parameters);
		Light.Packed.SetNumZeroed(FDreamSkyCloudViewExtension::NumLookParameters);
		FDreamSkyCloudViewExtension::PackLookParameters(Parameters, Light.Packed.GetData());
		Light.Shadow = W.Sky->GetCloudShadowPlacement();
		return Light;
	};
	for (const EDreamSkyCloudLook SkyLook : { EDreamSkyCloudLook::Realistic, EDreamSkyCloudLook::Toon, EDreamSkyCloudLook::Painted })
	{
		W.Sky->CloudLook = SkyLook;
		W.Style->Looks.Clouds = EDreamSkyLayerLook::AsStyle;
		const FLight AsStyle = Read();
		const FString Sky = UEnum::GetValueAsString(SkyLook);
		TestEqual(Sky + TEXT(": lit by the sky's look"), AsStyle.Look, SkyLook);
		for (const EDreamSkyLayerLook Own : { EDreamSkyLayerLook::Toon, EDreamSkyLayerLook::Realistic, EDreamSkyLayerLook::Painted })
		{
			W.Style->Looks.Clouds = Own;
			const FLight Light = Read();
			const FString Name = Sky + TEXT(", clouds ") + UEnum::GetValueAsString(Own);
			TestEqual(Name + TEXT(": drawn in their own look"), W.Sky->GetEffectiveCloudLook(),
				*FDreamSkyLayerLooks::Resolve(Own, SkyLook));
			TestEqual(Name + TEXT(": lit by the sky's"), Light.Look, AsStyle.Look);
			TestTrue(Name + TEXT(": the same parameters, to the bit"),
				FMemory::Memcmp(Light.Packed.GetData(), AsStyle.Packed.GetData(), Light.Packed.Num() * sizeof(FVector4f)) == 0);
			if (bRenders)
			{
				TestEqual(Name + TEXT(": the same shadow"), Light.Shadow.W, AsStyle.Shadow.W);
			}
		}
	}
	if (bRenders)
	{
		TestTrue(TEXT("a shadow at all"), W.Sky->GetCloudShadowPlacement().W > 0.0f);
	}

	// The level's extinction: the clouds' own look's as seen, and still the one of the look they are lit by.
	W.Sky->CloudOverrides.bOverride_Extinction = true;
	W.Sky->CloudOverrides.Extinction = 0.07f;
	W.Sky->CloudLook = EDreamSkyCloudLook::Realistic;
	W.Style->Looks.Clouds = EDreamSkyLayerLook::Painted;
	W.Hold(0.0f, 0.0f, 0.5f, 1.0f);
	FDreamSkyCloudLookParameters Overridden;
	W.Sky->GetCloudLookParameters(Overridden);
	TestEqual(TEXT("overridden: the painted clouds' as seen"), Overridden.PaintExtinction, 0.07f);
	TestEqual(TEXT("overridden: the realistic one they are lit by"), Overridden.Extinction, 0.07f);
	W.Sky->CloudLook = EDreamSkyCloudLook::Painted;
	W.Style->Looks.Clouds = EDreamSkyLayerLook::Realistic;
	W.Hold(0.0f, 0.0f, 0.5f, 1.0f);
	W.Sky->GetCloudLookParameters(Overridden);
	TestEqual(TEXT("overridden: the realistic clouds' as seen"), Overridden.Extinction, 0.07f);
	TestEqual(TEXT("overridden: the painted one they are lit by"), Overridden.PaintExtinction, 0.07f);
	W.Sky->CloudOverrides.bOverride_Extinction = false;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLooksLayersTest, "DreamSky.Looks.Layers", DreamSky::DirectingTests::Flags)
bool FDreamSkyLooksLayersTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using namespace DreamSky::Names;
	FDirectingWorld W(FDateTime(2026, 1, 20, 23, 0, 0));
	if (!TestTrue(TEXT("winter night world"), W.IsValid()))
	{
		return false;
	}
	W.Style->Aurora.Directing.Mode = EDreamSkyEffectMode::Art;
	W.Sky->CloudLook = EDreamSkyCloudLook::Toon;
	// (The flare by day: none is drawn with the sun down.)
	FDirectingWorld D(FDateTime(2026, 7, 13, 12, 0, 0));
	if (!TestTrue(TEXT("summer noon world"), D.IsValid()))
	{
		return false;
	}
	D.Style->LensFlare.Preset = EDreamSkyLensFlarePreset::Natural;
	auto Flare = [&D]()
	{
		D.Clock->Tick(0.016f);
		D.Clock->Tick(0.016f);
		DreamSky::LensFlare::FSettings Settings;
		DreamSky::LensFlare::MakeSettings(Settings, *D.Style, *D.SkySubsystem, *D.Clock);
		return Settings.bEnabled ? EDreamSkyLensFlarePreset(uint8(Settings.Flare.Z)) : EDreamSkyLensFlarePreset::None;
	};
	auto SetAll = [&W, &D](EDreamSkyLayerLook Look)
	{
		for (const EDreamSkyLayer Layer : { EDreamSkyLayer::FlatClouds, EDreamSkyLayer::Stars, EDreamSkyLayer::Aurora, EDreamSkyLayer::LensFlare })
		{
			W.Style->Looks.Set(Layer, Look);
			D.Style->Looks.Set(Layer, Look);
		}
	};
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	const FLinearColor Stars = W.Parameter(MPC_StarPole), Flat = W.Parameter(MPC_FlatClouds), Aurora = W.Parameter(MPC_Aurora);
	TestEqual(TEXT("as the style: its stars"), Stars.A, W.Style->StarField == EDreamSkyStarField::Catalogue ? 1.0f : 0.0f);
	TestEqual(TEXT("as the style: its flat clouds' tones"), Flat.G, float(W.Style->FlatClouds.Tones));
	TestTrue(FString::Printf(TEXT("as the style: a smooth aurora (%.4f)"), Aurora.R), Aurora.R > 0.0f);
	TestEqual(TEXT("as the style: its flare"), Flare(), EDreamSkyLensFlarePreset::Natural);

	SetAll(EDreamSkyLayerLook::Toon);
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("toon: the scatter"), W.Parameter(MPC_StarPole).A, 0.0f);
	TestEqual(TEXT("toon: flat clouds in as many tones as the clouds' bands"), W.Parameter(MPC_FlatClouds).G,
		float(FMath::Clamp(W.Style->CloudBands, 2, 4)));
	TestNearlyEqual(TEXT("toon: the aurora in tones, as bright"), W.Parameter(MPC_Aurora).R, -Aurora.R, FMath::Abs(Aurora.R) * 1.0e-2f);
	TestEqual(TEXT("toon: the stylized flare"), Flare(), EDreamSkyLensFlarePreset::Stylized);
	W.Style->FlatClouds.Tones = 4;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("toon: the flat clouds' own tones where they have some"), W.Parameter(MPC_FlatClouds).G, 4.0f);

	SetAll(EDreamSkyLayerLook::Realistic);
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("realistic: the catalogue"), W.Parameter(MPC_StarPole).A, 1.0f);
	TestEqual(TEXT("realistic: smooth flat clouds"), W.Parameter(MPC_FlatClouds).G, 0.0f);
	TestTrue(TEXT("realistic: a smooth aurora"), W.Parameter(MPC_Aurora).R > 0.0f);
	TestEqual(TEXT("realistic: the style's natural flare"), Flare(), EDreamSkyLensFlarePreset::Natural);
	D.Style->LensFlare.Preset = EDreamSkyLensFlarePreset::Stylized;
	TestEqual(TEXT("realistic over a stylized flare: a natural one"), Flare(), EDreamSkyLensFlarePreset::Natural);
	D.Style->LensFlare.Preset = EDreamSkyLensFlarePreset::None;
	SetAll(EDreamSkyLayerLook::Toon);
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("a look draws no flare the style has none of"), Flare(), EDreamSkyLensFlarePreset::None);

	// The aurora apart from the clouds: as the style, in tones only where it asks them and the clouds are not realistic;
	// in a look of its own, whatever the clouds'.
	W.Style->Aurora.bStylizedTones = true;
	W.Style->Looks.Aurora = EDreamSkyLayerLook::AsStyle;
	W.Style->Looks.Clouds = EDreamSkyLayerLook::Realistic;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestTrue(TEXT("as the style under realistic clouds: smooth"), W.Parameter(MPC_Aurora).R > 0.0f);
	W.Style->Looks.Aurora = EDreamSkyLayerLook::Toon;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestTrue(TEXT("toon under realistic clouds: in tones"), W.Parameter(MPC_Aurora).R < 0.0f);
	W.Style->Looks.Clouds = EDreamSkyLayerLook::AsStyle;
	W.Style->Looks.Aurora = EDreamSkyLayerLook::Realistic;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestTrue(TEXT("realistic under toon clouds: smooth"), W.Parameter(MPC_Aurora).R > 0.0f);

	// Following the sky's look.
	W.Style->Looks.Stars = EDreamSkyLayerLook::FollowSky;
	W.Sky->CloudLook = EDreamSkyCloudLook::Realistic;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("following a realistic sky: the catalogue"), W.Parameter(MPC_StarPole).A, 1.0f);

	// What the dome is told of the layers it draws in looks of their own: the sun and the moon, a painted dome (only a
	// painted one), the optics, the Milky Way (the stars' look).
	TestTrue(TEXT("as the style: nothing told"), W.Parameter(MPC_LayerLooks) == FLinearColor(0.0f, 0.0f, 0.0f, 1.0f)
		|| W.Parameter(MPC_LayerLooks) == FLinearColor::Transparent);
	W.Style->Looks.SunMoon = EDreamSkyLayerLook::Toon;
	W.Style->Looks.Dome = EDreamSkyLayerLook::Toon;
	W.Style->Looks.Optics = EDreamSkyLayerLook::Painted;
	W.Style->Looks.Stars = EDreamSkyLayerLook::Painted;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestTrue(TEXT("told: toon sun and moon, no painted dome, painted optics and Milky Way"),
		W.Parameter(MPC_LayerLooks) == FLinearColor(1.0f, 0.0f, 2.0f, 2.0f));
	W.Style->Looks.Dome = EDreamSkyLayerLook::Painted;
	W.Style->Looks.SunMoon = EDreamSkyLayerLook::Realistic;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("told: a painted dome"), W.Parameter(MPC_LayerLooks).G, 2.0f);
	TestEqual(TEXT("told: realistic sun and moon as ever"), W.Parameter(MPC_LayerLooks).R, 0.0f);
	TestEqual(TEXT("no painting: none read"), W.Parameter(MPC_PaintedSky).R, 0.0f);
	W.Style->Looks.SunMoon = EDreamSkyLayerLook::AsStyle;
	W.Style->Looks.Dome = EDreamSkyLayerLook::AsStyle;
	W.Style->Looks.Optics = EDreamSkyLayerLook::AsStyle;

	// As the style again: as at first, to the bit.
	SetAll(EDreamSkyLayerLook::AsStyle);
	W.Style->Aurora.bStylizedTones = false;
	W.Style->FlatClouds.Tones = int32(Flat.G);
	D.Style->LensFlare.Preset = EDreamSkyLensFlarePreset::Natural;
	W.Sky->CloudLook = EDreamSkyCloudLook::Toon;
	W.Hold(0.0f, 0.0f, 0.0f, 1.0f);
	TestEqual(TEXT("as the style again: the stars as they were"), W.Parameter(MPC_StarPole).A, Stars.A);
	TestTrue(TEXT("the flat clouds as they were"), W.Parameter(MPC_FlatClouds) == Flat);
	TestNearlyEqual(TEXT("the aurora as it was (the night a few seconds on)"), W.Parameter(MPC_Aurora).R, Aurora.R, FMath::Abs(Aurora.R) * 1.0e-2f);
	TestEqual(TEXT("the flare as it was"), Flare(), EDreamSkyLensFlarePreset::Natural);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLooksFlareDissolveTest, "DreamSky.Looks.FlareDissolve", DreamSky::DirectingTests::Flags)
bool FDreamSkyLooksFlareDissolveTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::DirectingTests;
	using DreamSky::LensFlare::PresetFor;
	// The preset a look draws the flare in.
	const TOptional<EDreamSkyCloudLook> Style;
	TestEqual(TEXT("as the style: its own"), PresetFor(EDreamSkyLensFlarePreset::Natural, Style), EDreamSkyLensFlarePreset::Natural);
	TestEqual(TEXT("toon: stylized"), PresetFor(EDreamSkyLensFlarePreset::Natural, EDreamSkyCloudLook::Toon), EDreamSkyLensFlarePreset::Stylized);
	TestEqual(TEXT("painted: stylized"), PresetFor(EDreamSkyLensFlarePreset::Anamorphic, EDreamSkyCloudLook::Painted), EDreamSkyLensFlarePreset::Stylized);
	TestEqual(TEXT("realistic over stylized: natural"), PresetFor(EDreamSkyLensFlarePreset::Stylized, EDreamSkyCloudLook::Realistic), EDreamSkyLensFlarePreset::Natural);
	TestEqual(TEXT("realistic: its own otherwise"), PresetFor(EDreamSkyLensFlarePreset::Anamorphic, EDreamSkyCloudLook::Realistic), EDreamSkyLensFlarePreset::Anamorphic);
	TestEqual(TEXT("none stays none"), PresetFor(EDreamSkyLensFlarePreset::None, EDreamSkyCloudLook::Toon), EDreamSkyLensFlarePreset::None);

	FDirectingWorld D(FDateTime(2026, 7, 13, 12, 0, 0));
	if (!TestTrue(TEXT("summer noon world"), D.IsValid()))
	{
		return false;
	}
	D.Style->LensFlare.Preset = EDreamSkyLensFlarePreset::Natural;
	auto Frame = [&D](float Seconds)
	{
		D.Clock->Tick(Seconds);
		DreamSky::LensFlare::FSettings Settings;
		DreamSky::LensFlare::MakeSettings(Settings, *D.Style, *D.SkySubsystem, *D.Clock);
		return Settings;
	};
	auto Preset = [](float Value) { return EDreamSkyLensFlarePreset(uint8(Value + 0.5f)); };
	const FVector4f None(0.0f, 1.0f, 0.0f, 0.0f);
	DreamSky::LensFlare::FSettings S = Frame(0.016f);
	TestTrue(TEXT("a flare by day"), S.bEnabled);
	TestTrue(TEXT("nothing dissolving: drawn in its own alone"), S.FlareDissolve == None);

	// A moment draws it toon, dissolving over two seconds.
	UDreamSkyModifier* Toon = NewObject<UDreamSkyModifier>(GetTransientPackage(), TEXT("DM_FlareToon"));
	Toon->FadeInSeconds = 0.0f;
	Toon->FadeOutSeconds = 0.0f;
	Toon->LookDissolveSeconds = 2.0f;
	FDreamSkyLayerLookOverride& Look = Toon->Settings.Looks.AddDefaulted_GetRef();
	Look.Layer = EDreamSkyLayer::LensFlare;
	Look.Look = EDreamSkyLayerLook::Toon;
	D.SkySubsystem->AddModifier(Toon);
	for (int32 Index = 0; Index < 4 && D.SkySubsystem->GetLayerLook(EDreamSkyLayer::LensFlare) != EDreamSkyLayerLook::Toon; ++Index)
	{
		Frame(0.016f);
	}
	S = Frame(0.5f);
	TestEqual(TEXT("in: drawn stylized"), Preset(S.Flare.Z), EDreamSkyLensFlarePreset::Stylized);
	TestEqual(TEXT("in: from the natural"), Preset(S.FlareDissolve.X), EDreamSkyLensFlarePreset::Natural);
	TestNearlyEqual(TEXT("in: a quarter of the way"), S.FlareDissolve.Y, 0.25f, 1.0e-3f);
	TestEqual(TEXT("in: the leak's ghosts from the natural too"), Preset(S.FlareDissolve.Z), EDreamSkyLensFlarePreset::Natural);
	S = Frame(2.0f);
	TestTrue(TEXT("done: stylized alone"), S.FlareDissolve == None);
	TestEqual(TEXT("done: stylized"), Preset(S.Flare.Z), EDreamSkyLensFlarePreset::Stylized);

	// A look that changes another layer only draws the flare as it was.
	D.SkySubsystem->RemoveModifier(Toon);
	for (int32 Index = 0; Index < 4 && D.SkySubsystem->GetLayerLook(EDreamSkyLayer::LensFlare) != EDreamSkyLayerLook::AsStyle; ++Index)
	{
		Frame(0.016f);
	}
	Frame(3.0f);
	TestTrue(TEXT("out: done"), Frame(0.016f).FlareDissolve == None);
	Look.Layer = EDreamSkyLayer::Clouds;
	D.SkySubsystem->AddModifier(Toon);
	Frame(0.016f);
	S = Frame(0.5f);
	TestTrue(FString::Printf(TEXT("another layer's dissolve (%.2f)"), D.SkySubsystem->GetLayerLookMix()), D.SkySubsystem->GetLayerLookMix() < 1.0f);
	TestTrue(TEXT("another layer's: the flare drawn in its own alone"), S.FlareDissolve == None);
	D.SkySubsystem->RemoveModifier(Toon);
	return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
