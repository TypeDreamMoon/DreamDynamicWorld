// Copyright DreamMoon. All Rights Reserved.

#include "DreamWindPassThroughComponent.h"
#include "DreamWindMoverComponent.h"
#include "GameFramework/Actor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamWindPassThroughComponent)

const FName UDreamWindPassThroughComponent::PassThroughTag(TEXT("DreamWind.PassThrough"));

namespace DreamWindPassThroughRules
{
	static TArray<TPair<FDelegateHandle, TFunction<bool(const AActor&)>>>& All()
	{
		static TArray<TPair<FDelegateHandle, TFunction<bool(const AActor&)>>> Rules;
		return Rules;
	}
}

UDreamWindPassThroughComponent::UDreamWindPassThroughComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bWantsInitializeComponent = false;
}

bool UDreamWindPassThroughComponent::IsPassThrough(const AActor* Actor)
{
	if (!Actor)
	{
		return false;
	}
	if (Actor->ActorHasTag(PassThroughTag))
	{
		return true;
	}
	if (Actor->FindComponentByClass<UDreamWindPassThroughComponent>() || Actor->FindComponentByClass<UDreamWindMoverComponent>())
	{
		return true;
	}
	for (const TPair<FDelegateHandle, TFunction<bool(const AActor&)>>& Rule : DreamWindPassThroughRules::All())
	{
		if (Rule.Value(*Actor))
		{
			return true;
		}
	}
	return false;
}

FDelegateHandle UDreamWindPassThroughComponent::AddRule(TFunction<bool(const AActor&)> Rule)
{
	check(IsInGameThread());
	const FDelegateHandle Handle(FDelegateHandle::GenerateNewHandle);
	DreamWindPassThroughRules::All().Emplace(Handle, MoveTemp(Rule));
	return Handle;
}

void UDreamWindPassThroughComponent::RemoveRule(FDelegateHandle Handle)
{
	check(IsInGameThread());
	DreamWindPassThroughRules::All().RemoveAll([Handle](const TPair<FDelegateHandle, TFunction<bool(const AActor&)>>& Rule) { return Rule.Key == Handle; });
}
