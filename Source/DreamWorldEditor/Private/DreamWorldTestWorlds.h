// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Collects the garbage after each of the plugin's tests that destroyed a world, so its renderer scene is let go of. */
namespace DreamWorld::TestWorlds
{
	void Register();
	void Unregister();
	/** How many times the garbage was collected after a test, this session. */
	int32 CollectionCount();
}
