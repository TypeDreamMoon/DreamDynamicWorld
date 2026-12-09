// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamSkyModifier.h"
#include "DreamSkySubsystem.h"
#include "UObject/Object.h"
#include "DreamSkyMomentTestListener.generated.h"

/** Writes down the sky's moment steps for the automation tests (dynamic delegates need a UFUNCTION to bind). */
UCLASS(Transient)
class UDreamSkyMomentTestListener : public UObject
{
	GENERATED_BODY()

public:
	/** Each step heard, as "<modifier> <In|Out|End>", in order. */
	TArray<FString> Steps;

	UFUNCTION()
	void HandleMoment(UDreamSkyModifier* Modifier, EDreamSkyMomentPhase Phase)
	{
		const TCHAR* Word = Phase == EDreamSkyMomentPhase::FadedIn ? TEXT("In") : Phase == EDreamSkyMomentPhase::FadingOut ? TEXT("Out") : TEXT("End");
		Steps.Add(FString::Printf(TEXT("%s %s"), *GetNameSafe(Modifier), Word));
	}

	UFUNCTION()
	void HandleNodeIn(UDreamSkyModifier* Modifier) { Steps.Add(FString::Printf(TEXT("%s node In"), *GetNameSafe(Modifier))); }

	UFUNCTION()
	void HandleNodeOut(UDreamSkyModifier* Modifier) { Steps.Add(FString::Printf(TEXT("%s node Out"), *GetNameSafe(Modifier))); }

	UFUNCTION()
	void HandleNodeEnd(UDreamSkyModifier* Modifier) { Steps.Add(FString::Printf(TEXT("%s node End"), *GetNameSafe(Modifier))); }
};
