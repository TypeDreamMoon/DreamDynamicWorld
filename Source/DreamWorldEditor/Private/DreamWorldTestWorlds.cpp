// Copyright DreamMoon. All Rights Reserved.

#include "DreamWorldTestWorlds.h"

#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

// The plugin's tests make and destroy a world each, a hundred and more in a run of a few seconds -- too quick for the
// engine's own garbage collection (once a minute) to come round. A destroyed world keeps its renderer scene until it is
// collected, and each scene holds some gigabytes of the GPU's reserved address space (the GPU scene's grow-only
// buffers): uncollected, a full run passes the RHI's budget (256 GB) and the device is lost. So after each of the
// plugin's tests that cleaned up a world, the garbage is collected, the scene with it.
namespace DreamWorld::TestWorlds
{
	static int32 WorldsCleaned = 0;
	static int32 WorldsCleanedAtStart = 0;
	static int32 Collections = 0;
	static FDelegateHandle StartHandle;
	static FDelegateHandle EndHandle;
	static FDelegateHandle CleanupHandle;

	static bool IsOurs(const FAutomationTestBase* Test)
	{
		return Test && Test->GetTestFullName().StartsWith(TEXT("Dream"));
	}

	void Register()
	{
		FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
		CleanupHandle = FWorldDelegates::OnWorldCleanup.AddLambda([](UWorld*, bool, bool) { ++WorldsCleaned; });
		StartHandle = Framework.OnTestStartEvent.AddLambda([](FAutomationTestBase*) { WorldsCleanedAtStart = WorldsCleaned; });
		EndHandle = Framework.OnTestEndEvent.AddLambda([](FAutomationTestBase* Test)
		{
			if (IsOurs(Test) && WorldsCleaned != WorldsCleanedAtStart && IsInGameThread() && !IsGarbageCollecting())
			{
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				++Collections;
			}
		});
	}

	void Unregister()
	{
		FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
		Framework.OnTestStartEvent.Remove(StartHandle);
		Framework.OnTestEndEvent.Remove(EndHandle);
		FWorldDelegates::OnWorldCleanup.Remove(CleanupHandle);
	}

	int32 CollectionCount()
	{
		return Collections;
	}
}

#else

namespace DreamWorld::TestWorlds
{
	void Register() {}
	void Unregister() {}
	int32 CollectionCount() { return 0; }
}

#endif
