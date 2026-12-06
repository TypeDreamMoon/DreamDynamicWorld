// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "DreamWeatherTypes.h"
#include "DDWEventRelay.generated.h"

class UDDWInterfaceSubsystem;
class UDreamWeatherPreset;

/** Listens to the plugin's own events (their signatures carry its own types) and passes them on in the interface's. */
UCLASS(Transient)
class UDDWEventRelay : public UObject
{
	GENERATED_BODY()

public:
	void Bind(UDDWInterfaceSubsystem& InOwner);
	void Unbind();

private:
	UFUNCTION() void HandleTimeJumped();
	UFUNCTION() void HandleHourChanged(int32 Hour);
	UFUNCTION() void HandleMinuteChanged(int32 Hour, int32 Minute);
	UFUNCTION() void HandleDateChanged(FDateTime Date);
	UFUNCTION() void HandleSunrise();
	UFUNCTION() void HandleSunset();
	UFUNCTION() void HandleTimeEvent(FName Name, float Hour);
	UFUNCTION() void HandleWeatherChanged(UDreamWeatherPreset* Previous, UDreamWeatherPreset* Current);
	UFUNCTION() void HandlePrecipitationStarted();
	UFUNCTION() void HandlePrecipitationStopped();
	UFUNCTION() void HandleLightningStrike(const FDreamLightningStrike& Strike);

	TWeakObjectPtr<UDDWInterfaceSubsystem> Owner;
};
