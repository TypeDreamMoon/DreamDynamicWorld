// Copyright DreamMoon. All Rights Reserved.

#include "DreamAmbiencePreset.h"
#include "DreamWeather.h"
#include "DreamWeatherAudioModel.h"
#include "DreamWeatherAudioSettings.h"
#include "DreamWeatherAudioSubsystem.h"
#include "DreamWeatherFallPaths.h"
#include "DreamWeatherFXSubsystem.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWeatherSettings.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Algo/Count.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWeatherAudio::Tests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	FDreamViewOcclusion Open()
	{
		FDreamViewOcclusion O;
		O.bValid = true;
		return O;
	}

	FDreamViewOcclusion ClosedRoom()
	{
		FDreamViewOcclusion O = Open();
		O.Interior = 1.0f;
		O.Overhead = 1.0f;
		O.PlusX = O.MinusX = O.PlusY = O.MinusY = 1.0f;
		return O;
	}

	FDreamWeatherVoiceMix Voice(const FDreamWeatherVoiceMix (&Mixes)[(int32)EDreamWeatherVoice::Num], EDreamWeatherVoice V)
	{
		return Mixes[(int32)V];
	}

	UDreamWeatherPreset* MakePreset(const TCHAR* Name, std::initializer_list<TPair<FGameplayTag, float>> Channels)
	{
		UDreamWeatherPreset* Preset = NewObject<UDreamWeatherPreset>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UDreamWeatherPreset::StaticClass(), Name));
		for (const TPair<FGameplayTag, float>& Channel : Channels)
		{
			Preset->Channels.Add(Channel.Key, Channel.Value);
		}
		return Preset;
	}

	/** A box of solid geometry (the engine's cube, which blocks visibility traces), tagged. */
	AStaticMeshActor* AddBox(UWorld* World, const FVector& Center, const FVector& Size, FName Tag)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Mesh)
		{
			return nullptr;
		}
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(Center, FRotator::ZeroRotator, Spawn);
		Actor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Actor->GetStaticMeshComponent()->SetStaticMesh(Mesh);
		Actor->SetActorScale3D(Size / 100.0);
		if (!Tag.IsNone())
		{
			Actor->Tags.Add(Tag);
		}
		return Actor;
	}

	/** A game world with weather fixed to Preset, the view at Location looking north. */
	struct FWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamWeatherSubsystem* Weather = nullptr;
		UDreamWeatherAudioSubsystem* Audio = nullptr;
		UDreamWeatherSelector_Fixed* Fixed = nullptr;

		explicit FWorld(UDreamWeatherPreset* Preset, const FVector& Location = FVector(0, 0, 170))
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!World)
			{
				return;
			}
			Clock = World->GetSubsystem<UDreamWorldSubsystem>();
			Weather = UDreamWeatherSubsystem::Get(World);
			Audio = UDreamWeatherAudioSubsystem::Get(World);
			Fixed = NewObject<UDreamWeatherSelector_Fixed>();
			Fixed->Preset = Preset;
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ADreamWeather* Actor = World->SpawnActor<ADreamWeather>(Spawn);
			Fixed->Rename(nullptr, Actor);
			Actor->Selector = Fixed;
			FDreamWorldClockConfig Config;
			Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
			Clock->ApplyClockConfig(Config, true);
			// The clock stands still: the checks of the hour hold however long the test runs the weather.
			Clock->SetPaused(true);
			Clock->ReportView(Location, FRotator(0, 90, 0), true);
		}

		~FWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}

		bool IsValid() const { return World && Clock && Weather && Audio; }

		void Settle(int32 Frames = 10, float Delta = 0.05f)
		{
			Clock->RefreshViewOcclusion();
			for (int32 i = 0; i < Frames; ++i)
			{
				Clock->Tick(Delta);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherAudioOcclusionTest, "DreamWeather.Audio.Occlusion", DreamWeatherAudio::Tests::Flags)
bool FDreamWeatherAudioOcclusionTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherAudio;
	using namespace DreamWeatherAudio::Tests;
	const FVector Right(1.0, 0.0, 0.0);

	const FDreamOutdoorOcclusion InTheOpen = Occlude(Open(), Right, 0.2f, 600.0f);
	TestEqual(TEXT("the open: full loudness"), InTheOpen.Volume, 1.0f);
	TestEqual(TEXT("the open: not muffled"), InTheOpen.Muffle, 0.0f);
	TestEqual(TEXT("the open: from all around"), InTheOpen.Balance, 0.0f);
	TestNearlyEqual(TEXT("the open: 20 kHz"), InTheOpen.CutoffHz, 20000.0f, 1.0f);

	const FDreamOutdoorOcclusion Closed = Occlude(ClosedRoom(), Right, 0.2f, 600.0f);
	TestNearlyEqual(TEXT("a closed room: the interior's loudness"), Closed.Volume, 0.2f, 1.0e-4f);
	TestNearlyEqual(TEXT("a closed room: fully muffled"), Closed.Muffle, 1.0f, 1.0e-4f);
	TestNearlyEqual(TEXT("a closed room: the lowest cutoff"), Closed.CutoffHz, 600.0f, 1.0f);

	FDreamViewOcclusion Doorway = ClosedRoom();
	Doorway.Interior = 0.7f;
	Doorway.PlusX = 0.0f;   // the door is on +X: the listener's right
	const FDreamOutdoorOcclusion Door = Occlude(Doorway, Right, 0.2f, 600.0f);
	TestTrue(FString::Printf(TEXT("a doorway: louder than a closed room (%.2f)"), Door.Volume), Door.Volume > Closed.Volume && Door.Volume < 1.0f);
	TestTrue(FString::Printf(TEXT("a doorway: less muffled (%.2f)"), Door.Muffle), Door.Muffle < Closed.Muffle && Door.Muffle > 0.0f);
	TestTrue(FString::Printf(TEXT("a doorway on the right: heard from the right (%.2f)"), Door.Balance), Door.Balance > 0.5f);
	const FDreamOutdoorOcclusion Turned = Occlude(Doorway, -Right, 0.2f, 600.0f);
	TestNearlyEqual(TEXT("turn around: the door is on the left"), Turned.Balance, -Door.Balance, 1.0e-4f);

	// In a room (UDreamInteriorComponent) the sound comes from its open doors and windows, whatever the sides say: a
	// window ahead and a little to the right is heard a little to the right.
	FDreamViewOcclusion Room = ClosedRoom();
	Room.Interior = 0.8f;
	Room.Opening = FVector(0.3, 0.6, 0.0);   // ahead (+Y) and to the right (+X)
	const FDreamOutdoorOcclusion InRoom = Occlude(Room, Right, 0.2f, 600.0f);
	const float Expected = float(FVector2D(0.3, 0.6).GetSafeNormal().X) * 0.8f;
	TestNearlyEqual(TEXT("a room: heard toward its opening"), InRoom.Balance, Expected, 1.0e-4f);

	float L = 0.0f, R = 0.0f;
	Place(0.8f, Door.Balance, L, R);
	TestTrue(TEXT("placed right: the right keeps its loudness, the left fades"), FMath::IsNearlyEqual(R, 0.8f) && L < R);

	FDreamViewOcclusion Unknown;
	TestEqual(TEXT("before the probe's first round: the open"), Occlude(Unknown, Right, 0.2f, 600.0f).Volume, 1.0f);

	// The cutoff runs log-spaced and only down.
	float Last = 1.0e9f;
	for (int32 i = 0; i <= 10; ++i)
	{
		const float Hz = MuffleToCutoff(i / 10.0f, 600.0f);
		TestTrue(TEXT("muffling only lowers the cutoff"), Hz < Last);
		Last = Hz;
	}
	TestNearlyEqual(TEXT("halfway is the geometric mean"), MuffleToCutoff(0.5f, 600.0f), FMath::Sqrt(600.0f * 20000.0f), 5.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherAudioMixTest, "DreamWeather.Audio.Mix", DreamWeatherAudio::Tests::Flags)
bool FDreamWeatherAudioMixTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherAudio;
	using namespace DreamWeatherAudio::Tests;
	const FDreamWeatherAudioTuning Tuning;
	FDreamWeatherVoiceMix Mixes[(int32)EDreamWeatherVoice::Num];

	FDreamWeatherAudioInputs Calm;
	Calm.Occlusion = Open();
	Mix(Calm, Tuning, Mixes);
	for (const EDreamWeatherVoice V : TEnumRange<EDreamWeatherVoice>())
	{
		TestEqual(*FString::Printf(TEXT("a calm dry day: voice %d silent"), int32(V)), Mixes[(int32)V].Loudest(), 0.0f);
	}

	FDreamWeatherAudioInputs Drizzle = Calm;
	Drizzle.Rain = 0.15f;
	Mix(Drizzle, Tuning, Mixes);
	TestTrue(TEXT("a drizzle is the light rain"), Voice(Mixes, EDreamWeatherVoice::RainLight).Loudest() > Voice(Mixes, EDreamWeatherVoice::RainHeavy).Loudest());

	FDreamWeatherAudioInputs Downpour = Calm;
	Downpour.Rain = 1.0f;
	Mix(Downpour, Tuning, Mixes);
	const FDreamWeatherVoiceMix OpenHeavy = Voice(Mixes, EDreamWeatherVoice::RainHeavy);
	TestTrue(TEXT("a downpour is the heavy rain"), OpenHeavy.Loudest() > Voice(Mixes, EDreamWeatherVoice::RainLight).Loudest());
	TestEqual(TEXT("no roof, no leaves: no rain on them"), Voice(Mixes, EDreamWeatherVoice::RainOnRoof).Loudest() + Voice(Mixes, EDreamWeatherVoice::RainOnLeaves).Loudest(), 0.0f);
	TestEqual(TEXT("in the open the rain is from all around"), OpenHeavy.Left, OpenHeavy.Right);

	// Indoors: the rain outside goes quiet and dull, the roof over the head drums.
	FDreamWeatherAudioInputs Indoors = Downpour;
	Indoors.Occlusion = ClosedRoom();
	Mix(Indoors, Tuning, Mixes);
	const FDreamWeatherVoiceMix InHeavy = Voice(Mixes, EDreamWeatherVoice::RainHeavy);
	const FDreamWeatherVoiceMix InRoof = Voice(Mixes, EDreamWeatherVoice::RainOnRoof);
	TestTrue(TEXT("indoors: the rain outside is quieter"), InHeavy.Loudest() < 0.5f * OpenHeavy.Loudest());
	TestTrue(TEXT("indoors: and muffled"), InHeavy.Muffle > 0.9f);
	TestTrue(FString::Printf(TEXT("indoors: the roof is loud (%.2f)"), InRoof.Loudest()), InRoof.Loudest() > 0.9f);
	TestTrue(TEXT("indoors: the roof is only a little dull"), InRoof.Muffle < 0.3f);

	// Under the trees.
	FDreamWeatherAudioInputs Grove = Downpour;
	Grove.Surfaces[1] = 0.4f;
	Grove.Surfaces[3] = 0.6f;
	Mix(Grove, Tuning, Mixes);
	TestTrue(TEXT("rain on leaves under trees"), Voice(Mixes, EDreamWeatherVoice::RainOnLeaves).Loudest() > 0.9f);

	// A gale.
	FDreamWeatherAudioInputs Gale = Calm;
	Gale.WindSpeed = 2500.0f;
	Gale.WindGust = 1.6f;
	Mix(Gale, Tuning, Mixes);
	TestNearlyEqual(TEXT("a gale is the full wind"), Voice(Mixes, EDreamWeatherVoice::Wind).Loudest(), 1.0f, 1.0e-4f);
	TestTrue(TEXT("and it whistles"), Voice(Mixes, EDreamWeatherVoice::WindGust).Loudest() > 0.5f);
	FDreamWeatherAudioInputs Breeze = Calm;
	Breeze.WindSpeed = 300.0f;
	Mix(Breeze, Tuning, Mixes);
	TestTrue(TEXT("a breeze: soft wind, no whistle"), Voice(Mixes, EDreamWeatherVoice::Wind).Loudest() < 0.4f && Voice(Mixes, EDreamWeatherVoice::WindGust).Loudest() == 0.0f);

	// How strong a gust is full (FullGust): the default the 0.8 over 1 it was, to the bit; the gust whistle by it.
	TestEqual(TEXT("FullGust's default"), GetDefault<UDreamWeatherAudioSettings>()->FullGust, 0.8f);
	TestEqual(TEXT("and the tuning's"), FDreamWeatherAudioTuning().FullGust, 0.8f);
	bool bAsItWas = true;
	for (float G = 0.5f; G <= 2.5f; G += 0.0371f)
	{
		bAsItWas &= GustAmount(G, 0.8f) == FMath::Clamp((G - 1.0f) / 0.8f, 0.0f, 1.0f);
	}
	TestTrue(TEXT("the default's gust as it was, to the bit"), bAsItWas);
	TestNearlyEqual(TEXT("a gust half as strong as full, half"), GustAmount(1.4f, 0.8f), 0.5f, 1.0e-6f);
	FDreamWeatherAudioTuning Gusty = Tuning;
	Gusty.FullGust = 1.2f;
	Mix(Gale, Tuning, Mixes);
	const float Whistle = Voice(Mixes, EDreamWeatherVoice::WindGust).Loudest();
	Mix(Gale, Gusty, Mixes);
	TestTrue(TEXT("the same gust whistles less when a full gust is stronger"), Voice(Mixes, EDreamWeatherVoice::WindGust).Loudest() < Whistle);

	// A slot's volume scales its voice.
	FDreamWeatherAudioTuning Quiet = Tuning;
	Quiet.SlotVolume[(int32)EDreamWeatherVoice::Wind] = 0.5f;
	Mix(Gale, Quiet, Mixes);
	TestNearlyEqual(TEXT("a slot at half volume"), Voice(Mixes, EDreamWeatherVoice::Wind).Loudest(), 0.5f, 1.0e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherAudioThunderModelTest, "DreamWeather.Audio.ThunderModel", DreamWeatherAudio::Tests::Flags)
bool FDreamWeatherAudioThunderModelTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherAudio;
	using namespace DreamWeatherAudio::Tests;
	const FDreamWeatherAudioTuning Tuning;
	const FVector Listener(0.0, 0.0, 170.0);
	const FVector Right(1.0, 0.0, 0.0);
	const FDreamOutdoorOcclusion Outside = Occlude(Open(), Right, 0.2f, 600.0f);

	FDreamLightningStrike Near;
	Near.Location = FVector(100000.0, 0.0, 0.0);   // 1 km to the right
	Near.Intensity = 1.0f;
	Near.ThunderDelay = 2.9f;
	FDreamThunder NearThunder;
	TestTrue(TEXT("a strike 1 km away is heard"), Thunder(Near, Listener, Right, Outside, Tuning, NearThunder));
	TestTrue(TEXT("as a clap"), NearThunder.bNear);
	TestEqual(TEXT("after the strike's own thunder delay"), NearThunder.Delay, 2.9f);
	TestTrue(TEXT("from the right"), NearThunder.Mix.Right > NearThunder.Mix.Left);

	FDreamLightningStrike Far = Near;
	Far.Location = FVector(0.0, 800000.0, 0.0);   // 8 km ahead
	Far.ThunderDelay = 23.3f;
	FDreamThunder FarThunder;
	TestTrue(TEXT("a strike 8 km away is heard"), Thunder(Far, Listener, Right, Outside, Tuning, FarThunder));
	TestFalse(TEXT("as a rumble"), FarThunder.bNear);
	TestTrue(TEXT("quieter"), FarThunder.Mix.Loudest() < NearThunder.Mix.Loudest());
	TestTrue(TEXT("and duller"), FarThunder.Mix.Muffle > NearThunder.Mix.Muffle);
	TestEqual(TEXT("ahead: both sides"), FarThunder.Mix.Left, FarThunder.Mix.Right);

	FDreamLightningStrike Beyond = Near;
	Beyond.Location = FVector(2000000.0, 0.0, 0.0);
	FDreamThunder Unheard;
	TestFalse(TEXT("20 km away is beyond hearing"), Thunder(Beyond, Listener, Right, Outside, Tuning, Unheard));

	const FDreamOutdoorOcclusion Inside = Occlude(ClosedRoom(), Right, 0.2f, 600.0f);
	FDreamThunder Indoors;
	Thunder(Near, Listener, Right, Inside, Tuning, Indoors);
	TestTrue(TEXT("indoors: duller"), Indoors.Mix.Muffle > NearThunder.Mix.Muffle);
	TestTrue(TEXT("indoors: thunder carries through walls better than rain"), Indoors.Mix.Loudest() > Inside.Volume * NearThunder.Mix.Loudest());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherAudioDuckTest, "DreamWeather.Audio.ThunderDuck", DreamWeatherAudio::Tests::Flags)
bool FDreamWeatherAudioDuckTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherAudio;
	TestEqual(TEXT("before the clap: in full"), ThunderDuck(-0.1f, -4.0f, 1.5f), 1.0f);
	TestNearlyEqual(TEXT("at the clap: -4 dB"), ThunderDuck(0.0f, -4.0f, 1.5f), FMath::Pow(10.0f, -0.2f), 1.0e-4f);
	TestNearlyEqual(TEXT("held for the first third"), ThunderDuck(0.45f, -4.0f, 1.5f), FMath::Pow(10.0f, -0.2f), 1.0e-4f);
	const float Back = ThunderDuck(1.0f, -4.0f, 1.5f);
	TestTrue(TEXT("then easing back"), Back > FMath::Pow(10.0f, -0.2f) && Back < 1.0f);
	TestEqual(TEXT("back in full after it"), ThunderDuck(1.5f, -4.0f, 1.5f), 1.0f);
	TestEqual(TEXT("0 dB ducks nothing"), ThunderDuck(0.2f, 0.0f, 1.5f), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherAudioSeasonsTest, "DreamWeather.Audio.Seasons", DreamWeatherAudio::Tests::Flags)
bool FDreamWeatherAudioSeasonsTest::RunTest(const FString& Parameters)
{
	float W[4];
	float Year = 0.0f;
	FDreamAmbienceParams::SeasonWeights(FDateTime::MinValue(), false, W, Year);
	TestNearlyEqual(TEXT("the first day is in winter"), W[3], 1.f, 1.e-5f);
	TestNearlyEqual(TEXT("ambience at the first instant"), Year, 306.f / 365.f, 1.e-6f);
	FDreamAmbienceParams::SeasonWeights(FDateTime::MaxValue(), true, W, Year);
	TestNearlyEqual(TEXT("the last day in the south is in summer"), W[1], 1.f, 1.e-5f);
	TestNearlyEqual(TEXT("ambience at the last instant"), Year, 306.f / 366.f, 1.e-6f);
	FDreamAmbienceParams::SeasonWeights(FDateTime(2026, 4, 15), false, W, Year);
	TestNearlyEqual(TEXT("mid April: spring"), W[0], 1.0f, 1.0e-3f);
	FDreamAmbienceParams::SeasonWeights(FDateTime(2026, 4, 15), true, W, Year);
	TestNearlyEqual(TEXT("mid April in the south: autumn"), W[2], 1.0f, 1.0e-3f);
	FDreamAmbienceParams::SeasonWeights(FDateTime(2026, 6, 1), false, W, Year);
	TestNearlyEqual(TEXT("1 June: half spring"), W[0], 0.5f, 0.03f);
	TestNearlyEqual(TEXT("1 June: half summer"), W[1], 0.5f, 0.03f);
	FDreamAmbienceParams::SeasonWeights(FDateTime(2027, 1, 15), false, W, Year);
	TestNearlyEqual(TEXT("mid January: winter"), W[3], 1.0f, 1.0e-3f);
	TestTrue(FString::Printf(TEXT("mid January is late in the year from March (%.3f)"), Year), Year > 0.85f && Year < 0.92f);
	for (int32 Day = 0; Day < 365; Day += 7)
	{
		FDreamAmbienceParams::SeasonWeights(FDateTime(2026, 1, 1) + FTimespan::FromDays(Day), false, W, Year);
		TestNearlyEqual(TEXT("the seasons always sum to one"), W[0] + W[1] + W[2] + W[3], 1.0f, 1.0e-4f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherAudioSubsystemTest, "DreamWeather.Audio.Subsystem", DreamWeatherAudio::Tests::Flags)
bool FDreamWeatherAudioSubsystemTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherAudio::Tests;
	using namespace DreamWeather::Tags;
	FWorld W(MakePreset(TEXT("Storm"), { { Channel_CloudCoverage, 1.0f }, { Channel_CloudDarkness, 1.0f }, { Channel_Precipitation, 1.0f }, { Channel_Wind, 1.0f } }));
	if (!TestTrue(TEXT("world"), W.IsValid()))
	{
		return false;
	}
	W.Settle();
	// (Gains include the slot's volume, which a project may have turned down.)
	const float HeavySlot = W.Audio->GetSounds().Get(EDreamWeatherVoice::RainHeavy).Volume;
	TestTrue(TEXT("it pours: the heavy rain plays"), W.Audio->GetVoiceMix(EDreamWeatherVoice::RainHeavy).Loudest() > 0.5f * HeavySlot);
	TestTrue(FString::Printf(TEXT("the wind at the listener is read from the wind field (%.0f cm/s)"), W.Audio->GetLastInputs().WindSpeed),
		W.Audio->GetLastInputs().WindSpeed > 500.0f);
	TestTrue(TEXT("and heard"), W.Audio->GetVoiceMix(EDreamWeatherVoice::Wind).Loudest() > 0.3f);
	TestEqual(TEXT("nothing around: the rain lands nowhere near"), W.Audio->GetVoiceMix(EDreamWeatherVoice::RainOnRoof).Loudest(), 0.0f);

	// A strike 2 km away: heard after its delay, once.
	W.Weather->StrikeLightning(FVector(200000.0, 0.0, 0.0), 1.0f);
	const TArray<FDreamThunder>& Pending = W.Audio->GetPendingThunder();
	if (TestEqual(TEXT("the thunder is on its way"), Pending.Num(), 1))
	{
		TestTrue(TEXT("a near clap"), Pending[0].bNear);
		TestNearlyEqual(TEXT("with the strike's delay"), Pending[0].Delay, W.Weather->GetLastStrike().ThunderDelay, 1.0e-3f);
	}
	const float Delay = W.Weather->GetLastStrike().ThunderDelay;
	for (float T = 0.0f; T < Delay - 0.5f; T += 0.1f)
	{
		W.Clock->Tick(0.1f);
	}
	TestEqual(TEXT("not heard before the delay"), W.Audio->GetThunderHeardCount(), 0);
	for (int32 i = 0; i < 10; ++i)
	{
		W.Clock->Tick(0.1f);
	}
	TestEqual(TEXT("heard once after it"), W.Audio->GetThunderHeardCount(), 1);
	TestEqual(TEXT("nothing left on its way"), W.Audio->GetPendingThunder().Num(), 0);
	// The clap ducks the wind and the rain for a moment, then lets them back.
	const float Ducked = W.Audio->GetThunderDuck();
	TestTrue(FString::Printf(TEXT("a near clap ducks the wind and the rain (%.2f)"), Ducked), Ducked < 0.75f);
	for (int32 i = 0; i < 20; ++i)
	{
		W.Clock->Tick(0.1f);
	}
	TestEqual(TEXT("and lets them back after a second and a half"), W.Audio->GetThunderDuck(), 1.0f);
	// A far strike rumbles without ducking anything.
	W.Weather->StrikeLightning(FVector(800000.0, 0.0, 0.0), 1.0f);
	const float FarDelay = W.Weather->GetLastStrike().ThunderDelay;
	for (float T = 0.0f; T < FarDelay + 0.5f; T += 0.1f)
	{
		W.Clock->Tick(0.1f);
	}
	TestEqual(TEXT("the far rumble is heard"), W.Audio->GetThunderHeardCount(), 2);
	TestEqual(TEXT("and ducks nothing"), W.Audio->GetThunderDuck(), 1.0f);

	// The ambience's numbers follow the clock and the weather.
	const FDreamAmbienceParams& P = W.Audio->GetAmbienceParams();
	TestNearlyEqual(TEXT("noon"), P.TimeOfDay, 0.5f, 0.01f);
	TestTrue(TEXT("a June noon is a summer day"), P.Phase.Day > 0.9f && P.Seasons[1] > 0.4f);
	TestTrue(TEXT("in the rain"), P.Rain > 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherAudioSurfacesTest, "DreamWeather.Audio.Surfaces", DreamWeatherAudio::Tests::Flags)
bool FDreamWeatherAudioSurfacesTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherAudio::Tests;
	using namespace DreamWeather::Tags;
	using ESurface = FDreamWeatherFallPaths::ESurface;
	UDreamWeatherPreset* Rain = MakePreset(TEXT("Rain"), { { Channel_CloudCoverage, 1.0f }, { Channel_Precipitation, 1.0f } });

	// Under a roof: a closed room around the listener, its roof tagged.
	{
		FWorld W(Rain);
		if (!TestTrue(TEXT("world"), W.IsValid()) || !AddBox(W.World, FVector(0, 0, -50), FVector(20000, 20000, 100), NAME_None))
		{
			return false;
		}
		AddBox(W.World, FVector(0, 0, 420), FVector(1200, 1200, 40), FDreamWeatherFallPaths::RoofTag);
		AddBox(W.World, FVector(600, 0, 200), FVector(40, 1200, 400), NAME_None);
		AddBox(W.World, FVector(-600, 0, 200), FVector(40, 1200, 400), NAME_None);
		AddBox(W.World, FVector(0, 600, 200), FVector(1200, 40, 400), NAME_None);
		AddBox(W.World, FVector(0, -600, 200), FVector(1200, 40, 400), NAME_None);
		W.Settle(20);
		const UDreamWeatherFXSubsystem* FX = UDreamWeatherFXSubsystem::Get(W.World);
		const TArray<uint8>& Surfaces = FX->GetPaths(UDreamWeatherFXSubsystem::RainLayer).GetSurfaces();
		const int32 Roofs = Algo::CountIf(Surfaces, [](uint8 S) { return S == uint8(ESurface::Roof); });
		const int32 Ground = Algo::CountIf(Surfaces, [](uint8 S) { return S == uint8(ESurface::Ground); });
		TestTrue(FString::Printf(TEXT("paths land on the roof (%d) and on the ground outside (%d)"), Roofs, Ground), Roofs > 0 && Ground > 0);
		TestTrue(FString::Printf(TEXT("the view probe calls it an interior (%.2f)"), W.Clock->GetViewOcclusion().Interior), W.Clock->GetViewOcclusion().Interior > 0.5f);
		TestTrue(TEXT("the roof drums"), W.Audio->GetVoiceMix(EDreamWeatherVoice::RainOnRoof).Loudest() > 0.5f);
		TestTrue(TEXT("the rain outside is muffled"), W.Audio->GetVoiceMix(EDreamWeatherVoice::RainHeavy).Muffle > 0.5f);
		TestTrue(TEXT("and so is the project's outdoor sound"), W.Audio->GetOutdoorOcclusion().Volume < 0.6f);
	}

	// Under trees: crowns tagged as leaves all around.
	{
		FWorld W(Rain);
		if (!TestTrue(TEXT("world"), W.IsValid()) || !AddBox(W.World, FVector(0, 0, -50), FVector(20000, 20000, 100), NAME_None))
		{
			return false;
		}
		AddBox(W.World, FVector(0, 0, 900), FVector(6000, 6000, 300), FDreamWeatherFallPaths::LeavesTag);
		W.Settle(20);
		float Shares[(int32)ESurface::Num];
		UDreamWeatherFXSubsystem::Get(W.World)->GetPaths(UDreamWeatherFXSubsystem::RainLayer).GetSurfaceShares(FVector(0, 0, 170), 1500.0, Shares);
		TestTrue(FString::Printf(TEXT("the rain lands on leaves (%.2f)"), Shares[(int32)ESurface::Leaves]), Shares[(int32)ESurface::Leaves] > 0.8f);
		const float LeavesSlot = W.Audio->GetSounds().Get(EDreamWeatherVoice::RainOnLeaves).Volume;
		TestTrue(TEXT("rain on leaves plays"), W.Audio->GetVoiceMix(EDreamWeatherVoice::RainOnLeaves).Intensity > 0.9f * LeavesSlot
			&& W.Audio->GetVoiceMix(EDreamWeatherVoice::RainOnLeaves).Loudest() > 0.0f);
		TestTrue(TEXT("a canopy is not a roof"), W.Audio->GetVoiceMix(EDreamWeatherVoice::RainOnRoof).Intensity < 0.2f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherAudioSeasonOverrideTest, "DreamWeather.Audio.SeasonOverride", DreamWeatherAudio::Tests::Flags)
bool FDreamWeatherAudioSeasonOverrideTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherAudio::Tests;
	using namespace DreamWeather::Tags;
	float W4[4];
	FDreamAmbienceParams::SeasonWeightsAt(0.5, W4);
	TestNearlyEqual(TEXT("a quarter of 0.5 from 1 March: spring"), W4[0], 1.0f, 1.0e-4f);
	FDreamAmbienceParams::SeasonWeightsAt(3.5, W4);
	TestNearlyEqual(TEXT("3.5: winter"), W4[3], 1.0f, 1.0e-4f);

	// The world in June: summer, until the clock is held at autumn.
	FWorld W(MakePreset(TEXT("Calm"), { { Channel_CloudCoverage, 0.2f } }));
	if (!TestTrue(TEXT("world"), W.IsValid()))
	{
		return false;
	}
	W.Settle(2);
	const float DateYear = W.Audio->GetAmbienceParams().Year;
	TestTrue(FString::Printf(TEXT("June: summer (%.2f)"), W.Audio->GetAmbienceParams().Seasons[1]), W.Audio->GetAmbienceParams().Seasons[1] > 0.5f);
	W.Clock->SetSeasonOverride(2.0f);
	W.Settle(2);
	TestNearlyEqual(TEXT("held at autumn: autumn"), W.Audio->GetAmbienceParams().Seasons[2], 1.0f, 1.0e-4f);
	TestNearlyEqual(TEXT("its year position"), W.Audio->GetAmbienceParams().Year, 2.5f / 4.0f, 1.0e-6f);
	W.Clock->ClearSeasonOverride();
	W.Settle(2);
	TestNearlyEqual(TEXT("let go: the date's"), W.Audio->GetAmbienceParams().Year, DateYear, 1.0e-6f);

	// A clock driven from elapsed seconds can still be in January of year one.
	W.Clock->SetWorldSeconds(12.0 * 3600.0);
	W.Clock->Tick(0.f);
	TestNearlyEqual(TEXT("first noon through the clock and weather"), W.Audio->GetAmbienceParams().Year, 306.5f / 365.f, 1.0e-5f);
	return true;
}

// Where the weather's simulations stand with a view focus pushed (UDreamWorldSubsystem::PushViewFocus): the precipitation's
// fall paths and the wind's volume round the focus; the sound at the camera unless bListenAtViewFocus. (The maps:
// DreamSurface.Gpu.ViewFocus.)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherViewFocusTest, "DreamWeather.ViewFocus", DreamWeatherAudio::Tests::Flags)
bool FDreamWeatherViewFocusTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherAudio::Tests;
	using namespace DreamWeather::Tags;
	const FVector Camera(0, 0, 170);
	FWorld W(MakePreset(TEXT("Rain"), { { Channel_CloudCoverage, 1.0f }, { Channel_Precipitation, 0.8f }, { Channel_Wind, 0.4f } }), Camera);
	UDreamWeatherFXSubsystem* FX = UDreamWeatherFXSubsystem::Get(W.World);
	UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(W.World);
	if (!TestTrue(TEXT("world"), W.IsValid()) || !TestNotNull(TEXT("weather effects"), FX) || !TestNotNull(TEXT("wind"), Wind))
	{
		return false;
	}
	UDreamWeatherAudioSettings* Audio = GetMutableDefault<UDreamWeatherAudioSettings>();
	const bool bListened = Audio->bListenAtViewFocus;
	ON_SCOPE_EXIT { Audio->bListenAtViewFocus = bListened; };
	Audio->bListenAtViewFocus = false;
	// (The wind's own view: a test world has no player's camera for it to find.)
	Wind->ReportViewOrigin(Camera, true);
	auto Run = [&W, Wind](int32 Frames)
	{
		W.Clock->RefreshViewOcclusion();
		for (int32 i = 0; i < Frames; ++i)
		{
			W.Clock->Tick(0.05f);
			Wind->Tick(0.05f);
		}
	};
	const int32 Rain = UDreamWeatherFXSubsystem::RainLayer;
	auto Near2D = [](const FVector& A, const FVector& B, double Within) { return FVector::Dist2D(A, B) <= Within; };

	Run(10);
	TestTrue(FString::Printf(TEXT("nothing pushed: the rain's paths round the camera (%s)"), *FX->GetPathOrigin(Rain).ToString()), Near2D(FX->GetPathOrigin(Rain), Camera, 1.0));
	TestTrue(FString::Printf(TEXT("the wind's volume round the camera (%s)"), *Wind->GetVolumeCenter().ToString()), Near2D(Wind->GetVolumeCenter(), Camera, 2000.0));
	TestEqual(TEXT("the sound heard at the camera"), W.Audio->GetListenerLocation(), Camera);

	// 60 m off: within the distance a focus is logged at.
	const FVector Focus(6000.0, -2000.0, 170.0);
	const int32 Id = W.Clock->PushViewFocus(Focus, 0, TEXT("Test"));
	Run(4);
	TestTrue(FString::Printf(TEXT("a focus pushed: the rain's paths round it (%s)"), *FX->GetPathOrigin(Rain).ToString()), Near2D(FX->GetPathOrigin(Rain), Focus, 1.0));
	TestTrue(FString::Printf(TEXT("the wind's volume round it (%s)"), *Wind->GetVolumeCenter().ToString()), Near2D(Wind->GetVolumeCenter(), Focus, 2000.0));
	TestEqual(TEXT("the sound still heard at the camera"), W.Audio->GetListenerLocation(), Camera);
	TestEqual(TEXT("and the camera stays where it was"), W.Clock->GetViewLocation(), Camera);
	Audio->bListenAtViewFocus = true;
	Run(1);
	TestEqual(TEXT("bListenAtViewFocus: heard at the focus"), W.Audio->GetListenerLocation(), Focus);
	Audio->bListenAtViewFocus = false;

	W.Clock->PopViewFocus(Id);
	Run(4);
	TestTrue(FString::Printf(TEXT("popped: the rain's paths round the camera again (%s)"), *FX->GetPathOrigin(Rain).ToString()), Near2D(FX->GetPathOrigin(Rain), Camera, 1.0));
	TestTrue(FString::Printf(TEXT("the wind's volume too (%s)"), *Wind->GetVolumeCenter().ToString()), Near2D(Wind->GetVolumeCenter(), Camera, 2000.0));
	TestEqual(TEXT("the sound at the camera"), W.Audio->GetListenerLocation(), Camera);
	return true;
}

#endif
