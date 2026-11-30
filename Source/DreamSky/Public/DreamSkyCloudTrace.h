// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FSceneView;

#if WITH_DEV_AUTOMATION_TESTS

/**
 * For tests: told what the sky clouds' renderer draws as it sets its passes up (render thread), of every world. One at a
 * time; none by default, and none of it outside builds with automation tests.
 */
class IDreamSkyCloudTrace
{
public:
	virtual ~IDreamSkyCloudTrace() = default;

	/** A view's own clouds: where their rays start from, and whether it counts as standing over the layer's base. */
	virtual void OnView(const FSceneView& View, const FVector& From, bool bOverCloudBase) = 0;

	/**
	 * One of the things every view's clouds read (What: "near sun map", "far sun map", "storm proximity", "panorama",
	 * "ground shadow"), drawn in View's graph round a place (a sun map's: its middle, snapped to its texels).
	 */
	virtual void OnShared(const FSceneView& View, const TCHAR* What, const FVector& Round) = 0;

	/** Game thread: from now on (the rendering so far is finished first), null: none. */
	static DREAMSKY_API void Set(const TSharedPtr<IDreamSkyCloudTrace, ESPMode::ThreadSafe>& Trace);
};

#endif
