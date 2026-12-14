// Copyright DreamMoon. All Rights Reserved.

#include "DreamWeather.h"
#include "DreamGroundFog.h"
#include "DreamWeatherFog.h"
#include "DreamWeatherFXSettings.h"
#include "DreamWeatherFXSubsystem.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Components/PostProcessComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWeatherFX::FogTests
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherFogTest, "DreamWeather.FX.Fog", DreamWeatherFX::FogTests::Flags)
bool FDreamWeatherFogTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherFX::FogTests;
	using namespace DreamWeather::Tags;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(World);
	UDreamWeatherFXSubsystem* Effects = UDreamWeatherFXSubsystem::Get(World);
	auto Frame = [Clock, Wind](float Seconds)
	{
		Clock->Tick(Seconds);
		if (Wind)
		{
			Wind->Tick(Seconds);
		}
		Clock->Tick(0.0f);
	};
	UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>();
	Fixed->Preset = MakePreset(TEXT("WindyFog"), { { Channel_CloudCoverage, 0.6f }, { Channel_Fog, 1.0f }, { Channel_Wind, 0.6f } });
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWeather* Weather = World->SpawnActor<ADreamWeather>(Spawn);
	Fixed->Rename(nullptr, Weather);
	Weather->Selector = Fixed;
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 10, 15, 8, 0, 0);
	Config.bAnimate = false;
	Clock->ApplyClockConfig(Config, true);
	Clock->ReportView(FVector(0, 0, 200), FRotator::ZeroRotator, true);
	Frame(0.016f);

	// The drift: the wind at the view summed, frame by frame.
	if (TestNotNull(TEXT("effects"), Effects) && TestNotNull(TEXT("wind"), Wind))
	{
		const FVector2D Before = Effects->GetFogDrift();
		const FVector Air = Wind->SampleWindVelocity(FVector(0, 0, 200));
		for (int32 i = 0; i < 10; ++i)
		{
			Frame(0.1f);
		}
		const FVector2D Moved = Effects->GetFogDrift() - Before;
		AddInfo(FString::Printf(TEXT("wind (%.0f, %.0f) cm/s; the drift moved (%.0f, %.0f) cm in a second"), Air.X, Air.Y, Moved.X, Moved.Y));
		TestTrue(TEXT("it blows"), Air.Size2D() > 50.0);
		TestTrue(TEXT("the drift follows the wind over a second"), (Moved - FVector2D(Air)).Size() < FVector2D(Air).Size() * 0.25 + 5.0);
		// On the wind's own time: still with the wind's time scale at 0, a quarter as far at a quarter (slow motion and
		// the game's pause come in by the frame's time already: the world's ticks are dilated, and do not run paused).
		auto MovedOverASecond = [&](float Scale)
		{
			Wind->SetTimeScale(Scale);
			const FVector2D From = Effects->GetFogDrift();
			for (int32 i = 0; i < 10; ++i)
			{
				Frame(0.1f);
			}
			Wind->SetTimeScale(1.0f);
			return Effects->GetFogDrift() - From;
		};
		const FVector2D Still = MovedOverASecond(0.0f);
		const FVector2D Slow = MovedOverASecond(0.25f);
		AddInfo(FString::Printf(TEXT("over a second at the wind's time scale 0: (%.1f, %.1f) cm; at 0.25: (%.0f, %.0f) cm"),
			Still.X, Still.Y, Slow.X, Slow.Y));
		TestTrue(TEXT("the wind's time scale 0: the drift stands still"), Still.Size() < 1.0e-3);
		TestTrue(TEXT("at a quarter: a quarter as far"), (Slow - FVector2D(Air) * 0.25).Size() < FVector2D(Air).Size() * 0.25 * 0.25 + 5.0);
	}

	// A fog bank as thick as the weather's fog makes it.
	ADreamFogBank* Bank = World->SpawnActor<ADreamFogBank>(FVector(0, 0, 0), FRotator::ZeroRotator, Spawn);
	Bank->Density = 0.4f;
	Bank->ClearWeatherShare = 0.25f;
	Bank->Refresh();
	TestNearlyEqual(TEXT("in a full fog, its density"), Bank->GetDensityNow(), 0.4f, 1.0e-3f);
	Fixed->Preset = MakePreset(TEXT("Clear"), { { Channel_CloudCoverage, 0.1f }, { Channel_Fog, 0.0f } });
	World->GetSubsystem<UDreamWeatherSubsystem>()->ForceWeather(Fixed->Preset, 0.0f);
	Frame(0.016f);
	Bank->Refresh();
	TestNearlyEqual(TEXT("no fog: the clear share of it"), Bank->GetDensityNow(), 0.1f, 1.0e-3f);
	// Drawn marched (the default): its mist over the box's floor, as thick as its density now.
	if (DreamWeatherFX::GroundFog::UseVolumetric() && TestNotNull(TEXT("the bank's fog volume"), Bank->FogVolume.Get()))
	{
		Bank->Tick(0.0f);
		const FDreamGroundFogParams& P = Bank->FogVolume->GetFogParams();
		TestTrue(TEXT("marched: the bank's fog draws"), Bank->FogVolume->IsVisible());
		TestNearlyEqual(TEXT("marched: its mist as thick as the bank now"), P.MistExtinction, 0.1f * DreamWeatherFX::GroundFog::ExtinctionPerDensity(), 1.0e-5f);
		TestNearlyEqual(TEXT("marched: on the box's floor, as high as the box"), P.BoxHigh - P.BoxLow, float(Bank->Extent.Z) + 10.0f, 0.5f);
	}
	// Its patches drift with the wind and stay in the box.
	if (TestTrue(TEXT("it has its patches"), Bank->GetPatchCount() == Bank->Patches))
	{
		// Steps in which the first patch moved (it may wrap round the box or start afresh: count steps, not distance).
		int32 Moving = 0;
		for (int32 i = 0; i < 20; ++i)
		{
			const FVector Before = Bank->GetPatchLocation(0);
			Bank->Drift(0.5f);
			Moving += FVector::Dist2D(Before, Bank->GetPatchLocation(0)) > 1.0 ? 1 : 0;
		}
		bool bInside = true;
		for (int32 i = 0; i < Bank->GetPatchCount(); ++i)
		{
			const FVector P = Bank->GetPatchLocation(i);
			bInside &= FMath::Abs(P.X) <= Bank->Extent.X + 1.0 && FMath::Abs(P.Y) <= Bank->Extent.Y + 1.0;
		}
		AddInfo(FString::Printf(TEXT("a patch moved in %d of 20 half-second steps"), Moving));
		TestTrue(TEXT("the patches drift"), Moving >= 15);
		TestTrue(TEXT("and stay in the box"), bInside);
		// Ticked with the wind's time scale at 0, they stand still too.
		if (Wind)
		{
			Wind->SetTimeScale(0.0f);
			const FVector Before = Bank->GetPatchLocation(0);
			Bank->Tick(0.5f);
			Wind->SetTimeScale(1.0f);
			TestTrue(TEXT("the wind's time scale 0: the patches stand still"), FVector::Dist(Before, Bank->GetPatchLocation(0)) < 1.0e-3);
		}
	}

	// The wind fog's pass knows its slab.
	ADreamWindFog* Wisps = World->SpawnActor<ADreamWindFog>(FVector(0, 0, 50), FRotator::ZeroRotator, Spawn);
	if (TestNotNull(TEXT("the wind fog's pass (compile M_DreamWindFog)"), Wisps->GetPass()))
	{
		float Base = 0.0f, Thickness = 0.0f;
		Wisps->GetPass()->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("FogBase")), Base);
		Wisps->GetPass()->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("FogThickness")), Thickness);
		TestNearlyEqual(TEXT("the slab's floor at the actor"), Base, 50.0f, 1.0e-3f);
		TestNearlyEqual(TEXT("its thickness"), Thickness, Wisps->Thickness, 1.0e-3f);
		TestTrue(TEXT("an unbound post process"), Wisps->PostProcess->bUnbound && Wisps->PostProcess->Settings.WeightedBlendables.Array.Num() == 1);
		if (Effects && Wind)
		{
			auto Offset = [this, Wisps]()
			{
				FLinearColor P = FLinearColor::Black;
				TestTrue(TEXT("per-layer drift reaches the material"), Wisps->GetPass()->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("WispDrift")), P));
				return FVector2D(P.R, P.G);
			};
			auto Travel = [&](float Scale)
			{
				const FVector2D A = Offset();
				const FVector2D AirBefore = Effects->GetFogDrift();
				for (int32 i = 0; i < 4; ++i)
				{
					Frame(0.1f);
					Wisps->UpdatePass();
				}
				const FVector2D Distance = Effects->GetFogDrift() - AirBefore;
				TestTrue(TEXT("the shared drift still moves"), Distance.Size() > 5.0);
				TestTrue(*FString::Printf(TEXT("wisps follow %.2f of the air"), Scale),
					(Offset() - A).Equals(Distance * Scale, 0.01));
			};
			Fixed->Preset = MakePreset(TEXT("WindyAgain"), { { Channel_Wind, 0.7f }, { Channel_Fog, 1.0f } });
			World->GetSubsystem<UDreamWeatherSubsystem>()->ForceWeather(Fixed->Preset, 0.0f);
			Frame(0.1f);
			Wisps->UpdatePass();
			Travel(0.65f);
			const FVector2D Before = Offset();
			Wisps->DriftSpeed = 0.0f;
			Wisps->UpdatePass();
			TestTrue(TEXT("editing speed does not rewind the wisps"), Before.Equals(Offset(), 0.001));
			Travel(0.0f);
			Wisps->DriftSpeed = 1.0f;
			Travel(1.0f);
			const FVector2D Held = Offset();
			Wind->SetTimeScale(0.0f);
			Frame(0.4f);
			Wind->SetTimeScale(1.0f);
			Wisps->UpdatePass();
			TestTrue(TEXT("wind pause holds this layer too"), Held.Equals(Offset(), 0.001));
			float Rain = -1.0f;
			TestTrue(TEXT("no spray in dry fog"), Wisps->GetPass()->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("RainVeil")), Rain)
				&& FMath::IsNearlyZero(Rain));

			auto StormVeil = [&](bool bSnow)
			{
				Fixed->Preset = MakePreset(TEXT("Downpour"), {
					{ Channel_CloudCoverage, 1.0f }, { Channel_Precipitation, 1.0f }, { Channel_Temperature, bSnow ? -40.0f : 20.0f } });
				World->GetSubsystem<UDreamWeatherSubsystem>()->ForceWeather(Fixed->Preset, 0.0f);
				for (int32 i = 0; i < 10; ++i)
				{
					Frame(0.1f);
				}
				const auto& Sample = World->GetSubsystem<UDreamWeatherSubsystem>()->GetViewSample();
				TestTrue(TEXT("fixture produces the intended precipitation"),
					bSnow ? (Sample.Snow > 0.95f && Sample.Rain < 0.01f) : (Sample.Rain > 0.95f && Sample.Snow < 0.01f));
				Wisps->UpdatePass();
				float Veil = -1.0f;
				Wisps->GetPass()->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("RainVeil")), Veil);
				return Veil;
			};
			TestTrue(TEXT("heavy liquid rain lifts spray"), StormVeil(false) > 0.25f);
			const FVector Fall = Effects->GetFallVelocity(UDreamWeatherFXSubsystem::RainLayer);
			FLinearColor Slant;
			TestTrue(TEXT("the veil starts at the slope of the rain"),
				Wisps->GetPass()->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("RainSlant")), Slant)
				&& FVector2D(Slant.R, Slant.G).Equals(FVector2D(Fall) / FMath::Max(-Fall.Z, 1.0), 0.001));
			{
				TGuardValue<bool> Disabled(GetMutableDefault<UDreamWeatherFXSettings>()->bPrecipitation, false);
				Frame(0.1f);
				Wisps->UpdatePass(0.1f);
				TestEqual(TEXT("stopping rain clears its presence"), Effects->GetPresence(UDreamWeatherFXSubsystem::RainLayer), 0.0f);
				TestTrue(TEXT("no lingering veil when precipitation is disabled"),
					Wisps->GetPass()->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("RainVeil")), Rain) && FMath::IsNearlyZero(Rain));
			}
			TestNearlyEqual(TEXT("snow has no rain veil"), StormVeil(true), 0.0f, 1.0e-4f);
			Wisps->RainVeil = 0.0f;
			TestNearlyEqual(TEXT("a dry-only layer opts out even in rain"), StormVeil(false), 0.0f, 1.0e-4f);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
