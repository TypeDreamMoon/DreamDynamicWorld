// Copyright DreamMoon. All Rights Reserved.

#include "DreamWorldTestVariables.h"

#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWorldTestVariablesTests
{
	constexpr TCHAR Name[] = TEXT("DreamWorld.Test.ScopedVariable");

	/** A console variable of its own for the test's length, at its default 1. */
	struct FOwnVariable
	{
		IConsoleVariable* Variable = nullptr;
		FOwnVariable()
		{
			Variable = IConsoleManager::Get().RegisterConsoleVariable(Name, 1, TEXT("Only while DreamWorld.TestVariables runs."), ECVF_Default);
		}
		~FOwnVariable()
		{
			IConsoleManager::Get().UnregisterConsoleObject(Name, false);
		}
	};

	EConsoleVariableFlags By(const IConsoleVariable* V)
	{
		return DreamWorld::Tests::FScopedVariables::SetByOf(V);
	}
}

// The guard the tests share: what a test sets is back as it was found once the guard goes, its value and the priority it
// had been set by (a test that set by code and put the value back by code left the quality levels shut out).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWorldTestVariablesTest, "DreamWorld.TestVariables", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamWorldTestVariablesTest::RunTest(const FString& Parameters)
{
	using namespace DreamWorldTestVariablesTests;
	using DreamWorld::Tests::FScopedVariables;
	const FOwnVariable Own;
	IConsoleVariable* V = Own.Variable;
	if (!TestNotNull(TEXT("the test's own variable"), V))
	{
		return false;
	}

	// Set by code, back to its default: the quality levels can set it again after.
	{
		FScopedVariables Variables;
		Variables.Set(Name, 5);
		TestEqual(TEXT("set: the value"), V->GetInt(), 5);
		TestEqual(TEXT("set: by code"), By(V), ECVF_SetByCode);
	}
	TestEqual(TEXT("gone: the default again"), V->GetInt(), 1);
	TestEqual(TEXT("gone: by the default again"), By(V), ECVF_SetByConstructor);
	V->Set(3, ECVF_SetByScalability);
	TestEqual(TEXT("then the quality levels take"), V->GetInt(), 3);

	// Found set by the levels: back to theirs, by them, after a set by the console and one by code.
	{
		FScopedVariables Variables;
		Variables.Set(V, 9, ECVF_SetByConsole);
		Variables.Set(V, 4);
		TestEqual(TEXT("the console's over code's"), V->GetInt(), 9);
	}
	TestEqual(TEXT("the levels' value again"), V->GetInt(), 3);
	TestEqual(TEXT("by the levels again"), By(V), ECVF_SetByScalability);

	// A test that returns early puts it back too.
	auto Early = [V]()
	{
		FScopedVariables Variables;
		Variables.Set(V, 7);
		if (V->GetInt() == 7)
		{
			return true;
		}
		Variables.Set(V, 8);
		return false;
	};
	TestTrue(TEXT("returned early"), Early());
	TestTrue(TEXT("returned early: as it was"), V->GetInt() == 3 && By(V) == ECVF_SetByScalability);

	// Held only (set some other way), one put back alone, and the report of those left.
	{
		FScopedVariables Variables;
		Variables.Hold(Name);
		V->Set(6, ECVF_SetByCode);
		Variables.Restore(Name);
		TestTrue(TEXT("held: back alone"), V->GetInt() == 3 && By(V) == ECVF_SetByScalability);
		Variables.Set(V, 2);
		Variables.Restore();
		TestEqual(TEXT("none left as the test set them"), Variables.NotRestored(), FString());
		Variables.Set(V, 2);
		TestEqual(TEXT("set again after: held again"), V->GetInt(), 2);
	}
	TestTrue(TEXT("and back again"), V->GetInt() == 3 && By(V) == ECVF_SetByScalability);
	return true;
}

#endif
