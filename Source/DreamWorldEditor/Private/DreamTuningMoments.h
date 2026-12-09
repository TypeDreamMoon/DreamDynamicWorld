// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamSkyLayerLook.h"
#include "DreamSkyTypes.h"

class ADreamSkyMomentVolume;
class UDreamSkyModifier;
class UDreamSkySubsystem;
class UWorld;

/** What the panel shows of the sky's moments beyond their rows: where a region's volume is, and a look dissolving. */
namespace DreamWorld::Tuning::Moments
{
	/** The moment volumes in World that bring Modifier (ADreamSkyMomentVolume::Modifier). */
	TArray<ADreamSkyMomentVolume*> VolumesOf(UWorld* World, const UDreamSkyModifier* Modifier);

	/** Selects those volumes in the level editor (the editor's own while a game plays) and moves the viewports to them.
	 *  How many it found. */
	int32 ShowVolumes(UWorld* World, const UDreamSkyModifier* Modifier);

	/** What the Looks card says under a layer's look: what a moment makes of it, and a dissolve under way. */
	struct FLookLine
	{
		/** The moment whose look the layer is drawn in (none: the style's). */
		FName Moment;
		/** The layer's look as the card's choices have it (UDreamSkySubsystem::GetLayerLook). */
		EDreamSkyLayerLook Now = EDreamSkyLayerLook::AsStyle;
		/** The looks drawn, dissolving from and to (unset: the style's own). */
		TOptional<EDreamSkyCloudLook> From;
		TOptional<EDreamSkyCloudLook> To;
		/** How far the dissolve is, 0..1 (1: none under way). */
		float Mix = 1.0f;
	};

	/** "Now Painted, from the moment X", and "Dissolving from Y to Z, n%" while Mix is under 1 and the two looks differ;
	 *  empty with neither. */
	FText DescribeLookLine(const FLookLine& Line);

	/** The line as the sky stands now. */
	FLookLine LookLineOf(const UDreamSkySubsystem& Sky, EDreamSkyLayer Layer);
}
