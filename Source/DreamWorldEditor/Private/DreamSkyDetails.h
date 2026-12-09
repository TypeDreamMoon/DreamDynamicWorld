// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

class UDreamSkyModifier;
class UDreamSkySubsystem;

/** A Dream Sky's details: as they are, with a button over them that opens the Dream World Panel. */
class FDreamSkyDetails : public IDetailCustomization
{
public:
	static void Register();
	static void Unregister();

	virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override;
};

/**
 * A sky modifier's details, in three groups: what it does (its settings, each kind in its own group, and its priority),
 * its timing (the fades and the hold) and its post process; over them a button that plays it in the level open now.
 */
class FDreamSkyModifierDetails : public IDetailCustomization
{
public:
	/** The groups its settings are shown in. */
	enum class EGroup : uint8
	{
		Action,
		Timing,
		PostProcess,
	};

	/** How long a preview holds a modifier that holds until removed (its HoldSeconds 0). */
	static constexpr float PreviewHoldSeconds = 5.0f;

	static void Register();
	static void Unregister();

	/** The group a setting of the modifier (one of its own, not of its Settings) is shown in. */
	static EGroup GroupOf(FName Property);
	/** The name of a group of what it does, by the category its settings are given; empty for one it does not know. */
	static FText GroupName(FName Category);

	/** The sky subsystem a preview plays in: the game's while one is played in the editor, else the level's. */
	static UDreamSkySubsystem* GetPreviewSky();
	/** Plays the modifier in the level as a moment (UDreamSkySubsystem::PlayMoment): it fades in, holds for its own
	 *  HoldSeconds (PreviewHoldSeconds where it holds until removed) and fades out. Nothing is saved with the level.
	 *  While it is in effect there already, fades it out instead. Whether there was a sky to play it in. */
	static bool TogglePreview(UDreamSkyModifier* Modifier);
	/** Whether the modifier is in effect in the level now (fading in or out included). */
	static bool IsInEffect(const UDreamSkyModifier* Modifier);

	virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override;
};
