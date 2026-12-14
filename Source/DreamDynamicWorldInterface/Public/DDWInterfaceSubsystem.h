// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DDWInterfaceTypes.h"
#include "DDWWindSnapshot.h"
#include "DDWInterfaceSubsystem.generated.h"

class AActor;
class UDDWEventRelay;
class UDDWShelterField;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDDWEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDDWHourEvent, int32, Hour);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDDWMinuteEvent, int32, Hour, int32, Minute);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDDWDateEvent, FDateTime, Date);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDDWTimeEvent, FName, Name, float, Hour);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDDWWeatherChangedEvent, FName, Previous, FName, Current);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDDWLightningEvent, const FDDWLightning&, Lightning);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDDWThunderEvent, const FDDWThunder&, Thunder);

/**
 * DreamDynamicWorld as other plugins and projects use it: one per world (game, play-in-editor and editor worlds).
 *
 * Read the time, the season, the weather, the ground and the wind; listen to the clock's and the weather's events; and
 * register what the world should know of (shelters, rooms and their openings, moving bodies, footprints, the sky's glow),
 * each registration a handle to Unregister. Game thread only (FDDWWindSnapshot samples on any thread).
 */
UCLASS()
class DREAMDYNAMICWORLDINTERFACE_API UDDWInterfaceSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** The interface of the world the object lives in, or null (a world DreamDynamicWorld does not run in). */
	UFUNCTION(BlueprintPure, Category = "DDW", meta = (WorldContext = "WorldContextObject", DisplayName = "Get Dream Dynamic World"))
	static UDDWInterfaceSubsystem* Get(const UObject* WorldContextObject);

	//~ USubsystem
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** A weather actor drives the weather in this world (without one the weather reads as clear). */
	UFUNCTION(BlueprintPure, Category = "DDW")
	bool IsWeatherActive() const;

	// ---- Time, calendar, season, sun ------------------------------------------------------------

	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	FDateTime GetDateTime() const;

	/** Hours since midnight, 0..24. */
	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	float GetTimeOfDay() const;

	/** Game seconds per real second. */
	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	float GetTimeScale() const;

	/** The clock runs on its own now (not paused, not held by a driver, animating in this kind of world). */
	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	bool IsClockRunning() const;

	/** The date as the world's calendar tells it. */
	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	FDDWDate GetDate() const;

	/** Moves the clock to an hour of today (a jump: OnTimeJumped, no hour events for what it skips). */
	UFUNCTION(BlueprintCallable, Category = "DDW|Time")
	void SetTimeOfDay(float Hours);

	/** Moves the clock to a date and time (a jump). */
	UFUNCTION(BlueprintCallable, Category = "DDW|Time")
	void SetDateTime(FDateTime DateTime);

	/**
	 * Holds the clock still while any source does (a menu, a scene, a sleep): each source counts once however often it
	 * asks, and the clock runs again once every source has resumed. Jumps (SetTimeOfDay, SetDateTime) still move it.
	 */
	UFUNCTION(BlueprintCallable, Category = "DDW|Time")
	void PauseClock(FName Source);

	UFUNCTION(BlueprintCallable, Category = "DDW|Time")
	void ResumeClock(FName Source);

	/** Game seconds per real second (1 real time, 72 a 20-minute day), above 0 and at most 14400; 0 or less changes nothing (PauseClock stops it). */
	UFUNCTION(BlueprintCallable, Category = "DDW|Time")
	void SetTimeScale(float Scale);

	/**
	 * Something else drives the time from now on (a cinematic, a game's own clock): the clock stops running on its own and
	 * follows DriveWorldSeconds until every driver has ended. Several drivers may hold it at once (each counted once), but
	 * they do not combine: the time is whatever DriveWorldSeconds was last called with, so have one drive at a time.
	 */
	void BeginExternalDrive(const UObject* Driver);
	void EndExternalDrive(const UObject* Driver);

	/** The world time in seconds of the clock's calendar (GetWorldSeconds); a small step forward runs, anything else jumps. */
	void DriveWorldSeconds(double Seconds, double MaxRunSeconds = 3600.0);
	double GetWorldSeconds() const;

	/**
	 * The season, 0 to 4 and round again: 0 the middle of spring, 1 of summer, 2 of autumn, 3 of winter, in a straight line
	 * with the date between (no holding at the whole numbers). The meteorological seasons, each a quarter of the year from
	 * 1 March (spring March to May north of the equator), half a year on south of it. An override set wins. Always in
	 * [0, 4), never 4.
	 */
	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	float GetSeason() const;

	/**
	 * Has GetSeason (and the frame's state) give this season whatever the date (a dream, a scene, a preview), wrapped into
	 * [0, 4). Of several sources the one set last wins; setting one again makes it the last. What the interface reports
	 * only, unless SetSeasonOverrideDrivesLooks: by default the plugin's own seasonal looks follow the date.
	 */
	UFUNCTION(BlueprintCallable, Category = "DDW|Time")
	void SetSeasonOverride(FName Source, float Season);

	/** Takes a source's override away (the one set before it, or the date's season, again). */
	UFUNCTION(BlueprintCallable, Category = "DDW|Time")
	void ClearSeasonOverride(FName Source);

	/**
	 * Whether the season override also drives the plugin's own seasonal looks (the amount and colour of the blown leaves,
	 * the ambience's seasons), so the two agree. Off by default (version 1's behaviour): they follow the date. The weather
	 * schedule, the temperature and the sun follow the date either way.
	 */
	UFUNCTION(BlueprintCallable, Category = "DDW|Time")
	void SetSeasonOverrideDrivesLooks(bool bDrive);

	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	bool GetSeasonOverrideDrivesLooks() const { return bSeasonDrivesLooks; }

	/** Toward the sun: the sun that lights the scene and casts its shadows. */
	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	FVector GetSunDirection() const;

	/** Toward the sun's disk as the sky shows it. The same as GetSunDirection unless a sky moment parts them (the disk
	 *  set apart from the light for the picture's sake). */
	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	FVector GetSunDiskDirection() const;

	/** Degrees above the horizon (below 0 at night). */
	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	float GetSunElevation() const;

	/** The sun is above the horizon. */
	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	bool IsDaytime() const;

	UFUNCTION(BlueprintPure, Category = "DDW|Time")
	FDDWDayPhase GetDayPhase() const;

	// ---- Weather and the ground ---------------------------------------------------------------

	UFUNCTION(BlueprintPure, Category = "DDW|Weather")
	FDDWWeatherSample SampleWeather(FVector Position) const;

	/** Degrees Celsius. */
	UFUNCTION(BlueprintPure, Category = "DDW|Weather")
	float GetTemperatureAt(FVector Position) const;

	/** How open a point is to the sky: 1 in the open, 0 under a roof, in a room or a shelter. */
	UFUNCTION(BlueprintPure, Category = "DDW|Weather")
	float GetExposureAt(FVector Position) const;

	/** Under cover (exposure below a half). */
	UFUNCTION(BlueprintPure, Category = "DDW|Weather")
	bool IsSheltered(FVector Position) const;

	/** The weather showing, by its asset's name (None without weather, or while ForceWeather holds no weather). */
	UFUNCTION(BlueprintPure, Category = "DDW|Weather")
	FName GetWeatherName() const;

	/** The weather showing, as a player reads it. */
	UFUNCTION(BlueprintPure, Category = "DDW|Weather")
	FText GetWeatherDisplayName() const;

	/** Strikes lightning there now (a spell, a story beat), whatever the weather: OnLightningStrike, then OnThunder. Intensity 0..1. */
	UFUNCTION(BlueprintCallable, Category = "DDW|Weather")
	void StrikeLightning(FVector Location, float Intensity = 1.0f);

	/** The plugin draws leaves blown round the view now (a strong wind, more in autumn; false while suppressed). */
	UFUNCTION(BlueprintPure, Category = "DDW|Weather")
	bool IsDrawingLeaves() const;

	/**
	 * Keeps the plugin's blown leaves away while any source asks (a game that draws its own): each source counts once
	 * however often it asks; they come back once every source has let go (bSuppress false).
	 */
	UFUNCTION(BlueprintCallable, Category = "DDW|Weather")
	void SuppressLeaves(FName Source, bool bSuppress);

	/**
	 * Forces the weather while Source asks: Weather is a preset by its asset's name (WP_Rain, as GetWeatherName gives it)
	 * or object path, or None for no weather (every channel at its fair default: no rain, snow, hail, fog or lightning).
	 * The plugin's own sky, weather effects, surfaces and water follow it. Each source counts once; of several the one
	 * set last shows, and clearing it brings back the one set before it, or the schedule. Blends over TransitionSeconds
	 * (real seconds). False, changing nothing, when no preset has that name.
	 */
	UFUNCTION(BlueprintCallable, Category = "DDW|Weather")
	bool ForceWeather(FName Source, FName Weather, float TransitionSeconds = 10.0f);

	/** Holds the weather showing now while Source asks (ForceWeather with its preset). False without weather. */
	UFUNCTION(BlueprintCallable, Category = "DDW|Weather")
	bool HoldWeather(FName Source, float TransitionSeconds = 0.0f);

	/** Takes a source's forcing away (the one set before it, or the schedule, again). */
	UFUNCTION(BlueprintCallable, Category = "DDW|Weather")
	void ClearForcedWeather(FName Source, float TransitionSeconds = 10.0f);

	/** Any source forces the weather. */
	UFUNCTION(BlueprintPure, Category = "DDW|Weather")
	bool IsWeatherForced() const { return ForcedWeatherSources.Num() > 0; }

	UFUNCTION(BlueprintPure, Category = "DDW|Ground")
	FDDWSurfaceSample SampleSurface(FVector Position) const;

	/** cm. */
	UFUNCTION(BlueprintPure, Category = "DDW|Ground")
	float GetSnowDepthAt(FVector Position) const;

	/** How well a foot or a tyre holds there, 0 ice .. 1 dry ground. */
	UFUNCTION(BlueprintPure, Category = "DDW|Ground")
	float GetGripAt(FVector Position) const;

	/** The water a point is over or in: of the plugin's water bodies whose area it is in, the one whose surface is nearest it. */
	UFUNCTION(BlueprintPure, Category = "DDW|Ground")
	FDDWWater SampleWater(FVector Position) const;

	// ---- Wind ---------------------------------------------------------------------------------

	/**
	 * The wind at a point, for gameplay: the global wind, its gusts, the terrain's lee and every live wind source (rooms are
	 * calm). Worked out on the CPU, the same on every machine and wherever the camera is.
	 */
	UFUNCTION(BlueprintPure, Category = "DDW|Wind")
	FDDWWindSample SampleWind(FVector Position) const;

	/**
	 * The wind as the eye sees it, for sound, the camera and what only looks: SampleWind with the wind fluid's eddies and
	 * wakes, read back from the GPU two or three frames late. Key names the asker (one point each, up to 16 a frame).
	 * Never for gameplay: it differs between machines and with the camera.
	 */
	UFUNCTION(BlueprintPure, Category = "DDW|Wind")
	FDDWWindSample SampleWindVisual(FName Key, FVector Position) const;

	/** The global wind: no gusts, terrain or sources (Gust 1). */
	UFUNCTION(BlueprintPure, Category = "DDW|Wind")
	FDDWWindSample GetGlobalWind() const;

	/** This frame's wind, to sample on any thread (see FDDWWindSnapshot). */
	FDDWWindSnapshot CaptureWindSnapshot() const;

	/**
	 * Holds the global wind down while Source asks: Scale 0..1 of its speed (0 calm), its gusts and turbulence with it.
	 * Each source counts once; every source's scale multiplies. Wind sources, impulses and moving bodies still blow.
	 * SampleWind, CaptureWindSnapshot, the global wind and what the plugin draws read the wind as modified, from the next
	 * frame.
	 */
	UFUNCTION(BlueprintCallable, Category = "DDW|Wind")
	void SetWindScale(FName Source, float Scale);

	/**
	 * Holds the global wind at this direction and speed (cm/s; its gusts and turbulence as they are) while Source asks,
	 * whatever the weather says meanwhile. Of several sources the one set last wins; scales still apply on top.
	 */
	UFUNCTION(BlueprintCallable, Category = "DDW|Wind")
	void LockWind(FName Source, FVector Direction, float Speed);

	/** Takes away what Source asked of the wind (its scale and its lock). */
	UFUNCTION(BlueprintCallable, Category = "DDW|Wind")
	void ClearWindModifier(FName Source);

	/** Any source holds the wind down or still. */
	UFUNCTION(BlueprintPure, Category = "DDW|Wind")
	bool IsWindModified() const;

	// ---- This frame, in one go ------------------------------------------------------------------

	/** The world as it stands this frame (worked out on the first call of a frame and kept). */
	const FDDWWorldState& GetWorldState() const;

	UFUNCTION(BlueprintPure, Category = "DDW", meta = (DisplayName = "Get World State"))
	FDDWWorldState K2_GetWorldState() const { return GetWorldState(); }

	// ---- Events ---------------------------------------------------------------------------------

	/** The clock jumped (set, scrubbed, a save loaded): what follows the time should be worked out again at once. */
	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWEvent OnTimeJumped;

	/** The hour changed as the clock ran (not on jumps). */
	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWHourEvent OnHourChanged;

	/** A new minute began (once a frame at most). */
	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWMinuteEvent OnMinuteChanged;

	/** The date changed as the clock ran. */
	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWDateEvent OnDateChanged;

	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWEvent OnSunrise;

	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWEvent OnSunset;

	/** The clock passed a time registered with RegisterTimeEvent. */
	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWTimeEvent OnTimeEvent;

	/** Have OnTimeEvent fire with Name each day the clock passes Hour (0..24; the same name again moves it). */
	UFUNCTION(BlueprintCallable, Category = "DDW|Events")
	void RegisterTimeEvent(FName Name, float Hour);

	UFUNCTION(BlueprintCallable, Category = "DDW|Events")
	void UnregisterTimeEvent(FName Name);

	/** The weather changed (by the weather assets' names). */
	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWWeatherChangedEvent OnWeatherChanged;

	/** Rain, snow or hail began at the view. */
	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWEvent OnPrecipitationStarted;

	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWEvent OnPrecipitationStopped;

	/** Lightning struck (it flashes now; its thunder follows, OnThunder). */
	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWLightningEvent OnLightningStrike;

	/** A strike's thunder reached the view (what startles someone: the sound, not the flash). */
	UPROPERTY(BlueprintAssignable, Category = "DDW|Events")
	FDDWThunderEvent OnThunder;

	// ---- Registration -------------------------------------------------------------------------

	/**
	 * Boxes that keep the weather out, and calm the wind fluid near the view (bWind): register them when what they stand
	 * for is built or streams in, unregister when it goes. The wind SampleWind gives does not see them (rooms calm it).
	 */
	UFUNCTION(BlueprintCallable, Category = "DDW|Register")
	FDDWHandle RegisterShelters(const TArray<FDDWShelterBox>& Shelters);

	/**
	 * Rooms and their doors and windows: nothing falls in them, their air is still, and the view inside hears and feels the
	 * weather through the openings. Index the openings by their place in Openings (SetOpeningOpenness).
	 */
	UFUNCTION(BlueprintCallable, Category = "DDW|Register")
	FDDWHandle RegisterRooms(const TArray<FDDWRoom>& Rooms, const TArray<FDDWOpening>& Openings);

	/** Opens or shuts an opening registered with RegisterRooms (0 shut .. 1 open). */
	UFUNCTION(BlueprintCallable, Category = "DDW|Register")
	void SetOpeningOpenness(FDDWHandle Rooms, int32 OpeningIndex, float Openness);

	/**
	 * Something that knows where many moving bodies are (a crowd, traffic): asked every frame for the nearest, it adds them
	 * to the wind fluid's movers (at most the wind's MaxMovers, components included). What only looks: not SampleWind.
	 */
	FDDWHandle RegisterMoverProvider(FDDWMoverProvider Provider);

	/** Removes anything registered here. */
	UFUNCTION(BlueprintCallable, Category = "DDW|Register")
	void Unregister(FDDWHandle Handle);

	/**
	 * Submit each step or wheel track once. Within 51.2 m of the view each batch is processed nearest first.
	 * Ground prints and enabled plant contacts have independent budgets of 256 per frame. Vegetation also
	 * checks the active ground layer and window, uses Velocity for direction and a longer stroke for wheels.
	 */
	void PushDisturbances(TConstArrayView<FDDWDisturbance> Disturbances);

	UFUNCTION(BlueprintCallable, Category = "DDW|Register", meta = (DisplayName = "Push Disturbances"))
	void PushDisturbanceArray(const TArray<FDDWDisturbance>& Disturbances) { PushDisturbances(Disturbances); }

	/** Something in this box changed shape (built, knocked down, streamed in): the wind sees its walls again there. */
	UFUNCTION(BlueprintCallable, Category = "DDW|Register")
	void MarkObstaclesDirty(FBox Bounds);

	/** How lit the night sky is by the artificial lights below it, 0..1; holds until set again or cleared. 1 = the strongest glow at the horizon the sky draws. */
	UFUNCTION(BlueprintCallable, Category = "DDW|Register")
	void SetSkyGlow(float Glow);

	/** The sky's own glow again. */
	UFUNCTION(BlueprintCallable, Category = "DDW|Register")
	void ClearSkyGlow();

private:
	friend class UDDWEventRelay;

	struct FRoomSet
	{
		TWeakObjectPtr<AActor> Holder;
		TArray<TWeakObjectPtr<class USceneComponent>> Openings;
	};

	void HandleWorldTick(float RealDeltaSeconds);
	void QueueThunder(const FDDWLightning& Strike);
	FDDWHandle NewHandle();

	UPROPERTY(Transient)
	TObjectPtr<UDDWEventRelay> Relay;

	UPROPERTY(Transient)
	TObjectPtr<UDDWShelterField> Shelters;

	UPROPERTY(Transient)
	TObjectPtr<UObject> SkyGlowModifier;

	/** Season overrides by source, the last set last. */
	TArray<TPair<FName, float>> SeasonOverrides;
	bool bSeasonDrivesLooks = false;
	/** This interface holds the clock's season override (SetSeasonOverrideDrivesLooks). */
	bool bSeasonPushed = false;
	void PushSeasonToClock();

	/** ForceWeather's sources in the order set, and their presets (the weather module's, by the same index). */
	TArray<FName> ForcedWeatherSources;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> ForcedWeatherPresets;
	/** What ForceWeather's None forces: a preset that sets nothing (every channel at its default). */
	UPROPERTY(Transient)
	TObjectPtr<UObject> NoWeatherPreset;
	/** The preset this interface last forced on the weather module (null when it forces nothing). */
	TWeakObjectPtr<UObject> AppliedForcedPreset;
	void PushForcedWeather(FName Source, UObject* Preset, float TransitionSeconds);
	void ApplyForcedWeather(float TransitionSeconds);
	TMap<int64, FRoomSet> RoomSets;
	TMap<int64, FDelegateHandle> MoverProviders;
	/** Shelter registrations by handle (their boxes live in the shelter field). */
	TSet<int64> ShelterSets;
	int64 NextHandle = 1;

	struct FPendingThunder
	{
		FDDWThunder Thunder;
		double FireAt = 0.0;
	};
	TArray<FPendingThunder> PendingThunder;
	/** Seconds the world clock's ticks have run (what the thunder waits by). */
	double TickSeconds = 0.0;
	FDelegateHandle WorldTickHandle;
	FDelegateHandle FluidShelterHandle;

	mutable FDDWWorldState CachedState;
	mutable uint64 CachedStateFrame = MAX_uint64;
	mutable double CachedStateSeconds = -1.0;
};
