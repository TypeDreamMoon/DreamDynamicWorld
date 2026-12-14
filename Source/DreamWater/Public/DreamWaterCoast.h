// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DreamWaterCoast.generated.h"

class UMaterialInstanceDynamic;
class UTexture2D;
class UDreamWorldSubsystem;
struct FDreamWorldSnapshot;
struct FDreamWaterCoastRuntime;
struct FDreamWaterSheet;

/** A cross section at mean water. Order points south to north in surface space (+X faces the sea). */
USTRUCT(BlueprintType)
struct DREAMWATER_API FDreamWaterShorePoint
{
	GENERATED_BODY()

	/** Local XY position of the shoreline at mean water, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shore", meta = (Units = "cm"))
	FVector2D Position = FVector2D::ZeroVector;

	/** Rise per horizontal cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shore", meta = (ClampMin = "0.005", ClampMax = "4"))
	float Slope = 0.085f;

	/** Sand washes out, a wall reflects. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shore", meta = (ClampMin = "0", ClampMax = "1"))
	float Hardness = 0.08f;

	/** Fraction of incident swell reaching this reach behind a headland. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shore", meta = (ClampMin = "0", ClampMax = "1"))
	float Exposure = 1.f;
};

/** Local detail below the coastal texture resolution. Use matching opaque geometry in the level. */
USTRUCT(BlueprintType)
struct DREAMWATER_API FDreamWaterShoreDetail
{
	GENERATED_BODY()

	/** Local centre on the bed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shore", meta = (Units = "cm"))
	FVector2D Center = FVector2D::ZeroVector;

	/** Local radii of the footprint along X and Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shore", meta = (Units = "cm", ClampMin = "1"))
	FVector2D Radii = FVector2D(13., 16.);

	/** Height above the authored bed. A negative value hollows out a shallow track. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shore", meta = (Units = "cm", ClampMin = "-35", ClampMax = "250"))
	float Rise = 6.f;

	/** Signed contribution to the bed at a point in local centimetres. */
	float Relief(FVector2D Local) const;
};

/** A basin cut into the reversible bed layer. Heights are relative to the usual sheet, in cm. */
USTRUCT(BlueprintType)
struct DREAMWATER_API FDreamWaterTidePool
{
	GENERATED_BODY()

	/** Local XY position of the pool centre, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pool", meta = (Units = "cm"))
	FVector2D Center = FVector2D::ZeroVector;

	/** Horizontal radius of the pool, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pool", meta = (Units = "cm", ClampMin = "20"))
	float Radius = 235.f;

	/** Height of the bottom relative to mean water, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pool", meta = (Units = "cm"))
	float Floor = -25.f;

	/** Elevation of the lowest gap in the rim. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pool", meta = (Units = "cm"))
	float Sill = 12.f;

	/** Retained water level relative to mean water at startup or reset, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pool", meta = (Units = "cm"))
	float InitialLevel = 8.f;

	/** Local direction from the centre to the lowest gap, degrees from +X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pool", meta = (Units = "deg"))
	float MouthHeading = 0.f;

	/** Time to exchange 63% of the difference once overtopped. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pool", meta = (Units = "s", ClampMin = "0.1"))
	float ExchangeTime = 1.25f;
};

/** A circular patch of reduced wind on the water. */
USTRUCT(BlueprintType)
struct DREAMWATER_API FDreamWaterWindShelter
{
	GENERATED_BODY()

	/** Additional shelter under a bridge or along a wooded shore. Local XY, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (Units = "cm"))
	FVector2D Center = FVector2D::ZeroVector;

	/** Horizontal radius of the sheltered area, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (Units = "cm", ClampMin = "1"))
	float Radius = 425.f;

	/** Fraction of the wind that reaches the centre, from calm (0) to fully exposed (1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (ClampMin = "0", ClampMax = "1"))
	float Exposure = 0.15f;
};

/** Tide, ice, wind and shoreline conditions at one world position. */
USTRUCT(BlueprintType)
struct DREAMWATER_API FDreamWaterCoastSample
{
	GENERATED_BODY()

	/** Tide or retained pool level, relative to today's weather-driven level. */
	UPROPERTY(BlueprintReadOnly, Category = "Water")
	float LevelOffset = 0.f;

	/** Gain for the underlying surface and its interactive wakes. */
	UPROPERTY(BlueprintReadOnly, Category = "Water")
	float WaveFactor = 1.f;

	/** Extra displacement in cm and its two slopes. Does not include LevelOffset. */
	FVector3f Swell = FVector3f::ZeroVector;

	/** Local ice thickness in cm. Zero marks open water. */
	UPROPERTY(BlueprintReadOnly, Category = "Ice")
	float IceThickness = 0.f;

	/** Gameplay flag. Collision and character movement belong to the host game. */
	UPROPERTY(BlueprintReadOnly, Category = "Ice")
	bool bLoadBearing = false;

	/** Fraction of the ice surface covered by snow. */
	UPROPERTY(BlueprintReadOnly, Category = "Ice")
	float Snow = 0.f;

	/** Horizontal wind in world axes, in cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "Wind")
	FVector2D Wind = FVector2D::ZeroVector;

	/** Wave amplitudes in the four world-axis bands (+X, -X, +Y, -Y), in units of 10 m/s of wind. */
	UPROPERTY(BlueprintReadOnly, Category = "Wind")
	FVector4 WindSea = FVector4(0., 0., 0., 0.);

	/** Fraction of the water surface covered by breaking foam. */
	UPROPERTY(BlueprintReadOnly, Category = "Shore")
	float Foam = 0.f;

	/** Remaining moisture after the wave recedes, from dry (0) to soaked (1). */
	UPROPERTY(BlueprintReadOnly, Category = "Shore")
	float Wetness = 0.f;

	/** Amount of water left in small hollows, from empty (0) to full (1). */
	UPROPERTY(BlueprintReadOnly, Category = "Shore")
	float Puddle = 0.f;

	/** Change in bed height from erosion and deposition, in cm. Negative means erosion. */
	UPROPERTY(BlueprintReadOnly, Category = "Shore")
	float SandOffset = 0.f;

	/** Local concentration of sand stirred into the water, from zero to one. */
	UPROPERTY(BlueprintReadOnly, Category = "Shore")
	float SuspendedSand = 0.f;

	/** Peak run-up relative to the local mean waterline, cm. */
	UPROPERTY(BlueprintReadOnly, Category = "Shore")
	float HighWater = 0.f;

	/** Bounded excitation after the darkness and bay gates, before the artistic gain. */
	UPROPERTY(BlueprintReadOnly, Category = "Bay")
	float Glow = 0.f;
};

/**
 * Optional, surface-owned coastal and climate simulation. No ticking component or view-relative
 * state. ADreamWaterSurface advances this once before publishing any material or physical query.
 * Edit the local region and shoreline before RebuildSurface. An empty shoreline preserves the bed.
 */
UCLASS(ClassGroup = (Dream), meta = (DisplayName = "Dream Water Coast and Climate"))
class DREAMWATER_API UDreamWaterCoastComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Local centre of the detailed water patch. The swell covers the full ocean. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Region", meta = (Units = "cm"))
	FVector2D RegionCenter = FVector2D::ZeroVector;

	/** Half size of the detailed patch along the two local axes, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Region", meta = (Units = "cm"))
	FVector2D RegionExtent = FVector2D(5500., 5500.);

	/** Per-axis simulation resolution. Keep two cells around the area of interest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Region", meta = (ClampMin = "32", ClampMax = "256"))
	int32 Resolution = 96;

	/** Use an ocean mesh with a dense near field and long swell. Rebuild the surface after changing this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ocean")
	bool bOcean = false;

	/** Half width of the dense part of the ocean mesh around RegionCenter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ocean", meta = (Units = "cm", ClampMin = "50"))
	float OceanNearRadius = 6500.f;

	/** Amplitude of the long wave group before shelter, in addition to WaveHeight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ocean", meta = (Units = "cm", ClampMin = "0", ClampMax = "180"))
	float SwellHeight = 32.f;

	/** Dominant wavelength of the incoming swell, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ocean", meta = (Units = "cm", ClampMin = "450", ClampMax = "30000"))
	float SwellLength = 3900.f;

	/** One-sided excursion from mean sea level. The tide runs on wave seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ocean", meta = (Units = "cm", ClampMin = "0", ClampMax = "500"))
	float TideRange = 0.f;

	/** Seconds between successive high tides on the wave clock. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ocean", meta = (Units = "s", ClampMin = "1"))
	float TidePeriod = 44712.f;

	/** Tide phase at wave time zero, in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ocean", meta = (Units = "deg"))
	float TidePhase = 0.f;

	/** Shoreline points in order of increasing local Y. Leave empty to keep the original bed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore")
	TArray<FDreamWaterShorePoint> Shore;

	/** Small fixed stones, shells and depressions on the shoreline. Use matching visible geometry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore")
	TArray<FDreamWaterShoreDetail> ShoreDetails;

	/** Shore basins that fill and drain when the tide reaches their lowest rim. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore")
	TArray<FDreamWaterTidePool> Pools;

	/** Maximum removable sand layer. The source mesh and landscape never change. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore", meta = (Units = "cm", ClampMin = "0", ClampMax = "12"))
	float SandDepth = 3.5f;

	/** Resolve local wind exposure and the delayed response of the water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wind")
	bool bLocalWind = false;

	/** Local wind shadows cast by bridges, trees or other shelter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wind")
	TArray<FDreamWaterWindShelter> Shelters;

	/** Use exposed signed bed heights for wind shadows and lateral deflection around headlands. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wind", meta = (EditCondition = "bLocalWind"))
	bool bWindTerrain = true;

	/** Wind-sea energy build time. Fine ripples respond sooner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wind", meta = (Units = "s", ClampMin = "0.05"))
	float WindResponse = 1.6f;

	/** Time for a wave band's energy to fall to about 37 percent after the wind turns away. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wind", meta = (Units = "s", ClampMin = "0.05", EditCondition = "bLocalWind"))
	float WindDecay = 3.6f;

	/** Gain for the longer directional wind waves. Zero leaves wind ripples, air and authored swell intact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wind", meta = (ClampMin = "0", ClampMax = "1.5", EditCondition = "bLocalWind"))
	float WindSeaGain = 1.f;

	/** Grow and thaw ice according to local depth, current and temperature. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ice")
	bool bLakeIce = false;

	/** Reference thickness in a protected shallow bay. Fast water stays open. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ice", meta = (Units = "cm", ClampMin = "0", ClampMax = "100"))
	float InitialIce = 0.f;

	/** Thickness in cm required for the load-bearing gameplay flag. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ice", meta = (Units = "cm", ClampMin = "1"))
	float BearingThickness = 14.f;

	/** Below -100 C the weather supplies the temperature. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ice")
	float TemperatureOverride = -1000.f;

	/** Zero follows the world clock. Positive values advance this lake independently. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Ice", meta = (ClampMin = "0"))
	float ClimateHoursPerSecond = 0.f;

	/** Requires ocean water and darkness. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Bay")
	bool bBioluminescence = false;

	/** Local XY centre of the bioluminescent bay, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Bay", meta = (Units = "cm"))
	FVector2D BayCenter = FVector2D::ZeroVector;

	/** Horizontal radius of the glowing bay, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Bay", meta = (Units = "cm", ClampMin = "50"))
	float BayRadius = 1750.f;

	/** Brightness multiplier for the light emitted by disturbed water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Bay", meta = (ClampMin = "0", ClampMax = "16"))
	float GlowGain = 2.25f;

	/** -1 follows solar elevation, 0 is full day and 1 is dark. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Bay", meta = (ClampMin = "-1", ClampMax = "1"))
	float NightOverride = -1.f;

	/** Read the tide, ice, wind and shoreline state at a world position. */
	UFUNCTION(BlueprintPure, Category = "Dream Water|Coast")
	FDreamWaterCoastSample SampleCoast(FVector Position) const;

	/** Authored world bed Z for a shoreline mesh, without the dynamic sand layer. */
	UFUNCTION(BlueprintPure, Category = "Dream Water|Coast")
	float ShoreHeight(FVector Position) const;

	/** Pool level in cm relative to mean water. An invalid index returns zero. */
	UFUNCTION(BlueprintPure, Category = "Dream Water|Coast")
	float GetPoolLevel(int32 PoolIndex) const;

	/** Advance ice growth and thaw by up to 720 hours at the supplied temperature in Celsius and snowfall intensity. */
	UFUNCTION(BlueprintCallable, Category = "Dream Water|Coast")
	void AdvanceClimate(float Hours, float TemperatureC, float Snowfall = 0.f);

	/** Restore the initial bed, clean shore, initial ice and pool levels. */
	UFUNCTION(BlueprintCallable, Category = "Dream Water|Coast")
	void ResetHistory();

	/** Optional external material, e.g. a procedurally built foreshore. */
	UFUNCTION(BlueprintCallable, Category = "Dream Water|Coast")
	void Bind(UMaterialInstanceDynamic* Material) const;

	void Advance(float DeltaSeconds, float WaveSeconds, float Amplitude, FVector2D Heading, bool bFrozen);
	void Disturb(FVector Position, float Radius, float Strength);
	void ClearDisturbances();
	FDreamWaterCoastSample SampleAt(FVector Position, float WaveSeconds) const;
	float WaterLevelOffset(FVector Position) const;
	float BedOffset(FVector Position) const;
	float ShoreReflection(FVector Position) const;
	bool HasSpray() const;
	void AppendSpray(TArray<FDreamWaterSheet>& Sheets, float Gain, int32 Limit) const;
	FVector2D ReturnFlow(FVector Position) const;
	FVector2D SurfaceAir(FVector Position, float& OutWeight) const;

	virtual void OnUnregister() override;

private:
	friend struct FDreamWaterChannel;
	friend struct FDreamWaterWaveDomain;
	void Publish();
	void CaptureHistory(FDreamWorldSnapshot& Snapshot) const;
	void RestoreHistory(const FDreamWorldSnapshot& Snapshot);

	UPROPERTY(Transient, DuplicateTransient)
	TObjectPtr<UTexture2D> Field;

	TSharedPtr<FDreamWaterCoastRuntime> Runtime;
	TWeakObjectPtr<UDreamWorldSubsystem> Clock;
	FDelegateHandle CaptureHandle;
	FDelegateHandle RestoreHandle;
};
