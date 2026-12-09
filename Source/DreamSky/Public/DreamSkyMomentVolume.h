// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DreamSkyMomentVolume.generated.h"

class UBoxComponent;
class USphereComponent;
class UDreamSkyModifier;

/** The shape of a sky moment volume. */
UENUM(BlueprintType)
enum class EDreamSkyMomentShape : uint8
{
	Box,
	Sphere,
};

/** How a sky moment volume puts its modifier on the sky. */
UENUM(BlueprintType)
enum class EDreamSkyMomentTrigger : uint8
{
	/** As far as the view is in: in full inside, fading out over BlendDistance outside, gone beyond it. */
	Follow,
	/** Played once the view is inside (UDreamSkySubsystem::PlayMoment): it runs its fades and hold, the view leaving or
	 *  not. */
	PlayOnEnter,
};

/**
 * A place where the sky changes, and only the sky: a sky modifier held by where the view is (the volume's source in the
 * stack is Region). Unlike a weather zone it brings no weather with it.
 */
UCLASS(hideCategories = (Collision, Physics, Input, Replication, HLOD, Networking, LevelInstance, WorldPartition, DataLayers, Cooking))
class DREAMSKY_API ADreamSkyMomentVolume : public AActor
{
	GENERATED_BODY()

public:
	ADreamSkyMomentVolume();

	/** What the sky turns into here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moment")
	TObjectPtr<UDreamSkyModifier> Modifier;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moment")
	EDreamSkyMomentTrigger Trigger = EDreamSkyMomentTrigger::Follow;

	/** Only the first time in a play: following, until the view first leaves; played, the first entry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moment")
	bool bOnce = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape")
	EDreamSkyMomentShape Shape = EDreamSkyMomentShape::Box;

	/** Half the box's size, cm (times the actor's scale). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0", EditCondition = "Shape == EDreamSkyMomentShape::Box", EditConditionHides))
	FVector Extent = FVector(1000.0, 1000.0, 500.0);

	/** The sphere's radius, cm (times the actor's largest scale). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0", EditCondition = "Shape == EDreamSkyMomentShape::Sphere", EditConditionHides))
	float Radius = 1000.0f;

	/** Following: how far outside (cm) it fades out over. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0", EditCondition = "Trigger == EDreamSkyMomentTrigger::Follow"))
	float BlendDistance = 500.0f;

	/** How far in Location is, 0..1: 1 inside, easing to 0 over BlendDistance outside (a hard edge with none). */
	UFUNCTION(BlueprintPure, Category = "Moment")
	float WeightAt(const FVector& Location) const;

	/** How far outside the shape Location is, cm (0 inside). */
	float DistanceOutside(const FVector& Location) const;

	/** The volume's state in a play, kept by the sky (UDreamSkySubsystem). */
	bool bWasIn = false;
	bool bSpent = false;

	virtual void PostRegisterAllComponents() override;
	virtual void UnregisterAllComponents(bool bForReregister = false) override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

private:
	/** The shapes drawn in the editor: inside, and the blend's outer edge. */
	UPROPERTY(VisibleAnywhere, Category = "Shape")
	TObjectPtr<UBoxComponent> BoxInner;
	UPROPERTY(VisibleAnywhere, Category = "Shape")
	TObjectPtr<UBoxComponent> BoxOuter;
	UPROPERTY(VisibleAnywhere, Category = "Shape")
	TObjectPtr<USphereComponent> SphereInner;
	UPROPERTY(VisibleAnywhere, Category = "Shape")
	TObjectPtr<USphereComponent> SphereOuter;

	void UpdateShapes();
};
