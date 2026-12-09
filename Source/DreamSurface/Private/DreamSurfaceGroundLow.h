// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct FDreamWindTerrainGridData;
struct FDreamWindTerrainCpuData;

/**
 * The ground's lows on the CPU (a contact's puddle), by the rule the cover map's pass runs on the GPU (DreamSurfaceMap.usf:
 * RuntimeCovers, RuntimeHeightAt, TerrainHeightAt, LowPair): the level's heights are the runtime terrain map's where it
 * covers a point and has captured it, the baked map's elsewhere. The wind's runtime grid stands for the GPU's near level.
 * Both maps are immutable snapshots (the wind's frame data): any thread.
 */
namespace DreamSurface::GroundLow
{
	/** Whether the runtime grid covers a point (well inside its window, as DW_L1Weight > 0.99). */
	bool RuntimeCovers(const FDreamWindTerrainGridData* Grid, double X, double Y);

	/**
	 * The runtime grid's height at a point, blended between the known heights of the four cells round it; where the cell
	 * holding it has none, that cell's value. bWhole: all four are known.
	 */
	float RuntimeHeightAt(const FDreamWindTerrainGridData& Grid, double X, double Y, bool& bWhole);

	/**
	 * The level's height at a point: the runtime grid's where it covers it and has captured it (or where the baked map does
	 * not reach), else the baked map's (beyond it, its edge's). Not every point has one (DW_HeightKnown). bWhole: as
	 * RuntimeHeightAt's; false where neither map has a height to give.
	 */
	float TerrainHeightAt(const FDreamWindTerrainGridData* Grid, const FDreamWindTerrainCpuData* Baked, double X, double Y, bool& bWhole);

	/** How far the ground lies below its surroundings within Radius (DSF_GroundLow), cm; 0 where it has no height. */
	float LowAt(const FDreamWindTerrainGridData* Grid, const FDreamWindTerrainCpuData* Baked, double X, double Y, float Radius);
}
