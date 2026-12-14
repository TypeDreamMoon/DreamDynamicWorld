// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSprayComponent.generated.h"

/** One crest in a water-relative frame. The render thread sees no actors or simulation buffers. */
struct FDreamWaterSheet
{
	FDreamWaterCrest Crest;
	FVector3f Foot = FVector3f::ZeroVector;
	float Intensity = 0.f;
	float DistanceToBank = 0.f;
	float WaterDepth = 0.f;
	/** Nonzero only for wind-stripped crests. Keep their launch wind fixed during flight. */
	FVector2f Air = FVector2f::ZeroVector;
};

/** Transient spray from hulls, surf and gusts. It never contributes to depth or collision. */
UCLASS(Transient, NotBlueprintable)
class UDreamWaterSprayComponent final : public UMeshComponent
{
	GENERATED_BODY()

public:
	UDreamWaterSprayComponent();
	static constexpr int32 Limit = 64;
	void Publish(TArray<FDreamWaterSheet>&& NewSheets);
	int32 GetNumMaterials() const override { return 1; }
	FBoxSphereBounds CalcBounds(const FTransform& Transform) const override;
	FPrimitiveSceneProxy* CreateSceneProxy() override;
	void SendRenderDynamicData_Concurrent() override;

private:
	TArray<FDreamWaterSheet> Sheets;
	FBox LocalBox = FBox(ForceInit);
};
