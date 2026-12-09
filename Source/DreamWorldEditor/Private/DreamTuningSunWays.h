// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

class UDreamSkySubsystem;
class UDreamWorldSubsystem;
struct FDreamSkySunSplit;

/** The Moments page's sun ways (FDreamSkySunSplit): what each way does now, and a compass to see them on. */
namespace DreamWorld::Tuning::SunWays
{
	/** A line a way: the picture's, the scene light's, the clouds' and the fog's, each following or moved by which moment. */
	FText Describe(const UDreamWorldSubsystem& Clock, const UDreamSkySubsystem* Sky);

	/** What a modifier's SunSplit does, in a few words (empty while it parts nothing). */
	FText DescribeSplit(const FDreamSkySunSplit& Split);

	/** The moment on top that parts the sun's ways now (none while none does). */
	FName PartedBy(const UDreamSkySubsystem* Sky);

	/** Seen from above: the sun where the clock (or a held sun) has it, and its three ways round it; the horizon the rim. */
	TSharedRef<SWidget> MakeCompass(TAttribute<const UDreamWorldSubsystem*> Clock);
}
