// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RenderGraphResources.h"
#include <atomic>

class FTextureRenderTargetResource;
class FRDGBuilder;
class UTextureRenderTarget2D;

/**
 * Draws a surface map (DreamSurfaceMap.usf's StateCS) into its render target, and the cover map (CoverCS). Keeps, per
 * map, the state at the start of the current step in a structured buffer: an update that integrates writes it, the
 * ones between only add the part of the step gone by.
 */
class FDreamSurfaceMapRenderer : public TSharedFromThis<FDreamSurfaceMapRenderer, ESPMode::ThreadSafe>
{
public:
	struct FStateArgs
	{
		FTextureRenderTargetResource* Target = nullptr;
		/** The ice, frost, rime and frozen water beside it (the state's second half). */
		FTextureRenderTargetResource* IceTarget = nullptr;
		/** The hail lying beside it (the state's third part). */
		FTextureRenderTargetResource* HailTarget = nullptr;
		/**
		 * The wind's runtime terrain map, for the wind where the surface lies (snow and dust drift into its lees): its
		 * levels (DW_UnpackL1Level, w = 0: off), its params, and each level's derived map and top-surface heights.
		 */
		FVector4f WindL1Near = FVector4f::Zero();
		FVector4f WindL1Far = FVector4f::Zero();
		FVector4f WindL1Params = FVector4f::Zero();
		FTextureRenderTargetResource* WindL1NearDerived = nullptr;
		FTextureRenderTargetResource* WindL1FarDerived = nullptr;
		FTextureRenderTargetResource* WindL1NearHeight = nullptr;
		FTextureRenderTargetResource* WindL1FarHeight = nullptr;
		FVector2f Center = FVector2f::ZeroVector;
		float Extent = 12800.0f;
		/** Integrate the whole steps first (a step went by, the map moved, the zones changed). */
		bool bIntegrate = true;
		/**
		 * Integrating: only the whole steps StepBegin .. StepEnd - 1 (StepEnd 0: to the last), from what the step start
		 * holds when StepBegin > 0; the map is written only by the slice that reaches the last step.
		 */
		int32 StepBegin = 0;
		int32 StepEnd = 0;
		/** Four float4 per whole step (FDreamSurfaceMapSteps::Steps). */
		TArray<FVector4f> Steps;
		float StepHours = 0.25f;
		FVector4f PartialWeather = FVector4f::Zero();
		FVector4f PartialChannels = FVector4f::Zero();
		FVector4f PartialAir = FVector4f::Zero();
		FVector4f PartialKinds = FVector4f::Zero();
		/** How the air cools with height and the height the steps are at (FDreamSurfaceMapSteps::AirLapse). */
		FVector2f AirLapse = FVector2f::ZeroVector;
		float PartialHours = 0.0f;
		FVector4f Rates[6];
		FVector2f PrecipitationGate = FVector2f::ZeroVector;
		/** NumZones records of five float4 (DreamSurfaceMap.usf), lowest priority first, then the polygons' points. */
		TArray<FVector4f> Zones;
		int32 NumZones = 0;
		/** When integrating: per zone, per whole step, its footprint's centre (xy) and strength (z) at the step's start. */
		TArray<FVector4f> ZoneTracks;
		/** The water bodies over each whole step, then the step in progress (FDreamSurfaceMapSteps::Floods). */
		TArray<FVector4f> Floods;
		int32 NumFloodBodies = 0;
		/** The box (min x, y, max x, y) every water body's area lies in over all the blocks of Floods. */
		FVector4f FloodBounds = FVector4f(1.0e30f, 1.0e30f, -1.0e30f, -1.0e30f);
		/** Where the integral steps the hail's part (DreamSurfaceMap.usf's HailWork; FDreamSurfaceMaps works it out): all of it by default. */
		uint32 HailWork = 0x80000000u;
		/** Bit i: zone i (of the first eight) stands still over the steps, its shape at a texel worked out once. */
		uint32 StaticZones = 0;
		/** Which draw of its map this is (GetStateDrawnSerial, GetStateFailedSerial); and, for tests, a draw that fails as
		 *  one whose targets cannot be written does. */
		uint32 Serial = 0;
		bool bFailForTest = false;
	};

	struct FCoverArgs
	{
		FTextureRenderTargetResource* Target = nullptr;
		FVector2f Center = FVector2f::ZeroVector;
		float Extent = 12800.0f;
		/** The wind's terrain map (null: none) and its DW_UnpackTerrain vectors. */
		FTextureRenderTargetResource* Terrain = nullptr;
		FVector4f TerrainParams[3];
		/** The wind's runtime terrain map's near level (DW_UnpackL1Level; w = 0: none) and its height map. */
		FVector4f L1Level = FVector4f::Zero();
		FTextureRenderTargetResource* L1Height = nullptr;
		/** How far around a texel the ground's lows are judged (cm). */
		float LowRadius = 300.0f;
		/** Three float4 per shelter box. */
		TArray<FVector4f> Shelters;
		/** Up to four roof captures: their depth targets and three float4 each (DreamSurfaceMap.usf). */
		TArray<FTextureRenderTargetResource*, TInlineAllocator<4>> RoofTargets;
		TArray<FVector4f> Roofs;
		/** The mask map the pass writes beside the cover (null: none), and three float4 per mask brush. */
		FTextureRenderTargetResource* MaskTarget = nullptr;
		TArray<FVector4f> Masks;
		/** Which draw this is (GetCoverDrawnSerial, GetCoverFailedSerial); and, for tests, a draw that fails as one whose
		 *  target cannot be written does. */
		uint32 Serial = 0;
		bool bFailForTest = false;
	};

	struct FTrailArgs
	{
		FTextureRenderTargetResource* Target = nullptr;
		/** Surface before the material's fine breakup. The trail pass drops a stamp on a change of cover. */
		FTextureRenderTargetResource* Ground = nullptr;
		FVector4f GroundAtTrail = FVector4f::Zero();
		/** Previous centre minus this centre, cm. Stamps also use this centre as their origin. */
		FVector2f PreviousCenter = FVector2f::ZeroVector;
		float Extent = 5120.0f;
		/** How much of a print and of the stirred water stays over this update. */
		float PrintKeep = 1.0f;
		float SnowKeep = 1.0f;
		float RippleKeep = 1.0f;
		/** The water's surface over this update (DreamSurfaceMap.usf's TrailsCS). */
		float WaveStep = 0.0f;
		float WaveKeep = 1.0f;
		float WaveSettle = 1.0f;
		/** Start from nothing (the first update, a jump). */
		bool bReset = false;
		/** NumStamps new pairs, then optional bin tables (ReplayGrid is the mask of grid sizes) and snow-only pairs. */
		uint32 NumStamps = 0;
		uint32 ReplayGrid = 0;
		TArray<FVector4f> Stamps;
	};

	/** Game thread: update the trail map this frame. */
	void EnqueueTrails(FTrailArgs&& Args);

	/** Game thread: draw a state map this frame. Slot tells the maps apart (each keeps its own step start). */
	void EnqueueState(int32 Slot, FStateArgs&& Args);

	/** Game thread: draw the cover map this frame. */
	void EnqueueCover(FCoverArgs&& Args);

	/** Maps drawn so far, and of them those that integrated (any thread; for tests and stats). */
	uint32 GetDrawCount() const { return DrawCount.load(); }
	uint32 GetIntegrateCount() const { return IntegrateCount.load(); }

	/** The last cover draw the render thread did, and the last it could not do (FCoverArgs::Serial; 0: none). Any thread. */
	uint32 GetCoverDrawnSerial() const { return CoverDrawnSerial.load(); }
	uint32 GetCoverFailedSerial() const { return CoverFailedSerial.load(); }

	/** The state maps' slots (0 the near map, 1 the far one) whose draws are told apart below. */
	static constexpr int32 NumStateSlots = 2;
	/** The last draw of a state map the render thread did, and the last it could not do (FStateArgs::Serial; 0: none). */
	uint32 GetStateDrawnSerial(int32 Slot) const { return Slot >= 0 && Slot < NumStateSlots ? StateDrawnSerial[Slot].load() : 0; }
	uint32 GetStateFailedSerial(int32 Slot) const { return Slot >= 0 && Slot < NumStateSlots ? StateFailedSerial[Slot].load() : 0; }

private:
	/** False when the state map could not be written. */
	bool State_RenderThread(FRDGBuilder& GraphBuilder, int32 Slot, const FStateArgs& Args);
	/** False when the cover map could not be written. */
	bool Cover_RenderThread(FRDGBuilder& GraphBuilder, const FCoverArgs& Args);
	void Trails_RenderThread(FRDGBuilder& GraphBuilder, const FTrailArgs& Args);

	/** Render thread: the previous trail map (what an update carries over). */
	TRefCountPtr<IPooledRenderTarget> TrailHistory;

	/** Render thread only. A change of shape invalidates history even if the cell count matches. */
	struct FStepHistory
	{
		TRefCountPtr<FRDGPooledBuffer> Cells;
		FIntPoint Extent = FIntPoint::ZeroValue;
	};
	TMap<int32, FStepHistory> StepStarts;

	std::atomic<uint32> DrawCount { 0 };
	std::atomic<uint32> IntegrateCount { 0 };
	std::atomic<uint32> CoverDrawnSerial { 0 };
	std::atomic<uint32> CoverFailedSerial { 0 };
	std::atomic<uint32> StateDrawnSerial[NumStateSlots] = { 0, 0 };
	std::atomic<uint32> StateFailedSerial[NumStateSlots] = { 0, 0 };
};
