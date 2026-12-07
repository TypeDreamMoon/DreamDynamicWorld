// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "DreamDynamicWorldInterface.h"
#include "DDWInterfaceProbeListener.generated.h"

/** Listens to the interface's events as a game's object would. */
UCLASS(Transient)
class UDDWInterfaceProbeListener : public UObject
{
	GENERATED_BODY()

public:
	int32 Strikes = 0;
	int32 Thunders = 0;

	UFUNCTION()
	void HandleLightning(const FDDWLightning& Lightning) { ++Strikes; }

	UFUNCTION()
	void HandleThunder(const FDDWThunder& Thunder) { ++Thunders; }
};
