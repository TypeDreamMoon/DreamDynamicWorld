// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DreamWeatherFallPaths.h"
#include "DreamWeatherFXSubsystem.generated.h"

class UNiagaraComponent;
class UDreamWorldSubsystem;
class UDreamWeatherSubsystem;
struct FDreamLightningStrike;
struct FDreamPrecipitationLayer;
struct FDreamWeatherSample;

/**
 * Rain, snow and lightning bolts around the view. Each frame the weather runs (UDreamWeatherSubsystem::
 * OnWeatherFrame), this keeps a buffer of fall paths for each kind of precipitation that is falling — traced
 * against the level, stopped by the weather's shelters, slanted by the wind (FDreamWeatherFallPaths) — and hands
 * them to its effect, which draws the drops along them. Nothing falls indoors, splashes land on what the rain
 * lands on, and an effect only lives while its precipitation falls. Where lightning strikes within reach, a bolt
 * comes down from the cloud base and flickers with the flash. What it draws is in UDreamWeatherFXSettings.
 */
UCLASS()
class DREAMWEATHERFX_API UDreamWeatherFXSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDreamWeatherFXSubsystem* Get(const UObject* WorldContextObject);

	//~ USubsystem
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Rain is layer 0, snow layer 1, blown dust (and the debris on its paths) layer 2. */
	static constexpr int32 RainLayer = 0;
	static constexpr int32 SnowLayer = 1;
	static constexpr int32 DustLayer = 2;
	static constexpr int32 HailLayer = 3;
	static constexpr int32 SleetLayer = 4;
	static constexpr int32 NumLayers = 5;

	/** The fall paths of a layer. */
	const FDreamWeatherFallPaths& GetPaths(int32 Layer) const { return States[FMath::Clamp(Layer, 0, NumLayers - 1)].Paths; }

	/** The effect of a layer, when one is alive. */
	UNiagaraComponent* GetEffect(int32 Layer) const;

	/** Drops and splashes per second being spawned now. */
	float GetDropRate(int32 Layer) const { return States[FMath::Clamp(Layer, 0, NumLayers - 1)].DropRate; }
	float GetSplashRate(int32 Layer) const { return States[FMath::Clamp(Layer, 0, NumLayers - 1)].SplashRate; }

	/** How much of the layer's dust is still in the air (0..1): what is already flying fades with it (the dust layer). */
	float GetPresence(int32 Layer) const { return States[FMath::Clamp(Layer, 0, NumLayers - 1)].Presence; }

	/** Drops the last fill put in the air at once (when the effect started or the view jumped). */
	float GetFillCount(int32 Layer) const { return States[FMath::Clamp(Layer, 0, NumLayers - 1)].FillCount; }

	/** Where the layer's fall paths were last laid round: the view focus (UDreamWorldSubsystem::GetFocusLocation) then. */
	FVector GetPathOrigin(int32 Layer) const { return States[FMath::Clamp(Layer, 0, NumLayers - 1)].PathOrigin; }

	/**
	 * How much of the precipitation falls round a view at ViewZ (world cm), 0..1: all of it under the clouds' base
	 * (CloudBase, world cm), none from the base up -- a view over the clouds has no rain or snow round it (it falls under
	 * the clouds, where a view on the ground sees it). Faded over the last 50 m under the base.
	 */
	static float BelowClouds(float ViewZ, float CloudBase);

	/**
	 * The spawn rate a layer may have (per second): Rate, lowered so the drops in the air -- the rate times how long
	 * each lives (FallSeconds, at most Lifetime) -- stay within MaxParticles.
	 */
	static float BudgetedRate(float Rate, float FallSeconds, float Lifetime, int32 MaxParticles);

	/**
	 * The volumetric fog's scattering distribution (Henyey-Greenstein g) for a weather's fog, 0..1: Clear's (the clear
	 * air's) under a light fog, Full's (FogForwardScattering) in a fog bank.
	 */
	static float FogScattering(float Fog, float Clear, float Full);

	/** The clouds' base the precipitation falls from now (world cm): the sky's style's (its overrides'), else the default. */
	float GetCloudBase() const;

	/** The drops' velocity now (down and downwind), cm/s. */
	FVector GetFallVelocity(int32 Layer) const { return States[FMath::Clamp(Layer, 0, NumLayers - 1)].FallVelocity; }

	/** The wind debris effect, when one is alive, and the pieces it spawns per second now. */
	UNiagaraComponent* GetDebrisEffect() const { return DebrisEffect; }
	float GetDebrisRate() const { return DebrisRate; }

	/**
	 * How much diamond dust the air holds, 0..1: the cold (Temperature, Celsius, between DiamondDustTemperature's two),
	 * the clear sky (CloudCoverage under DiamondDustMaxCloud), nothing falling (Precipitation), the sun up (SunZ, the z of
	 * the way to it) and the open air (Outside: 1 in the open .. 0 indoors or under a roof).
	 */
	static float DiamondDustAmount(float Temperature, float CloudCoverage, float Precipitation, float SunZ, float Outside);

	/** The diamond dust effect, when one is alive, how much dust the air holds at the view now (DiamondDustAmount) and
	 *  how strongly what is flying shows (it follows the amount within a few seconds). */
	UNiagaraComponent* GetDiamondDustEffect() const { return DiamondDustEffect; }
	float GetDiamondDust() const { return DiamondDust; }
	float GetDiamondDustShown() const { return DiamondDustShown; }

	/** How much debris the season brings now (spring .. winter blended), and its colour. */
	static float SeasonDebris(const FDateTime& Date, bool bSouthernHemisphere, FLinearColor& OutColor);

	/** The same for a season in quarters of the year from 1 March (spring whole at 0.5; a south half a year on, 2 more). */
	static float SeasonDebrisAt(double Quarter, FLinearColor& OutColor);

	/** The quarters the clock's season stands at: the date's, or its season override's (DreamWorld season + 0.5). */
	static double SeasonQuarter(const UDreamWorldSubsystem& Clock);

	/** Stop spawning; what is falling finishes. */
	void StopPrecipitation();

	/** The bolts alive now, newest last. */
	TArray<UNiagaraComponent*> GetBolts() const;

	/**
	 * How far the wind has carried the air at the view, cm: the wind summed frame by frame (so a change of wind never
	 * jumps it) over the wind's own time (still while the game is paused or the wind's time scale is 0), what the fog's
	 * noise drifts by (DDW_FogDrift).
	 */
	FVector2D GetFogDrift() const { return FogDrift; }

private:
	FVector2D FogDrift = FVector2D::ZeroVector;

	/** A lightning strike: draw its bolt if it is within reach. */
	UFUNCTION()
	void HandleLightningStrike(const FDreamLightningStrike& Strike);

	/** The newest bolt follows the flash; older ones fade out. */
	void UpdateBolts(const UDreamWeatherSubsystem& Weather, float DeltaTime);

	struct FBolt
	{
		TWeakObjectPtr<UNiagaraComponent> Effect;
		float Glow = 1.0f;
		float Age = 0.0f;
	};
	TArray<FBolt> Bolts;
	int32 BoltsDrawn = 0;

	struct FLayerState
	{
		FDreamWeatherFallPaths Paths;
		FVector PathOrigin = FVector::ZeroVector;
		FVector FallVelocity = FVector(0.0, 0.0, -900.0);
		uint32 UploadedGeneration = 0;
		float SinceUpload = 0.0f;
		float Idle = 0.0f;
		bool bActivated = false;
		/** Spawn the drops steady precipitation keeps in the air, at once, as soon as the effect runs. */
		bool bFillPending = false;
		/** How many drops the last fill spawned. */
		float FillCount = 0.0f;
		float DropRate = 0.0f;
		float SplashRate = 0.0f;
		/** How much of the dust is still in the air (the dust layer's particles fade with it). */
		float Presence = 0.0f;
	};

	void HandleWeatherFrame(UDreamWorldSubsystem& Clock, UDreamWeatherSubsystem& Weather, const FDreamWeatherSample& View, float DeltaTime);
	void UpdateLayer(int32 Index, const FDreamPrecipitationLayer& Layer, float Strength, UDreamWeatherSubsystem& Weather,
		const FVector& ViewLocation, const FVector& Forward, const FVector& Wind, float DeltaTime, float DropShare = 1.0f);
	void UpdateDebris(UDreamWorldSubsystem& Clock, float Strength, const FVector& ViewLocation);
	void UpdateDiamondDust(UDreamWorldSubsystem& Clock, const FDreamWeatherSample& View, const FVector& ViewLocation, float DeltaTime);
	/** The sky's height fog's volumetric scattering distribution by the weather's fog (FogForwardScattering). */
	void UpdateFogScattering(float Fog);
	UNiagaraComponent* EnsureEffect(int32 Index, const FDreamPrecipitationLayer& Layer, const FVector& ViewLocation);

	FLayerState States[NumLayers];

	/** Rain, snow (created when they first fall). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> Effects;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> DebrisEffect;
	float DebrisRate = 0.0f;
	uint32 DebrisUploaded = 0;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> DiamondDustEffect;
	float DiamondDust = 0.0f;
	float DiamondDustShown = 0.0f;
	float DiamondDustIdle = 0.0f;

	TWeakObjectPtr<UDreamWeatherSubsystem> WeatherSubsystem;
	FDelegateHandle FrameHandle;
	FDelegateHandle StoppedHandle;
};
