// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class ADreamSky;
class UDreamSkyStyle;
class UDreamWorldSubsystem;
struct FDreamSkyLighting;
struct FDreamSkyLook;

/**
 * The sky on the physical atmosphere (DreamAtmosphere): the style's air handed to the atmosphere, the physical sky read
 * back into the lighting and the look (the sun's light through the air, the ambient light, the fog's colour, the dome's
 * zenith and horizon for the sky light's capture and the clouds), the style's grade into the shared parameters, the sky
 * table onto the dome. As far as the grade's GradientBlend says, the style's own curves stay (all of them while the
 * atmosphere is not there: no renderer, the tables not built yet).
 */
namespace DreamSky::AtmosphereBridge
{
	/** The shared parameters the dome reads the grade from (DDW_SkyGrade0..3). */
	void RegisterParameters(FName Owner);

	/**
	 * After the style's weather (the lighting and the look as the style's curves have them, weather included): the
	 * physical sky in, as far as the grade says. Writes the grade parameters and binds the sky table to the dome.
	 */
	/** The dome's own colours and share of the gradient while it is in a look of its own (FDreamSkyLayerLooks::Dome). */
	struct FDomeOwn
	{
		bool bSet = false;
		FLinearColor Zenith = FLinearColor::Black;
		FLinearColor Horizon = FLinearColor::Black;
		FLinearColor Ground = FLinearColor::Black;
		float Share = 0.0f;
	};

	/**
	 * DomeGradient: the dome's own share of the gradient (0 the physical sky, 1 the style's gradient; below 0 the style's
	 * own), given in OutDome where the physical sky is drawn at all; everything else keeps the style's.
	 */
	void Apply(UDreamWorldSubsystem& Clock, ADreamSky& Sky, const UDreamSkyStyle& Style, FDreamSkyLighting& Lighting, FDreamSkyLook& Look,
		float DomeGradient = -1.0f, FDomeOwn* OutDome = nullptr);

	/** Sets a painted dome's painting on the dome's material (its own instance, made if need be). */
	void BindPainting(ADreamSky& Sky, UTexture* Painting);
}
