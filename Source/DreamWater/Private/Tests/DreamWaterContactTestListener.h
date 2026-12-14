// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamWaterInteraction.h"
#include "DreamWaterSurface.h"
#include "UObject/Object.h"
#include "DreamWaterContactTestListener.generated.h"

/** Bind the same reflected events as Blueprint. 用真实动态委托核对新旧事件和回调重入。 */
UCLASS(Transient)
class UDreamWaterContactTestListener : public UObject
{
	GENERATED_BODY()

public:
	TArray<FDreamWaterContactRecord> Legacy;
	TArray<FDreamWaterContactRecord> Records;
	TFunction<void()> AfterLegacy;
	TFunction<void()> AfterRecord;

	UFUNCTION()
	void HandleLegacy(ADreamWaterSurface* Surface, FVector Position, EDreamWaterContactMode Kind, float StrengthCm, bool bEntry)
	{
		FDreamWaterContactRecord& R = Legacy.AddDefaulted_GetRef();
		R.Surface = Surface;
		R.Position = Position;
		R.Kind = Kind;
		R.ImpulseCm = StrengthCm;
		R.bEntry = bEntry;
		if (AfterLegacy) { AfterLegacy(); }
	}

	UFUNCTION()
	void HandleContact(const FDreamWaterContactRecord& Contact)
	{
		Records.Add(Contact);
		if (AfterRecord) { AfterRecord(); }
	}
};
