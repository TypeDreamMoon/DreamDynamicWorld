// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyLayerLook.h"

EDreamSkyLayerLook FDreamSkyLayerLooks::Get(EDreamSkyLayer Layer) const
{
	switch (Layer)
	{
	case EDreamSkyLayer::Dome: return Dome;
	case EDreamSkyLayer::Clouds: return Clouds;
	case EDreamSkyLayer::FlatClouds: return FlatClouds;
	case EDreamSkyLayer::Stars: return Stars;
	case EDreamSkyLayer::Aurora: return Aurora;
	case EDreamSkyLayer::LensFlare: return LensFlare;
	case EDreamSkyLayer::SunMoon: return SunMoon;
	case EDreamSkyLayer::Optics: return Optics;
	default: return EDreamSkyLayerLook::AsStyle;
	}
}

void FDreamSkyLayerLooks::Set(EDreamSkyLayer Layer, EDreamSkyLayerLook Look)
{
	switch (Layer)
	{
	case EDreamSkyLayer::Dome: Dome = Look; break;
	case EDreamSkyLayer::Clouds: Clouds = Look; break;
	case EDreamSkyLayer::FlatClouds: FlatClouds = Look; break;
	case EDreamSkyLayer::Stars: Stars = Look; break;
	case EDreamSkyLayer::Aurora: Aurora = Look; break;
	case EDreamSkyLayer::LensFlare: LensFlare = Look; break;
	case EDreamSkyLayer::SunMoon: SunMoon = Look; break;
	case EDreamSkyLayer::Optics: Optics = Look; break;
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
