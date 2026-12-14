// Copyright DreamMoon. All Rights Reserved.

#include "DDWInterfaceSubsystem.h"
#include "DDWEventRelay.h"
#include "DDWInterfaceNames.h"
#include "DDWShelterField.h"
#include "DreamDynamicWorldInterface.h"
#include "DreamSkyModifier.h"
#include "DreamSkySubsystem.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWindMoverComponent.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldCalendar.h"
#include "DreamWorldInterior.h"
#include "DreamWorldSeason.h"
#include "DreamWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DDWInterfaceSubsystem)

/** What a wind snapshot holds behind the interface. */
struct FDDWWindSnapshotData
{
	FDreamWindSampleSnapshot Wind;
};

namespace DDWInterfaceSubsystemPrivate
{
	/**
	 * Where a thunder falls silent, cm: the plugin's sound's ThunderMaxDistance (Project Settings > Dream Weather
	 * Audio), so the two hear it to the same distance. Read by name, as the interface does not link the sound module;
	 * 15 km, that setting's default, without it.
	 */
	float ThunderSilentDistance()
	{
		static const FTopLevelAssetPath SettingsPath(TEXT("/Script/DreamWeatherAudio"), TEXT("DreamWeatherAudioSettings"));
		if (const UClass* Settings = FindObject<UClass>(SettingsPath))
		{
			if (const FFloatProperty* MaxDistance = FindFProperty<FFloatProperty>(Settings, TEXT("ThunderMaxDistance")))
			{
				return FMath::Max(MaxDistance->GetPropertyValue_InContainer(Settings->GetDefaultObject()), 1.0f);
			}
		}
		return 1500000.0f;
	}
	/** How far round the view footprints count, cm (the footprint map's reach). */
	constexpr double DisturbanceReach = 5120.0;
	/** Footprints the ground takes a frame. */
	constexpr int32 MaxDisturbances = 256;
	/** What SetSkyGlow's 1 is, in the sky's own measure of the glow at the horizon. */
	constexpr float SkyGlowScale = 0.3f;

	FDDWWindSample ToInterface(const FDreamWindSampleResult& In)
	{
		FDDWWindSample Out;
		Out.Velocity = In.Velocity;
		Out.Speed = In.Speed;
		Out.Direction = In.Direction;
		Out.Gust = In.Gust;
		return Out;
	}

	FDDWWeatherSample ToInterface(const FDreamWeatherSample& In)
	{
		FDDWWeatherSample Out;
		Out.CloudCoverage = In.CloudCoverage;
		Out.CloudDarkness = In.CloudDarkness;
		Out.Precipitation = In.Precipitation;
		Out.SnowRatio = In.SnowRatio;
		Out.Rain = In.Rain;
		Out.Snow = In.Snow;
		Out.Hail = In.Hail;
		Out.Sleet = In.Sleet;
		Out.FreezingRain = In.FreezingRain;
		Out.RainHere = In.RainHere;
		Out.SnowHere = In.SnowHere;
		Out.HailHere = In.HailHere;
		Out.SleetHere = In.SleetHere;
		Out.Fog = In.Fog;
		Out.Dust = In.Dust;
		Out.Wind = In.Wind;
		Out.Lightning = In.Lightning;
		Out.Temperature = In.Temperature;
		Out.Wetness = In.Wetness;
		Out.SnowCover = In.SnowCover;
		Out.Exposure = In.Exposure;
		Out.bSheltered = In.bSheltered;
		return Out;
	}

	FDDWSurfaceSample ToInterface(const FDreamSurfaceState& In)
	{
		FDDWSurfaceSample Out;
		Out.Wetness = In.Wetness;
		Out.Water = In.Water;
		Out.Snow = In.Snow;
		Out.Dust = In.Dust;
		Out.Ice = In.Ice;
		Out.Frost = In.Frost;
		Out.Rime = In.Rime;
		Out.Hail = In.Hail;
		Out.Flooded = In.Flooded;
		return Out;
	}

	FDDWDayPhase ToInterface(const FDreamDayPhase& In)
	{
		FDDWDayPhase Out;
		Out.Day = In.Day;
		Out.Twilight = In.Twilight;
		Out.Night = In.Night;
		return Out;
	}

	/** Into [0, 4), never 4. */
	/** A weather preset by object path, or by name: the weather showing, a loaded preset, or one of the plugin's own. */
	UDreamWeatherPreset* FindWeatherPreset(const UWorld* World, FName Name)
	{
		const FString Text = Name.ToString();
		if (Text.StartsWith(TEXT("/")))
		{
			return LoadObject<UDreamWeatherPreset>(nullptr, *Text, nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		if (const UDreamWeatherSubsystem* Weather = World ? World->GetSubsystem<UDreamWeatherSubsystem>() : nullptr)
		{
			UDreamWeatherPreset* Shown = Weather->GetWeatherShown();
			if (Shown && Shown->GetFName() == Name)
			{
				return Shown;
			}
		}
		for (TObjectIterator<UDreamWeatherPreset> It; It; ++It)
		{
			if (It->GetFName() == Name && !It->HasAnyFlags(RF_ClassDefaultObject | RF_Transient))
			{
				return *It;
			}
		}
		return LoadObject<UDreamWeatherPreset>(nullptr, *FString::Printf(TEXT("/DreamDynamicWorld/Weather/Presets/%s.%s"), *Text, *Text), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	float WrapSeason(float Season)
	{
		if (!FMath::IsFinite(Season))
		{
			return 0.0f;
		}
		float S = FMath::Fmod(Season, 4.0f);
		S = S < 0.0f ? S + 4.0f : S;
		return S >= 4.0f ? 0.0f : FMath::Min(S, 3.9999998f);
	}

	template <typename T>
	T* Find(const UWorld* World)
	{
		return World ? World->GetSubsystem<T>() : nullptr;
	}
}

// ---- Life -----------------------------------------------------------------------------------------

UDDWInterfaceSubsystem* UDDWInterfaceSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UDDWInterfaceSubsystem>() : nullptr;
}

bool UDDWInterfaceSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Editor);
}

void UDDWInterfaceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	UDreamWorldSubsystem* Clock = Collection.InitializeDependency<UDreamWorldSubsystem>();
	Collection.InitializeDependency<UDreamWeatherSubsystem>();
	UDreamWindSubsystem* Wind = Collection.InitializeDependency<UDreamWindSubsystem>();
	Collection.InitializeDependency<UDreamSurfaceSubsystem>();
	Collection.InitializeDependency<UDreamSkySubsystem>();

	Relay = NewObject<UDDWEventRelay>(this);
	Relay->Bind(*this);
	Shelters = NewObject<UDDWShelterField>(this);

	if (Clock)
	{
		WorldTickHandle = Clock->OnWorldTick.AddWeakLambda(this, [this](UDreamWorldSubsystem&, float RealDeltaSeconds) { HandleWorldTick(RealDeltaSeconds); });
	}
	if (Wind)
	{
		TWeakObjectPtr<UDDWShelterField> Field = Shelters;
		FluidShelterHandle = Wind->AddFluidShelterProvider(FDreamWindFluidShelterProvider::CreateLambda(
			[Field](const FVector& Center, float Radius, int32 Max, TArray<FDreamWindSourceDesc>& Out)
			{
				if (const UDDWShelterField* F = Field.Get())
				{
					F->GatherWindBoxes(Center, Radius, Max, Out);
				}
			}));
	}
}

void UDDWInterfaceSubsystem::Deinitialize()
{
	const UWorld* World = GetWorld();
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(World))
	{
		Clock->OnWorldTick.Remove(WorldTickHandle);
	}
	if (UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(World))
	{
		Wind->RemoveFluidShelterProvider(FluidShelterHandle);
		for (const TPair<int64, FDelegateHandle>& Provider : MoverProviders)
		{
			Wind->RemoveMoverProvider(Provider.Value);
		}
	}
	if (UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(World))
	{
		Weather->UnregisterShelter(Shelters);
	}
	ClearSkyGlow();
	if (bSeasonPushed)
	{
		if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(World))
		{
			Clock->ClearSeasonOverride();
		}
		bSeasonPushed = false;
	}
	ForcedWeatherSources.Reset();
	ForcedWeatherPresets.Reset();
	if (AppliedForcedPreset.IsValid())
	{
		if (UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(World))
		{
			Weather->ClearForcedWeather(0.0f);
		}
		AppliedForcedPreset.Reset();
	}
	if (Relay)
	{
		Relay->Unbind();
	}
	for (TPair<int64, FRoomSet>& Set : RoomSets)
	{
		if (AActor* Holder = Set.Value.Holder.Get())
		{
			Holder->Destroy();
		}
	}
	RoomSets.Reset();
	MoverProviders.Reset();
	ShelterSets.Reset();
	PendingThunder.Reset();
	Super::Deinitialize();
}

bool UDDWInterfaceSubsystem::IsWeatherActive() const
{
	const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	return Weather && Weather->IsActive();
}

// ---- Time -----------------------------------------------------------------------------------------

FDateTime UDDWInterfaceSubsystem::GetDateTime() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock ? Clock->GetDateTime() : FDateTime();
}

float UDDWInterfaceSubsystem::GetTimeOfDay() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock ? Clock->GetTimeOfDay() : 12.0f;
}

float UDDWInterfaceSubsystem::GetTimeScale() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock ? Clock->GetTimeScale() : 0.0f;
}

bool UDDWInterfaceSubsystem::IsClockRunning() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock && Clock->IsClockRunning();
}

FDDWDate UDDWInterfaceSubsystem::GetDate() const
{
	FDDWDate Out;
	if (const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		const FDreamCalendarDate In = Clock->GetCalendarDate();
		Out.Year = In.Year;
		Out.Month = In.Month;
		Out.Day = In.Day;
		Out.DayOfYear = In.DayOfYear;
		Out.WeekDay = In.WeekDay;
		Out.Hour = In.Hour;
		Out.Minute = In.Minute;
		Out.MonthName = In.MonthName;
		Out.WeekDayName = In.WeekDayName;
	}
	return Out;
}

void UDDWInterfaceSubsystem::SetTimeOfDay(float Hours)
{
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		Clock->SetTimeOfDay(Hours);
	}
}

void UDDWInterfaceSubsystem::SetDateTime(FDateTime DateTime)
{
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		Clock->SetDateTime(DateTime);
	}
}

void UDDWInterfaceSubsystem::BeginExternalDrive(const UObject* Driver)
{
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		Clock->BeginExternalDrive(Driver);
	}
}

void UDDWInterfaceSubsystem::EndExternalDrive(const UObject* Driver)
{
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		Clock->EndExternalDrive(Driver);
	}
}

void UDDWInterfaceSubsystem::DriveWorldSeconds(double Seconds, double MaxRunSeconds)
{
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		Clock->DriveWorldSeconds(Seconds, MaxRunSeconds);
	}
}

double UDDWInterfaceSubsystem::GetWorldSeconds() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock ? Clock->GetWorldSeconds() : 0.0;
}

float UDDWInterfaceSubsystem::GetSeason() const
{
	if (SeasonOverrides.Num() > 0)
	{
		return DDWInterfaceSubsystemPrivate::WrapSeason(SeasonOverrides.Last().Value);
	}
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock ? DreamWorld::Season::At(Clock->GetDateTime(), Clock->GetCelestialSettings().Latitude) : 1.0f;
}

void UDDWInterfaceSubsystem::SetSeasonOverride(FName Source, float Season)
{
	SeasonOverrides.RemoveAll([Source](const TPair<FName, float>& O) { return O.Key == Source; });
	SeasonOverrides.Emplace(Source, DDWInterfaceSubsystemPrivate::WrapSeason(Season));
	PushSeasonToClock();
}

void UDDWInterfaceSubsystem::ClearSeasonOverride(FName Source)
{
	SeasonOverrides.RemoveAll([Source](const TPair<FName, float>& O) { return O.Key == Source; });
	PushSeasonToClock();
}

void UDDWInterfaceSubsystem::SetSeasonOverrideDrivesLooks(bool bDrive)
{
	bSeasonDrivesLooks = bDrive;
	PushSeasonToClock();
}

void UDDWInterfaceSubsystem::PushSeasonToClock()
{
	UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	if (!Clock)
	{
		return;
	}
	if (bSeasonDrivesLooks && SeasonOverrides.Num() > 0)
	{
		Clock->SetSeasonOverride(SeasonOverrides.Last().Value);
		bSeasonPushed = true;
	}
	else if (bSeasonPushed)
	{
		Clock->ClearSeasonOverride();
		bSeasonPushed = false;
	}
}

void UDDWInterfaceSubsystem::PauseClock(FName Source)
{
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		Clock->AddPauseSource(Source);
	}
}

void UDDWInterfaceSubsystem::ResumeClock(FName Source)
{
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		Clock->RemovePauseSource(Source);
	}
}

void UDDWInterfaceSubsystem::SetTimeScale(float Scale)
{
	UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	if (!Clock || !(Scale > 0.0f))
	{
		return;
	}
	// The clock keeps a day's length in real minutes, at least 0.1 (a scale of 14400).
	Clock->SetDayLengthMinutes(1440.0f / FMath::Min(Scale, 14400.0f));
}

FVector UDDWInterfaceSubsystem::GetSunDirection() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock ? Clock->GetCelestial().SunDirection : FVector::UpVector;
}

FVector UDDWInterfaceSubsystem::GetSunDiskDirection() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock ? Clock->GetCelestial().SunDiskDirection : FVector::UpVector;
}

float UDDWInterfaceSubsystem::GetSunElevation() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock ? Clock->GetCelestial().SunElevation : 90.0f;
}

bool UDDWInterfaceSubsystem::IsDaytime() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return !Clock || Clock->IsDaytime();
}

FDDWDayPhase UDDWInterfaceSubsystem::GetDayPhase() const
{
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	return Clock ? DDWInterfaceSubsystemPrivate::ToInterface(Clock->GetDayPhase()) : FDDWDayPhase();
}

// ---- Weather and the ground ---------------------------------------------------------------------------

FDDWWeatherSample UDDWInterfaceSubsystem::SampleWeather(FVector Position) const
{
	const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	return Weather ? DDWInterfaceSubsystemPrivate::ToInterface(Weather->SampleWeather(Position)) : FDDWWeatherSample();
}

float UDDWInterfaceSubsystem::GetTemperatureAt(FVector Position) const
{
	const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	return Weather ? Weather->GetTemperatureAt(Position) : 15.0f;
}

float UDDWInterfaceSubsystem::GetExposureAt(FVector Position) const
{
	const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	return Weather ? Weather->GetExposureAt(Position) : 1.0f;
}

bool UDDWInterfaceSubsystem::IsSheltered(FVector Position) const
{
	const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	return Weather && Weather->IsSheltered(Position);
}

FName UDDWInterfaceSubsystem::GetWeatherName() const
{
	const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	const UDreamWeatherPreset* Shown = Weather ? Weather->GetWeatherShown() : nullptr;
	return Shown && Shown != NoWeatherPreset ? Shown->GetFName() : NAME_None;
}

FText UDDWInterfaceSubsystem::GetWeatherDisplayName() const
{
	const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	const UDreamWeatherPreset* Shown = Weather ? Weather->GetWeatherShown() : nullptr;
	if (!Shown || Shown == NoWeatherPreset)
	{
		return FText::GetEmpty();
	}
	return Shown->DisplayName.IsEmpty() ? FText::FromName(Shown->GetFName()) : Shown->DisplayName;
}

void UDDWInterfaceSubsystem::StrikeLightning(FVector Location, float Intensity)
{
	if (UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld()))
	{
		Weather->StrikeLightning(Location, Intensity);
	}
}

bool UDDWInterfaceSubsystem::IsDrawingLeaves() const
{
	const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	return Weather && !Weather->IsWindDebrisSuppressed() && Weather->IsDrawingWindDebris();
}

void UDDWInterfaceSubsystem::SuppressLeaves(FName Source, bool bSuppress)
{
	if (UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld()))
	{
		Weather->SuppressWindDebris(Source, bSuppress);
	}
}

bool UDDWInterfaceSubsystem::ForceWeather(FName Source, FName Weather, float TransitionSeconds)
{
	UDreamWeatherPreset* Preset = nullptr;
	if (Weather.IsNone())
	{
		if (!NoWeatherPreset)
		{
			NoWeatherPreset = NewObject<UDreamWeatherPreset>(this, TEXT("NoWeather"), RF_Transient);
		}
		Preset = Cast<UDreamWeatherPreset>(NoWeatherPreset);
	}
	else
	{
		Preset = DDWInterfaceSubsystemPrivate::FindWeatherPreset(GetWorld(), Weather);
	}
	if (!Preset)
	{
		return false;
	}
	PushForcedWeather(Source, Preset, TransitionSeconds);
	return true;
}

void UDDWInterfaceSubsystem::PushForcedWeather(FName Source, UObject* Preset, float TransitionSeconds)
{
	const int32 Index = ForcedWeatherSources.IndexOfByKey(Source);
	if (Index != INDEX_NONE)
	{
		ForcedWeatherSources.RemoveAt(Index);
		ForcedWeatherPresets.RemoveAt(Index);
	}
	ForcedWeatherSources.Add(Source);
	ForcedWeatherPresets.Add(Preset);
	ApplyForcedWeather(TransitionSeconds);
}

bool UDDWInterfaceSubsystem::HoldWeather(FName Source, float TransitionSeconds)
{
	const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	UDreamWeatherPreset* Shown = Weather ? Weather->GetWeatherShown() : nullptr;
	if (!Shown)
	{
		return false;
	}
	PushForcedWeather(Source, Shown, TransitionSeconds);
	return true;
}

void UDDWInterfaceSubsystem::ClearForcedWeather(FName Source, float TransitionSeconds)
{
	const int32 Index = ForcedWeatherSources.IndexOfByKey(Source);
	if (Index == INDEX_NONE)
	{
		return;
	}
	ForcedWeatherSources.RemoveAt(Index);
	ForcedWeatherPresets.RemoveAt(Index);
	ApplyForcedWeather(TransitionSeconds);
}

void UDDWInterfaceSubsystem::ApplyForcedWeather(float TransitionSeconds)
{
	UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld());
	if (!Weather)
	{
		return;
	}
	UObject* Top = ForcedWeatherPresets.Num() > 0 ? ForcedWeatherPresets.Last().Get() : nullptr;
	if (Top == AppliedForcedPreset.Get() && (Top == nullptr || Weather->GetForcedWeather() == Top))
	{
		return;
	}
	if (UDreamWeatherPreset* Preset = Cast<UDreamWeatherPreset>(Top))
	{
		Weather->ForceWeather(Preset, FMath::Max(TransitionSeconds, 0.0f));
	}
	else
	{
		Weather->ClearForcedWeather(FMath::Max(TransitionSeconds, 0.0f));
	}
	AppliedForcedPreset = Top;
}

FDDWSurfaceSample UDDWInterfaceSubsystem::SampleSurface(FVector Position) const
{
	const UDreamSurfaceSubsystem* Surface = DDWInterfaceSubsystemPrivate::Find<UDreamSurfaceSubsystem>(GetWorld());
	return Surface ? DDWInterfaceSubsystemPrivate::ToInterface(Surface->SampleSurface(Position)) : FDDWSurfaceSample();
}

float UDDWInterfaceSubsystem::GetSnowDepthAt(FVector Position) const
{
	const UDreamSurfaceSubsystem* Surface = DDWInterfaceSubsystemPrivate::Find<UDreamSurfaceSubsystem>(GetWorld());
	return Surface ? Surface->GetSnowDepthAt(Position) : 0.0f;
}

float UDDWInterfaceSubsystem::GetGripAt(FVector Position) const
{
	const UDreamSurfaceSubsystem* Surface = DDWInterfaceSubsystemPrivate::Find<UDreamSurfaceSubsystem>(GetWorld());
	return Surface ? Surface->GetGripAt(Position) : 1.0f;
}

FDDWWater UDDWInterfaceSubsystem::SampleWater(FVector Position) const
{
	FDDWWater Out;
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld());
	FDreamWorldWaterAt At;
	if (Clock && Clock->QueryWater(Position, At))
	{
		Out.bWater = true;
		Out.SurfaceHeight = At.SurfaceHeight;
		Out.Depth = At.Depth;
		Out.BottomHeight = At.BottomHeight;
		Out.Turbidity = At.Turbidity;
		Out.LevelOffset = At.LevelOffset;
	}
	return Out;
}

// ---- Wind -----------------------------------------------------------------------------------------

FDDWWindSample UDDWInterfaceSubsystem::SampleWind(FVector Position) const
{
	const UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld());
	return Wind ? DDWInterfaceSubsystemPrivate::ToInterface(Wind->SampleWind(Position, EDreamWindQuality::Cheap)) : FDDWWindSample();
}

FDDWWindSample UDDWInterfaceSubsystem::SampleWindVisual(FName Key, FVector Position) const
{
	const UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld());
	return Wind ? DDWInterfaceSubsystemPrivate::ToInterface(Wind->SampleWindVisual(Key, Position, EDreamWindQuality::Cheap)) : FDDWWindSample();
}

FDDWWindSample UDDWInterfaceSubsystem::GetGlobalWind() const
{
	FDDWWindSample Out;
	if (const UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld()))
	{
		Out.Direction = Wind->GetGlobalWindDirection();
		Out.Speed = Wind->IsWindEnabled() || Wind->GetTickCount() == 0 ? Wind->GetGlobalWind().Speed : 0.0f;
		Out.Velocity = Out.Direction * double(Out.Speed);
	}
	return Out;
}

FDDWWindSnapshot UDDWInterfaceSubsystem::CaptureWindSnapshot() const
{
	FDDWWindSnapshot Snapshot;
	if (const UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld()))
	{
		TSharedPtr<FDDWWindSnapshotData, ESPMode::ThreadSafe> Data = MakeShared<FDDWWindSnapshotData, ESPMode::ThreadSafe>();
		Data->Wind = Wind->CaptureSampleSnapshot();
		Snapshot.Data = Data;
	}
	return Snapshot;
}

void UDDWInterfaceSubsystem::SetWindScale(FName Source, float Scale)
{
	if (UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld()))
	{
		Wind->SetWindScale(Source, Scale);
	}
}

void UDDWInterfaceSubsystem::LockWind(FName Source, FVector Direction, float Speed)
{
	if (UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld()))
	{
		Wind->LockWind(Source, Direction, Speed);
	}
}

void UDDWInterfaceSubsystem::ClearWindModifier(FName Source)
{
	if (UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld()))
	{
		Wind->ClearWindModifier(Source);
	}
}

bool UDDWInterfaceSubsystem::IsWindModified() const
{
	const UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld());
	return Wind && Wind->IsWindModified();
}

FDDWWindSample FDDWWindSnapshot::Sample(const FVector& WorldPosition) const
{
	return Data.IsValid() ? DDWInterfaceSubsystemPrivate::ToInterface(Data->Wind.Sample(WorldPosition, EDreamWindQuality::Cheap)) : FDDWWindSample();
}

void FDDWWindSnapshot::SampleMany(TConstArrayView<FVector> Positions, TArrayView<FDDWWindSample> OutSamples) const
{
	const int32 Count = FMath::Min(Positions.Num(), OutSamples.Num());
	for (int32 i = 0; i < Count; ++i)
	{
		OutSamples[i] = Sample(Positions[i]);
	}
}

uint64 FDDWWindSnapshot::GetFrameNumber() const
{
	return Data.IsValid() ? Data->Wind.GetFrameNumber() : 0;
}

// ---- This frame -----------------------------------------------------------------------------------

const FDDWWorldState& UDDWInterfaceSubsystem::GetWorldState() const
{
	const UWorld* World = GetWorld();
	const UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(World);
	const double Seconds = Clock ? Clock->GetWorldSeconds() : 0.0;
	if (CachedStateFrame == GFrameCounter && CachedStateSeconds == Seconds)
	{
		return CachedState;
	}
	CachedStateFrame = GFrameCounter;
	CachedStateSeconds = Seconds;

	FDDWWorldState& S = CachedState;
	S = FDDWWorldState();
	S.FrameNumber = int64(GFrameCounter);
	if (!Clock)
	{
		return S;
	}
	S.bValid = true;
	S.TimeOfDay = Clock->GetTimeOfDay();
	S.DateTime = Clock->GetDateTime();
	S.Season = GetSeason();
	S.SunDirection = Clock->GetCelestial().SunDirection;
	S.SunElevation = Clock->GetCelestial().SunElevation;
	S.DayPhase = DDWInterfaceSubsystemPrivate::ToInterface(Clock->GetDayPhase());
	S.ViewInterior = Clock->GetViewOcclusion().Interior;

	if (const UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(World))
	{
		const FDreamWeatherSample& View = Weather->GetViewSample();
		S.CloudCoverage = View.CloudCoverage;
		S.Precipitation = View.Precipitation;
		S.Rain = View.Rain;
		S.Snow = View.Snow;
		S.Hail = View.Hail;
		S.Sleet = View.Sleet;
		S.Fog = View.Fog;
		S.Dust = View.Dust;
		S.Temperature = View.Temperature;
	}
	const FDDWWindSample Global = GetGlobalWind();
	S.WindVelocity = Global.Velocity;
	if (const UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(World))
	{
		S.WindGustStrength = Wind->GetGlobalWind().GustStrength;
	}
	if (const UDreamSurfaceSubsystem* Surface = DDWInterfaceSubsystemPrivate::Find<UDreamSurfaceSubsystem>(World))
	{
		const FDreamSurfaceState& Ground = Surface->GetViewState();
		S.ViewWetness = Ground.Wetness;
		S.ViewWater = Ground.Water;
		S.ViewSnow = Ground.Snow;
		if (Clock->HasFocusLocation())
		{
			S.ViewSnowDepth = Surface->GetSnowDepthAt(Clock->GetFocusLocation());
		}
	}
	return S;
}

// ---- Events ---------------------------------------------------------------------------------------

void UDDWInterfaceSubsystem::RegisterTimeEvent(FName Name, float Hour)
{
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		Clock->RegisterTimeEvent(Name, Hour);
	}
}

void UDDWInterfaceSubsystem::UnregisterTimeEvent(FName Name)
{
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		Clock->UnregisterTimeEvent(Name);
	}
}

void UDDWInterfaceSubsystem::QueueThunder(const FDDWLightning& Strike)
{
	using namespace DDWInterfaceSubsystemPrivate;
	const float SilentDistance = ThunderSilentDistance();
	if (Strike.Distance > SilentDistance || Strike.Intensity <= 0.0f)
	{
		return;
	}
	// As the plugin's sound has it: loud close by, a far rumble at the edge of hearing.
	FDDWThunder Thunder;
	Thunder.Location = Strike.Location;
	Thunder.Distance = Strike.Distance;
	Thunder.Loudness = FMath::Clamp(Strike.Intensity, 0.0f, 1.0f) * (1.0f - 0.85f * FMath::SmoothStep(0.0f, 1.0f, Strike.Distance / SilentDistance));
	if (Strike.ThunderDelay <= 0.0f)
	{
		OnThunder.Broadcast(Thunder);
		return;
	}
	FPendingThunder& Pending = PendingThunder.AddDefaulted_GetRef();
	Pending.Thunder = Thunder;
	Pending.FireAt = TickSeconds + double(Strike.ThunderDelay);
}

void UDDWInterfaceSubsystem::HandleWorldTick(float RealDeltaSeconds)
{
	TickSeconds += FMath::Max(double(RealDeltaSeconds), 0.0);
	if (UDreamWorldSubsystem* Clock = DDWInterfaceSubsystemPrivate::Find<UDreamWorldSubsystem>(GetWorld()))
	{
		// DDW_Season: the season this interface reports, and the ground at the view.
		FLinearColor Value(GetSeason(), 0.0f, 0.0f, 0.0f);
		if (const UDreamSurfaceSubsystem* Surface = DDWInterfaceSubsystemPrivate::Find<UDreamSurfaceSubsystem>(GetWorld()))
		{
			const FDreamSurfaceState& Ground = Surface->GetViewState();
			Value.G = Ground.Wetness;
			Value.B = Ground.Water;
			Value.A = Ground.Snow;
		}
		Clock->SetVectorParameter(DDW::Interface::SeasonParameter, Value);
	}
	if (PendingThunder.Num() == 0)
	{
		return;
	}
	TArray<FDDWThunder> Due;
	for (int32 Index = 0; Index < PendingThunder.Num();)
	{
		if (PendingThunder[Index].FireAt <= TickSeconds)
		{
			Due.Add(PendingThunder[Index].Thunder);
			PendingThunder.RemoveAt(Index);
		}
		else
		{
			++Index;
		}
	}
	for (const FDDWThunder& Thunder : Due)
	{
		OnThunder.Broadcast(Thunder);
	}
}

// ---- Registration ---------------------------------------------------------------------------------

FDDWHandle UDDWInterfaceSubsystem::NewHandle()
{
	FDDWHandle Handle;
	Handle.Id = NextHandle++;
	return Handle;
}

FDDWHandle UDDWInterfaceSubsystem::RegisterShelters(const TArray<FDDWShelterBox>& InShelters)
{
	const FDDWHandle Handle = NewHandle();
	if (Shelters && InShelters.Num() > 0)
	{
		const bool bWasEmpty = Shelters->IsEmpty();
		Shelters->Add(Handle.Id, InShelters);
		if (bWasEmpty)
		{
			if (UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld()))
			{
				Weather->RegisterShelter(Shelters);
			}
		}
	}
	ShelterSets.Add(Handle.Id);
	return Handle;
}

FDDWHandle UDDWInterfaceSubsystem::RegisterRooms(const TArray<FDDWRoom>& Rooms, const TArray<FDDWOpening>& Openings)
{
	const FDDWHandle Handle = NewHandle();
	UWorld* World = GetWorld();
	if (!World || (Rooms.Num() == 0 && Openings.Num() == 0))
	{
		RoomSets.Add(Handle.Id);
		return Handle;
	}
	// A hidden actor holds the rooms and openings as the plugin's own components: everything that knows rooms knows them.
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
#if WITH_EDITOR
	Params.bHideFromSceneOutliner = true;
#endif
	AActor* Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	FRoomSet& Set = RoomSets.Add(Handle.Id);
	if (!Holder)
	{
		return Handle;
	}
	Set.Holder = Holder;
	for (const FDDWRoom& Room : Rooms)
	{
		UDreamInteriorComponent* Component = NewObject<UDreamInteriorComponent>(Holder, NAME_None, RF_Transient);
		Component->Extent = Room.Extent.GetAbs().ComponentMax(FVector(1.0));
		Component->FadeDistance = FMath::Max(Room.FadeDistance, 0.0f);
		Component->bShelterWeather = Room.bWeather;
		Component->bShelterWind = Room.bWind;
		Component->SetRelativeTransform(FTransform(Room.Transform.GetRotation(), Room.Transform.GetLocation()));
		Component->RegisterComponent();
	}
	for (const FDDWOpening& Opening : Openings)
	{
		UDreamPortalComponent* Component = NewObject<UDreamPortalComponent>(Holder, NAME_None, RF_Transient);
		Component->Width = FMath::Max(Opening.Width, 1.0f);
		Component->Height = FMath::Max(Opening.Height, 1.0f);
		Component->Depth = FMath::Max(Opening.Depth, 1.0f);
		Component->Openness = FMath::Clamp(Opening.Openness, 0.0f, 1.0f);
		Component->bVentilate = Opening.bVentilate;
		Component->SetRelativeTransform(FTransform(Opening.Transform.GetRotation(), Opening.Transform.GetLocation()));
		Component->RegisterComponent();
		Set.Openings.Add(Component);
	}
	return Handle;
}

void UDDWInterfaceSubsystem::SetOpeningOpenness(FDDWHandle Rooms, int32 OpeningIndex, float Openness)
{
	const FRoomSet* Set = RoomSets.Find(Rooms.Id);
	if (!Set || !Set->Openings.IsValidIndex(OpeningIndex))
	{
		return;
	}
	if (UDreamPortalComponent* Portal = Cast<UDreamPortalComponent>(Set->Openings[OpeningIndex].Get()))
	{
		Portal->SetOpenness(Openness);
	}
}

FDDWHandle UDDWInterfaceSubsystem::RegisterMoverProvider(FDDWMoverProvider Provider)
{
	const FDDWHandle Handle = NewHandle();
	UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld());
	if (!Wind || !Provider.IsBound())
	{
		return Handle;
	}
	const FDelegateHandle WindHandle = Wind->AddMoverProvider(FDreamWindMoverProvider::CreateLambda(
		[Provider](const FVector& Center, float Radius, int32 Max, TArray<FDreamWindMoverBody>& Out)
		{
			TArray<FDDWMover> Movers;
			Provider.ExecuteIfBound(Center, Radius, Max, Movers);
			Out.Reserve(Out.Num() + Movers.Num());
			for (const FDDWMover& Mover : Movers)
			{
				FDreamWindMoverBody& Body = Out.AddDefaulted_GetRef();
				Body.Location = Mover.Location;
				Body.Rotation = Mover.Rotation.Quaternion();
				Body.Velocity = Mover.Velocity;
				Body.Radius = FMath::Max(Mover.Radius, 1.0f);
				Body.HalfHeight = FMath::Max(Mover.HalfHeight, 0.0f);
				Body.Push = FMath::Max(Mover.Push, 0.0f);
			}
		}));
	MoverProviders.Add(Handle.Id, WindHandle);
	return Handle;
}

void UDDWInterfaceSubsystem::Unregister(FDDWHandle Handle)
{
	if (!Handle.IsValid())
	{
		return;
	}
	if (ShelterSets.Remove(Handle.Id) > 0 && Shelters)
	{
		Shelters->Remove(Handle.Id);
		if (Shelters->IsEmpty())
		{
			if (UDreamWeatherSubsystem* Weather = DDWInterfaceSubsystemPrivate::Find<UDreamWeatherSubsystem>(GetWorld()))
			{
				Weather->UnregisterShelter(Shelters);
			}
		}
	}
	FRoomSet Set;
	if (RoomSets.RemoveAndCopyValue(Handle.Id, Set))
	{
		if (AActor* Holder = Set.Holder.Get())
		{
			Holder->Destroy();
		}
	}
	FDelegateHandle WindHandle;
	if (MoverProviders.RemoveAndCopyValue(Handle.Id, WindHandle))
	{
		if (UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld()))
		{
			Wind->RemoveMoverProvider(WindHandle);
		}
	}
}

void UDDWInterfaceSubsystem::PushDisturbances(TConstArrayView<FDDWDisturbance> Disturbances)
{
	using namespace DDWInterfaceSubsystemPrivate;
	UDreamSurfaceSubsystem* Surface = Find<UDreamSurfaceSubsystem>(GetWorld());
	const UDreamWorldSubsystem* Clock = Find<UDreamWorldSubsystem>(GetWorld());
	if (!Surface || !Clock || Disturbances.Num() == 0)
	{
		return;
	}
	const FVector View = Clock->GetFocusLocation();
	// The existing ground budget and reach stay unchanged. The plant field filters the same
	// sorted batch by its own layer and bounds, even if the weather has stopped drawing prints.
	TArray<TPair<double, int32>> Near;
	for (int32 Index = 0; Index < Disturbances.Num(); ++Index)
	{
		const double Distance2 = FVector::DistSquared2D(Disturbances[Index].Location, View);
		if (Distance2 <= FMath::Square(DisturbanceReach))
		{
			Near.Emplace(Distance2, Index);
		}
	}
	Near.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
	const int32 Room = FMath::Max(MaxDisturbances - Surface->GetPendingStamps().Num() / 2, 0);
	const int32 Limit = Surface->WantsPlantMotion() ? Near.Num() : FMath::Min(Near.Num(), Room);
	for (int32 i = 0; i < Limit; ++i)
	{
		if (i >= Room && Surface->GetPendingPlantCount() >= MaxDisturbances)
		{
			break;
		}
		const FDDWDisturbance& D = Disturbances[Near[i].Value];
		Surface->ReportStep(D.Location, D.Velocity, D.Radius, D.Strength, D.bSnowAndDust, D.bPuddles, D.Kind == EDDWDisturbanceKind::Wheel);
	}
}

void UDDWInterfaceSubsystem::MarkObstaclesDirty(FBox Bounds)
{
	if (UDreamWindSubsystem* Wind = DDWInterfaceSubsystemPrivate::Find<UDreamWindSubsystem>(GetWorld()))
	{
		Wind->MarkObstaclesDirty(Bounds);
	}
}

void UDDWInterfaceSubsystem::SetSkyGlow(float Glow)
{
	UDreamSkySubsystem* Sky = DDWInterfaceSubsystemPrivate::Find<UDreamSkySubsystem>(GetWorld());
	if (!Sky)
	{
		return;
	}
	UDreamSkyModifier* Modifier = Cast<UDreamSkyModifier>(SkyGlowModifier);
	if (!Modifier)
	{
		Modifier = NewObject<UDreamSkyModifier>(this, NAME_None, RF_Transient);
		Modifier->Settings.bOverride_LightPollution = true;
		SkyGlowModifier = Modifier;
	}
	Modifier->Settings.LightPollution = DDWInterfaceSubsystemPrivate::SkyGlowScale * FMath::Clamp(Glow, 0.0f, 1.0f);
	Sky->SetModifierAlpha(Modifier, 1.0f, 0.0f);
}

void UDDWInterfaceSubsystem::ClearSkyGlow()
{
	UDreamSkyModifier* Modifier = Cast<UDreamSkyModifier>(SkyGlowModifier);
	if (!Modifier)
	{
		return;
	}
	if (UDreamSkySubsystem* Sky = DDWInterfaceSubsystemPrivate::Find<UDreamSkySubsystem>(GetWorld()))
	{
		Sky->RemoveModifier(Modifier, 0.0f);
	}
	SkyGlowModifier = nullptr;
}
