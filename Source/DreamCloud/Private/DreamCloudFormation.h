// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "DreamCloudField.h"

namespace DreamCloud
{
	/** A local outline in units of nominal span. All randomness is resolved before baking starts. */
	struct FFormation
	{
		FFormation(EDreamCloudFormation Kind, int32 Seed);
		float Distance(const FVector3f& P) const;

		FBox Bounds = FBox(ForceInit);

	private:
		/** An egg-shaped puff or pocket, with three inverse axes prepared once for every texel. */
		struct FLobe
		{
			FVector3f Center;
			FVector3f U, V, W;
			FVector3f Ratio;
			float Minor;
			float Blend;
			float InvFourBlend;
			bool bCut;
		};

		void Add(const FVector& At, const FVector& Radii, float Blend, double Yaw = 0.0, double Pitch = 0.0, bool bCut = false);
		TArray<FLobe> Lobes;
	};
}
