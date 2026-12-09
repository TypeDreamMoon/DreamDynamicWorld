// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamWorldSunSplit.h"

struct FDreamCelestialState;
struct FDreamSkyLighting;
class UDreamWorldSubsystem;

/** The sun's ways as the sky reads them (FDreamSkySunSplit; UDreamSkySubsystem::UpdateSunSplit sets them on the clock). */
namespace DreamSky::SunSplit
{
	/**
	 * The main light as the picture has it: the light the rainbow, the glory, the halos and the pillar are drawn round. The
	 * moon by night; by day the sun light's direction (as the sky eases it) turned as far as the picture's sun is from the
	 * scene light's -- the very vector while they are one.
	 */
	FVector PictureLight(const FDreamSkyLighting& Lighting, const FDreamCelestialState& Celestial);

	/** The bearing of the picture's sun, degrees clockwise from north (the sun's own while they are one). */
	float PictureAzimuth(const FDreamCelestialState& Celestial, float NorthYaw);

	/** Direction turned by the turn that takes From to To (Direction itself while they are the same vector). */
	FVector Turn(const FVector& Direction, const FVector& From, const FVector& To);

	/** The main light the clouds and the air are lit by: as PictureLight, toward the clouds' and the air's sun. */
	FVector AirLight(const FDreamSkyLighting& Lighting, const FDreamCelestialState& Celestial);

	/** DDW_AirLight: DDW_MainLight's values with AirLight's direction (the very same values while the sun is one). */
	void WriteAirLight(UDreamWorldSubsystem& Clock, const FDreamSkyLighting& Lighting);

	/** What the console's DreamSky.SunSplit.* set, a way each (none: the modifiers' alone). */
	extern TOptional<FDreamSunSplit::FStep> Forced[int32(FDreamSunSplit::EWay::Num)];
}
