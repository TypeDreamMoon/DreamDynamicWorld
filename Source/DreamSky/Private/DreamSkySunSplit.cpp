// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkySunSplit.h"
#include "DreamSkyModifier.h"
#include "DreamSkyModule.h"
#include "DreamSkySubsystem.h"
#include "DreamSkyTypes.h"
#include "DreamWorldSubsystem.h"

FVector DreamSky::SunSplit::Turn(const FVector& Direction, const FVector& From, const FVector& To)
{
	if (From == To)
	{
		return Direction;
	}
	return FQuat::FindBetweenNormals(From.GetSafeNormal(), To.GetSafeNormal()).RotateVector(Direction);
}

FVector DreamSky::SunSplit::PictureLight(const FDreamSkyLighting& Lighting, const FDreamCelestialState& Celestial)
{
	return Lighting.bMainLightIsMoon ? Lighting.MainLightDirection : Turn(Lighting.MainLightDirection, Celestial.SunDirection, Celestial.SunDiskDirection);
}

FVector DreamSky::SunSplit::AirLight(const FDreamSkyLighting& Lighting, const FDreamCelestialState& Celestial)
{
	return Lighting.bMainLightIsMoon ? Lighting.MainLightDirection : Turn(Lighting.MainLightDirection, Celestial.SunDirection, Celestial.AirSunDirection);
}

void DreamSky::SunSplit::WriteAirLight(UDreamWorldSubsystem& Clock, const FDreamSkyLighting& Lighting)
{
	// (DDW_MainLight's strength, as UDreamSkySubsystem::WriteParameters writes it.)
	const FVector L = AirLight(Lighting, Clock.GetCelestial());
	Clock.SetVectorParameter(DreamSky::Names::MPC_AirLight, FLinearColor(float(L.X), float(L.Y), float(L.Z),
		Lighting.MainLightIlluminance * (Lighting.bMainLightIsMoon ? 1.0f : Lighting.SunOvercastScale)));
}

float DreamSky::SunSplit::PictureAzimuth(const FDreamCelestialState& Celestial, float NorthYaw)
{
	return Celestial.SunDiskDirection == Celestial.SunDirection ? Celestial.SunAzimuth : float(DreamWorld::Celestial::AzimuthOf(Celestial.SunDiskDirection, NorthYaw));
}

void UDreamSkySubsystem::UpdateSunSplit(UDreamWorldSubsystem& Clock)
{
	using EWay = FDreamSunSplit::EWay;
	const float NorthYaw = Clock.GetCelestialSettings().NorthYaw;
	// (Where the view looks, as a bearing from north; without a view, north: as a held sun has it.)
	const float ViewBearing = Clock.HasViewRotation() ? float(Clock.GetViewRotation().Yaw) - NorthYaw : 0.0f;
	FDreamSunSplit Split;
	// (In the order they go on: the later, higher priority, over the earlier.)
	for (const FDreamSkyModifierView& View : GetModifierStack())
	{
		if (!View.Modifier || !View.Modifier->Settings.bOverride_SunSplit || View.Alpha <= 0.0f)
		{
			continue;
		}
		const FDreamSkySunSplit& Ways = View.Modifier->Settings.SunSplit;
		auto Add = [&Split, &View, ViewBearing](EWay Way, const FDreamSkySunWay& From)
		{
			if (From.Mode == EDreamSkySunFollow::Follow)
			{
				return;
			}
			FDreamSunSplit::FStep& Step = Split.Of(Way).AddDefaulted_GetRef();
			Step.bOffset = From.Mode == EDreamSkySunFollow::Offset;
			Step.Azimuth = From.Azimuth + (!Step.bOffset && From.Frame == EDreamSkySunFrame::FromView ? ViewBearing : 0.0f);
			Step.Elevation = From.Elevation;
			Step.Weight = View.Alpha;
		};
		Add(EWay::Picture, Ways.Picture);
		Add(EWay::SceneLight, Ways.SceneLight);
		Add(EWay::Air, Ways.CloudsFog);
	}
	Clock.SetSunSplit(Split);
}
