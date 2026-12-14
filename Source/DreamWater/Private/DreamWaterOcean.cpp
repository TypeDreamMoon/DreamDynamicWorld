// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterOcean.h"
#include "DreamWaterMesh.h"

namespace DreamWaterOcean
{
	// 255 x 255 vertices including both endpoints. No overlapping strips or T junctions.
	static constexpr int32 CellBudget = 254;

	// Integrate a geometrically increasing cell width, meeting the actual horizon exactly.
	// A single polynomial stretch would consume most of the dense cells on the longest axis.
	static void BuildAxis(double Extent, double Centre, double Radius, double Spacing, TArray<double>& Axis)
	{
		Centre = FMath::Clamp(Centre, -Extent, Extent);
		double Left = FMath::Max(-Extent, Centre - Radius);
		double Right = FMath::Min(Extent, Centre + Radius);
		if (Left + Extent < Spacing) { Left = -Extent; }
		if (Extent - Right < Spacing) { Right = Extent; }
		auto Wings = [Spacing](double Span)
		{
			if (Span <= 0.) { return 0; }
			const double Count = FMath::Loge(1. + 0.18 * Span / Spacing) / FMath::Loge(1.18);
			return FMath::Clamp(int32(FMath::CeilToInt(Count)), 1, 55);
		};
		const int32 A = Wings(Left + Extent), B = Wings(Extent - Right);
		const int32 Limit = CellBudget - A - B;
		int32 Mid = FMath::Clamp(int32(FMath::CeilToInt((Right - Left) / Spacing)), 2, Limit);
		Mid += (Mid + A + B) & 1;
		Axis.SetNumUninitialized(Mid + A + B + 1);
		const double Step = (Right - Left) / Mid;
		for (int32 I = 0; I <= Mid; ++I) { Axis[A + I] = Left + I * Step; }

		auto Extend = [&Axis, Step](int32 Start, int32 Direction, int32 Count, double Stop)
		{
			if (Count == 0) { return; }
			const double Span = FMath::Abs(Stop - Axis[Start]);
			const double First = FMath::Min(Step, Span / Count);
			double Low = 1., High = 2.;
			for (int32 I = 0; I < 32; ++I)
			{
				const double R = (Low + High) * .5;
				const double Length = First * (FMath::Pow(R, double(Count)) - 1.) / (R - 1.);
				if (Length < Span) { Low = R; }
				else { High = R; }
			}
			double Width = First;
			for (int32 I = 1; I < Count; ++I)
			{
				const int32 Id = Start + Direction * I;
				Axis[Id] = Axis[Id - Direction] + Direction * Width;
				Width *= Low;
			}
			Axis[Start + Direction * Count] = Stop;
		};
		Extend(A, -1, A, -Extent);
		Extend(A + Mid, 1, B, Extent);
		Axis[0] = -Extent;
		Axis.Last() = Extent;
	}

	bool BuildOcean(FVector2D Extent, float Spacing, float NearRadius, FVector2D RegionCenter, DreamWaterMesh::FGeometry& Out)
	{
		Out = DreamWaterMesh::FGeometry();
		if (Extent.ContainsNaN() || RegionCenter.ContainsNaN() || Extent.GetAbsMax() > 1.e7
			|| Extent.X < .5 || Extent.Y < .5 || !FMath::IsFinite(Spacing) || Spacing <= 0.f
			|| !FMath::IsFinite(NearRadius) || NearRadius <= 0.f)
		{
			return false;
		}

		TArray<double> X;
		const double Step = FMath::Max(5., double(Spacing));
		const double Near = FMath::Clamp(double(NearRadius), 50., 1.e7);
		BuildAxis(Extent.X, RegionCenter.X, Near, Step, X);
		BuildAxis(Extent.Y, RegionCenter.Y, Near, Step, Out.ColumnPositions);
		Out.Across = Out.ColumnPositions.Num() - 1;
		Out.Rows.Reserve(X.Num());
		for (double Point : X)
		{
			Out.Rows.Add(DreamWaterMesh::FRow{ FVector(Point, 0., 0.), FVector::RightVector, Extent.Y, Point + Extent.X });
		}
		Out.Bounds = FBox(FVector(-Extent.X, -Extent.Y, 0.), FVector(Extent.X, Extent.Y, 0.));
		return Out.IsValid();
	}
}
