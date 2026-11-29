// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DreamSkyLensSplash.generated.h"

class UDreamWorldSubsystem;

/** What lands on the lens (FDreamSkyLensSplash sets how each looks and lasts). */
UENUM(BlueprintType)
enum class EDreamLensSplash : uint8
{
	/** Splashed water: bends the picture behind it, runs down and dries. */
	Water,
	/** Mud: covers the picture, stays until the rain or ClearLens washes it off. */
	Mud,
	/** Snow: whitens and blurs the picture; melts into water in the warm. */
	Snow,
};

/** One splat on the lens. */
struct FDreamLensSplat
{
	EDreamLensSplash Kind = EDreamLensSplash::Water;
	/** Where on the view, 0..1 across and down. */
	FVector2f Where = FVector2f(0.5f, 0.5f);
	/** How big (a share of the view's height, its radius). */
	float Radius = 0.03f;
	/** How thick at first (0..1), how long it has been there and how long it lasts (s). */
	float Amount = 1.0f;
	float Age = 0.0f;
	float Life = 5.0f;
	/** Its own shape. */
	float Seed = 0.0f;
	/** Snow: how long it has been in the warm (s). */
	float Melting = 0.0f;
	/** The age (s) it starts to fade from (wiping it brings that forward). */
	float FadeFrom = 0.0f;

	/** How thick it shows now, 0..1: fading over the last part of its life. */
	float GetShown() const;
};

/**
 * Splashes on the camera's lens, for a game to throw: mud from a car's wheels, water from a wave or a footstep in a
 * puddle, a snowball. Each splash lands as a few splats scattered round a point on the view; they age as the style's
 * LensSplash says and are drawn over the finished picture. Kept per world; a cinematic frame or a jump of the clock
 * leaves them (they are events, not weather).
 */
UCLASS()
class DREAMSKY_API UDreamLensSplashSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** At most so many splats on the lens at once; a new splash pushes out the oldest. */
	static constexpr int32 MaxSplats = 32;

	UFUNCTION(BlueprintPure, Category = "Dream Sky|Lens", meta = (WorldContext = "WorldContextObject", DisplayName = "Get Dream Lens Splash"))
	static UDreamLensSplashSubsystem* Get(const UObject* WorldContextObject);

	/**
	 * Splashes the lens: Count splats of Kind scattered over Spread (a share of the view's height) round Where (0..1
	 * across and down the view), each about Size times a splat's own size (some 4.5% of the view's height), Amount thick.
	 */
	UFUNCTION(BlueprintCallable, Category = "Dream Sky|Lens", meta = (AdvancedDisplay = "Amount"))
	void Splash(EDreamLensSplash Kind, FVector2D Where = FVector2D(0.5, 0.5), float Size = 1.0f, int32 Count = 6, float Spread = 0.15f, float Amount = 1.0f);

	/**
	 * Splashes the lens from something in the world (a wheel in the mud, a foot in a puddle, a wave breaking): as hard as
	 * it is near the view (none past Reach, cm), landing on the view where it stands (or the edge toward it), more and
	 * bigger splats the harder. Nothing while it stands behind the view.
	 */
	UFUNCTION(BlueprintCallable, Category = "Dream Sky|Lens", meta = (AdvancedDisplay = "Strength"))
	void SplashFrom(EDreamLensSplash Kind, FVector WorldLocation, float Reach = 600.0f, float Strength = 1.0f);

	/** Wipes the lens (a wiper, a sleeve): every splat goes over Seconds (0: at once). */
	UFUNCTION(BlueprintCallable, Category = "Dream Sky|Lens")
	void ClearLens(float Seconds = 0.3f);

	/** How many splats are on the lens. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky|Lens")
	int32 GetSplatCount() const { return Splats.Num(); }

	const TArray<FDreamLensSplat>& GetSplats() const { return Splats; }

	/** Ages the splats by DeltaTime: water runs down and dries, snow melts in Temperature (C) above the style's, the rain
	 *  (Wetness 0..1) washes mud and snow off. */
	void Advance(float DeltaTime, float Temperature, float Wetness);

	//~ USubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	void Update(UDreamWorldSubsystem& Clock, float DeltaTime);
	void Add(EDreamLensSplash Kind, const FVector2f& Where, float Radius, float Amount);
	const struct FDreamSkyLensSplash* GetStyle() const;

	TArray<FDreamLensSplat> Splats;
	TWeakObjectPtr<UDreamWorldSubsystem> ClockSubsystem;
	FDelegateHandle TickHandle;
	FRandomStream Random = FRandomStream(0x5917);
};
