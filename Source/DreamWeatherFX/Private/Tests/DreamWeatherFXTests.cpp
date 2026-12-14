// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamWeather.h"
#include "DreamWeatherFXSettings.h"
#include "DreamWeatherFXSubsystem.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWeatherFX::Tests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	UDreamWeatherPreset* MakePreset(const TCHAR* Name, std::initializer_list<TPair<FGameplayTag, float>> Channels)
	{
		UDreamWeatherPreset* Preset = NewObject<UDreamWeatherPreset>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UDreamWeatherPreset::StaticClass(), Name));
		for (const TPair<FGameplayTag, float>& Channel : Channels)
		{
			Preset->Channels.Add(Channel.Key, Channel.Value);
		}
		return Preset;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherFXPrecipitationTest, "DreamWeather.FX.Precipitation", DreamWeatherFX::Tests::Flags)
bool FDreamWeatherFXPrecipitationTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherFX::Tests;
	using namespace DreamWeather::Tags;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamWeatherFXSubsystem* FX = UDreamWeatherFXSubsystem::Get(World);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("weather effects"), FX))
	{
		return false;
	}
	UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>();
	Fixed->Preset = MakePreset(TEXT("Rain"), { { Channel_CloudCoverage, 1.0f }, { Channel_Precipitation, 1.0f } });
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWeather* Weather = World->SpawnActor<ADreamWeather>(Spawn);
	Fixed->Rename(nullptr, Weather);
	Weather->Selector = Fixed;
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
	Clock->ApplyClockConfig(Config, true);
	Clock->ReportView(FVector(0, 0, 170), FRotator(0, 90, 0), true);

	Clock->Tick(0.016f);
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	TestTrue(FString::Printf(TEXT("it rains: drops spawn (%.0f/s)"), FX->GetDropRate(UDreamWeatherFXSubsystem::RainLayer)),
		FX->GetDropRate(UDreamWeatherFXSubsystem::RainLayer) > 0.5f * S->Rain.DropsPerSecond);
	TestEqual(TEXT("a full buffer of rain paths at once"), FX->GetPaths(UDreamWeatherFXSubsystem::RainLayer).GetEnds().Num(), S->PathCount);
	TestEqual(TEXT("no snow on a warm noon"), FX->GetDropRate(UDreamWeatherFXSubsystem::SnowLayer), 0.0f);
	TestEqual(TEXT("an empty world: nothing to splash on"), FX->GetSplashRate(UDreamWeatherFXSubsystem::RainLayer), 0.0f);
	TestTrue(TEXT("rain falls down"), FX->GetFallVelocity(UDreamWeatherFXSubsystem::RainLayer).Z < -100.0);

	// The paths turn over while it rains: about one buffer per refresh.
	const int64 Before = FX->GetPaths(UDreamWeatherFXSubsystem::RainLayer).GetTracesCast();
	for (int32 i = 0; i < 10; ++i)
	{
		Clock->Tick(S->PathRefreshSeconds / 10.0f);
	}
	const int64 Traced = FX->GetPaths(UDreamWeatherFXSubsystem::RainLayer).GetTracesCast() - Before;
	TestTrue(FString::Printf(TEXT("a buffer per refresh (%lld of %d)"), Traced, S->PathCount), FMath::Abs(Traced - S->PathCount) <= 2);

	if (UNiagaraComponent* Effect = FX->GetEffect(UDreamWeatherFXSubsystem::RainLayer))
	{
		// (Whether it is active says nothing here: a GPU system cannot run without a renderer, as in -nullrhi.)
		TestTrue(TEXT("the rain effect is the configured one"), Effect->GetAsset() == Cast<UNiagaraSystem>(S->Rain.System.TryLoad()));
		TestTrue(TEXT("and follows the view"), Effect->GetComponentLocation().Equals(FVector(0, 0, 170), 1.0));
		const TArray<FVector4> Uploaded = UNiagaraDataInterfaceArrayFunctionLibrary::GetNiagaraArrayVector4(Effect, TEXT("User.Paths"));
		TestEqual(TEXT("the effect was handed every path"), Uploaded.Num(), S->PathCount);
		// (The effect stores them in single precision.)
		TestTrue(TEXT("the latest ones"), Uploaded.Num() > 0 && Uploaded.Last().Equals(FX->GetPaths(UDreamWeatherFXSubsystem::RainLayer).GetEnds().Last(), 0.05));
		// The drops run from each path's own start (DreamFallPath.dfm), so the starts go with the ends.
		const TArray<FVector> Starts = UNiagaraDataInterfaceArrayFunctionLibrary::GetNiagaraArrayVector(Effect, TEXT("User.Starts"));
		TestEqual(TEXT("and every path's start"), Starts.Num(), S->PathCount);
		TestTrue(TEXT("the latest one"), Starts.Num() > 0 && Starts.Last().Equals(FX->GetPaths(UDreamWeatherFXSubsystem::RainLayer).GetStarts().Last(), 0.05));
	}
	else
	{
		AddWarning(TEXT("No rain effect: NS_DreamRain is not built in this project (see DreamWeather.FX.Assets)."));
	}

	// The weather clears: nothing more spawns, and the traces stop.
	Fixed->Preset = MakePreset(TEXT("Clear"), { { Channel_CloudCoverage, 0.1f } });
	Clock->SetTimeOfDay(12.0f);   // a jump: the weather snaps to the new preset
	Clock->Tick(0.016f);
	Clock->Tick(0.016f);
	TestEqual(TEXT("no drops when it is dry"), FX->GetDropRate(UDreamWeatherFXSubsystem::RainLayer), 0.0f);
	const int64 Dry = FX->GetPaths(UDreamWeatherFXSubsystem::RainLayer).GetTracesCast();
	Clock->Tick(0.5f);
	TestEqual(TEXT("and no traces"), FX->GetPaths(UDreamWeatherFXSubsystem::RainLayer).GetTracesCast(), Dry);
	return true;
}

// Rain and snow fall under the clouds: a view over their base (5 km up, over a storm) has none round it, a view on the
// ground all of it. And however long the fall, the drops in the air stay within what the effect has room for.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherFXUnderTheCloudsTest, "DreamWeather.FX.UnderTheClouds", DreamWeatherFX::Tests::Flags)
bool FDreamWeatherFXUnderTheCloudsTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherFX::Tests;
	using namespace DreamWeather::Tags;
	// The fade and the budget themselves.
	TestEqual(TEXT("well under the base: all of it"), UDreamWeatherFXSubsystem::BelowClouds(170.0f, 60000.0f), 1.0f);
	TestEqual(TEXT("at the base: none"), UDreamWeatherFXSubsystem::BelowClouds(60000.0f, 60000.0f), 0.0f);
	TestEqual(TEXT("over the clouds: none"), UDreamWeatherFXSubsystem::BelowClouds(500000.0f, 60000.0f), 0.0f);
	TestEqual(TEXT("a short fall: the rate as asked"), UDreamWeatherFXSubsystem::BudgetedRate(3000.0f, 5.0f, 20.0f, 60000), 3000.0f);
	TestNearlyEqual(TEXT("a long fall: no more in the air than the room"), UDreamWeatherFXSubsystem::BudgetedRate(5000.0f, 60.0f, 20.0f, 60000) * 20.0f, 60000.0f, 1.0f);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamWeatherFXSubsystem* FX = UDreamWeatherFXSubsystem::Get(World);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("weather effects"), FX))
	{
		return false;
	}
	UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>();
	Fixed->Preset = MakePreset(TEXT("Snowstorm"), { { Channel_CloudCoverage, 1.0f }, { Channel_Precipitation, 1.0f }, { Channel_Temperature, -8.0f } });
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWeather* Weather = World->SpawnActor<ADreamWeather>(Spawn);
	Fixed->Rename(nullptr, Weather);
	Weather->Selector = Fixed;
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 1, 15, 12, 0, 0);
	Clock->ApplyClockConfig(Config, true);
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	const float Base = FX->GetCloudBase();

	// On the ground: it snows (an empty world: the paths fall their whole length, the longest falls there are).
	Clock->ReportView(FVector(0, 0, 170), FRotator(0, 90, 0), true);
	Clock->Tick(0.016f);
	Clock->Tick(0.016f);
	const float Ground = FX->GetDropRate(UDreamWeatherFXSubsystem::SnowLayer) + FX->GetDropRate(UDreamWeatherFXSubsystem::RainLayer);
	TestTrue(FString::Printf(TEXT("on the ground it snows (%.0f/s)"), Ground), Ground > 0.0f);
	for (int32 Layer : { UDreamWeatherFXSubsystem::RainLayer, UDreamWeatherFXSubsystem::SnowLayer })
	{
		const FDreamPrecipitationLayer& Settings = Layer == UDreamWeatherFXSubsystem::SnowLayer ? S->Snow : S->Rain;
		double Fall = 0.0;
		for (const FVector4& End : FX->GetPaths(Layer).GetEnds())
		{
			Fall += End.W;
		}
		const int32 Count = FX->GetPaths(Layer).GetEnds().Num();
		const float Lives = Count > 0 ? FMath::Min(float(Fall / double(Count)), Settings.Lifetime) : 0.0f;
		const float InTheAir = FX->GetDropRate(Layer) * Lives;
		TestTrue(FString::Printf(TEXT("layer %d: %.0f in the air, room for %d"), Layer, InTheAir, Settings.MaxParticles), InTheAir <= float(Settings.MaxParticles) + 1.0f);
		TestTrue(FString::Printf(TEXT("layer %d: its fill within the room (%.0f)"), Layer, FX->GetFillCount(Layer)), FX->GetFillCount(Layer) <= float(Settings.MaxParticles));
	}

	// Over the clouds, 5 km up: none round the view.
	Clock->ReportView(FVector(200, -300, 500000), FRotator(0, 90, 0), true);
	TestTrue(FString::Printf(TEXT("the view is over the clouds' base (%.0f cm)"), Base), Base < 500000.0f);
	Clock->Tick(0.016f);
	Clock->Tick(0.016f);
	for (int32 Layer = 0; Layer < UDreamWeatherFXSubsystem::NumLayers; ++Layer)
	{
		TestEqual(*FString::Printf(TEXT("over the clouds: layer %d spawns nothing"), Layer), FX->GetDropRate(Layer), 0.0f);
	}
	// And back down: it snows again.
	Clock->ReportView(FVector(0, 0, 170), FRotator(0, 90, 0), true);
	Clock->Tick(0.016f);
	Clock->Tick(0.016f);
	TestTrue(TEXT("back under the clouds: it snows again"), FX->GetDropRate(UDreamWeatherFXSubsystem::SnowLayer) + FX->GetDropRate(UDreamWeatherFXSubsystem::RainLayer) > 0.0f);
	return true;
}

// A fog's droplets scatter light forward: the sky's height fog's volumetric scattering distribution goes from the clear
// air's to FogForwardScattering as the weather's fog thickens (a lamp in a fog wears a halo, not a dome of lit fog).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherFXFogScatteringTest, "DreamWeather.FX.FogForwardScattering", DreamWeatherFX::Tests::Flags)
bool FDreamWeatherFXFogScatteringTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherFX::Tests;
	using namespace DreamWeather::Tags;
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	TestEqual(TEXT("clear air: the clear air's"), UDreamWeatherFXSubsystem::FogScattering(0.0f, 0.2f, 0.75f), 0.2f);
	TestEqual(TEXT("rain's haze: hardly any more"), UDreamWeatherFXSubsystem::FogScattering(0.1f, 0.2f, 0.75f), 0.2f);
	TestEqual(TEXT("a fog bank: forward"), UDreamWeatherFXSubsystem::FogScattering(0.95f, 0.2f, 0.75f), 0.75f);
	TestTrue(TEXT("a fog's droplets scatter forward by default"), S->FogForwardScattering >= 0.6f);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamSky* Sky = World->SpawnActor<ADreamSky>(Spawn);
	ADreamWeather* Weather = World->SpawnActor<ADreamWeather>(Spawn);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("sky"), Sky) || !TestNotNull(TEXT("its height fog"), Sky->HeightFog.Get()) || !TestNotNull(TEXT("weather"), Weather))
	{
		return false;
	}
	UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>(Weather);
	Fixed->Preset = MakePreset(TEXT("FogBank"), { { Channel_CloudCoverage, 0.7f }, { Channel_Fog, 1.0f } });
	Weather->Selector = Fixed;
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 1, 20, 21, 30, 0);
	Clock->ApplyClockConfig(Config, true);
	Clock->ReportView(FVector(0, 0, 170), FRotator(0, 90, 0), true);
	Clock->Tick(0.016f);
	Clock->Tick(0.016f);
	TestNearlyEqual(TEXT("in a fog bank the sky's fog scatters forward"), Sky->HeightFog->VolumetricFogScatteringDistribution, S->FogForwardScattering, 0.01f);
	Fixed->Preset = MakePreset(TEXT("Clear"), { { Channel_CloudCoverage, 0.1f } });
	Clock->SetTimeOfDay(21.5f);
	Clock->Tick(0.016f);
	Clock->Tick(0.016f);
	TestNearlyEqual(TEXT("in clear air, the fog's own again"), Sky->HeightFog->VolumetricFogScatteringDistribution,
		GetDefault<ADreamSky>()->HeightFog->VolumetricFogScatteringDistribution, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherFXLightningBoltTest, "DreamWeather.FX.LightningBolt", DreamWeatherFX::Tests::Flags)
bool FDreamWeatherFXLightningBoltTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherFX::Tests;
	using namespace DreamWeather::Tags;
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	if (!Cast<UNiagaraSystem>(S->LightningBolt.TryLoad()))
	{
		AddWarning(TEXT("No bolt effect: NS_DreamLightningBolt is not built in this project (see DreamWeather.FX.Assets)."));
		return true;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamWeatherFXSubsystem* FX = UDreamWeatherFXSubsystem::Get(World);
	UDreamWeatherSubsystem* Weather = World->GetSubsystem<UDreamWeatherSubsystem>();
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("weather effects"), FX) || !TestNotNull(TEXT("weather"), Weather))
	{
		return false;
	}
	UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>();
	Fixed->Preset = MakePreset(TEXT("Overcast"), { { Channel_CloudCoverage, 1.0f } });
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWeather* Actor = World->SpawnActor<ADreamWeather>(Spawn);
	Fixed->Rename(nullptr, Actor);
	Actor->Selector = Fixed;
	Clock->ReportView(FVector(0, 0, 170), FRotator::ZeroRotator, true);
	Clock->Tick(0.016f);

	// A strike two kilometres out: a bolt comes down onto it (no ground here, so it ends at the strike).
	Weather->StrikeLightning(FVector(200000, 0, 170), 1.0f);
	Clock->Tick(0.016f);
	TArray<UNiagaraComponent*> Bolts = FX->GetBolts();
	if (!TestEqual(TEXT("one bolt"), Bolts.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("the bolt effect is the configured one"), Bolts[0]->GetAsset() == Cast<UNiagaraSystem>(S->LightningBolt.TryLoad()));
	TestTrue(TEXT("standing on the strike"), Bolts[0]->GetComponentLocation().Equals(FVector(200000, 0, 170), 1.0));

	// A strike beyond reach draws none; the bolt goes once its flash is long over.
	Weather->StrikeLightning(FVector(S->BoltMaxDistance + 100000.0f, 0, 170), 1.0f);
	Clock->Tick(0.016f);
	TestEqual(TEXT("no bolt for a strike beyond reach"), FX->GetBolts().Num(), 1);
	for (int32 i = 0; i < 10; ++i)
	{
		Clock->Tick(0.5f);
	}
	TestEqual(TEXT("bolts are let go"), FX->GetBolts().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherFXAssetsTest, "DreamWeather.FX.Assets", DreamWeatherFX::Tests::Flags)
bool FDreamWeatherFXAssetsTest::RunTest(const FString& Parameters)
{
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	UNiagaraSystem* Rain = Cast<UNiagaraSystem>(S->Rain.System.TryLoad());
	TestNotNull(TEXT("the rain effect is built (DFX/Effects/NS_DreamRain.dfs)"), Rain);
	TestNotNull(TEXT("the drop material is built (DShader/Weather/M_DreamRainDrop.dss)"),
		LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Weather/M_DreamRainDrop.M_DreamRainDrop")));
	TestNotNull(TEXT("the splash material is built (DShader/Weather/M_DreamRainSplash.dss)"),
		LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Weather/M_DreamRainSplash.M_DreamRainSplash")));
	UMaterialInterface* FallingRain = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Weather/M_DreamFallingRain.M_DreamFallingRain"));
	if (TestNotNull(TEXT("the refracting rain material is built"), FallingRain) && Rain)
	{
		float Bend = 0.0f;
		float Transmission = 0.0f;
		TestTrue(TEXT("near rain bends the background by a few pixels"), FallingRain->GetScalarParameterDefaultValue(
			FHashedMaterialParameterInfo(TEXT("BendPixels")), Bend) && Bend > 0.0f && Bend <= 6.0f);
		TestTrue(TEXT("most background light passes through the drop"), FallingRain->GetScalarParameterDefaultValue(
			FHashedMaterialParameterInfo(TEXT("Transmission")), Transmission) && Transmission > 0.5f && Transmission <= 1.0f);
		int32 Streaks = 0;
		for (const FNiagaraEmitterHandle& Handle : Rain->GetEmitterHandles())
		{
			const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
			if (!Handle.GetIsEnabled() || !Data)
			{
				continue;
			}
			for (UNiagaraRendererProperties* Renderer : Data->GetRenderers())
			{
				const auto* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer);
				if (Sprite && Sprite->Material == FallingRain)
				{
					++Streaks;
					TestTrue(TEXT("rain lens follows the drop's velocity"), Sprite->Alignment == ENiagaraSpriteAlignment::VelocityAligned);
					TestTrue(TEXT("rain lens faces the view"), Sprite->FacingMode == ENiagaraSpriteFacingMode::FaceCamera);
				}
			}
		}
		TestEqual(TEXT("only the streak renderer uses refracting rain"), Streaks, 1);
	}
	UNiagaraSystem* Snow = Cast<UNiagaraSystem>(S->Snow.System.TryLoad());
	UMaterialInterface* FallingSnow = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Weather/M_DreamFallingSnow.M_DreamFallingSnow"));
	TestNotNull(TEXT("the falling snow material is built (DShader/Weather/M_DreamFallingSnow.dss)"), FallingSnow);
	if (TestNotNull(TEXT("the snow effect is built (DFX/Effects/NS_DreamSnow.dfs)"), Snow) && FallingSnow)
	{
		bool bHasFlakes = false;
		for (const FNiagaraEmitterHandle& Handle : Snow->GetEmitterHandles())
		{
			const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
			if (!Handle.GetIsEnabled() || !Data)
			{
				continue;
			}
			for (UNiagaraRendererProperties* Renderer : Data->GetRenderers())
			{
				const auto* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer);
				if (Sprite && Sprite->Material == FallingSnow)
				{
					bHasFlakes = true;
					TestEqual(TEXT("stable flake seed"), Sprite->MaterialRandomBinding.GetDataSetBindableVariable().GetName(), FName(TEXT("MaterialRandom")));
					TestEqual(TEXT("flake roll"), Sprite->SpriteRotationBinding.GetDataSetBindableVariable().GetName(), FName(TEXT("SpriteRotation")));
				}
			}
		}
		TestTrue(TEXT("falling flakes use the snow-only material"), bHasFlakes);
	}
	TestNotNull(TEXT("the flake material is built (DShader/Weather/M_DreamSnowFlake.dss)"),
		LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Weather/M_DreamSnowFlake.M_DreamSnowFlake")));
	TestNotNull(TEXT("the lightning bolt is built (DFX/Effects/NS_DreamLightningBolt.dfs)"), Cast<UNiagaraSystem>(S->LightningBolt.TryLoad()));
	TestNotNull(TEXT("the bolt material is built (DShader/Weather/M_DreamLightningBolt.dss)"),
		LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Weather/M_DreamLightningBolt.M_DreamLightningBolt")));

	// Every effect on the fall paths takes their starts: its drops run from a path's start to its end.
	auto TakesStarts = [](const UNiagaraSystem* System)
	{
		if (!System)
		{
			return false;
		}
		TArray<FNiagaraVariable> Exposed;
		System->GetExposedParameters().GetParameters(Exposed);
		return Exposed.ContainsByPredicate([](const FNiagaraVariable& V) { return V.GetName() == TEXT("User.Starts"); });
	};
	// Hail and sleet: their effects built, their wind responses (hail hardly any, sleet about half, rain whole).
	TestNotNull(TEXT("the hail effect is built (DFX/Effects/NS_DreamHail.dfs)"), Cast<UNiagaraSystem>(S->Hail.System.TryLoad()));
	TestNotNull(TEXT("the sleet effect is built (DFX/Effects/NS_DreamSleet.dfs)"), Cast<UNiagaraSystem>(S->Sleet.System.TryLoad()));
	TestNearlyEqual(TEXT("hail hardly takes the wind"), S->Hail.WindResponse, 0.05f, 1e-6f);
	TestNearlyEqual(TEXT("sleet half"), S->Sleet.WindResponse, 0.5f, 1e-6f);
	TestNearlyEqual(TEXT("rain all of it"), S->Rain.WindResponse, 1.0f, 1e-6f);
	TestTrue(TEXT("hail falls faster than rain"), S->Hail.FallSpeed > S->Rain.FallSpeed);
	for (const FSoftObjectPath& Path : { S->Rain.System, S->Snow.System, S->Dust.System, S->WindDebris })
	{
		TestTrue(FString::Printf(TEXT("%s takes the paths' starts (User.Starts)"), *Path.GetAssetName()), TakesStarts(Cast<UNiagaraSystem>(Path.TryLoad())));
	}
	return true;
}

namespace DreamWeatherFX::Tests
{
	/** A user parameter's value in a parameter store, as its bytes: false when the store has none of that name and type. */
	template <typename T>
	bool ReadUserParameter(const FNiagaraParameterStore& Store, const FNiagaraTypeDefinition& Type, const TCHAR* Name, T& Out)
	{
		const int32 Offset = Store.IndexOf(FNiagaraVariable(Type, Name));
		if (Offset == INDEX_NONE)
		{
			return false;
		}
		FMemory::Memcpy(&Out, Store.GetParameterData(Offset), sizeof(T));
		return true;
	}

	/** Every look setting and the user parameter it is given to, for one kind (the effect, its floats, its colours). */
	struct FLookParameters
	{
		const FSoftObjectPath* System;
		TArray<TPair<const TCHAR*, float>> Floats;
		TArray<TPair<const TCHAR*, FLinearColor>> Colors;
	};

	TArray<FLookParameters> LookParameters(const UDreamWeatherFXSettings& S)
	{
		return {
			{ &S.Rain.System, { { TEXT("User.DropWidth"), S.RainLook.Width }, { TEXT("User.DropLength"), S.RainLook.Length }, { TEXT("User.SplashSize"), S.RainLook.SplashSize } }, { { TEXT("User.Tint"), S.RainLook.Color } } },
			{ &S.Sleet.System, { { TEXT("User.StreakWidth"), S.SleetLook.Width }, { TEXT("User.StreakLength"), S.SleetLook.Length }, { TEXT("User.SplashSize"), S.SleetLook.SplashSize } }, { { TEXT("User.Tint"), S.SleetLook.Color } } },
			{ &S.Snow.System, { { TEXT("User.FlakeSize"), S.SnowLook.Size }, { TEXT("User.Sway"), S.SnowLook.Sway } }, { { TEXT("User.Tint"), S.SnowLook.Color } } },
			{ &S.Hail.System, { { TEXT("User.PelletSize"), S.HailLook.Size }, { TEXT("User.PelletStretch"), S.HailLook.Stretch } }, { { TEXT("User.Tint"), S.HailLook.Color } } },
			{ &S.Dust.System, { { TEXT("User.MoteSize"), S.DustLook.MoteSize }, { TEXT("User.PuffSize"), S.DustLook.PuffSize } }, { { TEXT("User.Tint"), S.DustLook.Color }, { TEXT("User.PuffTint"), S.DustLook.PuffColor } } },
		};
	}
}

// How rain, snow, hail, sleet and dust look is in the settings (and on the panel), given to the effects every frame. Left
// as they come, the settings are the effects' own defaults to the bit, so the weather draws as it did before they were
// settings; changed, the effect is given the change.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherFXLookTest, "DreamWeather.FX.Look", DreamWeatherFX::Tests::Flags)
bool FDreamWeatherFXLookTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherFX::Tests;
	using namespace DreamWeather::Tags;
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	for (const FLookParameters& Kind : LookParameters(*S))
	{
		const UNiagaraSystem* System = Cast<UNiagaraSystem>(Kind.System->TryLoad());
		if (!TestNotNull(FString::Printf(TEXT("%s is built"), *Kind.System->GetAssetName()), System))
		{
			continue;
		}
		for (const TPair<const TCHAR*, float>& Float : Kind.Floats)
		{
			float Own = 0.0f;
			const bool bHas = ReadUserParameter(System->GetExposedParameters(), FNiagaraTypeDefinition::GetFloatDef(), Float.Key, Own);
			TestTrue(FString::Printf(TEXT("%s %s: the setting %g is the effect's own %g, to the bit"), *Kind.System->GetAssetName(), Float.Key, Float.Value, Own),
				bHas && FMemory::Memcmp(&Own, &Float.Value, sizeof(float)) == 0);
		}
		for (const TPair<const TCHAR*, FLinearColor>& Color : Kind.Colors)
		{
			FLinearColor Own(ForceInit);
			const bool bHas = ReadUserParameter(System->GetExposedParameters(), FNiagaraTypeDefinition::GetColorDef(), Color.Key, Own);
			TestTrue(FString::Printf(TEXT("%s %s: the setting %s is the effect's own %s, to the bit"), *Kind.System->GetAssetName(), Color.Key, *Color.Value.ToString(), *Own.ToString()),
				bHas && FMemory::Memcmp(&Own, &Color.Value, sizeof(FLinearColor)) == 0);
		}
	}

	// It rains with the rain's look changed: the effect is given the change.
	UDreamWeatherFXSettings* Mutable = GetMutableDefault<UDreamWeatherFXSettings>();
	const FDreamStreakLook Kept = Mutable->RainLook;
	ON_SCOPE_EXIT { Mutable->RainLook = Kept; };
	Mutable->RainLook.Width = 7.0f;
	Mutable->RainLook.Length = 150.0f;
	Mutable->RainLook.Color = FLinearColor(1.0f, 0.2f, 0.1f, 0.5f);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamWeatherFXSubsystem* FX = UDreamWeatherFXSubsystem::Get(World);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("weather effects"), FX))
	{
		return false;
	}
	UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>();
	Fixed->Preset = MakePreset(TEXT("Rain"), { { Channel_CloudCoverage, 1.0f }, { Channel_Precipitation, 1.0f } });
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWeather* Weather = World->SpawnActor<ADreamWeather>(Spawn);
	Fixed->Rename(nullptr, Weather);
	Weather->Selector = Fixed;
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
	Clock->ApplyClockConfig(Config, true);
	Clock->ReportView(FVector(0, 0, 170), FRotator(0, 90, 0), true);
	Clock->Tick(0.016f);

	UNiagaraComponent* Effect = FX->GetEffect(UDreamWeatherFXSubsystem::RainLayer);
	if (!TestNotNull(TEXT("it rains: the rain effect"), Effect))
	{
		return false;
	}
	float Width = 0.0f, Length = 0.0f;
	FLinearColor Tint(ForceInit);
	const FNiagaraParameterStore& Given = Effect->GetOverrideParameters();
	const bool bWidth = ReadUserParameter(Given, FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.DropWidth"), Width);
	const bool bLength = ReadUserParameter(Given, FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.DropLength"), Length);
	const bool bTint = ReadUserParameter(Given, FNiagaraTypeDefinition::GetColorDef(), TEXT("User.Tint"), Tint);
	TestTrue(FString::Printf(TEXT("the effect is given the width (%g cm)"), Width), bWidth && Width == 7.0f);
	TestTrue(FString::Printf(TEXT("and the length (%g cm)"), Length), bLength && Length == 150.0f);
	TestTrue(FString::Printf(TEXT("and the colour (%s)"), *Tint.ToString()), bTint && Tint == FLinearColor(1.0f, 0.2f, 0.1f, 0.5f));

	// Changed again while it rains (as on the panel): the next frame has it.
	Mutable->RainLook.Width = 4.0f;
	Clock->Tick(0.016f);
	const bool bAgain = ReadUserParameter(Given, FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.DropWidth"), Width);
	TestTrue(FString::Printf(TEXT("a change while it rains reaches the effect the next frame (%g cm)"), Width), bAgain && Width == 4.0f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
