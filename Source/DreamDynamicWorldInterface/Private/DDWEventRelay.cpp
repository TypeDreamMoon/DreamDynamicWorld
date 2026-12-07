// Copyright DreamMoon. All Rights Reserved.

#include "DDWEventRelay.h"
#include "DDWInterfaceSubsystem.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWorldSubsystem.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DDWEventRelay)

void UDDWEventRelay::Bind(UDDWInterfaceSubsystem& InOwner)
{
	Owner = &InOwner;
	UWorld* World = InOwner.GetWorld();
	if (UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr)
	{
		Clock->OnTimeJumped.AddUniqueDynamic(this, &UDDWEventRelay::HandleTimeJumped);
		Clock->OnHourChanged.AddUniqueDynamic(this, &UDDWEventRelay::HandleHourChanged);
		Clock->OnMinuteChanged.AddUniqueDynamic(this, &UDDWEventRelay::HandleMinuteChanged);
		Clock->OnDateChanged.AddUniqueDynamic(this, &UDDWEventRelay::HandleDateChanged);
		Clock->OnSunrise.AddUniqueDynamic(this, &UDDWEventRelay::HandleSunrise);
		Clock->OnSunset.AddUniqueDynamic(this, &UDDWEventRelay::HandleSunset);
		Clock->OnTimeEvent.AddUniqueDynamic(this, &UDDWEventRelay::HandleTimeEvent);
	}
	if (UDreamWeatherSubsystem* Weather = World ? World->GetSubsystem<UDreamWeatherSubsystem>() : nullptr)
	{
		Weather->OnWeatherChanged.AddUniqueDynamic(this, &UDDWEventRelay::HandleWeatherChanged);
		Weather->OnPrecipitationStarted.AddUniqueDynamic(this, &UDDWEventRelay::HandlePrecipitationStarted);
		Weather->OnPrecipitationStopped.AddUniqueDynamic(this, &UDDWEventRelay::HandlePrecipitationStopped);
		Weather->OnLightningStrike.AddUniqueDynamic(this, &UDDWEventRelay::HandleLightningStrike);
	}
}

void UDDWEventRelay::Unbind()
{
	UDDWInterfaceSubsystem* InOwner = Owner.Get();
	UWorld* World = InOwner ? InOwner->GetWorld() : nullptr;
	if (UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr)
	{
		Clock->OnTimeJumped.RemoveAll(this);
		Clock->OnHourChanged.RemoveAll(this);
		Clock->OnMinuteChanged.RemoveAll(this);
		Clock->OnDateChanged.RemoveAll(this);
		Clock->OnSunrise.RemoveAll(this);
		Clock->OnSunset.RemoveAll(this);
		Clock->OnTimeEvent.RemoveAll(this);
	}
	if (UDreamWeatherSubsystem* Weather = World ? World->GetSubsystem<UDreamWeatherSubsystem>() : nullptr)
	{
		Weather->OnWeatherChanged.RemoveAll(this);
		Weather->OnPrecipitationStarted.RemoveAll(this);
		Weather->OnPrecipitationStopped.RemoveAll(this);
		Weather->OnLightningStrike.RemoveAll(this);
	}
	Owner.Reset();
}

void UDDWEventRelay::HandleTimeJumped()
{
	if (UDDWInterfaceSubsystem* O = Owner.Get()) { O->OnTimeJumped.Broadcast(); }
}

void UDDWEventRelay::HandleHourChanged(int32 Hour)
{
	if (UDDWInterfaceSubsystem* O = Owner.Get()) { O->OnHourChanged.Broadcast(Hour); }
}

void UDDWEventRelay::HandleMinuteChanged(int32 Hour, int32 Minute)
{
	if (UDDWInterfaceSubsystem* O = Owner.Get()) { O->OnMinuteChanged.Broadcast(Hour, Minute); }
}

void UDDWEventRelay::HandleDateChanged(FDateTime Date)
{
	if (UDDWInterfaceSubsystem* O = Owner.Get()) { O->OnDateChanged.Broadcast(Date); }
}

void UDDWEventRelay::HandleSunrise()
{
	if (UDDWInterfaceSubsystem* O = Owner.Get()) { O->OnSunrise.Broadcast(); }
}

void UDDWEventRelay::HandleSunset()
{
	if (UDDWInterfaceSubsystem* O = Owner.Get()) { O->OnSunset.Broadcast(); }
}

void UDDWEventRelay::HandleTimeEvent(FName Name, float Hour)
{
	if (UDDWInterfaceSubsystem* O = Owner.Get()) { O->OnTimeEvent.Broadcast(Name, Hour); }
}

void UDDWEventRelay::HandleWeatherChanged(UDreamWeatherPreset* Previous, UDreamWeatherPreset* Current)
{
	if (UDDWInterfaceSubsystem* O = Owner.Get())
	{
		O->OnWeatherChanged.Broadcast(Previous ? Previous->GetFName() : NAME_None, Current ? Current->GetFName() : NAME_None);
	}
}

void UDDWEventRelay::HandlePrecipitationStarted()
{
	if (UDDWInterfaceSubsystem* O = Owner.Get()) { O->OnPrecipitationStarted.Broadcast(); }
}

void UDDWEventRelay::HandlePrecipitationStopped()
{
	if (UDDWInterfaceSubsystem* O = Owner.Get()) { O->OnPrecipitationStopped.Broadcast(); }
}

void UDDWEventRelay::HandleLightningStrike(const FDreamLightningStrike& Strike)
{
	if (UDDWInterfaceSubsystem* O = Owner.Get())
	{
		FDDWLightning Lightning;
		Lightning.Location = Strike.Location;
		Lightning.Intensity = Strike.Intensity;
		Lightning.Distance = Strike.Distance;
		Lightning.ThunderDelay = Strike.ThunderDelay;
		O->OnLightningStrike.Broadcast(Lightning);
		O->QueueThunder(Lightning);
	}
}
