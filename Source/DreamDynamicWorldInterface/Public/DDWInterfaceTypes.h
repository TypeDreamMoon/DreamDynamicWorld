// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DDWInterfaceTypes.generated.h"

/** The groups the quality level is set by (0 low .. 4 cinematic each). */
UENUM(BlueprintType)
enum class EDDWQualityGroup : uint8
{
	/** The sky's clouds, light shafts, aurora and the rest of the sky. */
	Sky,
	/** The ground's wetness, snow and ice maps. */
	Surface,
	/** The weather's particles (rain, snow, dust, leaves). */
	Particles,
	/** The weather's volumetric fog. */
	Fog,
	/** The wind field. */
	Wind,
};

/** What left a footprint. The ground takes both alike. A wheel presses a longer strip of vegetation. */
UENUM(BlueprintType)
enum class EDDWDisturbanceKind : uint8
{
	Foot,
	Wheel,
};

/** Something registered with the interface, to unregister it with. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWHandle
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "DDW")
	int64 Id = 0;

	bool IsValid() const { return Id > 0; }
	bool operator==(const FDDWHandle& Other) const { return Id == Other.Id; }
	bool operator!=(const FDDWHandle& Other) const { return Id != Other.Id; }
	friend uint32 GetTypeHash(const FDDWHandle& Handle) { return ::GetTypeHash(Handle.Id); }
};

/** The date and time as the world's calendar tells it. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWDate
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "DDW") int32 Year = 1;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") int32 Month = 1;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") int32 Day = 1;
	/** 1 on the year's first day. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") int32 DayOfYear = 1;
	/** 0 the week's first day. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") int32 WeekDay = 0;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") int32 Hour = 0;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") int32 Minute = 0;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") FText MonthName;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") FText WeekDayName;
};

/** How much it is day, twilight and night (they add up to 1), from the sun's height. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWDayPhase
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Day = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Twilight = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Night = 0.0f;
};

/** The weather at a point. Everything 0..1 but the temperature. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWWeatherSample
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "DDW") float CloudCoverage = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float CloudDarkness = 0.0f;
	/** How hard it falls, whatever falls. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Precipitation = 0.0f;
	/** How much of what falls is snow. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float SnowRatio = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Rain = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Snow = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Hail = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Sleet = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float FreezingRain = 0.0f;
	/** What lands at the point itself: the fall times how open it is to the sky. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float RainHere = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float SnowHere = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float HailHere = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float SleetHere = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Fog = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Dust = 0.0f;
	/** The weather's windiness (the wind itself: SampleWind). */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Wind = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Lightning = 0.0f;
	/** Degrees Celsius. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Temperature = 15.0f;
	/** How wet the ground is (not the air: the air's humidity is not modelled). */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Wetness = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float SnowCover = 0.0f;
	/** How open the point is to the sky: 1 in the open, 0 under a roof. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Exposure = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") bool bSheltered = false;
};

/** The ground at a point, 0..1 each. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWSurfaceSample
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Wetness = 0.0f;
	/** Standing water: puddles, that grow while it rains and dry after. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Water = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Snow = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Dust = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Ice = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Frost = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Rime = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Hail = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Flooded = 0.0f;
};

/** The water at a point (a lake, a pond, a river the plugin's water bodies hold). */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWWater
{
	GENERATED_BODY()

	/** There is a water body here: the point is over or in its area. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") bool bWater = false;
	/** The surface's height, world cm. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float SurfaceHeight = 0.0f;
	/** How deep the point is under the surface, cm (0 above it, or below the bottom). */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Depth = 0.0f;
	/** The bottom's height, world cm. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float BottomHeight = 0.0f;
	/** 0 clear .. 1 as muddy as it gets. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Turbidity = 0.0f;
	/** The level against its usual one, cm (raised by rain, lowered by a dry spell). */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float LevelOffset = 0.0f;
};

/** The wind at a point. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWWindSample
{
	GENERATED_BODY()

	/** cm/s, world space. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") FVector Velocity = FVector::ZeroVector;
	/** cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Speed = 0.0f;
	/** Velocity / Speed, or the wind's heading when it is calm. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") FVector Direction = FVector(1.0, 0.0, 0.0);
	/** What the gusts multiply the speed by now (1 = the wind's own speed). */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Gust = 1.0f;
};

/** The world as it stands this frame, at the view where a value is a place's: everything most users read, in one go. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWWorldState
{
	GENERATED_BODY()

	/** A DreamDynamicWorld clock runs this world. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") bool bValid = false;
	/** Hours since midnight, 0..24. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float TimeOfDay = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") FDateTime DateTime;
	/** 0..4 (see UDDWInterfaceSubsystem::GetSeason). */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Season = 0.0f;
	/** Toward the sun. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") FVector SunDirection = FVector::UpVector;
	/** Degrees above the horizon. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float SunElevation = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") FDDWDayPhase DayPhase;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float CloudCoverage = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Precipitation = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Rain = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Snow = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Hail = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Sleet = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Fog = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Dust = 0.0f;
	/** Degrees Celsius. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Temperature = 15.0f;
	/** The global wind (no gusts, no terrain, no sources), cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") FVector WindVelocity = FVector::ZeroVector;
	/** How strong its gusts are (0 none; the gusts' factor itself: SampleWind). */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float WindGustStrength = 0.0f;
	/** The ground at the view, 0..1. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float ViewWetness = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float ViewWater = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float ViewSnow = 0.0f;
	/** cm. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float ViewSnowDepth = 0.0f;
	/** How much the view is indoors, 0..1. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float ViewInterior = 0.0f;
	/** The engine's frame it was taken on. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") int64 FrameNumber = 0;
};

/** A lightning strike, as it flashes. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWLightning
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "DDW") FVector Location = FVector::ZeroVector;
	/** 0..1. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Intensity = 1.0f;
	/** From the view, along the ground, cm. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Distance = 0.0f;
	/** Seconds until its thunder reaches the view (OnThunder then). */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float ThunderDelay = 0.0f;
};

/** A strike's thunder, as it reaches the view. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWThunder
{
	GENERATED_BODY()

	/** Where it struck. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") FVector Location = FVector::ZeroVector;
	/** 0..1: the strike's intensity, falling off to 0.15 of it at 15 km and silent beyond. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Loudness = 0.0f;
	/** From the view when it struck, along the ground, cm. */
	UPROPERTY(BlueprintReadOnly, Category = "DDW") float Distance = 0.0f;
};

/** A box that keeps the weather (and, near the view, the wind's eddies) out: an arcade, the space under a deck. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWShelterBox
{
	GENERATED_BODY()

	/** The box's centre and orientation (scale is not used). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FTransform Transform;
	/** Half size, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FVector Extent = FVector(300.0, 300.0, 200.0);
	/** Over how far outside the box the shelter fades out, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float FadeDistance = 100.0f;
	/** How much it keeps out, 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float Strength = 1.0f;
	/** Rain and snow do not land in it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") bool bWeather = true;
	/** The wind fluid is calm in it, near the view (the wind SampleWind gives is not: that is a room's). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") bool bWind = true;
};

/** A room: nothing falls in it, its air is still, and the weather is heard through its openings. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWRoom
{
	GENERATED_BODY()

	/** The room's centre and orientation (scale is not used). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FTransform Transform;
	/** Half size, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FVector Extent = FVector(300.0, 300.0, 150.0);
	/** Over how far inside its walls it becomes wholly indoors, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float FadeDistance = 80.0f;
	/** Rain and snow do not fall in it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") bool bWeather = true;
	/** Its air is still (in the wind SampleWind gives too). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") bool bWind = true;
};

/** A door or a window of a room. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWOpening
{
	GENERATED_BODY()

	/** Its centre, +X out of the room (scale is not used). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FTransform Transform;
	/** cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float Width = 120.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float Height = 220.0f;
	/** The wall's thickness through it, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float Depth = 60.0f;
	/** 0 shut .. 1 open. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float Openness = 1.0f;
	/** The air goes through it when open (a window of glass does not). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") bool bVentilate = true;
};

/** Something moving through the air (a person, a vehicle), as a capsule standing along Rotation's Z. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWMover
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FVector Location = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FRotator Rotation = FRotator::ZeroRotator;
	/** cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FVector Velocity = FVector::ZeroVector;
	/** cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float Radius = 40.0f;
	/** To the end of the capsule's straight part, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float HalfHeight = 50.0f;
	/** How hard its wake pulls the air along, as a fraction of its speed (a person 0.5, a vehicle 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float Push = 0.5f;
};

/** A footprint or a wheel's track on the ground. */
USTRUCT(BlueprintType)
struct DREAMDYNAMICWORLDINTERFACE_API FDDWDisturbance
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FVector Location = FVector::ZeroVector;
	/** cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float Radius = 50.0f;
	/** 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") float Strength = 1.0f;
	/** cm/s. Biases the direction plants lie in after the step. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") FVector Velocity = FVector::ZeroVector;
	/** A foot or a wheel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") EDDWDisturbanceKind Kind = EDDWDisturbanceKind::Foot;
	/** It packs snow and dust down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") bool bSnowAndDust = true;
	/** It stirs standing water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DDW") bool bPuddles = true;
};

/** Every frame, the movers nearest Center within Radius cm, at most Max of them, appended to Out (game thread). */
DECLARE_DELEGATE_FourParams(FDDWMoverProvider, const FVector& /*Center*/, float /*Radius*/, int32 /*Max*/, TArray<FDDWMover>& /*Out*/);
