// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ScreenPass.h"
#include "DreamSkyStyle.h"
#include "DreamSkyTypes.h"

class FRDGBuilder;
class FSceneView;
class FTextureResource;
class UDreamSkyStyle;
class UDreamSkySubsystem;
class UDreamWorldSubsystem;

namespace DreamSky::LensFlare
{
	/**
	 * What the game thread decided for the frame's flare (FDreamSkyLensFlare, the look's scale, the console's), the sun's
	 * light leaking in from outside the view (FDreamSkyLensLeak) and the dirt it lights on the lens (FDreamSkyLensDirt).
	 */
	struct FSettings
	{
		bool bEnabled = false;
		/** Toward the sun's disk as the dome draws it (lifted near the horizon); w = the drawn disk's angular radius (rad). */
		FVector4f SunDirection = FVector4f(0.0f, 0.0f, 1.0f, 0.01f);
		/** How tall the disk shows of its width (squashed near the horizon): the flare measures it over that. */
		float SunSquash = 1.0f;
		/** x intensity (0: the flare in view is not drawn), y threshold, z preset (EDreamSkyLensFlarePreset), w the preset the
		 *  leak's ghosts are drawn in (0: none). */
		FVector4f Flare = FVector4f(0.0f, 1.0f, 0.0f, 0.0f);
		/** While the flare's look dissolves (a sky modifier's LookDissolveSeconds): x the preset it dissolves from, y how far it
		 *  is (1: no dissolve, the flare drawn in Flare's alone), z the preset the leak's ghosts dissolve from. */
		FVector4f FlareDissolve = FVector4f(0.0f, 1.0f, 0.0f, 0.0f);
		FVector4f Tint = FVector4f(1.0f, 1.0f, 1.0f, 1.0f);
		/** x the ghosts' brightness, y the halo's, z the halo's radius (times the preset's), w the colours' dispersion. */
		FVector4f Look = FVector4f(1.0f, 1.0f, 1.0f, 0.5f);
		/** The sun's own spikes and rays (FDreamSkyLensGlare): x the spikes' intensity, y the rays', z their length (a share of
		 *  the view's height), w how many spikes; 0 intensities: none. */
		FVector4f SunStar = FVector4f(0.0f, 0.0f, 0.35f, 6.0f);
		/** x the spikes' angle from upright (rad). */
		FVector4f SunStarShape = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
		/** The leak: x intensity (0: none), y veil, z ghosts, w arc. */
		FVector4f Leak = FVector4f(0.0f, 1.0f, 1.0f, 1.0f);
		/** x the leak's field past the view's edge, y the handover inside it (rad), z the dirt's field (rad), w how far the
		 *  leak parts the picture's colours (FDreamSkyLensLeak::Fringe; 0 none). */
		FVector4f LeakField = FVector4f(0.6f, 0.035f, 0.8f, 0.0f);
		/** The sun as the dome draws it, before the clouds the renderer draws and the exposure: rgb (its disk's radiance
		 *  times what reaches the lens past the scene and the flat clouds), w unused. */
		FVector4f LeakSun = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
		/** The dirt: x intensity (0: none), y its share with the sun straight ahead, z the procedural pattern's scale, w how
		 *  far it is water marks (0..1). */
		FVector4f Dirt = FVector4f(0.0f, 0.3f, 1.0f, 0.0f);
		/** rgb its tint; w 1 while it reads Texture, 2 while it reads WetTexture too. */
		FVector4f DirtTint = FVector4f(1.0f, 1.0f, 1.0f, 0.0f);
		FTextureResource* DirtTexture = nullptr;
		FTextureResource* WetTexture = nullptr;
		/** The ground shadow's texture (the clouds' transmittance toward the sun at their base) and where it lies (middle x, y
		 *  world cm, half its width cm), and the cloud layer's base (cm); null: the clouds are not the renderer's. */
		FTextureResource* CloudShadow = nullptr;
		FVector4f CloudShadowPlacement = FVector4f(0.0f, 0.0f, 1.0f, 0.0f);
		float CloudBase = 0.0f;
		/** DreamSky.LensFlare.Debug. */
		int32 Debug = 0;
	};

	/** Dir drawn LiftDegrees higher, the way the dome lifts a disk near the horizon for the air's refraction
	 *  (DSky_Refracted in DreamSkyStylized.ush; keep the two the same). */
	FVector LiftDirection(const FVector& Dir, float LiftDegrees);

	/**
	 * Where the sun's disk is drawn: the sun's direction lifted as the dome draws it (the shared parameter
	 * DDW_DiskRefraction the sky writes), so the flare, the glare and the leak stand on the disk the view sees, not
	 * half a degree under it at sunset. OutSquash: how tall the disk shows of its width (1 when not squashed).
	 */
	FVector SeenSunDirection(const UDreamWorldSubsystem& Clock, float* OutSquash = nullptr);

	/** The preset a flare of its own preset is drawn in, in a layer look (unset: the style's own): toon and painted stylized,
	 *  realistic not; never one where it has none. */
	EDreamSkyLensFlarePreset PresetFor(EDreamSkyLensFlarePreset Own, const TOptional<EDreamSkyCloudLook>& Look);

	/** The settings for this frame from the sky's style, look and lens state (game thread). */
	void MakeSettings(FSettings& Out, const UDreamSkyStyle& Style, const UDreamSkySubsystem& Sky, const UDreamWorldSubsystem& Clock);

	/** How bright the lens leak and the lens dirt are drawn: the style's, or the console's (DreamSky.LensLeak,
	 *  DreamSky.LensDirt) over it. 0: not drawn. */
	float LeakStrength(const UDreamSkyStyle& Style);
	float DirtStrength(const UDreamSkyStyle& Style);

	/**
	 * Measures the sun on screen in SceneColor and adds its flare, the leak and the lit dirt over it (DreamSkyLensFlare.usf);
	 * while the leak shows and fringes, parts the colours into a new texture. Returns what the picture is now.
	 */
	FScreenPassTexture AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassTexture& SceneColor, const FSettings& Settings);

	/**
	 * Where the sun stands for the lens, as the shader works it out (DSkyF_Leak in DreamSkyLensFlare.usf; keep the two
	 * the same): positions in the view's height units about its middle, x right, y down.
	 */
	struct FLeakGeometry
	{
		/** The sun's angle off the view's edge (rad; below 0 inside the view). */
		float Outside = 0.0f;
		/** Toward the sun across the view, and where that line leaves it. */
		FVector2f Direction = FVector2f(1.0f, 0.0f);
		FVector2f Edge = FVector2f(1.0f, 0.0f);
		/** Where the sun stands (far off along Direction behind the view), and where the ghosts are drawn from (the same in
		 *  view, held on the edge outside it). */
		FVector2f Sun = FVector2f::ZeroVector;
		FVector2f GhostSun = FVector2f::ZeroVector;
		/** 0 well inside the view .. 1 at the handover's end (the disk about to touch the edge): the flare's share is 1 - it. */
		float Handover = 0.0f;
		/** The leak's ghosts, veil and arc, and the dirt's light, by the angle (0..1, before their intensities). */
		float Ghosts = 0.0f;
		float Veil = 0.0f;
		float Arc = 0.0f;
		float Dirt = 0.0f;
	};

	/**
	 * Sun, Forward, Right, Up: world directions. ProjX / ProjY: the projection's ViewToClip[0][0] and [1][1]; Aspect: width
	 * over height. Field, Handover, DirtField: rad. DiskRadius: the sun's drawn radius (rad).
	 */
	FLeakGeometry EvaluateLeak(const FVector3f& Sun, const FVector3f& Forward, const FVector3f& Right, const FVector3f& Up, float ProjX, float ProjY,
		float Aspect, float DiskRadius, float Field, float Handover, float DirtField, float DirtAhead);
}
