// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ScreenPass.h"

class FRDGBuilder;
class FSceneView;
struct FPostProcessMaterialInputs;

namespace DreamSky::Screen
{
	/**
	 * What the game thread decided for the frame's lens and the air before it (UDreamSkySubsystem::GetScreenWetness,
	 * GetScreenFrost, GetHeatHaze and GetRainbow, the style's ScreenDroplets, ScreenFrost, HeatHaze and Rainbow).
	 */
	struct FSettings
	{
		bool bEnabled = false;
		/** x wetness 0..1, y intensity, z drop size, w how far the drops bend the picture. */
		FVector4f Screen = FVector4f(0.0f, 1.0f, 1.0f, 1.0f);
		/** x how frosted 0..1, y intensity, z crystal size, w how far the frost blurs the picture. */
		FVector4f Frost = FVector4f(0.0f, 1.0f, 1.0f, 1.0f);
		/** rgb the frost's colour, w how far its crystals bend the picture. */
		FVector4f FrostTint = FVector4f(1.0f, 1.0f, 1.0f, 1.0f);
		/** The hot air's shimmer: x strength, y the band round the horizon (sine), z/w the distance (cm) it starts / is full. */
		FVector4f Haze = FVector4f(0.0f, 0.05f, 5000.0f, 60000.0f);
		/** x how fast it shimmers. */
		FVector4f HazeMotion = FVector4f(1.0f, 0.0f, 0.0f, 0.0f);
		/** The road mirage: x how much of it shows, y how far under the horizon (sine), z/w the distance (cm) it starts / is full. */
		FVector4f Mirage = FVector4f(0.0f, 0.01f, 8000.0f, 30000.0f);
		/** The rainbow: x strength, y the second bow's, z how patchy, w how wide its colours spread. */
		FVector4f Rainbow = FVector4f(0.0f, 0.43f, 0.4f, 1.0f);
		/** xyz away from the main light, w its illuminance (lux). */
		FVector4f RainbowAxis = FVector4f(0.0f, 0.0f, -1.0f, 0.0f);
		/** rgb the light's colour, w the faint ring inside a fine bow (of the bow). */
		FVector4f RainbowLight = FVector4f(1.0f, 1.0f, 1.0f, 0.0f);
		/** x/y the distance (cm) the rain that shows it starts / shows fully, z/w the fog's. */
		FVector4f RainbowRange = FVector4f(2000.0f, 25000.0f, 500.0f, 6000.0f);
		/** The rain it stands in: x in the air at the view (or fog), y 1 to ask the weather map the way it stands too, z the rain off the map. */
		FVector4f RainbowRain = FVector4f(1.0f, 0.0f, 0.0f, 0.0f);
		/** The weather map's placing (DDW_WeatherMap: xy offset (cm), z 1 / its size (cm), w 1 in use). */
		FVector4f RainMap = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
		/**
		 * The rain's height, for the rain the bow stands in on the map: y the cloud base (world cm) it falls from, z how far
		 * under it (cm) it thins out, w how much a cloud a view over the base looks down through hides the rain beyond (x,
		 * the view's height, is the view's own).
		 */
		FVector4f RainHeight = FVector4f(0.0f, 1.0e9f, 10000.0f, 0.0f);
		/** x how much colour the bows and the glory keep (the style's OpticsSaturation), y how much darker the sky between the bows. */
		FVector4f OpticsTone = FVector4f(1.0f, 0.15f, 0.0f, 0.0f);
		/** Their look dissolving: x the look it dissolves from, y how far (the share of the pixels in OpticsTone's z). */
		FVector4f OpticsDissolve = FVector4f(0.0f, 1.0f, 0.0f, 0.0f);
		/** The fogbow: x how fine the drops are (0 rain .. 1 fog), y where it is brightest (degrees), z how much wider than the rainbow, w how white. */
		FVector4f Fogbow = FVector4f(0.0f, 39.0f, 4.0f, 0.85f);
		/** The glory: x its strength on fog, y on the clouds below, z the first red ring's radius (degrees), w how far out its rings reach (radii). */
		FVector4f Glory = FVector4f(0.0f, 0.0f, 2.0f, 2.0f);
		/** xyz away from the main light, w its illuminance (lux). */
		FVector4f GloryAxis = FVector4f(0.0f, 0.0f, -1.0f, 0.0f);
		/** rgb the light's colour; x/y of GloryRange: the fog (cm along the view) it starts to show in / shows fully. */
		FVector4f GloryLight = FVector4f(1.0f, 1.0f, 1.0f, 0.0f);
		FVector4f GloryRange = FVector4f(500.0f, 5000.0f, 0.0f, 0.0f);
	};

	/** The clouds the sky cloud renderer drew below the view this frame (none when it is under their base or draws none). */
	struct FCloudsBelow
	{
		/** rgb their light, a the transmittance through them, one texel a ray, Downsample pixels apart from the view's rect. */
		FRDGTextureRef Color = nullptr;
		/** How far (cm) along each ray they stand; < 0 none. */
		FRDGTextureRef Depth = nullptr;
		int32 Downsample = 2;
	};

	/** Draws the rainbow, the glory, the hot air's shimmer, the drops and the frost over the finished picture (DreamSkyScreen.usf) into the pass's output. */
	FScreenPassTexture AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FSettings& Settings,
		const FCloudsBelow& Clouds = FCloudsBelow(), FRDGTextureRef RainMap = nullptr);
}
