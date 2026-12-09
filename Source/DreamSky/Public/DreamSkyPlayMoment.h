// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "DreamSkySubsystem.h"
#include "DreamSkyPlayMoment.generated.h"

class UDreamSkyModifier;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDreamSkyMomentStep, UDreamSkyModifier*, Modifier);

/**
 * Plays a sky modifier for a while (UDreamSkySubsystem::PlayMoment) and tells of its run: faded in, fading out, ended.
 */
UCLASS(meta = (ExposedAsyncProxy = "Moment"))
class DREAMSKY_API UDreamSkyPlayMoment : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	/**
	 * Adds a sky modifier for a while: it fades in (over FadeInSeconds; below 0, its own), stays in full HoldSeconds
	 * (below 0: its own HoldSeconds; 0: until removed) and fades out by itself.
	 */
	UFUNCTION(BlueprintCallable, Category = "Dream Sky|Modifiers", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Play Sky Moment"))
	static UDreamSkyPlayMoment* PlayMoment(UObject* WorldContextObject, UDreamSkyModifier* Modifier, float HoldSeconds = -1.0f, float FadeInSeconds = -1.0f);

	/** It has faded in, in full. */
	UPROPERTY(BlueprintAssignable)
	FDreamSkyMomentStep FadedIn;

	/** It has begun to fade out: removed, or its hold over. */
	UPROPERTY(BlueprintAssignable)
	FDreamSkyMomentStep FadingOut;

	/** It has faded out and left the stack (at once when there is no sky to play it on). */
	UPROPERTY(BlueprintAssignable)
	FDreamSkyMomentStep Ended;

	virtual void Activate() override;

private:
	UFUNCTION()
	void OnStep(UDreamSkyModifier* InModifier, EDreamSkyMomentPhase Phase);
	void Finish();

	UPROPERTY()
	TObjectPtr<UDreamSkyModifier> Modifier;
	TWeakObjectPtr<UDreamSkySubsystem> Subsystem;
	float HoldSeconds = -1.0f;
	float FadeInSeconds = -1.0f;
	/** Kept from the garbage collector by the root, with no game instance to keep it (an editor world). */
	bool bRooted = false;
};
