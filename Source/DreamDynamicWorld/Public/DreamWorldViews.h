// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FSceneView;

namespace DreamWorld
{
	/**
	 * Whether a view of a world is one it is watched from: a player's (each one's in split screen, each eye's in VR) or an
	 * editor viewport's. What a view extension remembers of where the world is seen from goes by this.
	 *
	 * Captures are not: a scene capture (2D or cube), a planar reflection, a reflection capture, the sky light's. Their
	 * views are set up in the same extensions, for game worlds as game views (bIsGameView), and after the view that
	 * watches; and a cube capture's leaves its ViewLocation unset, whatever was in that memory. (A planar reflection's
	 * carries its parent's location, not the mirrored one: the view it reflects for has told it already.)
	 *
	 * Nor are orthographic views: the editor's stand at far-off points.
	 */
	DREAMDYNAMICWORLD_API bool IsWatchingView(const FSceneView& View);
}
