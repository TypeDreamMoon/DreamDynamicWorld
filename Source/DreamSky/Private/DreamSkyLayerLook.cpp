// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyLayerLook.h"

EDreamSkyLayerLook FDreamSkyLayerLooks::Get(EDreamSkyLayer Layer) const
{
	switch (Layer)
	{
	case EDreamSkyLayer::Dome: return Dome;
	case EDreamSkyLayer::Clouds: return Clouds;
	default: return EDreamSkyLayerLook::AsStyle;
	}
}

void FDreamSkyLayerLooks::Set(EDreamSkyLayer Layer, EDreamSkyLayerLook Look)
{
	switch (Layer)
	{
	case EDreamSkyLayer::Dome: Dome = Look; break;
	case EDreamSkyLayer::Clouds: Clouds = Look; break;
	default: break;
	}
}

TOptional<EDreamSkyCloudLook> FDreamSkyLayerLooks::Resolve(EDreamSkyLayerLook Look, EDreamSkyCloudLook Sky)
{
	switch (Look)
	{
	case EDreamSkyLayerLook::FollowSky: return Sky;
	case EDreamSkyLayerLook::Toon: return EDreamSkyCloudLook::Toon;
	case EDreamSkyLayerLook::Realistic: return EDreamSkyCloudLook::Realistic;
	case EDreamSkyLayerLook::Painted: return EDreamSkyCloudLook::Painted;
	default: return {};
	}
}
