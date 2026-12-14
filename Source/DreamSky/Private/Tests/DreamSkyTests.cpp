// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyCloudRenderer.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldParameters.h"
#include "DreamWorldSettings.h"
#include "DreamWorldSubsystem.h"
#include "DreamWorldTestVariables.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureCube.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/VolumeTexture.h"
#include "HAL/IConsoleManager.h"
#include "MaterialShared.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "UObject/CoreRedirects.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSky::Tests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	struct FSkyWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamSkySubsystem* SkySubsystem = nullptr;
		ADreamSky* Sky = nullptr;

		FSkyWorld()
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
		}
		~FSkyWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyStyleContinuityTest, "DreamSky.Style.DayIsContinuous", DreamSky::Tests::Flags)
bool FDreamSkyStyleContinuityTest::RunTest(const FString& Parameters)
{
	const UDreamSkyStyle* Style = UDreamSkySubsystem::GetDefaultStyle();
	FDreamCelestialSettings Settings;
	const double Start = DreamWorld::Celestial::FromDateTime(FDateTime(2026, 6, 21, 0, 0, 0));

	float MaxMainStep = 0.0f;
	float MaxOverlap = 0.0f;
	float MaxEvStep = 0.0f;
	bool bPhaseOk = true;
	FDreamSkyLighting Prev = Style->EvaluateLighting(DreamWorld::Celestial::Evaluate(Settings, Start));
	for (int32 Minute = 1; Minute <= 1440; ++Minute)
	{
		const FDreamSkyLighting L = Style->EvaluateLighting(DreamWorld::Celestial::Evaluate(Settings, Start + Minute * 60.0));
		MaxMainStep = FMath::Max(MaxMainStep, FMath::Abs(L.MainLightIlluminance - Prev.MainLightIlluminance));
		MaxOverlap = FMath::Max(MaxOverlap, FMath::Min(L.SunIlluminance, L.MoonIlluminance));
		MaxEvStep = FMath::Max(MaxEvStep, FMath::Abs(L.ExposureEV100 - Prev.ExposureEV100));
		bPhaseOk &= FMath::IsNearlyEqual(L.DayPhase.Day + L.DayPhase.Twilight + L.DayPhase.Night, 1.0f, 1e-4f);
		Prev = L;
	}
	// A toon ramp reads the main light: it must never jump within a minute of game time.
	TestTrue(FString::Printf(TEXT("main light changes smoothly (largest step %.3f lux per game minute)"), MaxMainStep), MaxMainStep < 0.5f);
	TestTrue(FString::Printf(TEXT("sun and moon never light at once (overlap %.4f lux)"), MaxOverlap), MaxOverlap < 0.01f);
	TestTrue(FString::Printf(TEXT("exposure changes smoothly (largest step %.3f EV)"), MaxEvStep), MaxEvStep < 0.1f);
	TestTrue(TEXT("day phase weights sum to one"), bPhaseOk);

	// Midnight: the night light points down from above, and the sun is off.
	const FDreamSkyLighting Midnight = Style->EvaluateLighting(DreamWorld::Celestial::Evaluate(Settings, Start));
	TestTrue(TEXT("midnight main light is the moon"), Midnight.bMainLightIsMoon);
	TestTrue(TEXT("midnight main light is above the horizon"), Midnight.MainLightDirection.Z > 0.2);
	TestEqual(TEXT("midnight sun is off"), Midnight.SunIlluminance, 0.0f);
	TestTrue(TEXT("night is darker than day"), Midnight.MainLightIlluminance < Style->EvaluateLighting(DreamWorld::Celestial::Evaluate(Settings, Start + 12 * 3600.0)).MainLightIlluminance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCumulusEveningTest, "DreamSky.Style.CumulusFallApartAsTheSunSinks", DreamSky::Tests::Flags)
bool FDreamSkyCumulusEveningTest::RunTest(const FString& Parameters)
{
	using DreamSky::CumulusGrowth;
	using DreamSky::CumulusGrowthAt;
	// A summer afternoon, the sun high: as the hour has it.
	TestNearlyEqual(TEXT("a high afternoon sun changes nothing"), CumulusGrowthAt(17.5f, 30.0f), CumulusGrowth(17.5f), 1e-5f);
	TestNearlyEqual(TEXT("nor does the morning"), CumulusGrowthAt(8.0f, 3.0f), CumulusGrowth(8.0f), 1e-5f);
	// A winter's late afternoon, the sun a few degrees up: the afternoon's cumulus mostly gone.
	TestTrue(TEXT("a low afternoon sun: fewer, flatter"), CumulusGrowthAt(17.5f, 5.0f) < 0.65f);
	TestTrue(TEXT("lower still at sunset"), CumulusGrowthAt(17.5f, 0.0f) <= CumulusGrowthAt(17.5f, 5.0f));
	// No jump through the night: at the evening level the sun changes nothing, midnight the same from either side.
	TestNearlyEqual(TEXT("the night unchanged"), CumulusGrowthAt(23.9f, -30.0f), CumulusGrowth(23.9f), 1e-5f);
	TestNearlyEqual(TEXT("midnight joins up"), CumulusGrowthAt(23.999f, -30.0f), CumulusGrowthAt(0.0f, -30.0f), 1e-3f);
	return true;
}

// How far into its evening the afternoon's convection is (UDreamSkyStyle::CloudEveningCoherence's hour): exactly 0 in the
// morning, at a summer's midday and with the sun over CloudEveningFrom; with a winter's sun at 60 degrees north (some 6.6
// degrees at noon) it rises past noon and falls off before midnight a little a minute, never all at once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCumulusEveningAmountTest, "DreamSky.Style.CumulusEveningAmount", DreamSky::Tests::Flags)
bool FDreamSkyCumulusEveningAmountTest::RunTest(const FString& Parameters)
{
	using DreamSky::CumulusEveningAt;
	TestEqual(TEXT("a summer's 13:00"), CumulusEveningAt(13.0f, 62.0f), 0.0f);
	TestEqual(TEXT("the sun at the evening's start"), CumulusEveningAt(17.5f, 20.0f), 0.0f);
	TestEqual(TEXT("the sun over it"), CumulusEveningAt(18.0f, 35.0f), 0.0f);
	for (float Hour = 0.0f; Hour <= 12.0f; Hour += 0.25f)
	{
		TestEqual(*FString::Printf(TEXT("the morning, %.2f h, a low sun"), Hour), CumulusEveningAt(Hour, 2.0f), 0.0f);
	}
	TestTrue(TEXT("a low afternoon sun: well into its evening"), CumulusEveningAt(16.5f, 5.0f) > 0.8f);
	TestEqual(TEXT("midnight"), CumulusEveningAt(24.0f, -40.0f), 0.0f);
	// A winter's day at 60 degrees north, minute by minute.
	const float Lat = FMath::DegreesToRadians(60.0f), Dec = FMath::DegreesToRadians(-23.44f);
	auto SunAt = [&](float Hours) { return FMath::RadiansToDegrees(FMath::Asin(FMath::Sin(Lat) * FMath::Sin(Dec) + FMath::Cos(Lat) * FMath::Cos(Dec) * FMath::Cos(FMath::DegreesToRadians(15.0f * (Hours - 12.0f))))); };
	float Worst = 0.0f;
	for (const FVector2f& Span : { FVector2f(11.5f, 14.5f), FVector2f(23.5f, 24.5f) })
	{
		for (float Minute = 0.0f; Span.X + (Minute + 1.0f) / 60.0f <= Span.Y + 1e-4f; Minute += 1.0f)
		{
			const float A = Span.X + Minute / 60.0f, B = Span.X + (Minute + 1.0f) / 60.0f;
			Worst = FMath::Max(Worst, FMath::Abs(CumulusEveningAt(B, SunAt(B)) - CumulusEveningAt(A, SunAt(A))));
		}
	}
	TestTrue(FString::Printf(TEXT("a winter's day at 60 N changes it at most 0.02 a minute (%.4f)"), Worst), Worst <= 0.02f);
	TestTrue(TEXT("and it is well into its evening there in the afternoon"), CumulusEveningAt(14.5f, SunAt(14.5f)) > 0.8f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCumulusGrowthTest, "DreamSky.Style.CumulusFollowTheHour", DreamSky::Tests::Flags)
bool FDreamSkyCumulusGrowthTest::RunTest(const FString& Parameters)
{
	using DreamSky::CumulusGrowth;
	TestTrue(TEXT("fewer in the morning than in the afternoon"), CumulusGrowth(8.0f) < CumulusGrowth(15.0f));
	TestNearlyEqual(TEXT("fully grown in the mid-afternoon"), CumulusGrowth(15.0f), 1.0f, 1e-4f);
	TestTrue(TEXT("falling apart toward evening"), CumulusGrowth(20.0f) < CumulusGrowth(17.0f));
	TestTrue(TEXT("fewest in the night"), CumulusGrowth(3.0f) <= CumulusGrowth(8.0f) && CumulusGrowth(3.0f) > 0.0f);
	TestNearlyEqual(TEXT("midnight is the same from either side"), CumulusGrowth(0.0f), CumulusGrowth(24.0f), 1e-4f);
	TestNearlyEqual(TEXT("hours wrap around the day"), CumulusGrowth(-9.0f), CumulusGrowth(15.0f), 1e-4f);
	float Last = CumulusGrowth(0.0f);
	bool bSmooth = true;
	for (float H = 0.25f; H <= 24.0f; H += 0.25f)
	{
		bSmooth &= FMath::Abs(CumulusGrowth(H) - Last) < 0.1f;
		Last = CumulusGrowth(H);
	}
	TestTrue(TEXT("no jumps through the day"), bSmooth);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyStormCellClockTest, "DreamSky.Clouds.StormCellsAge", DreamSky::Tests::Flags)
bool FDreamSkyStormCellClockTest::RunTest(const FString& Parameters)
{
	using DreamSky::StormCellClock;
	// Some game days in: a storm cell's life (an hour) still advances by the minute.
	const double Start = 40.0 * 86400.0 + 16.0 * 3600.0;
	auto Gap = [](float A, float B) { const float D = FMath::Abs(A - B); return FMath::Min(D, 1.0f - D); };
	TestNearlyEqual(TEXT("a quarter of an hour's life in 15 minutes"), Gap(FMath::Frac(StormCellClock(Start, 60.0f)), FMath::Frac(StormCellClock(Start + 900.0, 60.0f))), 0.25f, 1e-3f);
	TestNearlyEqual(TEXT("a game minute moves it a sixtieth"), Gap(FMath::Frac(StormCellClock(Start, 60.0f)), FMath::Frac(StormCellClock(Start + 60.0, 60.0f))), 1.0f / 60.0f, 1e-3f);
	TestTrue(TEXT("no life: always grown"), StormCellClock(Start, 0.0f) < 0.0f);
	TestNearlyEqual(TEXT("a stage held"), StormCellClock(Start, 60.0f, 0.3f), 10.3f, 1e-5f);
	TestTrue(TEXT("within a float's reach"), StormCellClock(Start, 1.0f) < 1024.0f);
	// The sky writes it beside the formation phase.
	UDreamSkyStyle* Style = GetMutableDefault<UDreamSkyStyle>();
	TestTrue(TEXT("cells live an hour by default"), FMath::IsNearlyEqual(Style->StormCellLife, 60.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCloudFormationTest, "DreamSky.Clouds.FormationFollowsTheClock", DreamSky::Tests::Flags)
bool FDreamSkyCloudFormationTest::RunTest(const FString& Parameters)
{
	using DreamSky::CloudFormation;
	// Some game days in, where float seconds would have lost the minutes.
	const double Day = 86400.0;
	const double Start = 40.0 * Day + 16.0 * 3600.0;
	TestNearlyEqual(TEXT("the same moment gives the same clouds"), CloudFormation(Start, 1.0f), CloudFormation(Start, 1.0f), 0.0f);
	TestNearlyEqual(TEXT("speed 0 holds the shapes"), CloudFormation(Start, 0.0f), CloudFormation(Start + 7200.0, 0.0f), 0.0f);
	// Twenty game minutes take a cloud through about an eighth of the phase.
	auto Gap = [](float A, float B) { const float D = FMath::Abs(A - B); return FMath::Min(D, 1.0f - D); };
	TestNearlyEqual(TEXT("an eighth in twenty minutes"), Gap(CloudFormation(Start, 1.0f), CloudFormation(Start + 1200.0, 1.0f)), 0.125f, 1e-3f);
	TestNearlyEqual(TEXT("twice as far at twice the speed"), Gap(CloudFormation(Start, 2.0f), CloudFormation(Start + 600.0, 2.0f)), 0.125f, 1e-3f);
	// Smooth: a frame moves it a hair, and where it wraps it wraps to the same place in the noise (0 = 1).
	bool bInRange = true;
	bool bSmooth = true;
	float Last = CloudFormation(Start, 1.0f);
	for (double T = Start; T < Start + 6.0 * 3600.0; T += 30.0)
	{
		const float Now = CloudFormation(T, 1.0f);
		bInRange &= Now >= 0.0f && Now < 1.0f;
		bSmooth &= Gap(Now, Last) < 0.005f;
		Last = Now;
	}
	TestTrue(TEXT("0..1"), bInRange);
	TestTrue(TEXT("no jumps over six hours, the wrap included"), bSmooth);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyApplyTest, "DreamSky.Actor.SnapAndEase", DreamSky::Tests::Flags)
bool FDreamSkyApplyTest::RunTest(const FString& Parameters)
{
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("clock"), W.Clock) || !TestNotNull(TEXT("sky subsystem"), W.SkySubsystem) || !TestNotNull(TEXT("sky actor"), W.Sky))
	{
		return false;
	}
	TestTrue(TEXT("the sky actor is in charge"), W.SkySubsystem->GetSky() == W.Sky);

	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
	Config.bAnimate = true;
	W.Clock->ApplyClockConfig(Config, true);
	W.Clock->Tick(0.016f);

	const UDreamSkyStyle* Style = W.Sky->GetEffectiveStyle();
	const FDreamSkyLighting Noon = Style->EvaluateLighting(W.Clock->GetCelestial());
	TestNearlyEqual(TEXT("a jump snaps the sun to its target"), W.Sky->SunLight->Intensity, Noon.SunIlluminance, 1e-3f);
	TestTrue(TEXT("the sun light points down"), W.Sky->SunLight->GetForwardVector().Z < -0.5);
	TestEqual(TEXT("the moon light is off at noon"), W.Sky->MoonLight->Intensity, 0.0f);
	TestTrue(TEXT("the sun light is the atmosphere sun"), W.Sky->SunLight->IsUsedAsAtmosphereSunLight());

	// Jump to just before sunset, then let the clock run: the light eases toward a dimmer target.
	W.Clock->SetTimeOfDay(17.5f);
	W.Clock->Tick(0.016f);
	const float Before = W.Sky->SunLight->Intensity;
	W.Clock->SetDayLengthMinutes(0.5f); // 48 game minutes per real second
	W.Clock->Tick(0.25f);
	const float Target = Style->EvaluateLighting(W.Clock->GetCelestial()).SunIlluminance;
	const float After = W.Sky->SunLight->Intensity;
	TestTrue(FString::Printf(TEXT("eases instead of jumping (%.3f -> %.3f, target %.3f)"), Before, After, Target), After < Before && After > Target);

	// Midnight: the sun is black but still points at the sun (below), the moon takes over from above.
	W.Clock->SetTimeOfDay(0.0f);
	W.Clock->Tick(0.016f);
	TestEqual(TEXT("sun black at midnight"), W.Sky->SunLight->Intensity, 0.0f);
	TestTrue(TEXT("sun light still follows the sun"), W.Sky->SunLight->GetForwardVector().Z > 0.5);
	TestTrue(TEXT("moon lit at midnight"), W.Sky->MoonLight->Intensity > 0.0f);
	TestTrue(TEXT("moon light points down"), W.Sky->MoonLight->GetForwardVector().Z < -0.2);
	TestTrue(TEXT("the director reports the moon as main light"), W.SkySubsystem->GetLighting().bMainLightIsMoon);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyPerfTest, "DreamSky.Perf.GameThreadTick", DreamSky::Tests::Flags)
bool FDreamSkyPerfTest::RunTest(const FString& Parameters)
{
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("clock"), W.Clock) || !TestNotNull(TEXT("sky actor"), W.Sky))
	{
		return false;
	}
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 4, 0, 0);
	Config.DayLengthMinutes = 1.0f; // a whole day in a real minute: every light, colour and the moon change all the time
	Config.bAnimate = true;
	W.Clock->ApplyClockConfig(Config, true);
	// A view to probe (its rays find nothing in this empty world, but they are cast).
	W.Clock->ReportViewLocation(FVector(0, 0, 170), true);
	for (int32 i = 0; i < 30; ++i)
	{
		W.Clock->Tick(1.0f / 60.0f);
	}

	// The clock and everything it drives (view probe, sky director, lights, fog, exposure, shared parameters),
	// 60 fps for 20 seconds = a third of a game day, through sunrise.
	constexpr int32 Frames = 1200;
	double Worst = 0.0;
	const double Start = FPlatformTime::Seconds();
	for (int32 i = 0; i < Frames; ++i)
	{
		const double T0 = FPlatformTime::Seconds();
		W.Clock->Tick(1.0f / 60.0f);
		Worst = FMath::Max(Worst, FPlatformTime::Seconds() - T0);
	}
	const double AverageMs = (FPlatformTime::Seconds() - Start) * 1000.0 / Frames;
	const FString Summary = FString::Printf(TEXT("clock + sky game-thread tick: %.4f ms average, %.4f ms worst over %d frames"), AverageMs, Worst * 1000.0, Frames);
	AddInfo(Summary);
	UE_LOG(LogDreamSky, Display, TEXT("%s"), *Summary);
	TestTrue(Summary, AverageMs < 0.25);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyTestLevelTest, "DreamSky.Assets.TestLevel", DreamSky::Tests::Flags)
bool FDreamSkyTestLevelTest::RunTest(const FString& Parameters)
{
	const TCHAR* MapPath = TEXT("/DreamDynamicWorld/Sky/Maps/Lvl_DreamSkyTest");
	UPackage* Package = LoadPackage(nullptr, MapPath, LOAD_None);
	UWorld* World = Package ? UWorld::FindWorldInPackage(Package) : nullptr;
	if (!TestNotNull(TEXT("the sky test level loads"), World))
	{
		return false;
	}
	ADreamSky* Sky = nullptr;
	int32 Cameras = 0;
	for (AActor* Actor : World->PersistentLevel->Actors)
	{
		Sky = Sky ? Sky : Cast<ADreamSky>(Actor);
		Cameras += Actor && Actor->GetClass()->GetName() == TEXT("CameraActor") ? 1 : 0;
	}
	if (!TestNotNull(TEXT("the level has a Dream Sky"), Sky))
	{
		return false;
	}
	TestNotNull(TEXT("with a style asset"), Sky->Style.Get());
	TestEqual(TEXT("one camera for the shots"), Cameras, 1);
	const UMaterialInterface* DomeMaterial = Sky->SkyMaterial.LoadSynchronous();
	TestNotNull(TEXT("the sky material exists"), DomeMaterial);
	TestTrue(TEXT("the sky material is a sky material"), DomeMaterial && DomeMaterial->GetMaterial() && DomeMaterial->GetMaterial()->bIsSky);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCloudNoiseTest, "DreamSky.Assets.CloudNoise", DreamSky::Tests::Flags)
bool FDreamSkyCloudNoiseTest::RunTest(const FString& Parameters)
{
	const UVolumeTexture* Noise = LoadObject<UVolumeTexture>(nullptr, TEXT("/DreamDynamicWorld/Sky/T_DreamCloudNoise.T_DreamCloudNoise"));
	if (!TestNotNull(TEXT("the clouds' 3D noise exists"), Noise))
	{
		return false;
	}
	TestFalse(TEXT("stored as data, not colour"), Noise->SRGB);
#if WITH_EDITORONLY_DATA
	TestEqual(TEXT("a cube of voxels"), int32(Noise->Source.GetSizeX()), int32(Noise->Source.GetNumSlices()));
	TestEqual(TEXT("128 voxels across"), int32(Noise->Source.GetSizeX()), 128);
#else
	TestEqual(TEXT("a cube of voxels"), Noise->GetSizeX(), Noise->GetSizeZ());
	TestEqual(TEXT("128 voxels across"), Noise->GetSizeX(), 128);
#endif
	TestTrue(TEXT("tiles"), Noise->AddressMode == TA_Wrap);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCloudBackendTest, "DreamSky.Clouds.Backend", DreamSky::Tests::Flags)
bool FDreamSkyCloudBackendTest::RunTest(const FString& Parameters)
{
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("clock"), W.Clock) || !TestNotNull(TEXT("sky actor"), W.Sky))
	{
		return false;
	}
	const UMaterialParameterCollection* Collection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/DreamDynamicWorld/MPC_DreamDynamicWorld.MPC_DreamDynamicWorld"));
	auto DomeLeavesCloudsOut = [&W, Collection]()
	{
		FLinearColor Value = FLinearColor::Black;
		UMaterialParameterCollectionInstance* Instance = Collection ? W.World->GetParameterCollectionInstance(Collection) : nullptr;
		return Instance && Instance->GetVectorParameterValue(DreamSky::Names::MPC_CloudLayer, Value) && Value.A > 0.5f;
	};
	auto DomeRadius = [&W]()
	{
		const UStaticMesh* Mesh = W.Sky->SkyDome->GetStaticMesh();
		return Mesh ? W.Sky->SkyDome->GetComponentScale().X * Mesh->GetBounds().SphereRadius : 0.0;
	};

	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
	W.Clock->ApplyClockConfig(Config, true);
	W.Clock->Tick(0.016f);
	// The sky cloud renderer draws the clouds (where there is a renderer) and the dome's sky light capture shows its panorama.
	TestTrue(TEXT("the renderer draws the clouds where there is one"), W.Sky->DrawsClouds() == FApp::CanEverRender());
	TestTrue(TEXT("and the dome knows it"), DomeLeavesCloudsOut() == W.Sky->DrawsClouds());
	// No clouds where the console (a device profile) says so: none drawn, no panorama in the sky light, no cloud shadow.
	DreamWorld::Tests::FScopedVariables Variables;
	IConsoleVariable* Enable = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.CloudRender.Enable"));
	if (TestNotNull(TEXT("DreamSky.CloudRender.Enable"), Enable))
	{
		// (Each put back as it was found, its priority too, whichever way the test goes.)
		Variables.Set(Enable, 0, ECVF_SetByScalability);
		W.Clock->Tick(0.016f);
		TestFalse(TEXT("DreamSky.CloudRender.Enable 0: the renderer draws no clouds"), W.Sky->DrawsClouds());
		TestFalse(TEXT("the dome's sky light capture takes no panorama"), DomeLeavesCloudsOut());
		TestNull(TEXT("no shadow texture is kept"), W.Sky->GetCloudShadowTarget());
		// The flat clouds stand in: the dome draws them, the sun takes their shadow; with them off, nothing.
		TestTrue(TEXT("the flat clouds stand in"), W.Sky->DrawsFlatClouds());
		const UMaterialInterface* FlatShadow = W.Sky->SunLight->LightFunctionMaterial;
		TestTrue(TEXT("the sun takes the flat clouds' shadow"), FlatShadow && FlatShadow->GetName() == TEXT("M_DreamFlatCloudShadow"));
		IConsoleVariable* Flat = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.Clouds.Flat"));
		if (TestNotNull(TEXT("DreamSky.Clouds.Flat"), Flat))
		{
			Variables.Set(Flat, 0, ECVF_SetByScalability);
			W.Clock->Tick(0.016f);
			TestFalse(TEXT("flat clouds off: none"), W.Sky->DrawsFlatClouds());
			TestTrue(TEXT("the sun takes no cloud shadow"), W.Sky->SunLight->LightFunctionMaterial == nullptr);
		}
		Variables.Restore();
		W.Clock->Tick(0.016f);
		TestTrue(TEXT("on again: the clouds as before"), W.Sky->DrawsClouds() == FApp::CanEverRender());
		TestTrue(TEXT("and the flat clouds only where the renderer does not draw"), W.Sky->DrawsFlatClouds() == !W.Sky->DrawsClouds());
	}
	// DreamSky.Clouds.Flat 1: the flat clouds instead of the renderer (a low quality), what the dome is told.
	if (IConsoleVariable* Flat = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.Clouds.Flat")))
	{
		Variables.Set(Flat, 1, ECVF_SetByScalability);
		W.Clock->Tick(0.016f);
		TestFalse(TEXT("Flat 1: the renderer does not draw"), W.Sky->DrawsClouds());
		TestTrue(TEXT("the flat clouds do"), W.Sky->DrawsFlatClouds());
		FLinearColor Value = FLinearColor::Black;
		UMaterialParameterCollectionInstance* Instance = Collection ? W.World->GetParameterCollectionInstance(Collection) : nullptr;
		if (Instance && Instance->GetVectorParameterValue(DreamSky::Names::MPC_FlatClouds, Value))
		{
			TestNearlyEqual(TEXT("the dome draws them as opaque as the style says"), Value.R, W.Sky->GetEffectiveStyle()->FlatClouds.Opacity, 1e-5f);
			TestNearlyEqual(TEXT("their shadow as strong"), Value.A, W.Sky->GetEffectiveStyle()->FlatClouds.ShadowStrength, 1e-5f);
		}
		{
			// (The class defaults, the other tests' too: put back as they were.)
			const TGuardValue<bool> Off(W.Sky->GetEffectiveStyle()->FlatClouds.bEnabled, false);
			W.Clock->Tick(0.016f);
			TestFalse(TEXT("the style's flat clouds off: none"), W.Sky->DrawsFlatClouds());
			if (Instance && Instance->GetVectorParameterValue(DreamSky::Names::MPC_FlatClouds, Value))
			{
				TestEqual(TEXT("the dome draws none"), Value.R, 0.0f);
			}
		}
		Variables.Restore();
		W.Clock->Tick(0.016f);
	}
	// (It is in the depth buffer: a terrain reaching further than the dome stood out behind it as a black band under the
	// horizon. Its sky goes by the view direction alone, so it stands far beyond any terrain.)
	TestTrue(FString::Printf(TEXT("the dome stands beyond far terrain (%.0f km)"), DomeRadius() / 100000.0), DomeRadius() >= 50000000.0);
	TestTrue(TEXT("the moon is the second atmosphere light"),
		W.Sky->MoonLight->IsUsedAsAtmosphereSunLight() && W.Sky->MoonLight->GetAtmosphereSunLightIndex() == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCloudMigrationTest, "DreamSky.Clouds.Migration", DreamSky::Tests::Flags)
bool FDreamSkyCloudMigrationTest::RunTest(const FString& Parameters)
{
	// A level saved before the renderer drew every sky's clouds: what drew them picks the look that draws them now.
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("sky actor"), W.Sky))
	{
		return false;
	}
	ADreamSky& Sky = *W.Sky;
	const UDreamSkyStyle* Style = Sky.GetEffectiveStyle();
	const float StyleExtinction = Style ? Style->PaintedClouds.Extinction : 0.0f;
	struct FCase
	{
		EDreamSkyClouds Saved;
		const TCHAR* Material;
		EDreamSkyCloudLook Had;
		EDreamSkyCloudLook Wanted;
	};
	const FCase Cases[] = {
		{ EDreamSkyClouds::Toon, nullptr, EDreamSkyCloudLook::Realistic, EDreamSkyCloudLook::Toon },
		{ EDreamSkyClouds::Rendered, nullptr, EDreamSkyCloudLook::Painted, EDreamSkyCloudLook::Painted },
		{ EDreamSkyClouds::Volumetric, nullptr, EDreamSkyCloudLook::Toon, EDreamSkyCloudLook::Realistic },
		{ EDreamSkyClouds::Volumetric, TEXT("/DreamDynamicWorld/Sky/M_DreamVolumetricCloud.M_DreamVolumetricCloud"), EDreamSkyCloudLook::Toon, EDreamSkyCloudLook::Realistic },
		{ EDreamSkyClouds::Volumetric, TEXT("/DreamDynamicWorld/Sky/M_DreamVolumetricCloud_Painted.M_DreamVolumetricCloud_Painted"), EDreamSkyCloudLook::Toon, EDreamSkyCloudLook::Painted },
		{ EDreamSkyClouds::Volumetric, TEXT("/Game/Sky/MI_MyPaintedClouds.MI_MyPaintedClouds"), EDreamSkyCloudLook::Toon, EDreamSkyCloudLook::Painted },
		{ EDreamSkyClouds::Volumetric, TEXT("/Game/Sky/MI_StormClouds.MI_StormClouds"), EDreamSkyCloudLook::Toon, EDreamSkyCloudLook::Realistic },
	};
	// (A material of the level's own is not drawn any more: a warning says so, each time.)
	AddExpectedMessagePlain(TEXT("which is not drawn any more"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	for (const FCase& Case : Cases)
	{
		Sky.Clouds_DEPRECATED = Case.Saved;
		Sky.VolumetricCloudMaterial_DEPRECATED = Case.Material ? TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(Case.Material)) : TSoftObjectPtr<UMaterialInterface>();
		Sky.CloudLook = Case.Had;
		Sky.MigrateSavedClouds();
		TestEqual(FString::Printf(TEXT("saved as %d with %s: the look"), int32(Case.Saved), Case.Material ? Case.Material : TEXT("no material")),
			int32(Sky.CloudLook), int32(Case.Wanted));
	}
	TestNearlyEqual(TEXT("the shared style is left as it is"), Style ? Style->PaintedClouds.Extinction : 0.0f, StyleExtinction, 1e-6f);

	// The old names are read into the new ones (a property's path ends in ':').
	auto Redirected = [](const TCHAR* Old)
	{
		return FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Property, FCoreRedirectObjectName(FString(Old))).ToString();
	};
	TestEqual(TEXT("Clouds"), Redirected(TEXT("/Script/DreamSky.DreamSky.Clouds")), FString(TEXT("/Script/DreamSky.DreamSky:Clouds_DEPRECATED")));
	TestEqual(TEXT("VolumetricCloudMaterial"), Redirected(TEXT("/Script/DreamSky.DreamSky.VolumetricCloudMaterial")), FString(TEXT("/Script/DreamSky.DreamSky:VolumetricCloudMaterial_DEPRECATED")));
	TestEqual(TEXT("VolumetricSunScattering"), Redirected(TEXT("/Script/DreamSky.DreamSky.VolumetricSunScattering")), FString(TEXT("/Script/DreamSky.DreamSky:CloudSunScattering")));
	TestEqual(TEXT("VolumetricShadowTracingDistance"), Redirected(TEXT("/Script/DreamSky.DreamSky.VolumetricShadowTracingDistance")), FString(TEXT("/Script/DreamSky.DreamSky:CloudShadowTracingDistance")));
	return true;
}

// The clouds turned off and on again (DreamSky.CloudRender.Enable, as a device profile or a quality level may): the
// sun lights the ground again as it did, within a few frames. Their shadow's texture is made anew: it was made in the
// place of the old one, which the sun's light function still held, and the ground lost the sun for good.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCloudsBackSunTest, "DreamSky.Clouds.SunBackAfterSwitch", DreamSky::Tests::Flags)
bool FDreamSkyCloudsBackSunTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::Tests;
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("No RHI: skipped (run it in an editor that renders)."));
		return true;
	}
	FSkyWorld W;
	if (!TestNotNull(TEXT("clock"), W.Clock) || !TestNotNull(TEXT("sky actor"), W.Sky) || !TestNotNull(TEXT("sun"), W.Sky->SunLight.Get()))
	{
		return false;
	}
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
	Config.bAnimate = false;
	W.Clock->ApplyClockConfig(Config, true);

	// A slab of ground 100 m across, seen straight down from 20 m up.
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("a cube mesh"), Cube))
	{
		return false;
	}
	AStaticMeshActor* Ground = W.World->SpawnActor<AStaticMeshActor>(FVector(0.0, 0.0, -50.0), FRotator::ZeroRotator, Spawn);
	Ground->GetStaticMeshComponent()->SetStaticMesh(Cube);
	Ground->SetActorScale3D(FVector(100.0, 100.0, 1.0));
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	Target->RenderTargetFormat = RTF_RGBA16f;
	Target->InitAutoFormat(64, 64);
	Target->UpdateResourceImmediate(true);
	ASceneCapture2D* Capture = W.World->SpawnActor<ASceneCapture2D>(FVector(0.0, 0.0, 2000.0), FRotator(-90.0, 0.0, 0.0), Spawn);
	USceneCaptureComponent2D* Camera = Capture->GetCaptureComponent2D();
	Camera->TextureTarget = Target;
	Camera->CaptureSource = SCS_SceneColorHDR;
	Camera->FOVAngle = 30.0f;
	Camera->bCaptureEveryFrame = false;
	Camera->bCaptureOnMovement = false;
	W.Clock->ReportViewLocation(Capture->GetActorLocation(), false);

	// The ground's mean brightness after so many frames, each drawn.
	auto Brightness = [&W, Camera, Target](int32 Frames)
	{
		for (int32 i = 0; i < Frames; ++i)
		{
			W.Clock->Tick(0.016f);
			Camera->CaptureScene();
			FlushRenderingCommands();
		}
		TArray<FLinearColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
		double Sum = 0.0;
		for (const FLinearColor& P : Pixels)
		{
			Sum += P.R + P.G + P.B;
		}
		return Pixels.Num() > 0 ? Sum / Pixels.Num() : 0.0;
	};
	const double Lit = Brightness(16);
	// (What the ground is without the sun: the sky's light alone.)
	Camera->ShowFlags.SetDirectionalLights(false);
	const double Unlit = Brightness(4);
	Camera->ShowFlags.SetDirectionalLights(true);
	TestTrue(TEXT("control: the clouds drawn, a clear noon"), W.Sky->DrawsClouds());
	TestTrue(FString::Printf(TEXT("control: the sun lights the ground well above the sky alone (%.4g against %.4g)"), Lit, Unlit), Lit > 2.0 * Unlit);

	DreamWorld::Tests::FScopedVariables Variables;
	IConsoleVariable* Enable = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.CloudRender.Enable"));
	if (!TestNotNull(TEXT("DreamSky.CloudRender.Enable"), Enable))
	{
		return false;
	}
	Variables.Set(Enable, 0, ECVF_SetByScalability);
	const double Off = Brightness(8);
	Variables.Restore();
	const double Back = Brightness(8);
	const double Later = Brightness(30);
	AddInfo(FString::Printf(TEXT("the ground: clouds drawn %.4g, without the sun %.4g, clouds off %.4g, on again (8 frames) %.4g, (38 frames) %.4g"),
		Lit, Unlit, Off, Back, Later));
	TestTrue(TEXT("on again: the clouds drawn"), W.Sky->DrawsClouds());
	TestTrue(TEXT("and their shadow's texture made anew"), W.Sky->GetCloudShadowTarget() != nullptr);
	TestTrue(FString::Printf(TEXT("on again: within 8 frames the sun lights the ground as before (%.4g against %.4g)"), Back, Lit),
		FMath::Abs(Back - Lit) <= 0.02 * Lit);
	TestTrue(FString::Printf(TEXT("and it stays so (%.4g)"), Later), FMath::Abs(Later - Lit) <= 0.02 * Lit);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCloudShadowSunTest, "DreamSky.Clouds.ShadowsDoNotDimTheSunTwice", DreamSky::Tests::Flags)
bool FDreamSkyCloudShadowSunTest::RunTest(const FString& Parameters)
{
	// An overcast sky dims the sun for clouds that cast no shadow (the dome's), not for clouds that hide it themselves.
	const UDreamSkyStyle* Style = UDreamSkySubsystem::GetDefaultStyle();
	FDreamWorldEnvironment Env;
	Env.bActive = true;
	Env.CloudCoverage = 1.0f;
	auto Overcast = [Style, &Env](bool bCloudsShadowTheSun)
	{
		FDreamSkyLighting L;
		L.SunIlluminance = 10.0f;
		L.MoonIlluminance = 0.5f;
		L.MainLightIlluminance = 10.0f;
		L.bMainLightIsMoon = false;
		FDreamSkyLook Look;
		Style->ApplyWeather(Env, L, Look, bCloudsShadowTheSun);
		return L;
	};
	const FDreamSkyLighting Dome = Overcast(false);
	const FDreamSkyLighting Shadowing = Overcast(true);
	TestNearlyEqual(TEXT("the dome's overcast dims the sun"), Dome.SunIlluminance, 10.0f * (1.0f - Style->OvercastLightDimming), 1e-4f);
	TestNearlyEqual(TEXT("shadowing clouds leave the sun as it is"), Shadowing.SunIlluminance, 10.0f, 1e-4f);
	TestNearlyEqual(TEXT("and the main light with it"), Shadowing.MainLightIlluminance, 10.0f, 1e-4f);
	TestNearlyEqual(TEXT("the moon casts no cloud shadow: still dimmed"), Shadowing.MoonIlluminance, Dome.MoonIlluminance, 1e-5f);
	TestNearlyEqual(TEXT("what the shadow does not reach keeps the overcast's dimming"), Shadowing.SunOvercastScale, 1.0f - Style->OvercastLightDimming, 1e-4f);
	TestNearlyEqual(TEXT("nothing more to take where the sun was dimmed"), Dome.SunOvercastScale, 1.0f, 1e-6f);
	TestNearlyEqual(TEXT("exposure is the same either way"), Shadowing.ExposureEV100, Dome.ExposureEV100, 1e-5f);

	// While the sky cloud renderer draws the clouds, their shadow takes the sun off the ground through the sun's light
	// function: under an overcast the sun light is left whole (the same clouds are not counted twice) and only the shared
	// parameters' main light -- the materials read no light function -- is dimmed. So while the flat clouds stand in and
	// cast theirs. With neither the sky dims the sun light itself.
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("clock"), W.Clock) || !TestNotNull(TEXT("sky actor"), W.Sky))
	{
		return false;
	}
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
	auto SunUnder = [&W, &Config](float Cover)
	{
		FDreamWorldEnvironment Weather;
		Weather.bActive = true;
		Weather.CloudCoverage = Cover;
		W.Clock->SetEnvironment(Weather);
		// (A jump: the light is applied at once, not eased.)
		W.Clock->ApplyClockConfig(Config, true);
		W.Clock->Tick(0.016f);
		return W.Sky->SunLight->Intensity;
	};
	auto MainLight = [&W]()
	{
		FLinearColor Value = FLinearColor::Transparent;
		const UMaterialParameterCollection* Collection = Cast<UMaterialParameterCollection>(UDreamWorldSettings::Get()->ParameterCollection.TryLoad());
		const UMaterialParameterCollectionInstance* Instance = Collection ? W.World->GetParameterCollectionInstance(Collection) : nullptr;
		if (Instance)
		{
			Instance->GetVectorParameterValue(DreamSky::Names::MPC_MainLight, Value);
		}
		return Value.A;
	};
	const float Clear = SunUnder(0.0f);
	const float ClearMain = MainLight();
	const float Grey = SunUnder(1.0f);
	const float GreyMain = MainLight();
	if (!W.Clock->GetEnvironment().bActive || !FMath::IsNearlyEqual(W.Clock->GetEnvironment().CloudCoverage, 1.0f))
	{
		AddWarning(TEXT("the world's weather was set over the test's: the sky's dimming is not checked"));
		return true;
	}
	TestTrue(FString::Printf(TEXT("a clear noon has a sun (%.2f lux)"), Clear), Clear > 1.0f);
	const float Dimmed = Clear * (1.0f - Style->OvercastLightDimming);
	if (W.Sky->DrawsClouds() || W.Sky->DrawsFlatClouds())
	{
		TestNearlyEqual(FString::Printf(TEXT("the clouds' shadow (the renderer's, or the flat clouds') shades the ground: the sun light left whole (%.2f against %.2f lux)"), Grey, Clear), Grey,
			Clear, FMath::Max(1e-3f, Clear * 2e-3f));
	}
	else
	{
		TestNearlyEqual(FString::Printf(TEXT("no clouds' shadow: the overcast dims the sun light (%.2f against %.2f lux)"), Grey, Clear), Grey,
			Dimmed, FMath::Max(1e-3f, Clear * 2e-3f));
	}
	TestNearlyEqual(FString::Printf(TEXT("the materials' main light dimmed either way (%.2f against %.2f lux)"), GreyMain, ClearMain), GreyMain,
		ClearMain * (1.0f - Style->OvercastLightDimming), FMath::Max(1e-3f, ClearMain * 2e-3f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLightSourceTest, "DreamSky.Actor.SkyLightSource", DreamSky::Tests::Flags)
bool FDreamSkyLightSourceTest::RunTest(const FString& Parameters)
{
	// The sky light's source: the dome captured in real time (by default) or when it changed, or a cubemap, fixed or
	// tinted by the sky's ambient light.
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("clock"), W.Clock) || !TestNotNull(TEXT("sky actor"), W.Sky))
	{
		return false;
	}
	ADreamSky& Sky = *W.Sky;
	USkyLightComponent* Light = Sky.SkyLight;
	auto At = [&W](int32 Hour, float Minutes = 0.0f)
	{
		FDreamWorldClockConfig Config;
		Config.StartTime = FDateTime(2026, 6, 21, Hour, 0, 0) + FTimespan::FromMinutes(Minutes);
		W.Clock->ApplyClockConfig(Config, true);
		W.Clock->Tick(0.016f);
	};
	At(12);
	TestTrue(TEXT("by default: the dome captured in real time"), Light->SourceType == SLS_CapturedScene && Light->bRealTimeCapture);
	Sky.bRealTimeSkyCapture = false;
	At(12);
	TestTrue(TEXT("real time off: captured when it changed"), Sky.GetEffectiveSkyLightSource() == EDreamSkyLightSource::CaptureWhenChanged && !Light->bRealTimeCapture);
	Sky.bRealTimeSkyCapture = true;

	Sky.SkyLightSource = EDreamSkyLightSource::Cubemap;
	At(12);
	TestTrue(TEXT("a fixed cubemap: no capture"), Light->SourceType == SLS_SpecifiedCubemap && !Light->bRealTimeCapture);
	TestTrue(TEXT("none given: the engine's daylight one"), Light->Cubemap && Light->Cubemap->GetName() == TEXT("DaylightAmbientCubemap"));
	TestTrue(TEXT("white"), Light->GetLightColor().Equals(FLinearColor::White, 1e-5f));
	const float Fixed = Light->Intensity;

	Sky.SkyLightSource = EDreamSkyLightSource::TintedCubemap;
	At(12);
	TestTrue(TEXT("tinted: the plain white cube"), Light->Cubemap && Light->Cubemap->GetName() == TEXT("T_DreamSkyWhiteCube"));
	const FLinearColor Noon = Light->GetLightColor();
	const float NoonIntensity = Light->Intensity;
	TestTrue(FString::Printf(TEXT("tinted by the noon sky: blue (%s)"), *Noon.ToString()), Noon.B >= Noon.R && FMath::IsNearlyEqual(FMath::Max3(Noon.R, Noon.G, Noon.B), 1.0f, 1e-4f));
	TestTrue(TEXT("the ground below from the sky's ambient ground"), Light->bLowerHemisphereIsBlack);
	At(0);
	TestTrue(FString::Printf(TEXT("darker at night (%.4f against %.4f)"), Light->Intensity, NoonIntensity), Light->Intensity < 0.5f * NoonIntensity);
	TestTrue(TEXT("the fixed cubemap's brightness was the style's sky light intensity"), Fixed > 0.0f);

	// The console overrides it; back to the capture.
	DreamWorld::Tests::FScopedVariables Variables;
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.SkyLightSource"));
	if (TestNotNull(TEXT("DreamSky.SkyLightSource"), Forced))
	{
		Variables.Set(Forced, 0);
		At(12);
		TestTrue(TEXT("forced back to the real time capture"), Light->SourceType == SLS_CapturedScene && Light->bRealTimeCapture);
		TestTrue(TEXT("its colour white again"), Light->GetLightColor().Equals(FLinearColor::White, 1e-5f));
		Variables.Restore();
	}
	Sky.SkyLightSource = EDreamSkyLightSource::RealTimeCapture;
	At(12);
	TestTrue(TEXT("the capture again"), Light->SourceType == SLS_CapturedScene);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyOverridesTest, "DreamSky.Actor.Overrides", DreamSky::Tests::Flags)
bool FDreamSkyOverridesTest::RunTest(const FString& Parameters)
{
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("clock"), W.Clock) || !TestNotNull(TEXT("sky actor"), W.Sky))
	{
		return false;
	}
	ADreamSky& Sky = *W.Sky;
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
	// Every check jumps the clock to noon again: a jump applies the lighting at once (no easing).
	auto Noon = [&W, &Config]()
	{
		W.Clock->ApplyClockConfig(Config, true);
		W.Clock->Tick(0.016f);
	};
	Noon();
	const UDreamSkyStyle* Preset = Sky.GetEffectiveStyle();
	const float PresetCoverage = Preset->CloudCoverage;
	const float PlainSun = Sky.SunLight->Intensity;
	const float PlainBias = Sky.PostProcess->Settings.AutoExposureBias;
	const int32 DefaultCascades = GetDefault<ADreamSky>()->SunLight->DynamicShadowCascades;

	// A style setting: a private copy carries it, the preset stays as it was.
	Sky.CloudOverrides.bOverride_Coverage = true;
	Sky.CloudOverrides.Coverage = PresetCoverage > 0.5f ? 0.2f : 0.8f;
	Sky.RefreshOverrides();
	TestTrue(TEXT("the effective style is a copy"), Sky.GetEffectiveStyle() != Preset);
	TestNearlyEqual(TEXT("with the level's coverage"), Sky.GetEffectiveStyle()->CloudCoverage, Sky.CloudOverrides.Coverage, 1e-5f);
	TestNearlyEqual(TEXT("the preset is untouched"), Preset->CloudCoverage, PresetCoverage, 1e-5f);
	Sky.CloudOverrides.bOverride_FormationSpeed = true;
	Sky.CloudOverrides.FormationSpeed = Preset->CloudFormationSpeed + 1.5f;
	Sky.RefreshOverrides();
	TestNearlyEqual(TEXT("with the level's formation speed"), Sky.GetEffectiveStyle()->CloudFormationSpeed, Sky.CloudOverrides.FormationSpeed, 1e-5f);
	Sky.CloudOverrides.bOverride_FormationSpeed = false;
	Sky.RefreshOverrides();

	// A scale over the style's lighting.
	Sky.LightOverrides.bOverride_SunIntensity = true;
	Sky.LightOverrides.SunIntensity = 0.5f;
	Sky.RefreshOverrides();
	Noon();
	TestNearlyEqual(TEXT("the sun at half its illuminance"), Sky.SunLight->Intensity, PlainSun * 0.5f, FMath::Max(1e-3f, PlainSun * 1e-3f));

	// Exposure compensation: a brighter picture (manual mode, the bias is minus the exposure value).
	Sky.ExposureOverrides.bOverride_Compensation = true;
	Sky.ExposureOverrides.Compensation = 1.0f;
	Sky.RefreshOverrides();
	Noon();
	TestNearlyEqual(TEXT("one stop brighter"), Sky.PostProcess->Settings.AutoExposureBias, PlainBias + 1.0f, 1e-3f);

	// Auto exposure: eye adaptation held around the curve.
	Sky.ExposureOverrides.bOverride_Mode = true;
	Sky.ExposureOverrides.Mode = EDreamSkyExposureMode::Auto;
	Sky.RefreshOverrides();
	Noon();
	const FPostProcessSettings& Exposure = Sky.PostProcess->Settings;
	TestTrue(TEXT("auto exposure adapts (histogram)"), Exposure.bOverride_AutoExposureMethod && Exposure.AutoExposureMethod == AEM_Histogram);
	TestTrue(TEXT("within a range"), Exposure.bOverride_AutoExposureMinBrightness && Exposure.AutoExposureMinBrightness < Exposure.AutoExposureMaxBrightness);

	// A light's own setting, and back to the sky's default when unticked.
	Sky.LightOverrides.bOverride_ShadowCascades = true;
	Sky.LightOverrides.ShadowCascades = DefaultCascades + 2;
	Sky.RefreshOverrides();
	TestEqual(TEXT("the sun's cascades as set"), Sky.SunLight->DynamicShadowCascades, DefaultCascades + 2);
	Sky.LightOverrides.bOverride_ShadowCascades = false;
	Sky.RefreshOverrides();
	TestEqual(TEXT("unticked: the sky's default again"), Sky.SunLight->DynamicShadowCascades, DefaultCascades);

	// Nothing ticked: the preset itself.
	Sky.CloudOverrides = FDreamSkyCloudOverrides();
	Sky.LightOverrides = FDreamSkyLightOverrides();
	Sky.ExposureOverrides = FDreamSkyExposureOverrides();
	Sky.RefreshOverrides();
	TestTrue(TEXT("no overrides: the preset in effect"), Sky.GetEffectiveStyle() == Preset);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyInteriorAndFlashTest, "DreamSky.Style.InteriorAndFlash", DreamSky::Tests::Flags)
bool FDreamSkyInteriorAndFlashTest::RunTest(const FString& Parameters)
{
	const UDreamSkyStyle* Style = UDreamSkySubsystem::GetDefaultStyle();
	FDreamCelestialSettings Settings;
	const double Noon = DreamWorld::Celestial::FromDateTime(FDateTime(2026, 6, 21, 12, 0, 0));
	const FDreamSkyLighting Day = Style->EvaluateLighting(DreamWorld::Celestial::Evaluate(Settings, Noon));

	// Indoors lifts the exposure by InteriorExposureLift; half indoors by half; an unknown probe does nothing.
	FDreamViewOcclusion Room;
	Room.Interior = 1.0f;
	Room.bValid = true;
	FDreamSkyLighting In = Day;
	Style->ApplyInterior(Room, In);
	TestNearlyEqual(TEXT("indoors lifts the exposure"), In.ExposureEV100, Day.ExposureEV100 - Style->InteriorExposureLift, 1e-4f);
	Room.Interior = 0.5f;
	FDreamSkyLighting Half = Day;
	Style->ApplyInterior(Room, Half);
	TestNearlyEqual(TEXT("half indoors, half the lift"), Half.ExposureEV100, Day.ExposureEV100 - 0.5f * Style->InteriorExposureLift, 1e-4f);
	Room.bValid = false;
	FDreamSkyLighting Unknown = Day;
	Style->ApplyInterior(Room, Unknown);
	TestEqual(TEXT("no probe, no change"), Unknown.ExposureEV100, Day.ExposureEV100);

	// A flash at noon is brightened with the exposure, so it still reads in daylight.
	FDreamWorldEnvironment Env;
	Env.bActive = true;
	Env.LightningFlash = 1.0f;
	Env.LightningDirection = FVector(1, 0, 1).GetSafeNormal();
	FDreamSkyLighting Flash = Day;
	Style->ApplyFlash(Env, Flash);
	const float Gain = FMath::Pow(2.0f, FMath::Max(0.0f, Day.ExposureEV100 - Style->LightningReferenceEV) * Style->LightningExposureCompensation);
	TestNearlyEqual(TEXT("flash gain follows the exposure"), Flash.FlashGain, Gain, 1e-4f);
	TestTrue(TEXT("daylight brightens the flash"), Flash.FlashGain > 1.0f);
	TestNearlyEqual(TEXT("the flash light"), Flash.LightningIlluminance, Gain * Style->LightningLightIlluminance, 1e-3f);
	TestTrue(TEXT("the flash brightens the ambient light"), Flash.AmbientSky.R > Day.AmbientSky.R);
	Env.LightningFlash = 0.0f;
	FDreamSkyLighting Calm = Day;
	Style->ApplyFlash(Env, Calm);
	TestEqual(TEXT("no flash, no flash light"), Calm.LightningIlluminance, 0.0f);

	// The actor's flash light follows: lit toward the strike during a flash, black between flashes.
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("sky actor"), W.Sky))
	{
		return false;
	}
	W.Sky->ApplyLighting(Flash, *Style, true);
	TestNearlyEqual(TEXT("flash light on"), W.Sky->LightningLight->Intensity, Flash.LightningIlluminance, 1e-3f);
	TestTrue(TEXT("shining away from the strike"), FVector::DotProduct(W.Sky->LightningLight->GetForwardVector(), Env.LightningDirection) < -0.99);
	TestFalse(TEXT("no flash shadows by default"), W.Sky->LightningLight->CastShadows);
	W.Sky->ApplyLighting(Calm, *Style, false);
	TestEqual(TEXT("flash light off between flashes"), W.Sky->LightningLight->Intensity, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyParametersTest, "DreamSky.Parameters", DreamSky::Tests::Flags)
bool FDreamSkyParametersTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::Names;
	for (const FName& Name : { MPC_Zenith, MPC_Horizon, MPC_SunDisk, MPC_Cloud0, MPC_MainLight, MPC_AmbientSky, MPC_DayPhase, MPC_SkyExtra, MPC_SkyHaze, MPC_Cloud2, MPC_Cloud3 })
	{
		TestTrue(*FString::Printf(TEXT("%s registered"), *Name.ToString()), FDreamWorldParameters::IsRegistered(Name));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCloudShaderArraysTest, "DreamSky.Clouds.ShaderArrays", DreamSky::Tests::Flags)
bool FDreamSkyCloudShaderArraysTest::RunTest(const FString& Parameters)
{
	// The cloud renderer's shader declares its parameter arrays by size: one shorter than the C++ fills reads what lies
	// past its end as 0, with no error anywhere (the realistic look's multiple scattering went unused so).
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("DreamDynamicWorld"));
	if (!TestTrue(TEXT("the plugin"), Plugin.IsValid()))
	{
		return false;
	}
	FString Source;
	if (!TestTrue(TEXT("the shader's source"), FFileHelper::LoadFileToString(Source, *FPaths::Combine(Plugin->GetBaseDir(), TEXT("Shaders/Private/DreamSkyCloudRender.usf")))))
	{
		return false;
	}
	const auto Declared = [&Source](const TCHAR* Name) -> int32
	{
		const FString Key = FString::Printf(TEXT("float4 %s["), Name);
		const int32 At = Source.Find(Key, ESearchCase::CaseSensitive);
		return At == INDEX_NONE ? -1 : FCString::Atoi(*Source.Mid(At + Key.Len(), 6));
	};
	TestEqual(TEXT("LookParameters as packed"), Declared(TEXT("LookParameters")), FDreamSkyCloudViewExtension::NumLookParameters);
	TestEqual(TEXT("Parameters as the collection's"), Declared(TEXT("Parameters")), FDreamSkyCloudViewExtension::NumParameters);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCloudLookParametersTest, "DreamSky.Clouds.LookParameters", DreamSky::Tests::Flags)
bool FDreamSkyCloudLookParametersTest::RunTest(const FString& Parameters)
{
	// The rendered clouds' realistic and painted looks go by the style's realistic and painted clouds, the level's
	// overrides over them.
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("sky actor"), W.Sky))
	{
		return false;
	}
	ADreamSky& Sky = *W.Sky;
	Sky.CloudLook = EDreamSkyCloudLook::Realistic;
	TestTrue(TEXT("the actor's look (the console's left alone)"), Sky.GetEffectiveCloudLook() == EDreamSkyCloudLook::Realistic);
	FDreamSkyCloudLookParameters P;
	Sky.GetCloudLookParameters(P);
	// The style's defaults are the looks as they were tuned (the parameters' own defaults).
	const FDreamSkyCloudLookParameters Tuned;
	TestNearlyEqual(TEXT("the default style: the tuned realistic extinction"), P.Extinction, Tuned.Extinction, 1e-6f);
	TestNearlyEqual(TEXT("its multiple scattering"), P.MultiScatter, Tuned.MultiScatter, 1e-6f);
	TestNearlyEqual(TEXT("its diffuse relief"), P.DiffuseRelief, Tuned.DiffuseRelief, 1e-6f);
	TestNearlyEqual(TEXT("its internal motion"), P.BillowMotion, Tuned.BillowMotion, 1e-6f);
	TestNearlyEqual(TEXT("the tuned painted extinction"), P.PaintExtinction, Tuned.PaintExtinction, 1e-6f);
	TestNearlyEqual(TEXT("its tone"), P.LitToneAt, Tuned.LitToneAt, 1e-6f);
	TestTrue(TEXT("its shade tint"), P.PaintShadeTint.Equals(Tuned.PaintShadeTint, 1e-6f));
	TestNearlyEqual(TEXT("the shading's reach"), P.ShadowReach, Tuned.ShadowReach, 1.0f);
	TestTrue(TEXT("the multiple scattering: the tails with the field's confidence"), P.MultipleScattering == EDreamSkyMultipleScattering::Combined);

	UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
	Style->RealisticClouds.Extinction = 0.12f;
	Style->RealisticClouds.Glow = 1.1f;
	Style->RealisticClouds.DiffuseRelief = 0.23f;
	Style->RealisticClouds.BillowMotion = 0.61f;
	Style->PaintedClouds.Extinction = 0.45f;
	Style->PaintedClouds.EdgeSoftness = 0.1f;
	Style->PaintedClouds.SilverLining = 2.0f;
	Style->PaintedClouds.DeckTopRelief = 0.4f;
	Style->RealisticClouds.MultipleScattering = EDreamSkyMultipleScattering::DualExponential;
	Style->RealisticClouds.LongTail = 0.9f;
	Style->RealisticClouds.LeeSlope = 0.7f;
	Style->CloudShadowReach = 3000000.0f;
	Sky.Style = Style;
	Sky.RefreshOverrides();
	Sky.GetCloudLookParameters(P);
	TestNearlyEqual(TEXT("realistic: the style's extinction"), P.Extinction, 0.12f, 1e-6f);
	TestNearlyEqual(TEXT("its glow"), P.Glow, 1.1f, 1e-6f);
	TestNearlyEqual(TEXT("painted: the style's extinction"), P.PaintExtinction, 0.45f, 1e-6f);
	TestNearlyEqual(TEXT("its edge softness"), P.EdgeSoftness, 0.1f, 1e-6f);
	TestNearlyEqual(TEXT("its silver lining"), P.SilverLining, 2.0f, 1e-6f);
	TestNearlyEqual(TEXT("its deck top's relief"), P.PaintDeckTopRelief, 0.4f, 1e-6f);
	{
		// (Packed where the march reads it: the painted look's last vector's w.)
		TArray<FVector4f> Packed;
		Packed.SetNumZeroed(FDreamSkyCloudViewExtension::NumLookParameters);
		FDreamSkyCloudViewExtension::PackLookParameters(P, Packed.GetData());
		TestNearlyEqual(TEXT("packed for the march"), Packed[156].W, 0.4f, 1e-6f);
		// The realistic look's multiple scattering: its model and its settings, after the colour scales.
		TestTrue(TEXT("the style's multiple scattering"), P.MultipleScattering == EDreamSkyMultipleScattering::DualExponential);
		TestNearlyEqual(TEXT("its model packed"), Packed[164].W, 1.0f, 1e-6f);
		TestNearlyEqual(TEXT("the style's diffuse relief packed"), Packed[162].Z, 0.23f, 1e-6f);
		TestNearlyEqual(TEXT("the style's motion packed"), Packed[162].W, 0.61f, 1e-6f);
		TestTrue(TEXT("the shared lighting has no view inspection"), Packed[17].Z == 0.0f && Packed[17].W == 0.0f && Packed[7].W == 0.0f);
		TestNearlyEqual(TEXT("its long tail packed"), Packed[163].Z, 0.9f, 1e-6f);
		TestNearlyEqual(TEXT("its lee slope packed"), Packed[165].Z, 0.7f, 1e-6f);
	}
	TestNearlyEqual(TEXT("the style's shading reach"), P.ShadowReach, 3000000.0f, 1.0f);
	TestNearlyEqual(TEXT("the sun's scattering, the sky's own"), P.SunScattering, Sky.CloudSunScattering, 1e-5f);
	TestNearlyEqual(TEXT("how far a shadow looks, the sky's own"), P.ShadowTracingDistance, Sky.CloudShadowTracingDistance, 1e-5f);
	// The light as the engine's clouds take it: by day the sun light component, its own colour times its illuminance.
	if (W.Clock)
	{
		FDreamWorldClockConfig Config;
		Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
		W.Clock->ApplyClockConfig(Config, true);
		W.Clock->Tick(0.016f);
		Sky.GetCloudLookParameters(P);
		const FLinearColor Sun = Sky.SunLight->GetLightColor() * Sky.SunLight->Intensity;
		TestTrue(FString::Printf(TEXT("noon: the sun light's colour x lux (%s vs %s)"), *P.LightIlluminance.ToString(), *Sun.ToString()),
			Sun.R > 0.0f && P.LightIlluminance.Equals(Sun, 1e-3f * FMath::Max(1.0f, Sun.R)));
		// The height fog the engine lays over its clouds, as the sky's fog component has it.
		TestNearlyEqual(TEXT("the fog's density"), P.FogDensity, Sky.HeightFog->FogDensity, 1e-6f);
		TestNearlyEqual(TEXT("its falloff"), P.FogHeightFalloff, Sky.HeightFog->FogHeightFalloff, 1e-6f);
		TestNearlyEqual(TEXT("its max opacity"), P.FogMaxOpacity, Sky.HeightFog->FogMaxOpacity, 1e-6f);
		TestTrue(TEXT("its colour"), P.FogColor.Equals(Sky.HeightFog->FogInscatteringLuminance, 1e-5f));
	}
	const float RealisticExtinction = P.Extinction;
	const float PaintedExtinction = P.PaintExtinction;

	Sky.CloudOverrides.bOverride_Extinction = true;
	Sky.CloudOverrides.Extinction = 0.2f;
	Sky.CloudOverrides.bOverride_Glow = true;
	Sky.CloudOverrides.Glow = 1.7f;
	Sky.CloudOverrides.bOverride_SilverLining = true;
	Sky.CloudOverrides.SilverLining = 3.0f;
	Sky.GetCloudLookParameters(P);
	TestNearlyEqual(TEXT("overridden extinction: the look in use takes it"), P.Extinction, 0.2f, 1e-5f);
	TestNearlyEqual(TEXT("the other keeps its own"), P.PaintExtinction, PaintedExtinction, 1e-5f);
	TestNearlyEqual(TEXT("overridden glow"), P.Glow, 1.7f, 1e-5f);
	TestNearlyEqual(TEXT("overridden silver lining"), P.SilverLining, 3.0f, 1e-5f);
	Sky.CloudLook = EDreamSkyCloudLook::Painted;
	Sky.GetCloudLookParameters(P);
	TestNearlyEqual(TEXT("painted in use: it takes the extinction"), P.PaintExtinction, 0.2f, 1e-5f);
	TestNearlyEqual(TEXT("and the realistic keeps its own"), P.Extinction, RealisticExtinction, 1e-5f);
	TestNearlyEqual(TEXT("the style itself is left as it was"), Style->PaintedClouds.Extinction, 0.45f, 1e-6f);
#if WITH_EDITOR
	// An artist dragging a slider on the style asset: the sky takes it at once -- through its private copy too, where
	// the level overrides some of the style (as here) -- and the renderer reads it every frame.
	Style->RealisticClouds.LongTail = 1.4f;
	FPropertyChangedEvent Dragged(FDreamSkyRealisticClouds::StaticStruct()->FindPropertyByName(TEXT("LongTail")), EPropertyChangeType::Interactive);
	FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Style, Dragged);
	Sky.GetCloudLookParameters(P);
	TestNearlyEqual(TEXT("a style edit reaches the renderer's settings at once"), P.LongTail, 1.4f, 1e-6f);
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyCloudToStyleTest, "DreamSky.Clouds.ColoursTowardStyle", DreamSky::Tests::Flags)
bool FDreamSkyCloudToStyleTest::RunTest(const FString& Parameters)
{
	// The clouds' physical colours take the style's hue as the sun goes down: none of it at noon, at night all of it for
	// the shade and most of it for the lit side (so the night's blue ambient floor never comes out saturated blue), the
	// colour scales after it white.
	DreamSky::Tests::FSkyWorld W;
	if (!TestNotNull(TEXT("sky actor"), W.Sky) || !TestNotNull(TEXT("clock"), W.Clock))
	{
		return false;
	}
	ADreamSky& Sky = *W.Sky;
	auto At = [&W, &Sky](int32 Hour)
	{
		FDreamWorldClockConfig Config;
		Config.StartTime = FDateTime(2026, 6, 21, Hour, 0, 0);
		W.Clock->ApplyClockConfig(Config, true);
		W.Clock->Tick(0.016f);
		FDreamSkyCloudLookParameters P;
		Sky.GetCloudLookParameters(P);
		return P;
	};
	const FDreamSkyCloudLookParameters Noon = At(12);
	TestTrue(FString::Printf(TEXT("noon: the physical hue as it is (%s)"), *Noon.CloudToStyle.ToString()), Noon.CloudToStyle.Equals(FVector4f(0.0f, 0.0f, 0.0f, 0.0f), 1e-5f));
	const FDreamSkyCloudLookParameters Night = At(0);
	TestNearlyEqual(TEXT("night: the toon shade all of the way to the style's hue"), Night.CloudToStyle.Y, 1.0f, 1e-5f);
	TestNearlyEqual(TEXT("and the painted shade"), Night.CloudToStyle.W, 1.0f, 1e-5f);
	TestTrue(FString::Printf(TEXT("the lit side most of the way (%s)"), *Night.CloudToStyle.ToString()), Night.CloudToStyle.X >= 0.5f && Night.CloudToStyle.Z >= 0.5f);
	for (const FLinearColor& Scale : { Night.CloudLitScale, Night.CloudShadeScale, Night.PaintedCloudLitScale, Night.PaintedCloudShadeScale })
	{
		TestTrue(FString::Printf(TEXT("the scales white (%s)"), *Scale.ToString()), Scale.Equals(FLinearColor::White, 1e-4f));
	}
	return true;
}
