// Copyright DreamMoon. All Rights Reserved.

#include "DreamWorldSubsystem.h"
#include "DreamWorldInterior.h"
#include "DreamWorldQuality.h"
#include "DreamWorldSeason.h"
#include "DreamDynamicWorldModule.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldSettings.h"
#include "DreamWorldViewExtension.h"

#include "Engine/Engine.h"
#include "Engine/EngineCustomTimeStep.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/App.h"
#include "SceneViewExtension.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamWorldSubsystem)

DECLARE_STATS_GROUP(TEXT("DreamWorld"), STATGROUP_DreamWorld, STATCAT_Advanced);
DECLARE_CYCLE_STAT(TEXT("DreamWorld Tick"), STAT_DreamWorldTick, STATGROUP_DreamWorld);
DECLARE_CYCLE_STAT(TEXT("DreamWorld View Probe"), STAT_DreamWorldViewProbe, STATGROUP_DreamWorld);

static TAutoConsoleVariable<int32> CVarDreamWorldCinematicMode(
	TEXT("DreamWorld.CinematicMode"),
	-1,
	TEXT("Cinematic updates (every frame a full update, no easing): -1 while a Movie Render Queue render drives the frames (default), 0 never, 1 always."),
	ECVF_Default);

UDreamWorldSubsystem* UDreamWorldSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
}

bool UDreamWorldSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Editor);
}

void UDreamWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ApplyClockConfig(UDreamWorldSettings::Get()->DefaultClock, true);
	if (FApp::CanEverRender())
	{
		ViewExtension = FSceneViewExtensions::NewExtension<FDreamWorldViewExtension>(GetWorld(), this);
	}
}

void UDreamWorldSubsystem::Deinitialize()
{
	if (ViewExtension.IsValid())
	{
		ViewExtension->Detach();
		ViewExtension.Reset();
	}
	OnWorldPreTick.Clear();
	OnWorldTick.Clear();
	OnCaptureSnapshot.Clear();
	OnApplySnapshot.Clear();
	ParameterCollectionInstance = nullptr;
	ParameterCollection = nullptr;
	Super::Deinitialize();
}

bool UDreamWorldSubsystem::IsTickable() const
{
	return Super::IsTickable() && !IsTemplate() && GetWorld() != nullptr;
}

bool UDreamWorldSubsystem::IsTickableInEditor() const
{
	return UDreamWorldSettings::Get()->bTickInEditor;
}

TStatId UDreamWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDreamWorldSubsystem, STATGROUP_Tickables);
}

// -------------------------------------------------------------------------------------------------
// Tick
// -------------------------------------------------------------------------------------------------

void UDreamWorldSubsystem::Tick(float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_DreamWorldTick);
	const double TickStart = FPlatformTime::Seconds();
	// (The quality levels: their console variables set again when a level changed, before anything reads them.)
	UDreamWorldQuality::Apply();

	const double PrevSeconds = WorldSeconds;
	bool bJumped = bJumpPending;
	bJumpPending = false;
	// Cinematic updates: everything that eases snaps instead, every frame.
	const bool bCinematic = IsCinematicMode();
	if (bCinematic)
	{
		++TimeJumpSerial;
	}

	if (bTransitionActive)
	{
		TransitionElapsed += DeltaTime;
		const float Alpha = TransitionDuration > 0.0f ? FMath::Clamp(TransitionElapsed / TransitionDuration, 0.0f, 1.0f) : 1.0f;
		// Smooth start and stop; the hours in between run, so their events fire.
		WorldSeconds = FMath::Lerp(TransitionFrom, TransitionTo, double(FMath::SmoothStep(0.0f, 1.0f, Alpha)));
		if (Alpha >= 1.0f)
		{
			bTransitionActive = false;
		}
	}
	else if (IsClockRunning())
	{
		WorldSeconds += double(DeltaTime) * double(GetTimeScale());
	}

	UpdateCelestial();
	FireClockEvents(PrevSeconds, bJumped);
	WriteClockParameters();
	// (A player followed has moved since; the camera has been reported again.)
	if (ViewFocuses.Num() > 0)
	{
		ResolveViewFocus();
		NoteFarViewFocus();
	}
	UpdateViewProbe(DeltaTime, bCinematic);

	OnWorldPreTick.Broadcast(*this, DeltaTime);
	OnWorldTick.Broadcast(*this, DeltaTime);

	Scheduler.Tick(FPlatformTime::Seconds(), UDreamWorldSettings::Get()->SchedulerBudgetMs);

	LastTickMs = (FPlatformTime::Seconds() - TickStart) * 1000.0;
	AverageTickMs = AverageTickMs <= 0.0 ? LastTickMs : FMath::Lerp(AverageTickMs, LastTickMs, 0.01);
}

bool UDreamWorldSubsystem::IsClockRunning() const
{
	if (IsPaused() || ExternalDrivers.Num() > 0)
	{
		return false;
	}
	const UWorld* World = GetWorld();
	return World && World->IsGameWorld() ? Clock.bAnimate : Clock.bAnimateInEditor;
}

void UDreamWorldSubsystem::UpdateCelestial()
{
	Celestial = DreamWorld::Celestial::Evaluate(Clock.Celestial, WorldSeconds);
	// (The sun first: a moon placed from the sun, and its phase, go by the sun as it is shown.)
	DreamWorld::Celestial::PinSun(Celestial, SunPin, Clock.Celestial.NorthYaw);
	DreamWorld::Celestial::PinMoon(Celestial, MoonPin, Clock.Celestial.NorthYaw);
	// (Last: the sun's ways part from where it is shown, the moon going by that.)
	DreamWorld::Celestial::SplitSun(Celestial, SunSplit, Clock.Celestial.NorthYaw);
}

void UDreamWorldSubsystem::SetSunSplit(const FDreamSunSplit& Split)
{
	if (Split == SunSplit)
	{
		return;
	}
	SunSplit = Split;
	UpdateCelestial();
	WriteClockParameters();
}

void UDreamWorldSubsystem::SetSunPin(const FDreamSunPin& Pin)
{
	if (Pin == SunPin)
	{
		return;
	}
	SunPin = Pin;
	UpdateCelestial();
	WriteClockParameters();
}

void UDreamWorldSubsystem::SetMoonPin(const FDreamMoonPin& Pin)
{
	if (Pin == MoonPin)
	{
		return;
	}
	MoonPin = Pin;
	UpdateCelestial();
	WriteClockParameters();
}

void UDreamWorldSubsystem::FireClockEvents(double PrevSeconds, bool bJumped)
{
	if (!bEventsPrimed || bJumped)
	{
		// Nothing ran between the two times; report the jump once and start counting from here.
		if (bEventsPrimed)
		{
			OnTimeJumped.Broadcast();
		}
		bEventsPrimed = true;
		LastEventSeconds = WorldSeconds;
		LastSunElevation = Celestial.SunElevation;
		return;
	}

	using namespace DreamWorld::Celestial;
	const int64 PrevHour = int64(FMath::FloorToDouble(LastEventSeconds / 3600.0));
	const int64 NowHour = int64(FMath::FloorToDouble(WorldSeconds / 3600.0));
	if (NowHour != PrevHour)
	{
		OnHourChanged.Broadcast(int32(FMath::FloorToDouble(HoursOfDay(WorldSeconds))));
	}
	if (DayIndex(WorldSeconds) != DayIndex(LastEventSeconds))
	{
		OnDateChanged.Broadcast(ToDateTime(WorldSeconds));
	}
	if (int64(FMath::FloorToDouble(WorldSeconds / 60.0)) != int64(FMath::FloorToDouble(LastEventSeconds / 60.0)))
	{
		const double Hours = HoursOfDay(WorldSeconds);
		OnMinuteChanged.Broadcast(int32(Hours), int32((Hours - FMath::FloorToDouble(Hours)) * 60.0));
	}
	// (Each registered time the clock passed since the last frame: a day's crossing of it counted from midnight.)
	for (const TPair<FName, float>& Event : TimeEvents)
	{
		const double At = double(Event.Value) * 3600.0;
		if (FMath::FloorToDouble((WorldSeconds - At) / 86400.0) > FMath::FloorToDouble((LastEventSeconds - At) / 86400.0))
		{
			OnTimeEvent.Broadcast(Event.Key, Event.Value);
		}
	}
	if (LastSunElevation <= 0.0f && Celestial.SunElevation > 0.0f)
	{
		OnSunrise.Broadcast();
	}
	else if (LastSunElevation > 0.0f && Celestial.SunElevation <= 0.0f)
	{
		OnSunset.Broadcast();
	}
	LastEventSeconds = WorldSeconds;
	LastSunElevation = Celestial.SunElevation;
}

void UDreamWorldSubsystem::WriteClockParameters()
{
	using namespace DreamWorld::Celestial;
	const FDateTime Date = ToDateTime(WorldSeconds);
	const float DayOfYear = float(Date.GetDayOfYear() - 1) / 365.0f;
	const float SeedFraction = float(uint32(Clock.Seed) % 65536u) / 65536.0f;
	SetVectorParameter(DreamWorld::Names::MPC_Time, FLinearColor(float(HoursOfDay(WorldSeconds) / 24.0), DayOfYear, Celestial.StarRotation / 360.0f, SeedFraction));
	SetVectorParameter(DreamWorld::Names::MPC_SunDir, FLinearColor(float(Celestial.SunDirection.X), float(Celestial.SunDirection.Y), float(Celestial.SunDirection.Z), Celestial.SunElevation / 90.0f));
	SetVectorParameter(DreamWorld::Names::MPC_SunDiskDir, FLinearColor(float(Celestial.SunDiskDirection.X), float(Celestial.SunDiskDirection.Y), float(Celestial.SunDiskDirection.Z), Celestial.SunDiskElevation / 90.0f));
	SetVectorParameter(DreamWorld::Names::MPC_AirSunDir, FLinearColor(float(Celestial.AirSunDirection.X), float(Celestial.AirSunDirection.Y), float(Celestial.AirSunDirection.Z), Celestial.AirSunElevation / 90.0f));
	SetVectorParameter(DreamWorld::Names::MPC_MoonDir, FLinearColor(float(Celestial.MoonDirection.X), float(Celestial.MoonDirection.Y), float(Celestial.MoonDirection.Z), Celestial.MoonPhase));
}

// -------------------------------------------------------------------------------------------------
// Clock
// -------------------------------------------------------------------------------------------------

void UDreamWorldSubsystem::ApplyClockConfig(const FDreamWorldClockConfig& Config, bool bResetTime)
{
	Clock = Config;
	Clock.DayLengthMinutes = FMath::Max(Clock.DayLengthMinutes, 0.1f);
	// (A picked city's place, time and daylight saving written into the settings everything reads.)
	UDreamWorldCalendar::ApplyCity(Clock.Celestial);
	if (bResetTime)
	{
		bTransitionActive = false;
		WorldSeconds = DreamWorld::Celestial::FromDateTime(Clock.StartTime);
	}
	NoteJump();
	UpdateCelestial();
}

void UDreamWorldSubsystem::RegisterTimeEvent(FName Name, float Hour)
{
	TimeEvents.Add(Name, FMath::Fmod(FMath::Max(Hour, 0.0f), 24.0f));
}

void UDreamWorldSubsystem::UnregisterTimeEvent(FName Name)
{
	TimeEvents.Remove(Name);
}

FDreamCalendarDate UDreamWorldSubsystem::GetCalendarDate() const
{
	return Clock.Calendar ? Clock.Calendar->ToDate(WorldSeconds) : UDreamWorldCalendar::GregorianDate(WorldSeconds);
}

FDateTime UDreamWorldSubsystem::GetDateTime() const
{
	return DreamWorld::Celestial::ToDateTime(WorldSeconds);
}

float UDreamWorldSubsystem::GetTimeOfDay() const
{
	return float(DreamWorld::Celestial::HoursOfDay(WorldSeconds));
}

void UDreamWorldSubsystem::SetTimeOfDay(float Hours)
{
	const double Midnight = double(DreamWorld::Celestial::DayIndex(WorldSeconds)) * 86400.0;
	SetWorldSeconds(Midnight + double(FMath::Clamp(Hours, 0.0f, 23.9999f)) * 3600.0);
}

void UDreamWorldSubsystem::SetDateTime(FDateTime DateTime)
{
	SetWorldSeconds(DreamWorld::Celestial::FromDateTime(DateTime));
}

void UDreamWorldSubsystem::SetWorldSeconds(double Seconds)
{
	bTransitionActive = false;
	WorldSeconds = FMath::Max(Seconds, 0.0);
	NoteJump();
	UpdateCelestial();
}

void UDreamWorldSubsystem::TransitionToTimeOfDay(float Hours, float Duration, bool bForward)
{
	const double Now = WorldSeconds;
	const double Midnight = double(DreamWorld::Celestial::DayIndex(Now)) * 86400.0;
	double Target = Midnight + double(FMath::Clamp(Hours, 0.0f, 23.9999f)) * 3600.0;
	if (bForward)
	{
		if (Target < Now)
		{
			Target += 86400.0;
		}
	}
	else if (FMath::Abs(Target - Now) > 43200.0)
	{
		Target += Target > Now ? -86400.0 : 86400.0;
	}
	if (Duration <= 0.0f)
	{
		SetWorldSeconds(Target);
		return;
	}
	bTransitionActive = true;
	TransitionFrom = Now;
	TransitionTo = FMath::Max(Target, 0.0);
	TransitionDuration = Duration;
	TransitionElapsed = 0.0f;
}

void UDreamWorldSubsystem::SetDayLengthMinutes(float Minutes)
{
	Clock.DayLengthMinutes = FMath::Max(Minutes, 0.1f);
}

float UDreamWorldSubsystem::GetTimeScale() const
{
	return 1440.0f / FMath::Max(Clock.DayLengthMinutes, 0.1f);
}

void UDreamWorldSubsystem::NoteJump()
{
	bJumpPending = true;
	++TimeJumpSerial;
}

void UDreamWorldSubsystem::SetCelestialSettings(const FDreamCelestialSettings& Settings)
{
	Clock.Celestial = Settings;
	NoteJump();
	UpdateCelestial();
}

FDreamDayPhase UDreamWorldSubsystem::GetDayPhase() const
{
	return DreamWorld::Celestial::DayPhase(Celestial.SunElevation);
}

// -------------------------------------------------------------------------------------------------
// Snapshots
// -------------------------------------------------------------------------------------------------

FDreamWorldSnapshot UDreamWorldSubsystem::CaptureSnapshot() const
{
	FDreamWorldSnapshot Snapshot;
	// A running transition is saved as where it is headed.
	Snapshot.WorldSeconds = bTransitionActive ? TransitionTo : WorldSeconds;
	Snapshot.TimeScale = GetTimeScale();
	Snapshot.bPaused = bPaused;
	Snapshot.Seed = Clock.Seed;
	Snapshot.Celestial = Clock.Celestial;
	OnCaptureSnapshot.Broadcast(Snapshot);
	return Snapshot;
}

void UDreamWorldSubsystem::ApplySnapshot(const FDreamWorldSnapshot& Snapshot)
{
	Clock.Seed = Snapshot.Seed;
	Clock.Celestial = Snapshot.Celestial;
	Clock.DayLengthMinutes = 1440.0f / FMath::Max(Snapshot.TimeScale, 0.001f);
	bPaused = Snapshot.bPaused;
	SetWorldSeconds(Snapshot.WorldSeconds);
	OnApplySnapshot.Broadcast(Snapshot);
}

// -------------------------------------------------------------------------------------------------
// Shared material parameters
// -------------------------------------------------------------------------------------------------

void UDreamWorldSubsystem::ResolveParameterCollection()
{
	if (ParameterCollection)
	{
		return;
	}
	// Retry now and then: the Setup step may create the collection while the editor runs.
	const double Now = FPlatformTime::Seconds();
	if (Now - LastCollectionResolve < 5.0)
	{
		return;
	}
	const bool bFirst = LastCollectionResolve < 0.0;
	LastCollectionResolve = Now;
	const FSoftObjectPath& Path = UDreamWorldSettings::Get()->ParameterCollection;
	ParameterCollection = Path.IsValid() ? Cast<UMaterialParameterCollection>(Path.TryLoad()) : nullptr;
	if (!ParameterCollection && bFirst)
	{
		UE_LOG(LogDreamWorld, Warning, TEXT("Parameter collection '%s' not found; materials get no time or sky values until the DreamDynamicWorldSetup step has run."), *Path.ToString());
	}
}

float UDreamWorldSubsystem::GetSeason() const
{
	return bSeasonOverride ? SeasonOverride : DreamWorld::Season::At(GetDateTime(), GetCelestialSettings().Latitude);
}

void UDreamWorldSubsystem::SetSeasonOverride(float Season)
{
	const float Wrapped = FMath::IsFinite(Season) ? FMath::Fmod(FMath::Fmod(Season, 4.0f) + 4.0f, 4.0f) : 0.0f;
	SeasonOverride = Wrapped >= 4.0f ? 0.0f : FMath::Min(Wrapped, 3.9999998f);
	bSeasonOverride = true;
}

void UDreamWorldSubsystem::SetVectorParameter(FName Name, const FLinearColor& Value)
{
	if (const FLinearColor* Old = WrittenParameters.Find(Name); Old && *Old == Value && ParameterCollectionInstance)
	{
		return;
	}
	ResolveParameterCollection();
	UWorld* World = GetWorld();
	if (!ParameterCollection || !World)
	{
		return;
	}
	if (!ParameterCollectionInstance || ParameterCollectionInstance->GetCollection() != ParameterCollection)
	{
		ParameterCollectionInstance = World->GetParameterCollectionInstance(ParameterCollection);
		WrittenParameters.Reset();
	}
	if (ParameterCollectionInstance && ParameterCollectionInstance->SetVectorParameterValue(Name, Value))
	{
		WrittenParameters.Add(Name, Value);
	}
}

// -------------------------------------------------------------------------------------------------
// View
// -------------------------------------------------------------------------------------------------

void UDreamWorldSubsystem::ReportView(const FVector& Location, const FRotator& Rotation, bool bIsGameView)
{
	// A game view beats editor views of the same world.
	if (bHasGameViewLocation && !bIsGameView)
	{
		return;
	}
	ViewLocation = Location;
	ViewRotation = Rotation;
	bHasViewLocation = true;
	bHasViewRotation = true;
	bHasGameViewLocation |= bIsGameView;
}

void UDreamWorldSubsystem::ReportViewLocation(const FVector& Location, bool bIsGameView)
{
	if (bHasGameViewLocation && !bIsGameView)
	{
		return;
	}
	ViewLocation = Location;
	bHasViewLocation = true;
	bHasGameViewLocation |= bIsGameView;
}

// View focus
// -------------------------------------------------------------------------------------------------

int32 UDreamWorldSubsystem::PushViewFocus(FVector Location, int32 Priority, FName Reason)
{
	FViewFocus& Focus = ViewFocuses.AddDefaulted_GetRef();
	Focus.Id = NextViewFocusId++;
	Focus.Priority = Priority;
	Focus.Reason = Reason;
	Focus.Location = Location;
	ResolveViewFocus();
	return Focus.Id;
}

int32 UDreamWorldSubsystem::PushViewFocusPlayer(int32 PlayerIndex, int32 Priority, FName Reason)
{
	if (PlayerIndex < 0)
	{
		return 0;
	}
	FViewFocus& Focus = ViewFocuses.AddDefaulted_GetRef();
	Focus.Id = NextViewFocusId++;
	Focus.Priority = Priority;
	Focus.Reason = Reason;
	Focus.PlayerIndex = PlayerIndex;
	ResolveViewFocus();
	return Focus.Id;
}

bool UDreamWorldSubsystem::UpdateViewFocus(int32 Id, FVector Location)
{
	FViewFocus* Focus = ViewFocuses.FindByPredicate([Id](const FViewFocus& F) { return F.Id == Id; });
	if (!Focus || Focus->PlayerIndex != INDEX_NONE)
	{
		return false;
	}
	Focus->Location = Location;
	ResolveViewFocus();
	return true;
}

bool UDreamWorldSubsystem::PopViewFocus(int32 Id)
{
	if (ViewFocuses.RemoveAll([Id](const FViewFocus& F) { return F.Id == Id; }) == 0)
	{
		return false;
	}
	FarFocusesLogged.Remove(Id);
	ResolveViewFocus();
	return true;
}

FName UDreamWorldSubsystem::GetViewFocusReason() const
{
	const FViewFocus* Focus = ViewFocuses.FindByPredicate([this](const FViewFocus& F) { return F.Id == FocusId; });
	return Focus && FocusId != 0 ? Focus->Reason : NAME_None;
}

void UDreamWorldSubsystem::ResolveViewFocus()
{
	FocusLocation.Reset();
	FocusId = 0;
	int32 Best = MIN_int32;
	const UWorld* World = GetWorld();
	const UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	// (The last pushed of equal priority holds: later ones win the ties.)
	for (const FViewFocus& Focus : ViewFocuses)
	{
		if (Focus.Priority < Best)
		{
			continue;
		}
		FVector At = Focus.Location;
		if (Focus.PlayerIndex != INDEX_NONE)
		{
			const TArray<ULocalPlayer*>& Players = Game ? Game->GetLocalPlayers() : TArray<ULocalPlayer*>();
			const ULocalPlayer* Player = Players.IsValidIndex(Focus.PlayerIndex) ? Players[Focus.PlayerIndex] : nullptr;
			const APlayerController* Controller = Player ? Player->GetPlayerController(World) : nullptr;
			if (!Controller)
			{
				continue;
			}
			FRotator Unused;
			Controller->GetPlayerViewPoint(At, Unused);
		}
		Best = Focus.Priority;
		FocusLocation = At;
		FocusId = Focus.Id;
	}
}

void UDreamWorldSubsystem::NoteFarViewFocus()
{
	const float Far = UDreamWorldSettings::Get()->ViewFocusWarnDistance;
	if (FocusId == 0 || !bHasViewLocation || Far <= 0.0f)
	{
		return;
	}
	const double Distance = FVector::Dist(FocusLocation.GetValue(), ViewLocation);
	if (Distance <= Far)
	{
		FarFocusesLogged.Remove(FocusId);
	}
	else if (!FarFocusesLogged.Contains(FocusId))
	{
		FarFocusesLogged.Add(FocusId);
		UE_LOG(LogDreamWorld, Warning, TEXT("The view focus '%s' (%d) is %.0f m from the camera: the camera's surroundings have no surface maps or weather particles of their own (ViewFocusWarnDistance %.0f m)."),
			*GetViewFocusReason().ToString(), FocusId, Distance / 100.0, Far / 100.0);
	}
}

void UDreamWorldSubsystem::RegisterInterior(const UDreamInteriorComponent* Interior)
{
	Interiors.RemoveAll([](const TWeakObjectPtr<const UDreamInteriorComponent>& W) { return !W.IsValid(); });
	Interiors.AddUnique(Interior);
}

void UDreamWorldSubsystem::UnregisterInterior(const UDreamInteriorComponent* Interior)
{
	Interiors.RemoveAll([Interior](const TWeakObjectPtr<const UDreamInteriorComponent>& W) { return !W.IsValid() || W.Get() == Interior; });
}

void UDreamWorldSubsystem::RegisterPortal(const UDreamPortalComponent* Portal)
{
	Portals.RemoveAll([](const TWeakObjectPtr<const UDreamPortalComponent>& W) { return !W.IsValid(); });
	Portals.AddUnique(Portal);
}

void UDreamWorldSubsystem::UnregisterPortal(const UDreamPortalComponent* Portal)
{
	Portals.RemoveAll([Portal](const TWeakObjectPtr<const UDreamPortalComponent>& W) { return !W.IsValid() || W.Get() == Portal; });
}

TArray<const UDreamInteriorComponent*> UDreamWorldSubsystem::GetInteriors() const
{
	TArray<const UDreamInteriorComponent*> Out;
	for (const TWeakObjectPtr<const UDreamInteriorComponent>& W : Interiors)
	{
		if (const UDreamInteriorComponent* I = W.Get())
		{
			Out.Add(I);
		}
	}
	return Out;
}

TArray<const UDreamPortalComponent*> UDreamWorldSubsystem::GetPortals() const
{
	TArray<const UDreamPortalComponent*> Out;
	for (const TWeakObjectPtr<const UDreamPortalComponent>& W : Portals)
	{
		if (const UDreamPortalComponent* P = W.Get())
		{
			Out.Add(P);
		}
	}
	return Out;
}

float UDreamWorldSubsystem::GetInteriorAt(const FVector& Position, bool bWeatherOnly) const
{
	float Best = 0.0f;
	for (const TWeakObjectPtr<const UDreamInteriorComponent>& W : Interiors)
	{
		const UDreamInteriorComponent* I = W.Get();
		if (I && (!bWeatherOnly || I->bShelterWeather))
		{
			// (the weather: all of it anywhere inside; the view fades in over the room's FadeDistance)
			const float Weight = I->GetWeightAt(Position);
			Best = FMath::Max(Best, bWeatherOnly ? (Weight > 0.0f ? 1.0f : 0.0f) : Weight);
		}
	}
	return Best;
}

void UDreamWorldSubsystem::RefreshViewOcclusion()
{
	UpdateViewProbe(0.0f, true);
}

void UDreamWorldSubsystem::UpdateViewProbe(float DeltaTime, bool bSnap)
{
	SCOPE_CYCLE_COUNTER(STAT_DreamWorldViewProbe);
	const UDreamWorldSettings* S = UDreamWorldSettings::Get();
	UWorld* World = GetWorld();
	if (!S->bProbeViewOcclusion || !bHasViewLocation || !World)
	{
		if (ViewOcclusion.bValid)
		{
			ViewProbe.Reset();
			ViewOcclusion = FDreamViewOcclusion();
			SetVectorParameter(DreamWorld::Names::MPC_Interior, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
		}
		return;
	}

	FDreamViewProbe::FParams Params;
	Params.Channel = S->ProbeChannel;
	Params.Distance = S->ProbeDistance;
	Params.RoundSeconds = S->ProbeRoundSeconds;
	Params.ResponseSeconds = S->ProbeResponseSeconds;
	Params.InteriorRange = S->ProbeInteriorRange;
	Params.TeleportDistance = S->ProbeTeleportDistance;
	// The camera usually sits in or near the player's own pawn; it is not a wall.
	if (const APlayerController* Player = World->GetFirstPlayerController())
	{
		Params.IgnoredActor = Player->GetPawn();
	}
	ViewProbe.Update(World, ViewLocation, DeltaTime, Params, bSnap);
	// Inside a room the room says it (closed but where its doors and windows are open); the rays elsewhere.
	ViewOcclusion = DreamWorld::Interiors::Apply(ViewProbe.Get(), ViewLocation, GetInteriors(), GetPortals());
	SetVectorParameter(DreamWorld::Names::MPC_Interior,
		FLinearColor(ViewOcclusion.Interior, ViewOcclusion.Overhead, 0.0f, ViewOcclusion.bValid ? 1.0f : 0.0f));
}

// -------------------------------------------------------------------------------------------------

void UDreamWorldSubsystem::BeginExternalDrive(const UObject* Driver)
{
	ExternalDrivers.RemoveAll([](const TWeakObjectPtr<const UObject>& D) { return !D.IsValid(); });
	ExternalDrivers.AddUnique(Driver);
}

void UDreamWorldSubsystem::EndExternalDrive(const UObject* Driver)
{
	ExternalDrivers.RemoveAll([Driver](const TWeakObjectPtr<const UObject>& D) { return !D.IsValid() || D.Get() == Driver; });
}

void UDreamWorldSubsystem::DriveWorldSeconds(double Seconds, double MaxRunSeconds)
{
	Seconds = FMath::Max(Seconds, 0.0);
	if (Seconds >= WorldSeconds && Seconds - WorldSeconds <= MaxRunSeconds && bEventsPrimed)
	{
		// As if it ran: the next tick fires the events of the hours passed.
		bTransitionActive = false;
		WorldSeconds = Seconds;
		UpdateCelestial();
		return;
	}
	if (Seconds != WorldSeconds)
	{
		SetWorldSeconds(Seconds);
	}
}

bool UDreamWorldSubsystem::IsCinematicMode() const
{
	if (bCinematicOverride)
	{
		return true;
	}
	const int32 Mode = CVarDreamWorldCinematicMode.GetValueOnGameThread();
	if (Mode >= 0)
	{
		return Mode > 0;
	}
	// A Movie Render Queue render steps the engine with its own custom time step.
	static const FName MoviePipelineTimeStep(TEXT("MoviePipelineCustomTimeStep"));
	const UEngineCustomTimeStep* TimeStep = GEngine ? GEngine->GetCustomTimeStep() : nullptr;
	for (const UClass* Class = TimeStep ? TimeStep->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
	{
		if (Class->GetFName() == MoviePipelineTimeStep)
		{
			return true;
		}
	}
	return false;
}

int32 UDreamWorldSubsystem::SetVortex(int32 Id, const FDreamWorldVortex& Vortex)
{
	if (Id <= 0 || !Vortices.Contains(Id))
	{
		Id = Id > 0 ? Id : NextVortexId++;
		NextVortexId = FMath::Max(NextVortexId, Id + 1);
	}
	Vortices.Add(Id, Vortex);
	return Id;
}

void UDreamWorldSubsystem::RemoveVortex(int32 Id)
{
	Vortices.Remove(Id);
}
