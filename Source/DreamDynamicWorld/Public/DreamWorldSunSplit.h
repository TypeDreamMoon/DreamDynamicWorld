// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamWorldTypes.h"

/**
 * Where something directing the sky takes the sun's three ways from where the sun is (UDreamWorldSubsystem::SetSunSplit):
 * the picture (FDreamCelestialState::SunDiskDirection), the light on the scene (SunDirection) and the clouds and the air
 * (AirSunDirection). Each way is a run of steps; each moves it its weight of the way toward its own place, in turn, from
 * where the sun is. A way with no steps is the sun's own direction, the very vector.
 */
struct FDreamSunSplit
{
	enum class EWay : uint8
	{
		Picture,
		SceneLight,
		Air,
		Num
	};

	struct FStep
	{
		/** Away from where the sun is, by the angles (degrees added to its bearing and its height); else at them. */
		bool bOffset = false;
		/** Degrees clockwise from north (or added to the sun's bearing). */
		float Azimuth = 0.0f;
		/** Degrees above the horizon (or added to the sun's height). */
		float Elevation = 0.0f;
		/** How far of the way there, 0..1. */
		float Weight = 0.0f;

		bool operator==(const FStep& Other) const
		{
			return bOffset == Other.bOffset && Azimuth == Other.Azimuth && Elevation == Other.Elevation && Weight == Other.Weight;
		}
	};

	TArray<FStep> Ways[int32(EWay::Num)];

	TArray<FStep>& Of(EWay Way) { return Ways[int32(Way)]; }
	const TArray<FStep>& Of(EWay Way) const { return Ways[int32(Way)]; }

	bool IsSet() const
	{
		for (const TArray<FStep>& Steps : Ways)
		{
			if (Steps.Num() > 0)
			{
				return true;
			}
		}
		return false;
	}

	bool operator==(const FDreamSunSplit& Other) const
	{
		for (int32 Index = 0; Index < int32(EWay::Num); ++Index)
		{
			if (Ways[Index] != Other.Ways[Index])
			{
				return false;
			}
		}
		return true;
	}
	bool operator!=(const FDreamSunSplit& Other) const { return !(*this == Other); }
};

namespace DreamWorld::Celestial
{
	/**
	 * The sun's three ways as Split takes them from where the sun is now (after it is held: PinSun). SunMainDirection keeps
	 * where it is; SunDirection (with its elevation and azimuth) becomes the scene light's way. Nothing split: the picture's
	 * and the air's ways are SunDirection itself, untouched.
	 */
	DREAMDYNAMICWORLD_API void SplitSun(FDreamCelestialState& State, const FDreamSunSplit& Split, double NorthYawDeg);

	/** The direction of one way of a split: Main moved by each of its steps in turn (Main itself with none). */
	DREAMDYNAMICWORLD_API FVector SplitWay(const FVector& Main, TConstArrayView<FDreamSunSplit::FStep> Steps, double NorthYawDeg);

	/** Degrees clockwise from north of a direction. */
	DREAMDYNAMICWORLD_API double AzimuthOf(const FVector& Direction, double NorthYawDeg);
}
