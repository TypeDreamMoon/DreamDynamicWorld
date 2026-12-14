// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UDreamWaterInteractionComponent;
class UPrimitiveComponent;

namespace DreamWater::Interaction
{
	// Resolve one exposed profile per hull. Splitting a pontoon into smaller
	// probes changes the spatial samples without multiplying the windage.
	struct FHullWind
	{
		struct FPressure
		{
			FVector Air = FVector::ZeroVector;
			FVector Point = FVector::ZeroVector;
			FVector Forward = FVector::ZeroVector;
			double Exposure = 0.;

			// Point velocity includes the hull's roll. Returned load and budget use kg cm/s².
			FVector Force(const UDreamWaterInteractionComponent& Sensor, FVector PointVelocity, double Mass,
				double Step, double Budget) const;
		};

		// Reuse the horizontal beam axis and the projected area per unit wet mass across all pontoons.
		struct FSideDrag
		{
			FSideDrag(const UDreamWaterInteractionComponent& Sensor, const FTransform& Frame, double Mass, double Density);
			FVector Force(FVector Relative, FVector ExistingDrag, double WetMass, double Step) const;

		private:
			FVector Right = FVector::ZeroVector;
			double Rate = 0.;
		};

		static bool HasWindDriver(const UPrimitiveComponent& Hull);
		void Add(FVector Velocity, double Depth, double WetVolume);
		FPressure Resolve(const UDreamWaterInteractionComponent& Sensor, const FTransform& Frame, double FullVolume) const;

	private:
		FVector AirSum = FVector::ZeroVector;
		double DepthSum = 0.;
		double Weight = 0.;
	};
}
