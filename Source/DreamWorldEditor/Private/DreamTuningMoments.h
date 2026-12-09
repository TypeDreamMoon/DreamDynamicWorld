// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamSkyLayerLook.h"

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

	/** A layer's look dissolving now (a sky modifier's LookDissolveSeconds): from which, to which, how far; empty while it
	 *  is not. */
	FText DescribeDissolve(const UDreamSkySubsystem& Sky, EDreamSkyLayer Layer);
}
