// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "DreamWeatherFXSettings.generated.h"

class UNiagaraSystem;

/**
 * How rain or sleet looks: streaks along the way it falls, splashes where it lands. Given to its effect every frame
 * (User.DropWidth / StreakWidth, User.DropLength / StreakLength, User.SplashSize, User.Tint).
 */
USTRUCT(BlueprintType)
struct DREAMWEATHERFX_API FDreamStreakLook
{
	GENERATED_BODY()

	/** How wide a streak is, cm (wider than a real drop, so far streaks stay a pixel wide). */
	UPROPERTY(Config, EditAnywhere, Category = "Look", meta = (ClampMin = "0.1", UIMax = "20", Units = "cm"))
	float Width = 2.5f;

	/** How long a streak is, cm: the drop's fall blurred over the frame. */
	UPROPERTY(Config, EditAnywhere, Category = "Look", meta = (ClampMin = "1", UIMax = "300", Units = "cm"))
	float Length = 80.0f;

	/** How big a splash is where it lands, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Look", meta = (ClampMin = "0", UIMax = "100", Units = "cm"))
	float SplashSize = 22.0f;

	/** Its colour, lit by the sky (over 1 lifts it above the light round it); alpha how much of it shows. */
	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FLinearColor Color = FLinearColor(0.78f, 0.85f, 0.97f, 0.75f);
};

/** How snow looks: flakes drifting down, swaying (User.FlakeSize, User.Sway, User.Tint). */
USTRUCT(BlueprintType)
struct DREAMWEATHERFX_API FDreamFlakeLook
{
	GENERATED_BODY()

	/** How big a flake is, cm (larger than real flakes, so far ones still read). */
	UPROPERTY(Config, EditAnywhere, Category = "Look", meta = (ClampMin = "0.1", UIMax = "30", Units = "cm"))
	float Size = 5.0f;

	/** How fast a flake sways from side to side as it falls, cm/s. */
	UPROPERTY(Config, EditAnywhere, Category = "Look", meta = (ClampMin = "0", UIMax = "200"))
	float Sway = 35.0f;

	/** Its colour, lit by the sky; alpha how much of it shows. */
	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FLinearColor Color = FLinearColor(0.95f, 0.97f, 1.0f, 0.85f);
};

/** How hail looks: icy pellets, a little blurred as they fall (User.PelletSize, User.PelletStretch, User.Tint). */
USTRUCT(BlueprintType)
struct DREAMWEATHERFX_API FDreamPelletLook
{
	GENERATED_BODY()

	/** How big a pellet is, cm (larger than most hail, so far ones still read). */
	UPROPERTY(Config, EditAnywhere, Category = "Look", meta = (ClampMin = "0.1", UIMax = "30", Units = "cm"))
	float Size = 5.5f;

	/** A falling pellet's length over its width: its motion blur (1 = round). */
	UPROPERTY(Config, EditAnywhere, Category = "Look", meta = (ClampMin = "1", UIMax = "10"))
	float Stretch = 2.2f;

	/** Its colour, lit by the sky: over 1 keeps it icy white even under a dark sky; alpha how much of it shows. */
	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FLinearColor Color = FLinearColor(1.6f, 1.6f, 1.65f, 1.0f);
};

/** How blown dust looks: motes streaming past, and puffs of haze among them (User.MoteSize, User.PuffSize, User.Tint, User.PuffTint). */
USTRUCT(BlueprintType)
struct DREAMWEATHERFX_API FDreamDustLook
{
	GENERATED_BODY()

	/** How big a mote is, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Look", meta = (ClampMin = "0.1", UIMax = "30", Units = "cm"))
	float MoteSize = 3.0f;

	/** How big a puff of haze is, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Look", meta = (ClampMin = "10", UIMax = "3000", Units = "cm"))
	float PuffSize = 700.0f;

	/** The motes' colour; alpha how much of them shows. */
	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FLinearColor Color = FLinearColor(0.78f, 0.64f, 0.46f, 0.7f);

	/** The puffs' colour; alpha how thick they are. */
	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FLinearColor PuffColor = FLinearColor(0.72f, 0.60f, 0.44f, 0.12f);
};

/** One kind of precipitation: the effect that draws it, how much of it falls at full strength and how it falls. */
USTRUCT(BlueprintType)
struct DREAMWEATHERFX_API FDreamPrecipitationLayer
{
	GENERATED_BODY()

	/**
	 * The effect. Every frame it is given its fall paths (User.Paths, User.Starts, User.Normals: see
	 * DreamFallPath.dfm; a drop runs from its path's start to its end) and how many drops and splashes to spawn
	 * (User.DropRate, User.SplashRate).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem"))
	FSoftObjectPath System;

	/**
	 * Drops spawned per second at full strength. About this times the fall time are in the air at once (rain:
	 * some three seconds), which the effect's drop emitter must have room for.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation", meta = (ClampMin = "0", UIMax = "20000"))
	float DropsPerSecond = 10000.0f;

	/** Splashes spawned per second at full strength, if every path landed. */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation", meta = (ClampMin = "0", UIMax = "8000"))
	float SplashesPerSecond = 1500.0f;

	/** Fall speed in still air, cm/s. */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation", meta = (ClampMin = "10", UIMax = "2000"))
	float FallSpeed = 900.0f;

	/** Share of the wind's velocity the drops take: rain a little, snow most of it. */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation", meta = (ClampMin = "0", ClampMax = "1"))
	float WindDrift = 0.3f;

	/** The most the drops slant: sideways speed at most this times the fall speed (1 = 45 degrees). */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation", meta = (ClampMin = "0", UIMax = "4"))
	float MaxSlant = 0.8f;

	/**
	 * How much of the wind's deviation each drop takes (User.WindResponse; rain and freezing rain 1, sleet some 0.5, hail
	 * 0.05): the wind field's per-particle deviation goes by it.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation", meta = (ClampMin = "0", UIMax = "2"))
	float WindResponse = 1.0f;

	/**
	 * The most drops in the air at once: a little short of what the effect's drop emitter has room for (its
	 * PreAllocationCount: rain 40000, snow 65536, hail 32768, sleet 40000, dust 32768). The spawn rate is lowered so the
	 * drops in the air -- the rate times how long each lives (its fall, at most Lifetime) -- stay within it: a long fall
	 * (a high view, a slow snow) thins the fall rather than overflow the emitter.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation", meta = (ClampMin = "100"))
	int32 MaxParticles = 36000;

	/** How long a drop lives at the most, s: the effect's own lifetime (rain and hail 3, sleet 6, snow and dust 20). */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation", meta = (ClampMin = "0.1", Units = "s"))
	float Lifetime = 3.0f;
};

/**
 * Project Settings > DreamPlugin > Dream Weather Effects: the rain and snow drawn around the view, and the fall
 * paths they are drawn along.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Dream Weather Effects"))
class DREAMWEATHERFX_API UDreamWeatherFXSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDreamWeatherFXSettings();

	static const UDreamWeatherFXSettings* Get() { return GetDefault<UDreamWeatherFXSettings>(); }

	//~ UDeveloperSettings
	virtual FName GetCategoryName() const override { return TEXT("DreamPlugin"); }

	/** Draw rain and snow at all (in game worlds). */
	UPROPERTY(Config, EditAnywhere, Category = "General")
	bool bPrecipitation = true;

	/** Draw them in editor viewports too. */
	UPROPERTY(Config, EditAnywhere, Category = "General")
	bool bPrecipitationInEditor = true;

	/** Every local player's camera buffets in a strong wind, calmed indoors (UDreamWindCameraModifier). */
	UPROPERTY(Config, EditAnywhere, Category = "Wind")
	bool bWindCameraShake = true;

	UPROPERTY(Config, EditAnywhere, Category = "Precipitation")
	FDreamPrecipitationLayer Rain;

	UPROPERTY(Config, EditAnywhere, Category = "Precipitation")
	FDreamPrecipitationLayer Snow;

	/** Hail: pellets falling fast and hardly blown, bouncing where they land (NS_DreamHail). */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation")
	FDreamPrecipitationLayer Hail;

	/** Sleet: wet snow and ice pellets, slower than rain, blown about half as much as snow (NS_DreamSleet). */
	UPROPERTY(Config, EditAnywhere, Category = "Precipitation")
	FDreamPrecipitationLayer Sleet;

	/**
	 * Dust and sand blown along the ground: its paths run nearly flat downwind (FallSpeed is how fast motes settle,
	 * MaxSlant how flat they may go), so motes stream past outside and never blow indoors. Its strength is the Dust
	 * channel; the same paths carry the wind's debris.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Dust and Debris")
	FDreamPrecipitationLayer Dust;

	/**
	 * How each kind looks, given to its effect every frame (an effect of your own reads the same user parameters, and
	 * keeps its own where it has none of them).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FDreamStreakLook RainLook;

	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FDreamFlakeLook SnowLook;

	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FDreamPelletLook HailLook;

	/** Sleet: shorter, wider streaks than rain, and slush splashes. */
	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FDreamStreakLook SleetLook;

	UPROPERTY(Config, EditAnywhere, Category = "Look")
	FDreamDustLook DustLook;

	/**
	 * Debris in a strong wind (leaves, twigs, scraps): spawned on the dust layer's paths like the motes and carried by
	 * the wind field. Given User.Paths / User.Normals, User.DebrisRate (per second) and User.DebrisColor (the season's).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Dust and Debris", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem"))
	FSoftObjectPath WindDebris;

	/** Wind speed at the view (cm/s) where debris starts to fly, and where it is at its most. */
	UPROPERTY(Config, EditAnywhere, Category = "Dust and Debris")
	FVector2D DebrisWindSpeed = FVector2D(900.0, 2200.0);

	/** Pieces spawned per second at the most. */
	UPROPERTY(Config, EditAnywhere, Category = "Dust and Debris", meta = (ClampMin = "0", UIMax = "1000"))
	float DebrisPerSecond = 300.0f;

	/** How much debris each season has (spring, summer, autumn, winter): autumn leaves, a bare winter. */
	UPROPERTY(Config, EditAnywhere, Category = "Dust and Debris")
	FVector4f DebrisSeasonAmount = FVector4f(0.6f, 0.4f, 1.6f, 0.25f);

	/** The debris's colour in each season. */
	UPROPERTY(Config, EditAnywhere, Category = "Dust and Debris")
	FLinearColor DebrisSpring = FLinearColor(0.35f, 0.55f, 0.15f);

	UPROPERTY(Config, EditAnywhere, Category = "Dust and Debris")
	FLinearColor DebrisSummer = FLinearColor(0.25f, 0.45f, 0.12f);

	UPROPERTY(Config, EditAnywhere, Category = "Dust and Debris")
	FLinearColor DebrisAutumn = FLinearColor(0.75f, 0.42f, 0.10f);

	UPROPERTY(Config, EditAnywhere, Category = "Dust and Debris")
	FLinearColor DebrisWinter = FLinearColor(0.42f, 0.33f, 0.24f);

	/**
	 * Diamond dust: on a clear, still day of hard frost, ice crystals hang in the air round the view and flash where one
	 * turns its face to the sun and the eye (NS_DreamDiamondDust). Only in the open (not indoors, not under a roof), in
	 * the sun, under a clear sky with nothing falling. Given User.Rate, User.Intensity and User.SunDir.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Diamond Dust", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem"))
	FSoftObjectPath DiamondDust;

	/** The air temperature at the view (Celsius) where the crystals start to show, and where they are at their most. */
	UPROPERTY(Config, EditAnywhere, Category = "Diamond Dust")
	FVector2D DiamondDustTemperature = FVector2D(-5.0, -15.0);

	/** The cloud cover above which there are none (a little cloud thins them first). */
	UPROPERTY(Config, EditAnywhere, Category = "Diamond Dust", meta = (ClampMin = "0", ClampMax = "1"))
	float DiamondDustMaxCloud = 0.4f;

	/** Crystals spawned per second at the most (each lives some 5 s round the view). */
	UPROPERTY(Config, EditAnywhere, Category = "Diamond Dust", meta = (ClampMin = "0", UIMax = "10000"))
	float DiamondDustPerSecond = 3000.0f;

	/**
	 * How strongly a fog's droplets scatter light forward (the volumetric fog's scattering distribution, the
	 * Henyey-Greenstein g, -1..1) in a full fog: a fog's droplets send most of a lamp's light on in the way it was going,
	 * so in a fog at night each lamp wears a bright halo with its light's cone round it, rather than lighting the whole
	 * fog round it into a dome. The sky's height fog takes it as the weather's fog thickens (from its own setting, the
	 * engine's 0.2, in clear air); 0 leaves the height fog's own.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Fog", meta = (ClampMin = "0", ClampMax = "0.95"))
	float FogForwardScattering = 0.75f;

	/**
	 * How thick the fog actors' fog is for their Density: a Density of 1 is this much extinction per metre (0.04 sees some
	 * 75 m). It scales the fog of every fog actor drawn as a volume (DreamWeather.Fog.Volumetric 1).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Fog", meta = (ClampMin = "0.001", UIMax = "0.2"))
	float FogDensityScale = 0.04f;

	/** Fall paths kept per kind of precipitation. More = less visible repetition, more traces. */
	UPROPERTY(Config, EditAnywhere, Category = "Fall Paths", meta = (ClampMin = "16", UIMax = "8192"))
	int32 PathCount = 1024;

	/** Seconds to re-trace every path once (PathCount / this = line traces per second while it rains). */
	UPROPERTY(Config, EditAnywhere, Category = "Fall Paths", meta = (ClampMin = "0.1", UIMax = "5"))
	float PathRefreshSeconds = 1.0f;

	/** Paths land within this radius around the view, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Fall Paths", meta = (ClampMin = "100", UIMax = "10000"))
	float PathRadius = 3000.0f;

	/** 0 = all around the view .. 1 = mostly in front of it. */
	UPROPERTY(Config, EditAnywhere, Category = "Fall Paths", meta = (ClampMin = "0", ClampMax = "1"))
	float PathForwardBias = 0.6f;

	/** Height above the view where the paths start, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Fall Paths", meta = (ClampMin = "100", UIMax = "10000"))
	float PathStartHeight = 2500.0f;

	/** A path that hits nothing ends after falling this far below its start, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Fall Paths", meta = (ClampMin = "100", UIMax = "20000"))
	float PathMaxLength = 8000.0f;

	/** The channel the paths trace on: roofs, ground and canopies must block it. */
	UPROPERTY(Config, EditAnywhere, Category = "Fall Paths")
	TEnumAsByte<ECollisionChannel> PathChannel = ECC_Visibility;

	/** Seconds between hand-overs of the paths to the effects. */
	UPROPERTY(Config, EditAnywhere, Category = "Fall Paths", meta = (ClampMin = "0", UIMax = "1"))
	float UploadInterval = 0.1f;

	/** Draw a bolt where lightning strikes (the flash on the sky is drawn either way). */
	UPROPERTY(Config, EditAnywhere, Category = "Lightning")
	bool bLightningBolts = true;

	/**
	 * The bolt. It is given User.Start (the cloud base above the strike), User.End (the strike point on the ground),
	 * User.Seed (its shape) and, every frame, User.Glow (the flash's strokes, 0..1): see NS_DreamLightningBolt.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Lightning", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem"))
	FSoftObjectPath LightningBolt;

	/** Height above the ground where a bolt leaves the cloud, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Lightning", meta = (ClampMin = "1000", UIMax = "500000"))
	float BoltHeight = 120000.0f;

	/** Strikes further from the view than this draw no bolt, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Lightning", meta = (ClampMin = "0", UIMax = "5000000"))
	float BoltMaxDistance = 1500000.0f;
};
