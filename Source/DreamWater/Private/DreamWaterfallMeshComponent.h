// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "DreamWaterfallMeshComponent.generated.h"

struct FDreamWaterfallFrame
{
	FVector3f Wind = FVector3f::ZeroVector;
	float Width = 0.f;
	float Flight = 0.f;
	float Gravity = 980.f;
	float Speed = 0.f;
	float Discharge = 0.f;
	float Mist = 0.f;
	float Impact = 1.f;
	float Clock = 0.f;
	float Oldest = 1.f;
	float Youngest = 0.f;
	bool bFine = true;
	// A free sheet may reach its drawn end without hitting the assigned pool.
	// 水帘落到绘制终点时，接收潭未必仍在落点下方。
	bool HasImpact() const { return Discharge > .001f && Youngest < 1.f && Oldest >= 1.f && (Mist > 0.f || Impact > 0.f); }
	float Travel() const { return Speed * Flight; }
	float Height() const { return .5f * Gravity * Flight * Flight; }
};

/** Scene proxy owns a numerical copy; it never reads the actor or the world. */
UCLASS(NotBlueprintable)
class UDreamWaterfallMeshComponent final : public UMeshComponent
{
	GENERATED_BODY()
public:
	UDreamWaterfallMeshComponent();
	void Publish(const FDreamWaterfallFrame& Value);
	const FDreamWaterfallFrame& Frame() const { return State; }
	virtual int32 GetNumMaterials() const override { return 1; }
	virtual FBoxSphereBounds CalcBounds(const FTransform& Transform) const override;
	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual void SendRenderDynamicData_Concurrent() override;
private:
	FDreamWaterfallFrame State;
};
