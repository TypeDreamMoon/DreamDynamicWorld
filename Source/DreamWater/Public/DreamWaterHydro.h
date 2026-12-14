// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "DreamWaterHydro.generated.h"

/** Dimensions at one spline point. Missing points keep the ordinary spline's values. */
USTRUCT(BlueprintType)
struct DREAMWATER_API FDreamWaterSection
{
	GENERATED_BODY()

	/** Full width in local cm, before component scaling. Zero inherits Width times the point's Y scale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "cm"))
	float Width = 0.f;

	/** Depth on the centreline in world cm. A positive value also overrides a terrain sample at this key. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "cm"))
	float Depth = 0.f;

	/** Multiplier on the signed discharge control FlowSpeed. Zero stops this section. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "-8", ClampMax = "8"))
	float SpeedScale = 1.f;

	/** Additional elevation above the spline, in surface-local cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (Units = "cm"))
	float Elevation = 0.f;

	/** Soft sand absorbs an incoming wave. Hard walls return part of its energy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", ClampMax = "1"))
	float BankReflection = 0.32f;
};
