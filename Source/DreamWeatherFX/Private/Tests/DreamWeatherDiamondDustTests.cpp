// Copyright DreamMoon. All Rights Reserved.

// Diamond dust: when the air holds it (UDreamWeatherFXSubsystem::DiamondDustAmount) and the effect the weather keeps at
// the view (NS_DreamDiamondDust).

#include "DreamWeather.h"
#include "DreamWeatherFXSettings.h"
#include "DreamWeatherFXSubsystem.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWorldInterior.h"
#include "DreamWorldSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWeatherFX::DiamondDustTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	UDreamWeatherPreset* MakeDustPreset(const TCHAR* Name, float Cloud, float Temperature, float Precipitation)
	{
		using namespace DreamWeather::Tags;
		UDreamWeatherPreset* Preset = NewObject<UDreamWeatherPreset>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UDreamWeatherPreset::StaticClass(), Name));
		Preset->Channels.Add(Channel_CloudCoverage, Cloud);
		Preset->Channels.Add(Channel_Temperature, Temperature);
		Preset->Channels.Add(Channel_Precipitation, Precipitation);
		return Preset;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherDiamondDustAmountTest, "DreamWeather.FX.DiamondDust.Amount", DreamWeatherFX::DiamondDustTests::Flags)
bool FDreamWeatherDiamondDustAmountTest::RunTest(const FString& Parameters)
{
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	const float Full = float(S->DiamondDustTemperature.Y) - 5.0f;
	auto Amount = [](float T, float Cloud, float Fall, float SunZ, float Outside) { return UDreamWeatherFXSubsystem::DiamondDustAmount(T, Cloud, Fall, SunZ, Outside); };

	TestNearlyEqual(TEXT("a clear, still day of hard frost in the sun: all of it"), Amount(Full, 0.0f, 0.0f, 0.4f, 1.0f), 1.0f, 1.0e-4f);
	TestEqual(TEXT("warmer than the first temperature: none"), Amount(float(S->DiamondDustTemperature.X) + 1.0f, 0.0f, 0.0f, 0.4f, 1.0f), 0.0f);
	const float Between = Amount(float(S->DiamondDustTemperature.X + S->DiamondDustTemperature.Y) * 0.5f, 0.0f, 0.0f, 0.4f, 1.0f);
	TestTrue(TEXT("between the two: some"), Between > 0.2f && Between < 0.8f);
	TestTrue(TEXT("colder, more"), Amount(-18.0f, 0.0f, 0.0f, 0.4f, 1.0f) > Amount(-14.0f, 0.0f, 0.0f, 0.4f, 1.0f));
	TestEqual(TEXT("under a cloudy sky: none"), Amount(Full, S->DiamondDustMaxCloud + 0.05f, 0.0f, 0.4f, 1.0f), 0.0f);
	TestTrue(TEXT("a little cloud thins it"), Amount(Full, S->DiamondDustMaxCloud * 0.75f, 0.0f, 0.4f, 1.0f) < 1.0f);
	TestEqual(TEXT("while it snows: none (snowflakes, not diamond dust)"), Amount(Full, 0.0f, 0.5f, 0.4f, 1.0f), 0.0f);
	TestEqual(TEXT("at night: none (no sun to flash in)"), Amount(Full, 0.0f, 0.0f, -0.2f, 1.0f), 0.0f);
	TestEqual(TEXT("indoors: none"), Amount(Full, 0.0f, 0.0f, 0.4f, 0.0f), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherDiamondDustEffectTest, "DreamWeather.FX.DiamondDust.Effect", DreamWeatherFX::DiamondDustTests::Flags)
bool FDreamWeatherDiamondDustEffectTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherFX::DiamondDustTests;
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	TestNotNull(TEXT("the effect is built (DFX/Effects/NS_DreamDiamondDust.dfs)"), Cast<UNiagaraSystem>(S->DiamondDust.TryLoad()));
	TestNotNull(TEXT("its material is built (DShader/Weather/M_DreamDiamondDust.dss)"),
		LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Weather/M_DreamDiamondDust.M_DreamDiamondDust")));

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
	Fixed->Preset = MakeDustPreset(TEXT("HardFrost"), 0.0f, -40.0f, 0.0f);
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWeather* Weather = World->SpawnActor<ADreamWeather>(Spawn);
	Fixed->Rename(nullptr, Weather);
	Weather->Selector = Fixed;
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 1, 20, 12, 0, 0);
	Clock->ApplyClockConfig(Config, true);
	const FVector View(0, 0, 170);
	Clock->ReportView(View, FRotator(0, 90, 0), true);
	Clock->Tick(0.016f);
	Clock->Tick(0.5f);

	AddInfo(FString::Printf(TEXT("a January noon of hard frost: the air holds %.2f diamond dust, shown %.2f"), FX->GetDiamondDust(), FX->GetDiamondDustShown()));
	TestTrue(TEXT("a clear noon of hard frost: diamond dust"), FX->GetDiamondDust() > 0.8f);
	UNiagaraComponent* Effect = FX->GetDiamondDustEffect();
	if (TestNotNull(TEXT("its effect"), Effect))
	{
		TestTrue(TEXT("the configured one"), Effect->GetAsset() == Cast<UNiagaraSystem>(S->DiamondDust.TryLoad()));
		TestTrue(TEXT("at the view"), Effect->GetComponentLocation().Equals(View, 1.0));
		TestTrue(TEXT("given the way to the sun (up, at noon)"), Clock->GetCelestial().SunDirection.Z > 0.1);
	}
	TestTrue(TEXT("what is flying fades in, not at once"), FX->GetDiamondDustShown() < FX->GetDiamondDust());

	// Indoors: none.
	AActor* Room = World->SpawnActor<AActor>(Spawn);
	UDreamInteriorComponent* Interior = NewObject<UDreamInteriorComponent>(Room, TEXT("Room"));
	Room->SetRootComponent(Interior);
	Interior->SetWorldLocation(View);
	Interior->Extent = FVector(500.0, 500.0, 300.0);
	Interior->RegisterComponent();
	Clock->Tick(0.1f);
	TestEqual(TEXT("indoors: none"), FX->GetDiamondDust(), 0.0f);
	Interior->DestroyComponent();
	Clock->Tick(0.1f);
	TestTrue(TEXT("out again: back"), FX->GetDiamondDust() > 0.8f);

	// Warm, snowing, night: none.
	Fixed->Preset = MakeDustPreset(TEXT("Mild"), 0.0f, 10.0f, 0.0f);
	Clock->SetTimeOfDay(12.0f);   // (a jump: the weather snaps to the new preset)
	Clock->Tick(0.1f);
	TestEqual(TEXT("a mild day: none"), FX->GetDiamondDust(), 0.0f);
	Fixed->Preset = MakeDustPreset(TEXT("Snowing"), 1.0f, -40.0f, 0.8f);
	Clock->SetTimeOfDay(12.0f);
	Clock->Tick(0.1f);
	TestEqual(TEXT("a snowfall: none"), FX->GetDiamondDust(), 0.0f);
	Fixed->Preset = MakeDustPreset(TEXT("HardFrostNight"), 0.0f, -40.0f, 0.0f);
	Clock->SetTimeOfDay(1.0f);
	Clock->Tick(0.1f);
	TestEqual(TEXT("a night of hard frost: none (no sun)"), FX->GetDiamondDust(), 0.0f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
