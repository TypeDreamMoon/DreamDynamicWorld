// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DDWInterfaceTypes.h"

/**
 * The wind of one frame, to sample on any thread (thousands of leaves and grass blades on worker threads): taken on the
 * game thread with UDDWInterfaceSubsystem::CaptureWindSnapshot, it answers exactly what SampleWind answered that frame.
 * Cheap to copy (it shares its data); a default one answers no wind.
 */
struct DREAMDYNAMICWORLDINTERFACE_API FDDWWindSnapshot
{
	/** The wind at a point, as SampleWind gave it the frame the snapshot was taken. Any thread. */
	FDDWWindSample Sample(const FVector& WorldPosition) const;

	/** Many points at once: OutSamples[i] for Positions[i] (the shorter of the two sets the count). Any thread. */
	void SampleMany(TConstArrayView<FVector> Positions, TArrayView<FDDWWindSample> OutSamples) const;

	/** Taken from a world with DreamDynamicWorld's wind. */
	bool IsValid() const { return Data.IsValid(); }

	/** The engine's frame it was taken on (0 when not valid). */
	uint64 GetFrameNumber() const;

private:
	friend class UDDWInterfaceSubsystem;
	TSharedPtr<const struct FDDWWindSnapshotData, ESPMode::ThreadSafe> Data;
};
