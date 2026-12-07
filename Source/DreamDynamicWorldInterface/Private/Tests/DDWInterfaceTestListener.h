// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "DDWInterfaceTypes.h"
#include "DDWInterfaceTestListener.generated.h"

class UDDWInterfaceSubsystem;

/** Counts the interface's events for the automation tests (dynamic delegates need a UFUNCTION to bind). */
UCLASS(Transient)
class UDDWInterfaceTestListener : public UObject
{
	GENERATED_BODY()

public:
	void Bind(UDDWInterfaceSubsystem* Interface);

	int32 Jumps = 0;
	int32 Strikes = 0;
	TArray<FDDWThunder> Thunders;
	FDDWLightning LastStrike;

	UFUNCTION()
	void HandleTimeJumped() { ++Jumps; }

	UFUNCTION()
	void HandleLightning(const FDDWLightning& Lightning) { ++Strikes; LastStrike = Lightning; }

	UFUNCTION()
	void HandleThunder(const FDDWThunder& Thunder) { Thunders.Add(Thunder); }
};
