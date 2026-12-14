// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DreamWaterfall.generated.h"

class ADreamWaterSurface;
class UDreamWaterfallMeshComponent;

/** Place the lip at the top, facing downstream (+X). Distances and speeds are in centimetres. */
UCLASS(Blueprintable, ClassGroup = (Dream), meta = (DisplayName = "Dream Waterfall"))
class DREAMWATER_API ADreamWaterfall : public AActor
{
	GENERATED_BODY()

public:
	ADreamWaterfall();

	/** Receiving water surface. Its height sets where the falling water lands. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Waterfall")
	TObjectPtr<ADreamWaterSurface> Basin;

	/** Optional source. When set, its local current sets the outflow speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Waterfall")
	TObjectPtr<ADreamWaterSurface> Upstream;

	/** Full width of the falling sheet at the lip, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Waterfall", meta = (Units = "cm", ClampMin = "10", ClampMax = "6000"))
	float Width = 550.f;

	/** Vertical distance to the pool in the absence of a receiver. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Waterfall", meta = (Units = "cm", ClampMin = "10", ClampMax = "20000"))
	float Drop = 680.f;

	/** Horizontal speed at the lip when no upstream surface supplies a current, in cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Waterfall", meta = (Units = "cm/s", ClampMin = "0", ClampMax = "2000"))
	float LipSpeed = 210.f;

	/** Zero cuts the supply, leaving the water in flight and the pool response to run out. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Waterfall", meta = (ClampMin = "0", ClampMax = "2"))
	float Flow = 1.f;

	/** Amount of fine spray around the base of the fall. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Waterfall", meta = (ClampMin = "0", ClampMax = "2"))
	float Mist = 1.f;

	/** Strength of the disturbance applied to the pool by falling water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Waterfall", meta = (ClampMin = "0", ClampMax = "2"))
	float Impact = .85f;

	/** Position at the centre of the active impact strip. */
	UFUNCTION(BlueprintPure, Category = "Dream Water")
	FVector GetLandingPoint() const;

	/** Sample the changing spray footprint for wet rocks, sound or gameplay. */
	UFUNCTION(BlueprintPure, Category = "Dream Water")
	float MistAt(FVector Position) const;

	/** Smoothly decaying wetness at the base; suitable for a rock material parameter. */
	UFUNCTION(BlueprintPure, Category = "Dream Water")
	float GetRockWetness() const { return Wetness; }

	/** The lip path is ballistic in game gravity. All distances are world cm. */
	static float FlightSeconds(float Height, float Gravity);
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Waterfall")
	TObjectPtr<UDreamWaterfallMeshComponent> Curtain;

	void Refresh(float DeltaSeconds);
	float Wetness = 0.f;
	float PulseAge = 0.f;
	int32 Pulse = 0;
	double Clock = 0.;
};
