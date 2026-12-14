// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DreamPlantPatch.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;

/** A small interactive meadow on a flat bed. The field itself is shared by all patches and
 * can drive other materials without this actor. Existing levels do not acquire a patch. */
UCLASS(meta = (DisplayName = "Dream Plant Patch"))
class DREAMSURFACE_API ADreamPlantPatch : public AActor
{
	GENERATED_BODY()

public:
	ADreamPlantPatch();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plants")
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Beds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plants")
	int32 Seed = 56012;

	/** Scale the number of grass tufts without moving the larger plants. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plants", meta = (ClampMin = "0", ClampMax = "1"))
	float GrassDensity = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plants")
	bool bCastPlantShadows = true;

	/** Applied to the palette only. BendBands is independent and off by default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plants")
	bool bToon = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plants", meta = (ClampMin = "0", ClampMax = "12"))
	int32 BendBands = 0;

	/** Number of leaves lying on the bed. A contact can kick a resting leaf into the wind. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plants", meta = (ClampMin = "0", ClampMax = "512"))
	int32 LitterCount = 160;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plants", meta = (ClampMin = "0", Units = "cm"))
	int32 MotionDistance = 5500;

	UFUNCTION(BlueprintCallable, Category = "Plants")
	void Rebuild();

	int32 GetAirborneCount() const { return Flying.Num(); }

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void PostRegisterAllComponents() override;
	virtual void PostUnregisterAllComponents() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void Kick(FVector At, FVector Velocity, float Radius, float Strength);

	struct FLeaf
	{
		int32 Index;
		FVector Speed;
		FVector Spin;
		float Age;
	};

	TArray<FLeaf> Flying;
	FRandomStream Kicks;

	UPROPERTY()
	TArray<TSoftObjectPtr<UStaticMesh>> Species;

	UPROPERTY()
	TSoftObjectPtr<UMaterialInterface> Parent;

	UPROPERTY()
	TSoftObjectPtr<UMaterialInterface> LowParent;
};
