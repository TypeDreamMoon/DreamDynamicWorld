// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyPlayMoment.h"
#include "DreamSkyModifier.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

UDreamSkyPlayMoment* UDreamSkyPlayMoment::PlayMoment(UObject* WorldContextObject, UDreamSkyModifier* Modifier, float HoldSeconds, float FadeInSeconds)
{
	UDreamSkyPlayMoment* Action = NewObject<UDreamSkyPlayMoment>();
	Action->Modifier = Modifier;
	Action->Subsystem = UDreamSkySubsystem::Get(WorldContextObject);
	Action->HoldSeconds = HoldSeconds;
	Action->FadeInSeconds = FadeInSeconds;
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (World && World->GetGameInstance())
	{
		Action->RegisterWithGameInstance(World->GetGameInstance());
	}
	else
	{
		Action->AddToRoot();
		Action->bRooted = true;
	}
	return Action;
}

void UDreamSkyPlayMoment::Activate()
{
	UDreamSkySubsystem* Sky = Subsystem.Get();
	if (!Sky || !Modifier)
	{
		Ended.Broadcast(Modifier);
		Finish();
		return;
	}
	Sky->OnMoment.AddDynamic(this, &UDreamSkyPlayMoment::OnStep);
	Sky->PlayMoment(Modifier, HoldSeconds, FadeInSeconds);
}

void UDreamSkyPlayMoment::OnStep(UDreamSkyModifier* InModifier, EDreamSkyMomentPhase Phase)
{
	if (InModifier != Modifier)
	{
		return;
	}
	switch (Phase)
	{
	case EDreamSkyMomentPhase::FadedIn:
		FadedIn.Broadcast(Modifier);
		break;
	case EDreamSkyMomentPhase::FadingOut:
		FadingOut.Broadcast(Modifier);
		break;
	case EDreamSkyMomentPhase::Ended:
		Ended.Broadcast(Modifier);
		Finish();
		break;
	}
}

void UDreamSkyPlayMoment::Finish()
{
	if (UDreamSkySubsystem* Sky = Subsystem.Get())
	{
		Sky->OnMoment.RemoveDynamic(this, &UDreamSkyPlayMoment::OnStep);
	}
	if (bRooted)
	{
		RemoveFromRoot();
		bRooted = false;
	}
	SetReadyToDestroy();
}
