// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterHullWind.h"

#include "Components/PrimitiveComponent.h"
#include "DreamWaterInteraction.h"
#include "DreamWindForceComponent.h"
#include "GameFramework/Actor.h"

namespace DreamWater::Interaction
{
	FHullWind::FSideDrag::FSideDrag(const UDreamWaterInteractionComponent& Sensor, const FTransform& Frame, double Mass, double Density)
	{
		if (!Sensor.bHullWind || Mass <= 0. || Density <= 0. || !FMath::IsFinite(Mass) || !FMath::IsFinite(Density)
			|| Sensor.HullSideArea <= 0.f || Sensor.HullSideDragCoefficient <= 0.f
			|| !FMath::IsFinite(Sensor.HullSideArea) || !FMath::IsFinite(Sensor.HullSideDragCoefficient)) { return; }

		const FVector Forward = Frame.GetUnitAxis(EAxis::X).GetSafeNormal2D();
		Right = FVector(-Forward.Y, Forward.X, 0.);
		// A point sees 2 A_design * WetMass / Mass, so the quadratic 1/2 cancels.
		// Rate is per metre, independent of the number and radii of the probes.
		Rate = Density * Sensor.HullSideArea * Sensor.HullSideDragCoefficient / Mass;
	}

	FVector FHullWind::FSideDrag::Force(FVector Relative, FVector ExistingDrag, double WetMass, double Step) const
	{
		if (Rate <= 0. || WetMass <= 0. || Step <= 0. || !FMath::IsFinite(WetMass) || !FMath::IsFinite(Step)
			|| Relative.ContainsNaN() || ExistingDrag.ContainsNaN()) { return FVector::ZeroVector; }

		const double Speed = Relative | Right;
		// Use the current cross-flow speed for the physical pressure, independent of frame rate.
		// Even on a hitch the two water impulses together cannot reverse the lateral slip.
		const double Remaining = FMath::Max(0., WetMass * FMath::Abs(Speed) / Step - FMath::Abs(ExistingDrag | Right));
		const double Load = WetMass * Rate * .01 * Speed * Speed;
		return Right * (FMath::Sign(Speed) * FMath::Min(Load, Remaining));
	}

	bool FHullWind::HasWindDriver(const UPrimitiveComponent& Hull)
	{
		// A separate Dream Wind Force may be limited to a tagged flag, sail or cargo.
		const TInlineComponentArray<UDreamWindForceComponent*> Drivers(Hull.GetOwner());
		for (const auto* Driver : Drivers)
		{
			if (IsValid(Driver) && Driver->IsRegistered() && Driver->IsComponentTickEnabled()
				&& Driver->ForceScale != 0.f && Driver->DragCoefficient != 0.f
				&& (Driver->ComponentTag.IsNone() || Hull.ComponentHasTag(Driver->ComponentTag)))
			{
				return true;
			}
		}
		return false;
	}

	void FHullWind::Add(FVector Velocity, double Depth, double WetVolume)
	{
		if (!FMath::IsFinite(WetVolume) || WetVolume <= 0. || Velocity.ContainsNaN() || !FMath::IsFinite(Depth)) { return; }
		Velocity.Z = 0.;
		AirSum += Velocity * WetVolume;
		DepthSum += Depth * WetVolume;
		Weight += WetVolume;
	}

	FHullWind::FPressure FHullWind::Resolve(const UDreamWaterInteractionComponent& Sensor, const FTransform& Frame, double FullVolume) const
	{
		FPressure Result;
		if (Weight <= 0. || !FMath::IsFinite(FullVolume) || FullVolume <= 0. || Frame.ContainsNaN()
			|| !FMath::IsFinite(Sensor.WindPressureHeight) || Sensor.WindPressureHeight < 1.f)
		{
			return Result;
		}
		Result.Air = AirSum / Weight;
		const FVector Up = Frame.GetUnitAxis(EAxis::Z);
		if (Up.Z <= UE_DOUBLE_SMALL_NUMBER) { return Result; }

		// The silhouette runs from the design waterline to twice the pressure height.
		// As a wave covers the lower edge, reduce its area and lift the remaining centroid.
		const double H = FMath::Min(double(Sensor.WindPressureHeight), 10000.);
		const double Covered = FMath::Clamp(DepthSum / Weight / (2. * H * Up.Z), 0., 1.);
		Result.Exposure = (1. - Covered) * Up.Z * FMath::SmoothStep(0., .08, Weight / FullVolume);
		Result.Point = Frame.GetLocation() + Up * (H * (1. + Covered));
		Result.Forward = Frame.GetUnitAxis(EAxis::X).GetSafeNormal2D();
		return Result;
	}

	FVector FHullWind::FPressure::Force(const UDreamWaterInteractionComponent& Sensor, FVector PointVelocity, double Mass,
		double Step, double Budget) const
	{
		if (Exposure <= 0. || Forward.IsZero() || PointVelocity.ContainsNaN() || Air.ContainsNaN()
			|| !FMath::IsFinite(Mass) || Mass <= 0. || !FMath::IsFinite(Step) || Step <= 0.
			|| !FMath::IsFinite(Budget) || Budget <= 0. || !FMath::IsFinite(Sensor.WindDragCoefficient)
			|| Sensor.WindDragCoefficient <= 0.f || !FMath::IsFinite(Sensor.WindFrontArea) || !FMath::IsFinite(Sensor.WindSideArea))
		{
			return FVector::ZeroVector;
		}
		const FVector Relative(Air.X - PointVelocity.X, Air.Y - PointVelocity.Y, 0.);
		const double Speed = Relative.Size();
		if (Speed < UE_DOUBLE_SMALL_NUMBER || !FMath::IsFinite(Speed)) { return FVector::ZeroVector; }
		const FVector Direction = Relative / Speed;
		const FVector Right(-Forward.Y, Forward.X, 0.);
		const double Area = FMath::Max(0.f, Sensor.WindFrontArea) * FMath::Abs(Direction | Forward)
			+ FMath::Max(0.f, Sensor.WindSideArea) * FMath::Abs(Direction | Right);
		const FVector Load = UDreamWindForceComponent::Drag(Relative, float(Area * Exposure), Sensor.WindDragCoefficient) * 100.;
		// Reserve lift and water drag first. Never push the hull's translation past air speed on a hitch.
		return Load.ContainsNaN() ? FVector::ZeroVector : Load.GetClampedToMaxSize(FMath::Min(Budget, Mass * Speed / Step));
	}
}
