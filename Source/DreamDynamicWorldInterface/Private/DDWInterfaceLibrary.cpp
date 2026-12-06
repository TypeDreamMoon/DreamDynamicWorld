// Copyright DreamMoon. All Rights Reserved.

#include "DDWInterfaceLibrary.h"
#include "DreamDynamicWorldInterface.h"
#include "DreamWindPassThroughComponent.h"
#include "DreamWorldQuality.h"
#include "GameFramework/Actor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DDWInterfaceLibrary)

int32 UDDWInterfaceLibrary::GetInterfaceVersion()
{
	return DREAMDYNAMICWORLD_INTERFACE_VERSION;
}

int32 UDDWInterfaceLibrary::GetQualityLevel(EDDWQualityGroup Group)
{
	EDreamWorldQualityGroup Own = EDreamWorldQualityGroup::Sky;
	switch (Group)
	{
	case EDDWQualityGroup::Sky:       Own = EDreamWorldQualityGroup::Sky; break;
	case EDDWQualityGroup::Surface:   Own = EDreamWorldQualityGroup::Surface; break;
	case EDDWQualityGroup::Particles: Own = EDreamWorldQualityGroup::Particles; break;
	case EDDWQualityGroup::Fog:       Own = EDreamWorldQualityGroup::Fog; break;
	case EDDWQualityGroup::Wind:      Own = EDreamWorldQualityGroup::Wind; break;
	}
	return UDreamWorldQuality::GetLevel(Own);
}

FName UDDWInterfaceLibrary::GetPassWindTag()
{
	return UDreamWindPassThroughComponent::PassThroughTag;
}

void UDDWInterfaceLibrary::SetActorPassesWind(AActor* Actor, bool bPasses)
{
	if (!Actor)
	{
		return;
	}
	if (bPasses)
	{
		Actor->Tags.AddUnique(UDreamWindPassThroughComponent::PassThroughTag);
	}
	else
	{
		Actor->Tags.Remove(UDreamWindPassThroughComponent::PassThroughTag);
	}
}
