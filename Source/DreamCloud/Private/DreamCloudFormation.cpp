// Copyright DreamMoon. All Rights Reserved.

#include "DreamCloudFormation.h"
#include "Math/RandomStream.h"

namespace DreamCloud
{
	FFormation::FFormation(EDreamCloudFormation Kind, int32 Seed)
	{
		FRandomStream Stream(Seed);
		auto Vary = [&Stream](double Range) { return Stream.FRandRange(-Range, Range); };
		// Draw each coordinate in order, independently of the compiler's function argument evaluation order.
		auto Scatter = [&Vary](double X, double Y, double Z)
		{
			const double DX = Vary(X);
			const double DY = Vary(Y);
			const double DZ = Vary(Z);
			return FVector(DX, DY, DZ);
		};
		auto Puff = [&](const FVector& At, const FVector& Radii, float Blend)
		{
			const FVector Offset = Scatter(0.019, 0.023, 0.013);
			const FVector Scale = FVector::OneVector + Scatter(0.13, 0.13, 0.10);
			const double Turn = Vary(22.0);
			const double Lean = Vary(9.0);
			Add(At + Offset, Radii * Scale, Blend, Turn, Lean);
		};

		switch (Kind)
		{
		case EDreamCloudFormation::Cumulus:
		{
			// A low shared condensation level. One crown breaks through, another trails in its lee.
			Lobes.Reserve(22);
			const double Side = Stream.FRand() < 0.5f ? -1.0 : 1.0;
			const double Height = Vary(0.050);
			const double Lean = Vary(0.052);
			Puff(FVector(0.00, 0.00, -0.145), FVector(0.34, 0.225, 0.117), 0.066f);
			Puff(FVector(-0.285, 0.04, -0.127), FVector(0.190, 0.155, 0.110), 0.052f);
			Puff(FVector(0.310, -0.03, -0.128), FVector(0.175, 0.122, 0.105), 0.048f);
			Puff(FVector(0.085 * Side, 0.02, 0.034), FVector(0.210, 0.180, 0.236), 0.063f);
			const FVector Summit(0.100 * Side + Lean, 0.035, 0.217 + Height);
			Puff(Summit, FVector(0.141, 0.143, 0.142), 0.049f);
			Puff(FVector(-0.16 * Side, 0.032, 0.008), FVector(0.155, 0.163, 0.165), 0.050f);
			Puff(FVector(-0.272 * Side, -0.044, -0.02), FVector(0.104, 0.123, 0.104), 0.031f);

			// The shoulders rise to different levels, leaving open scallops below the crown.
			const double Phase = Vary(0.60);
			for (int32 I = 0; I < 7; ++I)
			{
				const double Angle = Phase + I * 0.898 + Vary(0.16);
				const double Reach = 0.235 + Vary(0.032);
				const double Lift = Vary(0.071);
				const double Radius = 0.110 + Vary(0.031);
				const FVector At(Reach * FMath::Cos(Angle), 0.86 * Reach * FMath::Sin(Angle), -0.034 + Lift);
				Puff(At, FVector(Radius, Radius * 0.89, Radius * 1.13), 0.037f);
			}
			Puff(Summit + FVector(0.095 * Side, -0.061, -0.056), FVector(0.092, 0.077, 0.095), 0.034f);
			Puff(Summit + FVector(-0.079 * Side, 0.091, -0.01), FVector(0.087, 0.075, 0.070), 0.028f);
			// Part of the rising shoulder breaks up into smaller puffs. Keep solid cloud behind its notch.
			Puff(FVector(-0.241 * Side, 0.012, -0.070), FVector(0.143, 0.149, 0.110), 0.045f);
			Puff(FVector(-0.352 * Side, -0.071, -0.025), FVector(0.090, 0.095, 0.088), 0.026f);
			Puff(FVector(-0.414 * Side, -0.106, -0.046), FVector(0.058, 0.062, 0.064), 0.023f);
			Puff(FVector(0.155 * Side, -0.139, 0.103), FVector(0.091, 0.097, 0.084), 0.032f);
			Puff(FVector(0.032 * Side, -0.191, 0.052), FVector(0.075, 0.069, 0.075), 0.024f);
			Add(FVector(-0.200 * Side, -0.232, 0.029), FVector(0.070, 0.067, 0.083), 0.021f, -17.0 * Side, -9.0, true);
			break;
		}
		case EDreamCloudFormation::Lenticular:
		{
			// Three wave crests shear in opposite directions above and below the main deck.
			// Keep their cores distinct. Tuck the flanks into the neighbouring layers on alternating sides.
			Lobes.Reserve(8);
			const double Tilt = 3.2 + Vary(2.7);
			const double Yaw = Vary(12.0);
			const double Shear = 0.108 + Vary(0.031);
			const double Width = 0.353 + Vary(0.039);
			const double Upper = 0.352 + Vary(0.035);
			const double Lower = 0.375 + Vary(0.034);
			const double Rise = FMath::Sin(FMath::DegreesToRadians(Tilt));
			Add(FVector::ZeroVector, FVector(0.490, Width, 0.084), 0.015f, Yaw, Tilt);
			Add(FVector(-Shear, 0.019, -0.175 - Rise * Shear), FVector(Lower, Width * 0.83, 0.067), 0.012f, Yaw - 6.0, Tilt - 2.5);
			Add(FVector(Shear, -0.035, 0.188 + Rise * Shear), FVector(Upper, Width * 0.77, 0.075), 0.012f, Yaw + 8.0, Tilt + 2.6);

			// Swept lips wrap back over the windward edge. The trailing wisps lift out of the broad outline.
			Add(FVector(0.245, -0.082, 0.128 + Rise * 0.245), FVector(0.161, 0.187, 0.085), 0.026f, Yaw + 11.0, Tilt - 9.0);
			Add(FVector(-0.257, 0.010, -0.115 - Rise * 0.257), FVector(0.171, 0.196, 0.077), 0.022f, Yaw - 9.0, Tilt - 13.0);
			Add(FVector(0.352, -0.043, 0.199 + Rise * 0.352), FVector(0.137, 0.102, 0.039), 0.014f, Yaw + 6.0, Tilt + 13.0);
			Add(FVector(-0.420, -0.026, 0.027 - Rise * 0.42), FVector(0.108, 0.083, 0.027), 0.012f, Yaw - 15.0, Tilt - 16.0);
			Add(FVector(0.410, 0.073, 0.012 + Rise * 0.41), FVector(0.128, 0.073, 0.022), 0.009f, Yaw + 11.0, Tilt + 12.0);
			break;
		}
		case EDreamCloudFormation::Supercell:
		{
			// A broad rotating wall feeds the updraft. Its core widens into the sheared top.
			Lobes.Reserve(30);
			const double Shear = 0.096 + Vary(0.037);
			const double Wall = -0.085 + Vary(0.022);
			const double Phase = -148.0 + Vary(34.0);
			const double Hand = Stream.FRand() < 0.5f ? -1.0 : 1.0;
			const double Offset = Vary(0.7);
			Add(FVector(Wall + 0.019, 0.010, -0.021), FVector(0.241, 0.197, 0.229), 0.048f, 0.0, -9.0);
			Add(FVector(0.010, 0.008, 0.101), FVector(0.321, 0.260, 0.146), 0.057f, 8.0, 4.0);
			Add(FVector(Wall, -0.010, -0.173), FVector(0.211, 0.170, 0.107), 0.049f, -15.0, 4.0);
			Puff(FVector(Wall - 0.038, 0.019, -0.234), FVector(0.150, 0.117, 0.087), 0.039f);
			Puff(FVector(Wall + 0.074, -0.087, -0.244), FVector(0.091, 0.103, 0.074), 0.032f);

			// Overshooting dome, flat anvil and a thinner tail, blown out along +X.
			Add(FVector(Shear, 0.039, 0.220), FVector(0.504, 0.345, 0.085), 0.048f, 5.0, 2.5);
			Add(FVector(Shear + 0.300, 0.066, 0.243), FVector(0.226, 0.217, 0.047), 0.031f, 11.0, 4.0);
			Puff(FVector(-0.070, 0.018, 0.240), FVector(0.166, 0.162, 0.111), 0.047f);

			// The outer ledges wrap into the core. Stronger inflow pushes some sections inwards while
			// adjacent sections flare into shelves. The turns meet in places and pull apart in others.
			for (int32 I = 0; I <= 16; ++I)
			{
				const double T = I / 16.0;
				const double Degrees = Phase + Hand * (I * 45.0 + Vary(5.0));
				const double A = FMath::DegreesToRadians(Degrees);
				const double Flare = FMath::Sin(1.5 * A + Offset);
				const double Radius = 0.175 + 0.115 * T + 0.031 * Flare;
				const double Height = -0.173 + 0.308 * T + 0.021 * FMath::Cos(A + Offset) + 0.013 * Flare;
				const double Depth = 0.118 + 0.031 * T + Vary(0.012);
				const double Thick = 0.074 + 0.012 * T + Vary(0.010);
				const FVector Center(Wall + 0.108 * T + Radius * FMath::Cos(A), Radius * 0.90 * FMath::Sin(A), Height);
				Add(Center, FVector(0.61 * Radius + 0.026, Depth, Thick), 0.036f, Degrees + Hand * 90.0, 5.0 + 4.0 * Flare);
			}
			Puff(FVector(Wall - 0.217, 0.025, -0.173), FVector(0.147, 0.110, 0.067), 0.031f);
			Add(FVector(0.029, -0.149, 0.060), FVector(0.300, 0.166, 0.106), 0.044f, -14.0, 8.0);
			Add(FVector(0.022, -0.116, -0.121), FVector(0.235, 0.172, 0.091), 0.041f, -9.0, 6.0);
			// A shallow inflow groove opens to the front. A continuous wall remains behind the lip.
			Add(FVector(0.050, -0.268, -0.031), FVector(0.191, 0.119, 0.049), 0.028f, -12.0, 8.0, true);
			break;
		}
		default:
			break;
		}
	}

	void FFormation::Add(const FVector& At, const FVector& Radii, float Blend, double Yaw, double Pitch, bool bCut)
	{
		const FQuat Rotation = FRotator(Pitch, Yaw, 0.0).Quaternion();
		const FVector X = Rotation.GetAxisX(), Y = Rotation.GetAxisY(), Z = Rotation.GetAxisZ();
		FLobe& L = Lobes.AddDefaulted_GetRef();
		L.Center = FVector3f(At);
		L.U = FVector3f(X / Radii.X);
		L.V = FVector3f(Y / Radii.Y);
		L.W = FVector3f(Z / Radii.Z);
		L.Minor = float(Radii.GetMin());
		L.Ratio = FVector3f(FVector(Radii.GetMin()) / Radii);
		L.Blend = Blend;
		L.InvFourBlend = 0.25f / Blend;
		L.bCut = bCut;
		if (!bCut)
		{
			// Tight axis-aligned extents of a rotated ellipsoid, with room for blended seams.
			const FVector A = X * Radii.X, B = Y * Radii.Y, C = Z * Radii.Z;
			const FVector R2 = A * A + B * B + C * C;
			const FVector Half = FVector(FMath::Sqrt(R2.X), FMath::Sqrt(R2.Y), FMath::Sqrt(R2.Z)) + FVector(Blend * 0.5);
			Bounds += At - Half;
			Bounds += At + Half;
		}
	}

	float FFormation::Distance(const FVector3f& P) const
	{
		float D = 1.0e6f;
		for (const FLobe& L : Lobes)
		{
			const float A = L.bCut ? -D : D;
			const float Limit = A + L.Blend;
			if (Limit <= -L.Minor)
			{
				continue;
			}
			const FVector3f V = P - L.Center;
			const FVector3f Q(V | L.U, V | L.V, V | L.W);
			const float K2 = Q.SizeSquared();
			// The shortest axis times distance to the unit ball is a cheap outside lower bound.
			if (K2 >= 1.0f && K2 * L.Minor * L.Minor >= FMath::Square(L.Minor + Limit))
			{
				continue;
			}
			const float G2 = (Q * L.Ratio).SizeSquared();
			// Outside, the tangent plane at the radial surface point separates P from the whole ellipsoid.
			// Inside, bound the quadratic along any direction by its steepest slope and greatest curvature.
			// This keeps flat decks broad under erosion without overestimating a safe empty-space step.
			const float E = K2 >= 1.0f
				? L.Minor * (K2 - FMath::Sqrt(K2)) / FMath::Sqrt(G2)
				: L.Minor * (FMath::Sqrt(G2) - FMath::Sqrt(G2 + (1.0f - K2)));
			const float H = FMath::Max(L.Blend - FMath::Abs(A - E), 0.0f);
			const float Joined = FMath::Min(A, E) - H * H * L.InvFourBlend;
			D = L.bCut ? -Joined : Joined;
		}
		return D;
	}
}
