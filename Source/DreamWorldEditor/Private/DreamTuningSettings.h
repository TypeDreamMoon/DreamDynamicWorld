// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamSkyStyle.h"
#include "UObject/Object.h"
#include "DreamTuningSettings.generated.h"

/**
 * What the Dream World Panel remembers for whoever uses the editor, in their own editor settings: nothing of it is in the
 * project or an asset. (No UDeveloperSettings: those all go into Dream World Configs.)
 */
UCLASS(config = EditorPerProjectUserSettings)
class UDreamTuningSettings : public UObject
{
	GENERATED_BODY()

public:
	/** The settings with a star: "Member.Property" of the style, "DreamSky:..." of the sky, "SettingsClass:..." of the project. */
	UPROPERTY(config)
	TArray<FString> Favourites;

	/** The lens flare preset each style had last (by its path), for turning its flare on again. */
	UPROPERTY(config)
	TMap<FString, EDreamSkyLensFlarePreset> FlarePresets;

	/** The cards folded down to their title, by their name in the code (the style's member that holds their settings). */
	UPROPERTY(config)
	TArray<FString> CollapsedCards;

	/** The cards that show the level's overrides of their settings, by their name in the code. */
	UPROPERTY(config)
	TArray<FString> ShownOverrides;

	/** Writes them to the user's editor settings (only the class defaults are those; a test's own object stays in memory). */
	void Save()
	{
		if (HasAnyFlags(RF_ClassDefaultObject))
		{
			SaveConfig();
		}
	}
};
