// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DDWInterfaceTypes.h"
#include "DDWInterfaceLibrary.generated.h"

class AActor;

/** What of the interface needs no world. */
UCLASS()
class DREAMDYNAMICWORLDINTERFACE_API UDDWInterfaceLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** The interface's version at run time (DREAMDYNAMICWORLD_INTERFACE_VERSION of the plugin that runs). */
	UFUNCTION(BlueprintPure, Category = "DDW")
	static int32 GetInterfaceVersion();

	/** The quality level of a group, 0 low .. 4 cinematic. */
	UFUNCTION(BlueprintPure, Category = "DDW")
	static int32 GetQualityLevel(EDDWQualityGroup Group);

	/** The actor tag that lets the wind through an actor (trees along a street, railings, bushes): it casts no wind shadow. */
	UFUNCTION(BlueprintPure, Category = "DDW|Wind")
	static FName GetPassWindTag();

	/** Lets the wind through the whole actor, or not (adds or removes GetPassWindTag). Mark it before it streams in, or MarkObstaclesDirty its box after. */
	UFUNCTION(BlueprintCallable, Category = "DDW|Wind")
	static void SetActorPassesWind(AActor* Actor, bool bPasses);
};
