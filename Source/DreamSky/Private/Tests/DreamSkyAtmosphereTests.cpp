// Copyright DreamMoon. All Rights Reserved.

#include "DreamAtmosphereAerial.h"
#include "DreamAtmosphereSettings.h"
#include "DreamAtmosphereSubsystem.h"
#include "DreamAtmosphereTables.h"
#include "DreamSky.h"
#include "DreamSkyLayerLook.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamSkyTestHelpers.h"
#include "Engine/VolumeTexture.h"
#include "DreamWorldSettings.h"
#include "DreamWorldSubsystem.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

#include "Engine/World.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSkyAtmosphereTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	float Luma(const FLinearColor& C)
	{
		return 0.2126f * C.R + 0.7152f * C.G + 0.0722f * C.B;
	}

	using DreamSkyTests::FKeptSetting;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyAtmosphereBridgeTest, "DreamSky.Atmosphere.PhysicalSky", DreamSkyAtmosphereTests::Flags)
bool FDreamSkyAtmosphereBridgeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSkyAtmosphereTests;
	if (!FApp::CanEverRender() || GUsingNullRHI)
	{
		AddInfo(TEXT("No renderer (-nullrhi): no atmosphere tables, the sky keeps the style's curves. Run with a renderer (-RenderOffscreen)."));
		return true;
	}
	FKeptSetting GradientBlend(TEXT("r.DreamSky.GradientBlendOverride"));
	if (!TestNotNull(TEXT("the gradient's switch"), GradientBlend.Variable))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamSkySubsystem* SkySubsystem = World->GetSubsystem<UDreamSkySubsystem>();
	UDreamAtmosphereSubsystem* Atmosphere = UDreamAtmosphereSubsystem::Get(World);
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamSky* Sky = World->SpawnActor<ADreamSky>(Spawn);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("sky"), SkySubsystem) || !TestNotNull(TEXT("atmosphere"), Atmosphere) || !TestNotNull(TEXT("sky actor"), Sky))
	{
		return false;
	}
	const UDreamSkyStyle* Style = Sky->GetEffectiveStyle();
	if (!TestNotNull(TEXT("style"), Style))
	{
		return false;
	}
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 14, 0, 0);
	Config.bAnimate = false;
	Clock->ApplyClockConfig(Config, true);
	auto Settle = [&]()
	{
		for (int32 i = 0; i < 3; ++i)
		{
			Atmosphere->Tick(0.0f);
			Clock->Tick(0.0f);
		}
		FlushRenderingCommands();
	};

	// The style's air reaches the atmosphere, its tables are built and read back.
	Settle();
	TestTrue(TEXT("the atmosphere takes the style's air"), Atmosphere->GetParameters().Equals(Style->Atmosphere));
	if (!TestTrue(TEXT("and its sky is ready"), Atmosphere->IsSkyReady()))
	{
		return false;
	}

	// The gradient all the way: the style's curves, exactly.
	GradientBlend.Set(TEXT("1"));
	Settle();
	const FDreamSkyLighting Curves = SkySubsystem->GetLighting();
	const FDreamSkyLook CurvesLook = SkySubsystem->GetLook();

	// The physical sky: the sun's light through the air, the sky as bright as the style's (its colour the air's), the fog
	// only the weather's (none in this calm).
	GradientBlend.Set(TEXT("0"));
	Settle();
	const FDreamSkyLighting Air = SkySubsystem->GetLighting();
	const FDreamSkyLook AirLook = SkySubsystem->GetLook();
	const float SunZ = float(Clock->GetCelestial().SunDirection.GetSafeNormal().Z);
	const float Expected = Luma(Atmosphere->GetSunLight()) * Luma(Atmosphere->GetTables()->LightTransmittance(SunZ));
	TestTrue(FString::Printf(TEXT("the sun is the air's (%.2f, expected %.2f; the style's %.2f)"), Air.SunIlluminance, Expected, Curves.SunIlluminance),
		FMath::IsNearlyEqual(Air.SunIlluminance, Expected, 0.05f * Expected + 1.0e-3f));
	TestTrue(TEXT("about as bright as the style's sun"), FMath::IsNearlyEqual(Air.SunIlluminance, Curves.SunIlluminance, 0.25f * Curves.SunIlluminance));
	const float StyleSky = 0.5f * (Luma(CurvesLook.Zenith) + Luma(CurvesLook.Horizon));
	const float AirSky = 0.5f * (Luma(AirLook.Zenith) + Luma(AirLook.Horizon));
	TestTrue(FString::Printf(TEXT("the sky as bright as the style's (%.4f against %.4f)"), AirSky, StyleSky), FMath::IsNearlyEqual(AirSky, StyleSky, 0.05f * StyleSky));
	TestTrue(TEXT("a zenith bluer than its horizon"), AirLook.Zenith.B / FMath::Max(AirLook.Zenith.R, 1.0e-6f) > AirLook.Horizon.B / FMath::Max(AirLook.Horizon.R, 1.0e-6f));
	TestTrue(TEXT("the ambient light from it"), Luma(Air.AmbientSky) > 0.0f && !Air.AmbientSky.Equals(Curves.AmbientSky, 1.0e-4f));
	if (UDreamAtmosphereSettings::Get()->bAerialPerspective)
	{
		TestTrue(FString::Printf(TEXT("no clear-weather haze in the height fog (%.5f; the style's %.5f)"), Air.FogDensity, Curves.FogDensity), Air.FogDensity < 0.1f * Curves.FogDensity);
	}

	// Back to the gradient: the curves again, to the last digit.
	GradientBlend.Set(TEXT("1"));
	Settle();
	const FDreamSkyLighting Again = SkySubsystem->GetLighting();
	TestTrue(TEXT("the gradient again gives the style's lighting exactly"),
		Again.SunIlluminance == Curves.SunIlluminance && Again.SunColor.Equals(Curves.SunColor, 1.0e-6f) && Again.AmbientSky.Equals(Curves.AmbientSky, 1.0e-6f)
		&& Again.FogDensity == Curves.FogDensity && Again.FogColor.Equals(Curves.FogColor, 1.0e-6f));
	TestTrue(TEXT("and the style's dome colours"), SkySubsystem->GetLook().Zenith.Equals(CurvesLook.Zenith, 1.0e-6f) && SkySubsystem->GetLook().Horizon.Equals(CurvesLook.Horizon, 1.0e-6f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyAtmosphereBakedTest, "DreamSky.Atmosphere.BakedSky", DreamSkyAtmosphereTests::Flags)
bool FDreamSkyAtmosphereBakedTest::RunTest(const FString& Parameters)
{
	using namespace DreamSkyAtmosphereTests;
	if (!FApp::CanEverRender() || GUsingNullRHI)
	{
		AddInfo(TEXT("No renderer (-nullrhi): nothing to bake from."));
		return true;
	}
	FKeptSetting ForceBaked(TEXT("r.DreamAtmosphere.ForceBakedSky"));
	FKeptSetting Physical(TEXT("r.DreamSky.PhysicalSky"));
	FKeptSetting GradientBlend(TEXT("r.DreamSky.GradientBlendOverride"));
	if (!TestNotNull(TEXT("the baked sky's switch"), ForceBaked.Variable) || !TestNotNull(TEXT("the physical sky's switch"), Physical.Variable)
		|| !TestNotNull(TEXT("the gradient's switch"), GradientBlend.Variable))
	{
		return false;
	}
	ForceBaked.Set(TEXT("0"));
	Physical.Set(TEXT("1"));
#if WITH_EDITOR
	// (The bake of another layout below: one warning, however many frames it is there.)
	AddExpectedMessagePlain(TEXT("so it is not used"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
#endif
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamSkySubsystem* SkySubsystem = World->GetSubsystem<UDreamSkySubsystem>();
	UDreamAtmosphereSubsystem* Atmosphere = UDreamAtmosphereSubsystem::Get(World);
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamSky* Sky = World->SpawnActor<ADreamSky>(Spawn);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("sky"), SkySubsystem) || !TestNotNull(TEXT("atmosphere"), Atmosphere) || !TestNotNull(TEXT("sky actor"), Sky))
	{
		return false;
	}
	// A style of the test's own (the default one is an asset), the default's values.
	UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
	Sky->Style = Style;
	TestTrue(TEXT("the style the test changes is its own, not the asset"), Sky->GetEffectiveStyle() == Style && !Style->IsAsset()
		&& Style->GetOutermost() == GetTransientPackage() && Style != UDreamSkySubsystem::GetDefaultStyle());
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 17, 0, 0);
	Config.bAnimate = false;
	Clock->ApplyClockConfig(Config, true);
	auto Settle = [&]()
	{
		for (int32 i = 0; i < 3; ++i)
		{
			Atmosphere->Tick(0.0f);
			Clock->Tick(0.0f);
		}
		FlushRenderingCommands();
	};
	GradientBlend.Set(TEXT("0"));
	Settle();
	if (!TestTrue(TEXT("the GPU's sky is ready"), Atmosphere->IsSkyReady() && !Atmosphere->IsSkyBaked()))
	{
		return false;
	}
#if WITH_EDITOR
	const FDreamSkyLighting Gpu = SkySubsystem->GetLighting();
	const FDreamSkyLook GpuLook = SkySubsystem->GetLook();

	// Baked from the same air (as Setup and DreamSky.BakeSky do, into the transient package here).
	FDreamAtmosphereBakedSky Baked;
	UVolumeTexture* Texture = Atmosphere->GetTables()->BakeSky(GetTransientPackage(), TEXT("DreamSkyTestBakedSky"), 1.0e4f, Baked);
	if (!TestNotNull(TEXT("baked"), Texture))
	{
		return false;
	}
	TestTrue(TEXT("a zenith and a horizon for each light elevation"), Baked.Zenith.Num() == Atmosphere->GetTables()->GetCpuSkySize().Z && Baked.IsFor(Style->Atmosphere));
	Style->BakedSky = Baked;

	// As on a GPU that cannot build the tables: the baked sky, lighting the sky as the GPU's did.
	ForceBaked.Set(TEXT("1"));
	Settle();
	TestTrue(TEXT("the sky comes from the baked table"), Atmosphere->IsSkyReady() && Atmosphere->IsSkyBaked());
	TestTrue(TEXT("the dome samples the baked texture"), Atmosphere->GetSkyTexture() == Texture);
	TestTrue(TEXT("decoded by its scale"), FMath::IsNearlyEqual(Atmosphere->GetSkyDecode(), 1.0e-4f, 1.0e-9f));
	const FDreamSkyLighting Mobile = SkySubsystem->GetLighting();
	const FDreamSkyLook MobileLook = SkySubsystem->GetLook();
	TestTrue(FString::Printf(TEXT("the same sun (%.3f, the GPU's %.3f)"), Mobile.SunIlluminance, Gpu.SunIlluminance), FMath::IsNearlyEqual(Mobile.SunIlluminance, Gpu.SunIlluminance, 1.0e-3f));
	TestTrue(FString::Printf(TEXT("the same sky: zenith %s against %s"), *MobileLook.Zenith.ToString(), *GpuLook.Zenith.ToString()),
		MobileLook.Zenith.Equals(GpuLook.Zenith, 0.02f * FMath::Max(Luma(GpuLook.Zenith), 1.0e-3f)) && MobileLook.Horizon.Equals(GpuLook.Horizon, 0.02f * FMath::Max(Luma(GpuLook.Horizon), 1.0e-3f)));
	TestTrue(TEXT("the same ambient"), Mobile.AmbientSky.Equals(Gpu.AmbientSky, 0.02f * FMath::Max(Luma(Gpu.AmbientSky), 1.0e-3f)));

	// A bake in another layout (here one from before bakes had a number) is not read as one in this: the sky is exactly the
	// style's own gradient, as with the physical sky off, for as long as it is there -- and one warning says so.
	TestEqual(TEXT("baked in the layout the sky is read with"), Baked.Layout, FDreamAtmosphereBakedSky::CurrentLayout());
	Style->BakedSky.Layout = 0;
	Settle();
	Settle();
	TestFalse(TEXT("a bake in another layout is not taken"), Atmosphere->IsSkyReady() || Atmosphere->IsSkyBaked());
	TestTrue(TEXT("the dome has no table and draws the gradient"), Atmosphere->GetSkyTexture() == nullptr && Atmosphere->GetSkyDecode() == 0.0f);
	const FDreamSkyLighting Fallback = SkySubsystem->GetLighting();
	const FDreamSkyLook FallbackLook = SkySubsystem->GetLook();
	Physical.Set(TEXT("0"));
	Settle();
	const FDreamSkyLighting Curves = SkySubsystem->GetLighting();
	const FDreamSkyLook CurvesLook = SkySubsystem->GetLook();
	Physical.Set(TEXT("1"));
	TestTrue(FString::Printf(TEXT("the sky is the style's: zenith %s against %s"), *FallbackLook.Zenith.ToString(), *CurvesLook.Zenith.ToString()),
		FallbackLook.Zenith == CurvesLook.Zenith && FallbackLook.Horizon == CurvesLook.Horizon && FallbackLook.Ground == CurvesLook.Ground);
	TestTrue(TEXT("and so is its light"), Fallback.SunIlluminance == Curves.SunIlluminance && Fallback.SunColor == Curves.SunColor
		&& Fallback.AmbientSky == Curves.AmbientSky && Fallback.AmbientEquator == Curves.AmbientEquator && Fallback.FogColor == Curves.FogColor);
	TestFalse(TEXT("which is not the physical sky's"), FallbackLook.Zenith.Equals(MobileLook.Zenith, 1.0e-4f));
	Style->BakedSky.Layout = FDreamAtmosphereBakedSky::CurrentLayout();
	Settle();
	TestTrue(TEXT("back in this layout the bake is taken again"), Atmosphere->IsSkyReady() && Atmosphere->IsSkyBaked() && Atmosphere->GetSkyTexture() == Texture);

	// A bake for other air does not stand for this one: the gradient there.
	Style->BakedSky.BakedFor.MieScattering *= 3.0f;
	Settle();
	TestFalse(TEXT("a bake of other air is not taken"), Atmosphere->IsSkyReady());
	TestEqual(TEXT("and the dome draws the gradient (no table)"), Atmosphere->GetSkyDecode(), 0.0f);
#else
	// The CPU summary is available in a game build. Creating the source texture
	// and comparing it with the live GPU table require the editor bake.
	FDreamAtmosphereBakedSky Baked;
	if (!TestTrue(TEXT("sky summary"), Atmosphere->GetTables()->MakeBakedSummary(Baked))) { return false; }
	TestTrue(TEXT("a zenith and a horizon for each light elevation"), Baked.Zenith.Num() == Atmosphere->GetTables()->GetCpuSkySize().Z && Baked.IsFor(Style->Atmosphere));
	TestEqual(TEXT("baked in the layout the sky is read with"), Baked.Layout, FDreamAtmosphereBakedSky::CurrentLayout());
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyAtmosphereWeatherTest, "DreamSky.Atmosphere.AerialWeather", DreamSkyAtmosphereTests::Flags)
bool FDreamSkyAtmosphereWeatherTest::RunTest(const FString& Parameters)
{
	using namespace DreamSkyAtmosphereTests;
	namespace Aerial = DreamAtmosphere::Aerial;

	// The frame: clear weather leaves it exactly as it was; an overcast dims the lights and lends the air a grey.
	Aerial::FFrame Clear;
	Clear.SunLight = FVector3f(11.0f, 10.0f, 9.0f);
	Clear.MoonLight = FVector3f(1.0f, 1.0f, 1.2f);
	const FLinearColor Horizon(0.4f, 0.6f, 1.0f);
	Aerial::FFrame Same = Clear;
	Aerial::ApplyWeather(Same, FDreamAtmosphereWeather(), Horizon);
	TestTrue(TEXT("clear weather: the lights untouched"), Same.SunLight == Clear.SunLight && Same.MoonLight == Clear.MoonLight);
	TestTrue(TEXT("no veil, the identity grade"), Same.VeilLight == FVector3f::ZeroVector && Same.WeatherGrade == FVector4f(1.0f, 1.0f, 1.0f, 1.0f));
	FDreamAtmosphereWeather Deck;
	Deck.DirectLight = 0.25f;
	Deck.DiffuseLight = 0.75f;
	Deck.Saturation = 0.3f;
	Deck.Tint = FLinearColor(0.7f, 0.7f, 0.7f);
	Aerial::FFrame Grey = Clear;
	Aerial::ApplyWeather(Grey, Deck, Horizon);
	TestTrue(TEXT("the sun and the moon dimmed by the direct share"), Grey.SunLight.Equals(Clear.SunLight * 0.25f, 1.0e-5f) && Grey.MoonLight.Equals(Clear.MoonLight * 0.25f, 1.0e-5f));
	TestTrue(TEXT("the veil: the clear horizon's brightness, grey, times the diffuse share"),
		FMath::IsNearlyEqual(Grey.VeilLight.X, Luma(Horizon) * 0.75f, 1.0e-5f) && Grey.VeilLight.X == Grey.VeilLight.Y && Grey.VeilLight.Y == Grey.VeilLight.Z);
	TestTrue(TEXT("the grade carried"), Grey.WeatherGrade.Equals(FVector4f(0.7f, 0.7f, 0.7f, 0.3f), 1.0e-6f));

	// The sky sets it from the weather every frame.
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamAtmosphereSubsystem* Atmosphere = UDreamAtmosphereSubsystem::Get(World);
	if (!Atmosphere)
	{
		AddInfo(TEXT("The atmosphere is off in the project settings: nothing to weather."));
		return true;
	}
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamSky* Sky = World->SpawnActor<ADreamSky>(Spawn);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("sky actor"), Sky) || !TestNotNull(TEXT("style"), Sky->GetEffectiveStyle()))
	{
		return false;
	}
	const UDreamSkyStyle* Style = Sky->GetEffectiveStyle();
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
	Config.bAnimate = false;
	Clock->ApplyClockConfig(Config, true);
	auto WeatherFor = [&](float Coverage, float Darkness, float Precipitation, float Dust)
	{
		FDreamWorldEnvironment Env;
		Env.bActive = true;
		Env.CloudCoverage = Coverage;
		Env.CloudDarkness = Darkness;
		Env.Precipitation = Precipitation;
		Env.Dust = Dust;
		Clock->SetEnvironment(Env);
		Clock->Tick(0.016f);
		return Atmosphere->GetWeather();
	};

	TestTrue(TEXT("a fair sky: the air as clear as without weather (the noon blue stays)"), WeatherFor(0.3f, 0.0f, 0.0f, 0.0f).IsClear());

	const FDreamAtmosphereWeather Overcast = WeatherFor(1.0f, 0.0f, 0.0f, 0.0f);
	const float Expected = 1.0f - Style->OvercastLightDimming;
	TestTrue(FString::Printf(TEXT("an overcast hides the sun from the air (%.2f of it, expected %.2f)"), Overcast.DirectLight, Expected),
		FMath::IsNearlyEqual(Overcast.DirectLight, Expected, 1.0e-4f));
	TestTrue(FString::Printf(TEXT("and gives the rest back as the deck's grey (%.2f)"), Overcast.DiffuseLight), FMath::IsNearlyEqual(Overcast.DiffuseLight, 1.0f - Expected, 1.0e-4f));
	TestTrue(FString::Printf(TEXT("greyer (saturation %.2f)"), Overcast.Saturation), Overcast.Saturation < 0.9f);
	TestTrue(FString::Printf(TEXT("and dimmer (tint %.2f)"), Luma(Overcast.Tint)), Luma(Overcast.Tint) < 0.99f);

	const FDreamAtmosphereWeather Storm = WeatherFor(1.0f, 1.0f, 1.0f, 0.0f);
	TestTrue(FString::Printf(TEXT("a storm's deck is darker (%.2f against %.2f)"), Storm.DiffuseLight, Overcast.DiffuseLight), Storm.DiffuseLight < Overcast.DiffuseLight);

	const FDreamAtmosphereWeather Dusty = WeatherFor(0.3f, 0.0f, 0.0f, 1.0f);
	TestTrue(TEXT("dust dims the sun in the air and turns it ochre"), Dusty.DirectLight < 1.0f && Dusty.Tint.R > Dusty.Tint.B);

	Clock->SetEnvironment(FDreamWorldEnvironment());
	Clock->Tick(0.016f);
	TestTrue(TEXT("no weather: clear air again"), Atmosphere->GetWeather().IsClear());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLooksDomeTest, "DreamSky.Looks.Dome", DreamSkyAtmosphereTests::Flags)
bool FDreamSkyLooksDomeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSkyAtmosphereTests;
	if (!FApp::CanEverRender() || GUsingNullRHI)
	{
		AddInfo(TEXT("No renderer (-nullrhi): no physical sky for the dome to draw. Run with a renderer (-RenderOffscreen)."));
		return true;
	}
	FKeptSetting GradientBlend(TEXT("r.DreamSky.GradientBlendOverride"));
	if (!TestNotNull(TEXT("the gradient's switch"), GradientBlend.Variable))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamSkySubsystem* SkySubsystem = World->GetSubsystem<UDreamSkySubsystem>();
	UDreamAtmosphereSubsystem* Atmosphere = UDreamAtmosphereSubsystem::Get(World);
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamSky* Sky = World->SpawnActor<ADreamSky>(Spawn);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("sky"), SkySubsystem) || !TestNotNull(TEXT("atmosphere"), Atmosphere)
		|| !TestNotNull(TEXT("sky actor"), Sky) || !TestNotNull(TEXT("style"), Sky->GetEffectiveStyle()))
	{
		return false;
	}
	UDreamSkyStyle* Style = DuplicateObject<UDreamSkyStyle>(Sky->GetEffectiveStyle(), GetTransientPackage());
	Sky->Style = Style;
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 14, 0, 0);
	Config.bAnimate = false;
	Clock->ApplyClockConfig(Config, true);
	auto Settle = [&]()
	{
		for (int32 i = 0; i < 3; ++i)
		{
			Atmosphere->Tick(0.0f);
			Clock->Tick(0.0f);
		}
		FlushRenderingCommands();
	};
	Settle();
	if (!TestTrue(TEXT("the physical sky ready"), Atmosphere->IsSkyReady()))
	{
		return false;
	}
	const FName Grade2(TEXT("DDW_SkyGrade2"));
	auto Share = [&]()
	{
		FLinearColor Value = FLinearColor::Transparent;
		const UMaterialParameterCollection* Collection = Cast<UMaterialParameterCollection>(UDreamWorldSettings::Get()->ParameterCollection.TryLoad());
		const UMaterialParameterCollectionInstance* Instance = Collection ? World->GetParameterCollectionInstance(Collection) : nullptr;
		if (Instance)
		{
			Instance->GetVectorParameterValue(Grade2, Value);
		}
		return Value.A;
	};
	auto SameLight = [](const FDreamSkyLighting& A, const FDreamSkyLighting& B)
	{
		return A.SunIlluminance == B.SunIlluminance && A.SunColor.Equals(B.SunColor, 1.0e-6f) && A.AmbientSky.Equals(B.AmbientSky, 1.0e-6f)
			&& A.FogDensity == B.FogDensity && A.FogColor.Equals(B.FogColor, 1.0e-6f);
	};

	const FName DomeZenith(TEXT("DDW_DomeZenith")), DomeHorizon(TEXT("DDW_DomeHorizon"));
	auto Vector = [&](FName Name)
	{
		FLinearColor Value = FLinearColor::Transparent;
		const UMaterialParameterCollection* Collection = Cast<UMaterialParameterCollection>(UDreamWorldSettings::Get()->ParameterCollection.TryLoad());
		const UMaterialParameterCollectionInstance* Instance = Collection ? World->GetParameterCollectionInstance(Collection) : nullptr;
		if (Instance)
		{
			Instance->GetVectorParameterValue(Name, Value);
		}
		return Value;
	};

	// Half the style's gradient: the dome and the light alike.
	GradientBlend.Set(TEXT("0.5"));
	Settle();
	const FDreamSkyLighting Half = SkySubsystem->GetLighting();
	const FDreamSkyLook HalfLook = SkySubsystem->GetLook();
	TestNearlyEqual(TEXT("as the style: half the gradient"), Share(), 0.5f, 1.0e-6f);
	TestEqual(TEXT("as the style: no dome of its own"), Vector(DomeZenith).A, 0.0f);

	// A toon dome: the style's gradient on the dome as seen; everything else, the sky light's capture of the dome among
	// it, the style's.
	Style->Looks.Dome = EDreamSkyLayerLook::Toon;
	Settle();
	const FLinearColor ToonZenith = Vector(DomeZenith);
	TestEqual(TEXT("toon: a dome of its own"), ToonZenith.A, 1.0f);
	TestEqual(TEXT("toon: all the gradient on it"), Vector(DomeHorizon).A, 1.0f);
	TestFalse(TEXT("toon: its colours the gradient's"), FLinearColor(ToonZenith.R, ToonZenith.G, ToonZenith.B, HalfLook.Zenith.A).Equals(HalfLook.Zenith, 1.0e-4f));
	TestNearlyEqual(TEXT("toon: the style's share as it was"), Share(), 0.5f, 1.0e-6f);
	TestTrue(TEXT("toon: the light as it was"), SameLight(SkySubsystem->GetLighting(), Half));
	TestTrue(TEXT("toon: the style's colours as they were"), SkySubsystem->GetLook().Zenith == HalfLook.Zenith && SkySubsystem->GetLook().Horizon == HalfLook.Horizon);

	// A realistic dome: the physical sky on the dome as seen.
	Style->Looks.Dome = EDreamSkyLayerLook::Realistic;
	Settle();
	TestEqual(TEXT("realistic: none of the gradient on the dome as seen"), Vector(DomeHorizon).A, 0.0f);
	TestTrue(TEXT("realistic: the light as it was"), SameLight(SkySubsystem->GetLighting(), Half));

	// A style all gradient draws no physical sky: a realistic dome is the style's there.
	GradientBlend.Set(TEXT("1"));
	Settle();
	TestEqual(TEXT("realistic under all the gradient: no dome of its own"), Vector(DomeZenith).A, 0.0f);

	// As the style again: as it was, to the last digit.
	Style->Looks.Dome = EDreamSkyLayerLook::AsStyle;
	GradientBlend.Set(TEXT("0.5"));
	Settle();
	TestEqual(TEXT("as the style again: half the gradient"), Share(), 0.5f);
	TestEqual(TEXT("as the style again: no dome of its own"), Vector(DomeZenith).A, 0.0f);
	TestTrue(TEXT("its light as it was"), SameLight(SkySubsystem->GetLighting(), Half));
	TestTrue(TEXT("its colours as they were"), SkySubsystem->GetLook().Zenith.Equals(HalfLook.Zenith, 1.0e-6f)
		&& SkySubsystem->GetLook().Horizon.Equals(HalfLook.Horizon, 1.0e-6f));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
