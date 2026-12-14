// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamSnowPrintHistory.h"
#include "DreamWorldSharedTargets.h"
#include "UObject/WeakObjectPtr.h"

class FDreamSurfaceMapRenderer;
class UDreamSurfaceSubsystem;
class UDreamWeatherSubsystem;
class UDreamWorldSubsystem;
class UTextureRenderTarget2D;

/**
 * The surface maps a world keeps around the camera (game thread side): the near and far state maps and the cover map,
 * when to integrate them, and the shared material parameters that place them. Owned by UDreamSurfaceSubsystem.
 */
class FDreamSurfaceMaps
{
public:
	FDreamSurfaceMaps();
	~FDreamSurfaceMaps();

	/** Every weather frame, after the view's state. */
	void Update(UDreamSurfaceSubsystem& Surface, UDreamWorldSubsystem& Clock, UDreamWeatherSubsystem& Weather);

	/** The maps stop (the weather stopped, the surfaces are off): the materials fall back on the view's state. */
	void Stop(UDreamWorldSubsystem* Clock);

	/** Keeps the render targets alive. */
	void AddReferencedObjects(class FReferenceCollector& Collector);

	UTextureRenderTarget2D* GetNearMap() const { return Near.Target; }
	UTextureRenderTarget2D* GetFarMap() const { return Far.Target; }
	UTextureRenderTarget2D* GetNearIceMap() const { return Near.IceTarget; }
	UTextureRenderTarget2D* GetFarIceMap() const { return Far.IceTarget; }
	UTextureRenderTarget2D* GetNearHailMap() const { return Near.HailTarget; }
	UTextureRenderTarget2D* GetFarHailMap() const { return Far.HailTarget; }
	UTextureRenderTarget2D* GetCoverMap() const { return Cover; }
	UTextureRenderTarget2D* GetMaskMap() const { return Mask; }
	UTextureRenderTarget2D* GetTrailMap() const { return Trails; }
	FVector2D GetTrailCenter() const { return TrailCenter; }

	/** Remember an accepted snow contact across trail-map moves in this world. */
	bool RememberSnowPrint(const FVector& Location, float Radius, float Strength, const FVector2f& Sole,
		const FDreamSurfaceState& State, double WorldSeconds, bool bDeferred = false);
	/** A world origin change translates existing contacts by OldOrigin - NewOrigin, including their Z. */
	void ShiftSnowPrints(const FVector& Delta);
	void ClearSnowPrints();
	int32 GetSnowPrintCount() const { return SnowPrints.Num(); }

	bool HasMovingWater() const { return Trails && TrailCenter.X < 1.0e29 && FPlatformTime::Seconds() < WavesUntil; }
	FVector2D GetNearCenter() const { return Near.Center; }
	float GetNearExtent() const { return Near.Extent; }
	FVector2D GetFarCenter() const { return Far.Center; }
	float GetFarExtent() const { return Far.Extent; }

	/** Integrate every map afresh on the next update (console: DreamSurface.Remap). */
	void RequestIntegrate() { bIntegrateRequested = true; }

	/** Nothing in the maps is this world's any more (another world drew them): integrate and draw everything afresh. */
	void ForgetDrawn();

	/** Tests: the next cover draws fail, so many on the game thread (as with no target) and so many on the render thread. */
	void FailCoverDrawsForTest(int32 OnGameThread, int32 OnRenderThread)
	{
		CoverFailsOnGameThread = OnGameThread;
		CoverFailsOnRenderThread = OnRenderThread;
	}

	/** Tests: the next draws of the near and the far state maps fail on the render thread, so many of each. */
	void FailStateDrawsForTest(int32 OnNear, int32 OnFar)
	{
		Near.FailsForTest = OnNear;
		Far.FailsForTest = OnFar;
	}

	/** Maps drawn, and of them those that integrated (tests and stats). */
	uint32 GetDrawCount() const;
	uint32 GetIntegrateCount() const;

private:
	struct FMap
	{
		TObjectPtr<UTextureRenderTarget2D> Target;
		/** The ice, frost, rime and frozen water beside it. */
		TObjectPtr<UTextureRenderTarget2D> IceTarget;
		/** The hail lying beside it (x; the rest free). */
		TObjectPtr<UTextureRenderTarget2D> HailTarget;
		FVector2D Center = FVector2D(1.0e30, 1.0e30);
		float Extent = 0.0f;
		int64 Step = TNumericLimits<int64>::Min();
		double LastDraw = -1.0e30;
		bool bLive = false;
		/** Its integration was put off by a frame (the other map integrated in it): integrate next time. */
		bool bOwesIntegrate = false;
		/** An integration a slice of its steps a frame: how many slices, the next one, and what it integrates for. */
		int32 SliceCount = 0;
		int32 SliceNext = 0;
		int64 SliceStep = TNumericLimits<int64>::Min();
		FVector2D SliceCenter = FVector2D::ZeroVector;
		float SliceExtent = 0.0f;
		/** Its last draw handed to the renderer (FStateArgs::Serial), and the last failed one seen (integrated afresh). */
		uint32 Serial = 0;
		uint32 FailureSeen = 0;
		/** Tests: its draws to fail on the render thread. */
		int32 FailsForTest = 0;
	};

	/** bGameWorld: a game's world (the surface maps sized for the quality level, r.DreamSurface.Quality, once, here). */
	bool Resolve(bool bGameWorld);
	/** Draws a state map (bMayIntegrate false: a map whose integration is due waits a frame); true when it integrated. */
	bool DrawState(int32 Slot, FMap& Map, const FVector2D& Center, float Extent, bool bForce, bool bMayIntegrate, UDreamSurfaceSubsystem& Surface, UDreamWeatherSubsystem& Weather, double Now);
	/**
	 * Hands the renderer a state map's update at Center, Extent (bIntegrate: the whole steps first). StepEnd > 0: only the
	 * whole steps StepBegin .. StepEnd - 1, from what the step start holds (the map written only by the slice reaching
	 * the last step). False when the map's targets are missing.
	 */
	bool EnqueueState(int32 Slot, FMap& Map, const FVector2D& Center, float Extent, bool bIntegrate, int32 StepBegin, int32 StepEnd, UDreamSurfaceSubsystem& Surface);
	void DrawCover(UDreamWorldSubsystem& Clock, const FVector2D& Center, float Extent, double Now);
	void DrawTrails(UDreamSurfaceSubsystem& Surface, UDreamWorldSubsystem& Clock, const struct FDreamWeatherSample& View, double Now, bool bValidGround);

	/** The maps are shared by every world: this world draws them only while it owns them. */
	DreamWorld::SharedTargets::FWriter Writer;
	FMap Near;
	FMap Far;
	TObjectPtr<UTextureRenderTarget2D> Cover;
	TObjectPtr<UTextureRenderTarget2D> Mask;
	TObjectPtr<UTextureRenderTarget2D> Trails;
	FVector2D TrailCenter = FVector2D(1.0e30, 1.0e30);
	/** Translate the snap grid along with the map so a rebase never rounds a fraction of a texel. */
	FVector2D TrailGridOrigin = FVector2D::ZeroVector;
	double LastTrailDraw = -1.0e30;
	/** Real time until which the water in the puddles may still be moving (the trail map updates every frame till then). */
	double WavesUntil = -1.0e30;
	double LastTrailWorldSeconds = -1.0e30;
	double LastCoverCheckSeconds = -1.0e30;
	float LastTrailExtent = 0.0f;
	FIntPoint LastTrailResolution = FIntPoint::ZeroValue;
	FDreamSnowPrintHistory SnowPrints;
	/** Active snow ages at each footprint. The separate water simulation continues between these updates. */
	double LastSnowSync = -1.0e30;
	bool bHadSnowPrints = false;
	bool bDeferredSnow = false;
	bool bClearPrints = false;
	/** Where the cover and the mask maps were last drawn. */
	FVector2D CoverCenter = FVector2D(1.0e30, 1.0e30);
	float CoverExtent = 0.0f;
	double LastCoverDraw = -1.0e30;
	int32 LastRoofCaptures = -1;
	/** The last cover draw handed to the renderer (FCoverArgs::Serial), and the last failed one seen (drawn again). */
	uint32 CoverSerial = 0;
	uint32 CoverFailureSeen = 0;
	/** Tests: cover draws to fail on the game thread (as with no target) and on the render thread. */
	int32 CoverFailsOnGameThread = 0;
	int32 CoverFailsOnRenderThread = 0;
	double LastResolve = -1.0e30;
	TArray<FVector4f> LastZones;
	TArray<FVector4f> LastZoneTracks;
	int32 LastNumZones = 0;
	bool bIntegrateRequested = false;
	TSharedPtr<FDreamSurfaceMapRenderer, ESPMode::ThreadSafe> Renderer;
};
