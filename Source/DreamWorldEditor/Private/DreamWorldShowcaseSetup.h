// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UDreamSkyModifier;
class UDreamSkyStyle;

namespace DreamWorld::Setup
{
	inline const TCHAR* ShowcaseMapPackage = TEXT("/DreamDynamicWorld/Showcase/Maps/Lvl_DreamWorldShowcase");
	inline const TCHAR* ShowcaseDuskMapPackage = TEXT("/DreamDynamicWorld/Showcase/Maps/Lvl_DreamWorldShowcaseDusk");
	inline const TCHAR* ShowcaseDuskSequencePackage = TEXT("/DreamDynamicWorld/Showcase/LS_DreamWorldShowcaseDusk");
	inline const TCHAR* ShowcaseAuroraPackage = TEXT("/DreamDynamicWorld/Showcase/DSM_ShowcaseAurora");
	inline const TCHAR* ShowcaseHaloPackage = TEXT("/DreamDynamicWorld/Showcase/DSM_ShowcaseHalo");
	inline const TCHAR* ShowcaseNoctilucentPackage = TEXT("/DreamDynamicWorld/Showcase/DSM_ShowcaseNoctilucent");
	inline const TCHAR* ShowcaseMeteorsPackage = TEXT("/DreamDynamicWorld/Showcase/DSM_ShowcaseMeteors");
	inline const TCHAR* ShowcaseCloudPaintPackage = TEXT("/DreamDynamicWorld/Showcase/CP_ShowcaseClouds");
	inline const TCHAR* ShowcasePondPackage = TEXT("/DreamDynamicWorld/Showcase/Meshes/SM_DreamShowcasePond");
	/** The open sea, out past the horizon seen from 20 km up, bending away with the sky's planet. */
	inline const TCHAR* ShowcaseSeaPackage = TEXT("/DreamDynamicWorld/Showcase/Meshes/SM_DreamShowcaseSea");

	/**
	 * The showcase pond: its middle, its usual water level (cm), and how high its water can rise (its water body's brim):
	 * the water's mesh reaches out under the bank to where the bank stands that high, so the risen water still meets it.
	 */
	inline const FVector2D ShowcasePondCenter(900.0, -1100.0);
	constexpr double ShowcasePondLevel = -55.0;
	constexpr double ShowcasePondRise = 30.0;
	constexpr double ShowcasePondReach = 40.0;

	/** The clear basin in the sun (its caustics): its middle and its inner size (cm). */
	inline const FVector2D ShowcaseBasinCenter(2700.0, -1500.0);
	inline const FVector2D ShowcaseBasinSize(300.0, 200.0);

	/**
	 * The showcase's tornado, in the afternoon's storm: a spawner's (ADreamWindVortexSpawner) whose path crosses this
	 * point, 2.5 km east of the hut, heading north; it lives ShowcaseTornadoMinutes and is half way through its life at
	 * ShowcaseTornadoMidHour on the showcase's day (the schedule tour's storm), so its stages fall at fixed hours: forming
	 * at 14.074, touching down 14.14, moving on 14.2, roping out 14.317, breaking 14.328.
	 */
	inline const FVector2D ShowcaseTornadoPass(252450.0, 700.0);
	constexpr double ShowcaseTornadoMidHour = 14.2;
	constexpr float ShowcaseTornadoMinutes = 18.0f;

	/** The far land round the set (near hills 5-7.5 km out, mid mountains 12-16 km, a far range 24-30 km, to 2 km high). */
	inline const TCHAR* ShowcaseFarLandPackage = TEXT("/DreamDynamicWorld/Showcase/Meshes/SM_DreamShowcaseFarLand");
	inline const FVector2D ShowcaseFarCenter(2500.0, 0.0);

	/**
	 * The open horizon to the east: the far land's ranges give way between these azimuths (degrees clockwise from north,
	 * +X) and the land beyond some 700 m sinks under a still sea (ShowcaseSeaLevel, cm), out to the true horizon --
	 * for the sunrise over the sea, a storm's towers and the green flash.
	 */
	constexpr double ShowcaseOpenAzimuth0 = 60.0;
	constexpr double ShowcaseOpenAzimuth1 = 120.0;
	constexpr double ShowcaseSeaLevel = -150.0;

	/**
	 * The summer road: dark asphalt from the set's east edge 600 m straight out toward the open horizon, level at
	 * ShowcaseRoadLevel (cm) on land levelled for it, ending a little short of the shore (for the mirage).
	 */
	inline const TCHAR* ShowcaseRoadPackage = TEXT("/DreamDynamicWorld/Showcase/Meshes/SM_DreamShowcaseRoad");
	inline const FVector2D ShowcaseRoadStart(3300.0, 4000.0);
	constexpr double ShowcaseRoadLength = 60000.0;
	constexpr double ShowcaseRoadWidth = 700.0;
	constexpr double ShowcaseRoadLevel = -30.0;

	/**
	 * The showcase: everything the plugin does in one place, for looking it over as a whole. Rolling ground and a paved
	 * square under the surface materials (realistic) with toon props and a toon figure on it; a hut to step into (a
	 * doorway, a window), a porch before it found by a roof capture box; a pond, a window in the open, an irregular snow
	 * field, a grove (leaves to the rain), a campfire (warm air, no snow round it), crates the wind pushes and a storm that
	 * drifts through. The weather runs a short day: clear - cloudy - rain - storm - after the rain - snow - dust - a clear
	 * night with an aurora (a sky modifier). The dusk level is the same set with a level sequence playing: dusk into night
	 * as the clear sky turns to rain (the time and weather tracks), in cinematic mode.
	 *
	 * Built afresh every time (rerun Setup -WorldShowcase to take in what the plugin has gained since).
	 */
	bool BuildShowcaseMaps(UDreamSkyStyle* Style);

	/** Rebuild only the surrounding land and road against the saved ground, leaving both levels alone. */
	bool BuildShowcaseTerrain();

	/** The sample moments: sky modifiers a game plays (UDreamSkySubsystem::PlayMoment), holds in a sky moment volume or
	 *  puts on a sequence's sky track. */
	enum class EMomentSample : uint8
	{
		/** A quest done: a rainbow in the artistic tier (whatever the weather, placed for the picture), eight seconds, then
		 *  gone. */
		QuestRainbow,
		/** A memory: every layer of the sky in toon and the colours drawn back, dissolving in and out over two seconds;
		 *  held until let go. */
		Memory,
		/** A boss coming on: the sun eclipsed and held straight ahead of the view, a little up, the clock stopped
		 *  meanwhile; held until let go. */
		BossEclipse,
		Num
	};
	inline const TCHAR* MomentSamplePackages[] = {
		TEXT("/DreamDynamicWorld/Showcase/Moments/DSM_MomentQuestRainbow"),
		TEXT("/DreamDynamicWorld/Showcase/Moments/DSM_MomentMemory"),
		TEXT("/DreamDynamicWorld/Showcase/Moments/DSM_MomentBossEclipse"),
	};
	static_assert(UE_ARRAY_COUNT(MomentSamplePackages) == int32(EMomentSample::Num));

	/** Sets a modifier up as the sample moment is. */
	void FillMomentSample(UDreamSkyModifier& Modifier, EMomentSample Which);
	/** Writes the sample moments' assets afresh (Setup -MomentSamples). */
	bool BuildMomentSamples();
}
