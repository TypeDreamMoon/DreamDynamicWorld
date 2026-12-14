// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DreamSurfaceTypes.h"
#include "DreamWeatherTypes.h"
#include "DreamSurfaceSubsystem.generated.h"

class FDreamSurfaceMaps;
class FDreamPlantField;
class UDreamWeatherSubsystem;
class UDreamWorldSubsystem;

/** Accepted foot or wheel contact. World-space location and velocity, radius in cm, strength in 0..1. */
DECLARE_MULTICAST_DELEGATE_FourParams(FDreamPlantStep, FVector, FVector, float, float);

/** The steps the surface maps integrate (DreamSurfaceMap.usf), rebuilt when a step goes by or the view moves away. */
struct FDreamSurfaceMapSteps
{
	/** The step they lead up to (the one in progress). */
	int64 Step = TNumericLimits<int64>::Min();
	/**
	 * Four float4 per whole step (FloatsPerStep), oldest first: the global weather (coverage, darkness, precipitation,
	 * snow ratio), the global channels (temperature offset, dust, wind, fog), the air (the temperature at AirLapse's
	 * reference height under a clear sky with no offset, the sun's Z, how much of the daily swing a closed cover takes off
	 * it, the freezing rain), the kinds (hail, sleet, -, -).
	 */
	TArray<FVector4f> Steps;
	static constexpr int32 FloatsPerStep = 4;
	/**
	 * How the air cools with height (C per cm) and the height the steps' temperatures are at (world cm: the ground under
	 * the view). A texel whose ground the wind's runtime map knows takes its own height's temperature, as a query there
	 * does; one whose ground it does not know takes the reference height's.
	 */
	FVector2f AirLapse = FVector2f::ZeroVector;
	/** The step in progress, and how much of it has gone by. */
	FVector4f PartialWeather = FVector4f::Zero();
	FVector4f PartialChannels = FVector4f::Zero();
	FVector4f PartialAir = FVector4f::Zero();
	FVector4f PartialKinds = FVector4f::Zero();
	float PartialHours = 0.0f;
	/**
	 * The water bodies over each whole step and then the step in progress (DreamWater): NumFloodBodies records of two
	 * float4 each, (centre x, y, cos yaw, sin yaw), (half x, half y, surface z, turbidity); the surface map floods the
	 * ground under a body's surface.
	 */
	TArray<FVector4f> Floods;
	int32 NumFloodBodies = 0;
	static constexpr int32 MaxFloodBodies = 8;
};

/**
 * What the weather has left on the surfaces of a world: wet, standing water, snow, dust, and what the cold makes of them
 * (ice, frost, rime, frozen puddles).
 *
 * A surface's state is the weather integrated over its past (Project Settings > Dream Surface > Memory Hours), in
 * steps of the weather's own timeline: the same moment gives the same state, whenever and however often it is asked,
 * on any machine, after a load or a jump in time. Nothing of it is saved.
 *
 * The weather of a past step: the schedule is a pure function of time, known for any past moment, but modifiers and
 * forced weather fade in real time and cannot be worked out afterwards. So each step this session runs through records
 * the global weather it had when it began (modifiers included): a modifier counts from the moment it took effect here.
 * A step the session never saw (before it started or was loaded, across a jump in time) takes the schedule's. After a
 * load the modifiers are back from the world snapshot and count from the load on. The zones apply at each step's own
 * time. The formula is DreamSurfaceShared.h: the surface map the materials read integrates the same steps on the GPU.
 */
UCLASS()
class DREAMSURFACE_API UDreamSurfaceSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Dream Surface", meta = (WorldContext = "WorldContextObject", DisplayName = "Get Dream Surface"))
	static UDreamSurfaceSubsystem* Get(const UObject* WorldContextObject);

	//~ USubsystem
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The surfaces follow the weather here (it runs, and the settings have them on). */
	UFUNCTION(BlueprintPure, Category = "Dream Surface")
	bool IsActive() const;

	/** What the weather has left on a surface at this point now: wet, water, snow, dust, ice, frost, rime. CPU, any time. */
	UFUNCTION(BlueprintPure, Category = "Dream Surface")
	FDreamSurfaceState SampleSurface(FVector Position) const;

	/** The same at any world time (the past this session saw, or the schedule's). */
	FDreamSurfaceState SampleSurfaceAt(const FVector& Position, double WorldSeconds) const;

	/**
	 * What the weather has left at this point now as if nothing covered it (a roof's own top, an eave): the state in the
	 * open, no mask brushes.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Surface")
	FDreamSurfaceState SampleOpenSurface(FVector Position) const;

	/** Lying snow at a point now, cm. */
	UFUNCTION(BlueprintPure, Category = "Dream Surface")
	float GetSnowDepthAt(FVector Position) const;

	/** The state in the open at the view this frame (no roof, the weather there): what the materials fall back on. */
	UFUNCTION(BlueprintPure, Category = "Dream Surface")
	const FDreamSurfaceState& GetViewState() const { return ViewState; }

	/**
	 * The region's state in the open at the ground under the view this frame: the weather with no zone, no wind lee and no water body over
	 * it -- what the land beyond both surface maps shows (DDW_SurfaceView*), as the far map has it away from the zones.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Surface")
	const FDreamSurfaceState& GetRegionState() const { return RegionState; }

	/**
	 * What drives a surface at this point over the step starting at WorldSeconds (bOpenSky: as if nothing covered it;
	 * bRegion: the region's weather there, open, with no zone, no wind lee and no water body -- GetRegionState's).
	 */
	FDreamSurfaceDrive DriveAt(const FVector& Position, double WorldSeconds, bool bOpenSky = false, bool bRegion = false) const;

	/** How much of the weather's wind reaches the surface at a point (UDreamWindSubsystem::GetTerrainWindFactor; 1 with bWindDrift off). */
	float WindFactorAt(const FVector& Position) const;

	/** One step of the shared formula (pure). */
	static FDreamSurfaceState Step(const FDreamSurfaceState& State, const FDreamSurfaceDrive& Drive, const FDreamSurfaceRates& Rates, float Hours);

	/** World seconds per step of the integral. */
	static double StepSeconds();

	/** Steps the integral spans. */
	static int32 MemorySteps();

	/** The global weather the integral takes for a step (what this session saw then, or the schedule's). */
	FDreamWeatherValues GlobalAtStep(int64 StepIndex) const;

	/** Steps whose weather this session saw. */
	int32 GetNumRecordedSteps() const { return History.Num(); }

	/** Runs one frame now (tests; the weather's frame normally does it). */
	void TickForTest(UDreamWorldSubsystem& Clock, UDreamWeatherSubsystem& Weather) { OnWeatherFrame(Clock, Weather, FDreamWeatherSample(), 0.0f); }

	/**
	 * What a contact at a point finds (a footstep, a wheel): the state there, how much of a puddle it stands in (as the
	 * materials draw it), the snow's depth, how much grip is left, and which of them dominates.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Surface")
	FDreamSurfaceContact SampleContact(FVector Location, FVector Normal) const;

	/**
	 * How much grip a surface facing up at this point has left now, a multiplier on its own: 1 as dry .. some 0.1 on black
	 * ice (Project Settings > Dream Surface > Grip). For a tyre, a foot, a sliding crate: SampleContact gives it too.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Surface")
	float GetGripAt(FVector Location) const;

	/**
	 * Press a print into the snow and the dust and stir the puddles here (a footstep, a blast: Radius in cm, Strength
	 * 0..1). The surface interaction component does it as it moves; drawn into the trail map with the next update.
	 */
	UFUNCTION(BlueprintCallable, Category = "Dream Surface")
	void Stamp(FVector Location, float Radius = 50.0f, float Strength = 1.0f, bool bSnowAndDust = true, bool bPuddles = true);

	/** A single received step or tyre contact, distributed to the ground and the vegetation independently. */
	void ReportStep(FVector Location, FVector Velocity, float Radius, float Strength, bool bSnowAndDust, bool bPuddles, bool bWheel = false);

	/** A sampled interaction. Reuse the hit and its ground state. A zero forward vector makes a round stamp. */
	void ReportContact(const FDreamSurfaceContact& Contact, FVector Velocity, FVector SoleForward, float Radius, float Strength, bool bSnowAndDust, bool bPuddles);

	/** Snow contacts remembered across trail-map moves in this world. Excludes transient water and plant motion. */
	UFUNCTION(BlueprintPure, Category = "Dream Surface|Trails")
	int32 GetSnowPrintCount() const;

	/** Clear the shared snow and dust print channel and remembered snow contacts. Leaves puddles undisturbed. */
	UFUNCTION(BlueprintCallable, Category = "Dream Surface|Trails")
	void ClearSurfacePrints();

	/** Hold vegetation apart for one frame with a capsule, without printing another footstep.
	 * Pass the two end centres in world cm. Use several capsules for a body on the ground.
	 * bGrounded treats Start as a foot on the selected floor, even on locally uneven ground. */
	UFUNCTION(BlueprintCallable, Category = "Dream Surface|Plants")
	void PushPlantCapsule(FVector Start, FVector End, FVector Velocity, float Radius = 15.0f, float Strength = 1.0f, bool bGrounded = false);

	/** Request the fields while this user is alive. Release with the same user when no longer needed. */
	UFUNCTION(BlueprintCallable, Category = "Dream Surface|Plants")
	void RequestPlantMotion(UObject* User, bool bEnable = true);

	/** True when the quality level and the opt-in allow plant contacts. */
	UFUNCTION(BlueprintPure, Category = "Dream Surface|Plants")
	bool WantsPlantMotion() const;

	/** One event per accepted step. A held capsule never kicks up more leaves. */
	FDreamPlantStep OnPlantStep;

	int32 GetPendingPlantCount() const;
	uint32 GetPlantDrawCount() const;

	/** The prints waiting for the next trail map update (two float4 each: x, y, radius, strength; off/dust/snow (0/1/2), ripple, sole forward xy). */
	const TArray<FVector4f>& GetPendingStamps() const { return PendingStamps; }
	/** Subtract the map centre in double precision. On a full replay skip only the archived snow channel. */
	TArray<FVector4f> TakePendingStamps(const FVector2D* RelativeTo = nullptr, bool bUseArchivedSnow = false);

	/** Mask brushes register themselves (UDreamSurfaceMaskComponent). */
	void RegisterMask(class UDreamSurfaceMaskComponent* Mask);
	void UnregisterMask(class UDreamSurfaceMaskComponent* Mask);

	/** The mask brushes' multipliers at a point (wet, water, snow, dust): their product, 1 where none reaches. */
	FVector4f GetMaskAt(const FVector& Position) const;

	/** The steps the surface maps integrate this frame. */
	const FDreamSurfaceMapSteps& GetMapSteps() const { return MapSteps; }

	/** The surface maps around the camera (render targets, placement); null before Initialize. */
	/** Surface maps this world has drawn (none while another world owns the shared maps: play in editor). */
	uint32 GetMapDrawCount() const;

	const FDreamSurfaceMaps* GetMaps() const { return Maps.Get(); }
	FDreamSurfaceMaps* GetMaps() { return Maps.Get(); }

	static void AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector);

private:
	friend class FDreamSnowPrintHistory;
	/** Use a known global sample and water levels, including when a distant print outlives the rolling map. */
	FDreamSurfaceDrive DriveFrom(const FVector& Position, double WorldSeconds, const FDreamWeatherValues& Global,
		const TArray<FVector4f>& Water, bool bOpenSky, bool bRegion) const;
	void SyncStampTimeline(double WorldSeconds);
	void QueueStep(FVector Location, FVector Velocity, float Radius, float Strength, bool bSnowAndDust, bool bPuddles, bool bWheel,
		FVector SoleForward, const FDreamSurfaceContact* Sampled);
	void OnPlantFrame(UDreamWorldSubsystem& Clock, float RealDeltaSeconds);
	double PlantGround(const FVector& Focus) const;
	void OnWeatherFrame(UDreamWorldSubsystem& Clock, UDreamWeatherSubsystem& Weather, const FDreamWeatherSample& View, float RealDeltaSeconds);
	void MapStepRecord(int64 StepIndex, FVector4f& OutWeather, FVector4f& OutChannels, FVector4f& OutAir, FVector4f& OutKinds) const;
	void BuildMapSteps(int64 StepIndex);
	void Record(int64 StepIndex, const FDreamWeatherValues& Global);
	FDreamSurfaceState IntegrateSteps(const FVector& Position, int64 FirstStep, int64 EndStep, const FDreamSurfaceState& Start, bool bOpenSky = false, bool bRegion = false) const;

	/** The global weather at each step this session saw, by step index (world seconds / StepSeconds). */
	TMap<int64, FDreamWeatherValues> History;

	/** The water bodies at each step this session ran through (FDreamSurfaceMapSteps::Floods' records); a step not seen takes them as they are now. */
	TMap<int64, TArray<FVector4f>> WaterHistory;
	TArray<FVector4f> WaterNow() const;
	const TArray<FVector4f>& WaterAtStep(int64 StepIndex) const;
	mutable TArray<FVector4f> WaterNowCache;

	FDreamSurfaceState ViewState;
	/** The view's open-sky state at the start of ViewStep, at ViewAnchor: a frame inside that step only adds its part. */
	FDreamSurfaceState ViewStepStart;
	/**
	 * The region's state (GetRegionState) and its start of GroundStep, at GroundAnchor: the ground under the view, not the
	 * view (a camera high above must not freeze the land beyond the maps).
	 */
	FDreamSurfaceState RegionState;
	FDreamSurfaceState RegionStepStart;
	int64 ViewStep = TNumericLimits<int64>::Min();
	FVector ViewAnchor = FVector(1.0e30);
	/** Where the region's state and the maps' steps are taken (the view's x, y; the ground's height under it), and their step. */
	int64 GroundStep = TNumericLimits<int64>::Min();
	FVector GroundAnchor = FVector(1.0e30);
	/** The ground's height under a point: the wind's runtime terrain grid, else its baked map, else the weather's base height. */
	double GroundHeightUnder(const FVector& Position) const;

	FDreamSurfaceMapSteps MapSteps;
	TSharedPtr<FDreamSurfaceMaps> Maps;
	TSharedPtr<FDreamPlantField> Plants;
	FDelegateHandle PlantFrameHandle;
	TArray<TWeakObjectPtr<class UDreamSurfaceMaskComponent>> MaskBrushes;
	TArray<FVector4f> PendingStamps;
	struct FPendingStamp
	{
		FVector2D Position;
		bool bArchived = false;
	};
	TArray<FPendingStamp> PendingStampData;
	double LastStampWorldSeconds = -1.0e30;

	TWeakObjectPtr<UDreamWeatherSubsystem> WeatherSubsystem;
	TWeakObjectPtr<UDreamWorldSubsystem> ClockSubsystem;
	FDelegateHandle FrameHandle;
	FDelegateHandle StoppedHandle;
	FDelegateHandle OriginHandle;
	void OnOriginShift(UWorld* World, FIntVector From, FIntVector To);
};
