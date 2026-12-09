// Copyright DreamMoon. All Rights Reserved.

#include "DreamSurfaceGroundLow.h"
#include "DreamSurfaceHlslShim.h"
#include "DreamWindSubsystem.h"

namespace DreamSurface::GroundLow
{
	bool RuntimeCovers(const FDreamWindTerrainGridData* Grid, double X, double Y)
	{
		if (!Grid || !Grid->IsValid())
		{
			return false;
		}
		const double Extent = double(Grid->Size) * Grid->CellSize;
		const double CenterX = (double(Grid->WindowMin.X) + Grid->Size * 0.5) * Grid->CellSize;
		const double CenterY = (double(Grid->WindowMin.Y) + Grid->Size * 0.5) * Grid->CellSize;
		const double Edge = FMath::Max(FMath::Abs(X - CenterX), FMath::Abs(Y - CenterY)) / Extent * 2.0;
		return FMath::Clamp((1.0 - Edge) * 8.0, 0.0, 1.0) > 0.99;
	}

	float RuntimeHeightAt(const FDreamWindTerrainGridData& Grid, double X, double Y, bool& bWhole)
	{
		using namespace DreamWind::Hlsl;
		bWhole = false;
		const float Own = Grid.RuntimeTopAt(X, Y);
		if (!DW_HeightKnown(Own))
		{
			return Own;
		}
		// Cell centres at (i + 0.5) * CellSize.
		const double FX = X / Grid.CellSize - 0.5 - Grid.WindowMin.X;
		const double FY = Y / Grid.CellSize - 0.5 - Grid.WindowMin.Y;
		const int32 X0 = FMath::FloorToInt32(FX);
		const int32 Y0 = FMath::FloorToInt32(FY);
		const float TX = float(FX - X0);
		const float TY = float(FY - Y0);
		auto Cell = [&Grid](int32 CX, int32 CY)
		{
			return CX >= 0 && CY >= 0 && CX < Grid.Size && CY < Grid.Size ? Grid.Heights[CY * Grid.Size + CX] : FDreamWindTerrainGridData::NotSwept;
		};
		const float H[4] = { Cell(X0, Y0), Cell(X0 + 1, Y0), Cell(X0, Y0 + 1), Cell(X0 + 1, Y0 + 1) };
		const float Weights[4] = { (1.0f - TX) * (1.0f - TY), TX * (1.0f - TY), (1.0f - TX) * TY, TX * TY };
		bWhole = DW_HeightKnown(H[0]) && DW_HeightKnown(H[1]) && DW_HeightKnown(H[2]) && DW_HeightKnown(H[3]);
		if (bWhole)
		{
			return FMath::Lerp(FMath::Lerp(H[0], H[1], TX), FMath::Lerp(H[2], H[3], TX), TY);
		}
		// (The point's own cell is known and weighs a quarter at least.)
		float Sum = 0.0f, Weight = 0.0f;
		for (int32 i = 0; i < 4; ++i)
		{
			if (DW_HeightKnown(H[i]))
			{
				Sum += Weights[i] * H[i];
				Weight += Weights[i];
			}
		}
		return Sum / Weight;
	}

	float TerrainHeightAt(const FDreamWindTerrainGridData* Grid, const FDreamWindTerrainCpuData* Baked, double X, double Y, bool& bWhole)
	{
		using namespace DreamWind::Hlsl;
		bWhole = true;
		const bool bBakedInside = Baked && Baked->IsInside(X, Y);
		if (RuntimeCovers(Grid, X, Y))
		{
			const float Height = RuntimeHeightAt(*Grid, X, Y, bWhole);
			if (DW_HeightCaptured(Height) || !bBakedInside)
			{
				return Height;
			}
			bWhole = true;
		}
		if (!Baked || !Baked->Bounds.bIsValid)
		{
			bWhole = false;
			return FDreamWindTerrainGridData::NotSwept;
		}
		return Baked->HeightBilinear(FMath::Clamp(X, Baked->Bounds.Min.X, Baked->Bounds.Max.X), FMath::Clamp(Y, Baked->Bounds.Min.Y, Baked->Bounds.Max.Y), 0)
			+ Baked->HeightBase;
	}

	float LowAt(const FDreamWindTerrainGridData* Grid, const FDreamWindTerrainCpuData* Baked, double X, double Y, float Radius)
	{
		using namespace DreamWind::Hlsl;
		if (!RuntimeCovers(Grid, X, Y) && !(Baked && Baked->IsInside(X, Y)))
		{
			return 0.0f;
		}
		bool bWhole = false;
		const float Here = TerrainHeightAt(Grid, Baked, X, Y, bWhole);
		if (!DW_HeightKnown(Here) || !bWhole)
		{
			// (None right where the ground ends.)
			return 0.0f;
		}
		// The heights on opposite sides: both or neither (an even slope's two sides cancel out; one alone would make a
		// hollow or a rise of it). Neither: so high that DSF_GroundLow leaves them out.
		auto Pair = [Grid, Baked, X, Y, Here](double DX, double DY, float& OutA, float& OutB)
		{
			bool bWholeA = false, bWholeB = false;
			const float A = TerrainHeightAt(Grid, Baked, X + DX, Y + DY, bWholeA);
			const float B = TerrainHeightAt(Grid, Baked, X - DX, Y - DY, bWholeB);
			const bool bBoth = bWholeA && bWholeB;
			OutA = bBoth ? A : Here + 1.0e6f;
			OutB = bBoth ? B : Here + 1.0e6f;
		};
		const double R = FMath::Max(Radius, 50.0f), H = R * 0.5;
		float4 A, B;
		Pair(R, 0.0, A.x, A.y);
		Pair(0.0, R, A.z, A.w);
		Pair(H, H, B.x, B.y);
		Pair(H, -H, B.z, B.w);
		return DSF_GroundLow(Here, A, B);
	}
}
