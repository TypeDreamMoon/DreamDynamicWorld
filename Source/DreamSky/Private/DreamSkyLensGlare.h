// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ScreenPass.h"

class FRDGBuilder;
class FSceneView;
class UDreamSkyStyle;
class UDreamSkySubsystem;
class UDreamWorldSubsystem;
struct FDreamSkyDirecting;
struct FDreamSkyWhy;

namespace DreamSky::LensGlare
{
	/** What the game thread decided for the frame's glare from the bright points in the picture (FDreamSkyLensGlare). */
	struct FSettings
	{
		bool bEnabled = false;
		/** x how bright a point has to show (pre-exposed, 1 = white), y the soft knee over it (the same units), z the
		 *  brightest a point counts as. */
		FVector4f Threshold = FVector4f(4.0f, 2.0f, 200.0f, 0.0f);
		/** The spikes: x intensity (0: none), y length (a share of the view's height), z the first line's angle from upright
		 *  (rad), w how many lines through each point (half the spikes). */
		FVector4f Star = FVector4f(0.0f, 0.08f, 0.0f, 3.0f);
		/** The horizontal streak: x intensity (0: none), y length (a share of the view's width). */
		FVector4f Streak = FVector4f(0.0f, 0.25f, 0.0f, 0.0f);
		FVector4f StreakTint = FVector4f(1.0f, 1.0f, 1.0f, 0.0f);
		/** The light pillars: x intensity times the ice in the air (0: none), y how far up (a share of the view's height), z
		 *  how far down (of that). */
		FVector4f Pillar = FVector4f(0.0f, 0.3f, 0.35f, 0.0f);
		FVector4f PillarTint = FVector4f(1.0f, 1.0f, 1.0f, 0.0f);
		/** Toward the sun, w its drawn radius (rad): its disk is left out (it takes its own spikes in the flare's pass);
		 *  w 0: not left out. */
		FVector4f SunMask = FVector4f(0.0f, 0.0f, 1.0f, 0.0f);
	};

	/** The settings for this frame from the sky's style (game thread). */
	void MakeSettings(FSettings& Out, const UDreamSkyStyle& Style, const UDreamSkySubsystem& Sky, const UDreamWorldSubsystem& Clock);

	/** How bright the glare is drawn: the style's, or the console's (DreamSky.LensGlare) over it. 0: not drawn. */
	float Strength(const UDreamSkyStyle& Style);

	/**
	 * How much ice hangs in the air near the ground, 0..1: the cold with fog, snow or diamond dust, as the sun pillar's
	 * ice is told (FDreamSkySunPillar's thresholds; its high cloud is too far up for a street lamp's pillar). 0 with no
	 * weather.
	 */
	float IceNearGround(const UDreamSkyStyle& Style, const UDreamWorldSubsystem& Clock);

	/** How bright the light pillars are drawn now: the style's (or DreamSky.LightPillars over it) times the ice, as
	 *  Directed (the style's LightPillars.Directing in effect) has them, if given. */
	float PillarStrength(const UDreamSkyStyle& Style, const UDreamWorldSubsystem& Clock, const FDreamSkyDirecting* Directed = nullptr,
		FDreamSkyWhy* Why = nullptr);

	/** How many spikes an aperture of so many blades draws round a point: as many as its blades when even, twice as many
	 *  when odd (the spikes of opposite blades fall on each other only when they stand opposite). */
	int32 SpikeCount(int32 Blades);

	/** Taps a streak pass takes along its line (0..StreakTaps-1, a step apart). */
	constexpr int32 StreakTaps = 8;

	/** The falloff per texel of a streak Length texels long. */
	float StreakFalloff(float Length);

	/**
	 * The steps of a streak's passes one way, Length texels long: 1, 8, 64, 512 texels, as many as reach six lengths (at
	 * most four, out to 4095 texels). Taps 0..7 at each step reach every texel out once (its offset's digits in base 8),
	 * so the passes, multiplied, fall off along it exactly as one long blur would.
	 */
	TArray<float, TInlineAllocator<4>> StreakSteps(float Length);

	/** What a pass's weights come to (it is drawn normalised; times this, the point itself at 1). */
	float StreakPassSum(float Length, float Step);

	/** How bright a streak one way is Offset texels out from a point (itself 1), from its passes as drawn: 0 past their
	 *  reach. */
	float StreakResponse(float Length, int32 Offset);

	/** The bright points into a quarter-resolution texture, their spikes and streak from it, added over SceneColor
	 *  (DreamSkyLensGlare.usf). */
	void AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassTexture& SceneColor, const FSettings& Settings);
}
