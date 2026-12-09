// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CoreMisc.h"

namespace DreamWorld::Tests
{
	/**
	 * Console variables a test sets, put back as they were found when it goes out of scope (a test that fails or returns
	 * early too): the value and the priority it was set by. A variable set by code stays set by code otherwise, and the
	 * quality levels (set by scalability, a lower priority) can no longer change it in that editor.
	 */
	class FScopedVariables
	{
	public:
		FScopedVariables() = default;
		~FScopedVariables() { Restore(); }
		FScopedVariables(const FScopedVariables&) = delete;
		FScopedVariables& operator=(const FScopedVariables&) = delete;

		/** Sets one by name (null: there is none). */
		IConsoleVariable* Set(const TCHAR* Name, const TCHAR* Value, EConsoleVariableFlags SetBy = ECVF_SetByCode)
		{
			IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
			Set(Variable, Value, SetBy);
			return Variable;
		}
		IConsoleVariable* Set(const TCHAR* Name, int32 Value, EConsoleVariableFlags SetBy = ECVF_SetByCode)
		{
			return Set(Name, *LexToString(Value), SetBy);
		}
		IConsoleVariable* Set(const TCHAR* Name, float Value, EConsoleVariableFlags SetBy = ECVF_SetByCode)
		{
			return Set(Name, *LexToSanitizedString(Value), SetBy);
		}

		/** Sets one found already (none: nothing). */
		void Set(IConsoleVariable* Variable, const TCHAR* Value, EConsoleVariableFlags SetBy = ECVF_SetByCode)
		{
			if (Hold(Variable))
			{
				Variable->Set(Value, SetBy);
			}
		}
		void Set(IConsoleVariable* Variable, int32 Value, EConsoleVariableFlags SetBy = ECVF_SetByCode)
		{
			Set(Variable, *LexToString(Value), SetBy);
		}
		void Set(IConsoleVariable* Variable, float Value, EConsoleVariableFlags SetBy = ECVF_SetByCode)
		{
			Set(Variable, *LexToSanitizedString(Value), SetBy);
		}

		/** Holds one as it is now without setting it, for what the test sets by other ways (a command, the code under test). */
		bool Hold(IConsoleVariable* Variable)
		{
			if (Variable && !HeldList.ContainsByPredicate([Variable](const FHeld& H) { return H.Variable == Variable; }))
			{
				HeldList.Add({ Variable, Variable->GetString(), SetByOf(Variable) });
			}
			return Variable != nullptr;
		}
		IConsoleVariable* Hold(const TCHAR* Name)
		{
			IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
			Hold(Variable);
			return Variable;
		}

		/** Each back as it was found, the last held first; later sets are held again. */
		void Restore()
		{
			if (!IsEngineExitRequested())
			{
				for (int32 Index = HeldList.Num() - 1; Index >= 0; --Index)
				{
					Put(HeldList[Index]);
				}
			}
			Restored.Append(MoveTemp(HeldList));
			HeldList.Reset();
		}

		/** Only the one named back as it was found (one not held: nothing); a later set holds it again. */
		void Restore(const TCHAR* Name)
		{
			const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
			const int32 Index = HeldList.IndexOfByPredicate([Variable](const FHeld& H) { return H.Variable == Variable; });
			if (Variable && Index != INDEX_NONE)
			{
				if (!IsEngineExitRequested())
				{
					Put(HeldList[Index]);
				}
				Restored.Add(HeldList[Index]);
				HeldList.RemoveAt(Index);
			}
		}

		/** After Restore: the names of those not as they were found, "name: value by priority" (none, empty). */
		FString NotRestored() const
		{
			TArray<FString> Names;
			for (const FHeld& H : Restored)
			{
				if (H.Variable->GetString() != H.Value || SetByOf(H.Variable) != H.SetBy)
				{
					Names.Add(FString::Printf(TEXT("%s: %s by %s (was %s by %s)"), *IConsoleManager::Get().FindConsoleObjectName(H.Variable),
						*H.Variable->GetString(), GetConsoleVariableSetByName(SetByOf(H.Variable)), *H.Value, GetConsoleVariableSetByName(H.SetBy)));
				}
			}
			return FString::Join(Names, TEXT(", "));
		}

		static EConsoleVariableFlags SetByOf(const IConsoleVariable* Variable)
		{
			return EConsoleVariableFlags(Variable->GetFlags() & ECVF_SetByMask);
		}

	private:
		struct FHeld
		{
			IConsoleVariable* Variable = nullptr;
			FString Value;
			EConsoleVariableFlags SetBy = ECVF_SetByConstructor;
		};

		static void Put(const FHeld& H)
		{
			// (What was set at a higher priority than the variable's own is taken away, down to its own.)
			for (int32 Step = 0; Step < 8 && SetByOf(H.Variable) > H.SetBy; ++Step)
			{
				H.Variable->Unset(SetByOf(H.Variable));
			}
			if (H.Variable->GetString() != H.Value || SetByOf(H.Variable) != H.SetBy)
			{
				H.Variable->Set(*H.Value, H.SetBy);
			}
		}

		TArray<FHeld> HeldList;
		TArray<FHeld> Restored;
	};
}
