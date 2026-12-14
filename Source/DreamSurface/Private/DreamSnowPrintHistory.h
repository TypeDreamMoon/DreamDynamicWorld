// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamSurfaceTypes.h"
#include "DreamWeatherTypes.h"

class UDreamSurfaceSubsystem;

/**
 * This world's snow impressions. A global oldest-first list bounds memory independently of camera motion.
 * Sparse world cells index the same records. The renderer only gets the newly exposed part of the local map.
 * All access is on the game thread. No render target, GPU readback or saved game data is owned here.
 */
class FDreamSnowPrintHistory
{
public:
	void AdvanceTo(double WorldSeconds, int32 Budget);
	/** True when the archive now owns the snow imprint. Water and dust are always live. */
	bool Remember(const FVector& Location, float Radius, float Strength, const FVector2f& Sole, float Snow);
	/** Shift to a rebased world without changing pressure, age or insertion order. */
	void ShiftSnowPrints(const FVector& Delta);
	static void ShiftWater(TArray<FVector4f>& Water, const FVector& Delta);
	/** Retain actual weather and water levels until distant prints have been settled through them. */
	void UpdateWeather(const UDreamSurfaceSubsystem& Surface);
	void Clear();
	int32 Num() const { return Prints.Num(); }

	/** Append a local lookup table and imprint pairs after any new stamps. Return the active grid sizes as a bit mask, or 0 for none.
	 * A null Previous means a full rebuild. The callback samples the weather at a print, never at the camera. */
	uint32 AppendReplay(const FVector2D& Center, float Extent, const FVector2D* Previous,
		TFunctionRef<FDreamSurfaceDrive(const FVector&, double)> SampleDrive, TArray<FVector4f>& Stamps,
		const UDreamSurfaceSubsystem* Surface = nullptr);

private:
	struct FPrint
	{
		FVector Location;
		double SettledAt;
		int32 CellIndex;
		FVector2f Sole;
		float Radius;
		float Strength;
		float Snow;
		int32 Older;
		int32 Newer;
		// SettledAt, Snow and Strength hold the last complete step (or the original contact).
		// A partial step only supplies the pressure at the requested time.
		int32 DrySteps; // INDEX_NONE until the first completed step checks the preceding dry spell.
		float VisibleStrength;
		double VisibleAt;
	};

	struct FObservation
	{
		double Time;
		double Begin;
		double End;
		FDreamWeatherValues Global;
		TArray<FVector4f> Water;
		bool bComplete;
	};

	void Remove(int32 Index);
	bool Settle(FPrint& Print, const FObservation& Observation, int32 Memory, TFunctionRef<FDreamSurfaceDrive()> Sample) const;
	void ResetWeather();

	// One entry per observed weather step, shared by all contacts. Sweep expired steps in insertion order.
	TArray<FObservation> Observed;
	int32 NextToSettle = INDEX_NONE;
	double ObservedStep = 0.0;

	TSparseArray<FPrint> Prints;
	TMap<FInt64Point, TArray<int32>> Cells;
	int32 Oldest = INDEX_NONE;
	int32 Newest = INDEX_NONE;
	int32 Limit = 0;
	double Now = 0.0;
	double MaxReach = 0.0;
};
