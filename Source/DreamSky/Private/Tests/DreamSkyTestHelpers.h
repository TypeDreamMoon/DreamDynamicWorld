// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSkyTests
{
	/**
	 * A console variable the test sets, put back however the test is left: the value it had, at the priority it had it by.
	 * The test sets it at that priority too, so nothing of a higher one stays behind to shut out who sets it after.
	 */
	struct FKeptSetting
	{
		IConsoleVariable* Variable = nullptr;
		FString Was;
		EConsoleVariableFlags By = ECVF_SetByConstructor;
		explicit FKeptSetting(const TCHAR* Name)
			: Variable(IConsoleManager::Get().FindConsoleVariable(Name))
		{
			if (Variable)
			{
				Was = Variable->GetString();
				By = EConsoleVariableFlags(Variable->GetFlags() & ECVF_SetByMask);
			}
		}
		~FKeptSetting()
		{
			Set(*Was);
		}
		FKeptSetting(const FKeptSetting&) = delete;
		FKeptSetting& operator=(const FKeptSetting&) = delete;
		void Set(const TCHAR* Value)
		{
			if (Variable)
			{
				Variable->Set(Value, By);
			}
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
