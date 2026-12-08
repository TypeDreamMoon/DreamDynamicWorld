// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace DDW::Interface
{
	/** Who registers the interface's parameters in the shared collection. */
	inline const FName ParameterOwner(TEXT("DreamDynamicWorldInterface"));

	/**
	 * DDW_Season, in the shared collection, each frame: x the season the interface reports (GetSeason, 0..4, overrides
	 * included), y how wet the ground is at the view, z its standing water, w its snow (0..1 each).
	 */
	inline const FName SeasonParameter(TEXT("DDW_Season"));
}
