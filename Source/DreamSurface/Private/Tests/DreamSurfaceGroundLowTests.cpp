// Copyright DreamMoon. All Rights Reserved.

// A contact's puddle judges the ground's lows by the cover map's rule (DreamSurfaceGroundLow.h): the runtime terrain map's
// heights where it covers a point and has swept it, the baked map's elsewhere. On a hand-built grid and baked map.

#include "DreamSurfaceGroundLow.h"
#include "DreamSurfaceHlslShim.h"
#include "DreamWindSubsystem.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSurfaceGroundLowTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	constexpr float Unknown = FDreamWindTerrainGridData::Unknown;
	constexpr float NotSwept = FDreamWindTerrainGridData::NotSwept;
	constexpr float Radius = 300.0f;
	constexpr float Base = 50.0f;

	/** A 32 x 32 grid of 1 m cells over 0 .. 32 m, the ground at Base, a cell 20 cm deep at (16, 16). */
	FDreamWindTerrainGridData MakeGrid()
	{
		FDreamWindTerrainGridData Grid;
		Grid.WindowMin = FIntPoint(0, 0);
		Grid.Size = 32;
		Grid.CellSize = 100.0f;
		Grid.Derived.Init(FVector4f(1.0f, 0.0f, 0.0f, Unknown), 32 * 32);
		Grid.Heights.Init(Base, 32 * 32);
		Grid.Heights[16 * 32 + 16] = Base - 20.0f;
		return Grid;
	}

	/** A baked map of 4 m texels over 0 .. 64 m, flat at Base but for a texel 20 cm deep at (12, 12) (x, y 48 .. 52 m). */
	FDreamWindTerrainCpuData MakeBaked()
	{
		FDreamWindTerrainCpuData Baked;
		Baked.Bounds = FBox2D(FVector2D(0.0, 0.0), FVector2D(6400.0, 6400.0));
		Baked.Width = 16;
		Baked.Height = 16;
		Baked.HeightBase = Base;
		Baked.Texels.Init(FVector4f(1.0f, 0.0f, 0.0f, 0.0f), 16 * 16 * 2);
		Baked.Texels[12 * 16 + 12].W = -20.0f;
		return Baked;
	}

	/** The contact's lows before: from the baked map alone, its heights without the base. */
	float BakedOnlyBefore(const FDreamWindTerrainCpuData& Baked, double X, double Y)
	{
		auto HeightAt = [&Baked](double PX, double PY)
		{
			return Baked.HeightBilinear(FMath::Clamp(PX, Baked.Bounds.Min.X, Baked.Bounds.Max.X), FMath::Clamp(PY, Baked.Bounds.Min.Y, Baked.Bounds.Max.Y), 0);
		};
		const double R = Radius, H = R * 0.5;
		using DreamWind::Hlsl::float4;
		const float4 A(HeightAt(X + R, Y), HeightAt(X - R, Y), HeightAt(X, Y + R), HeightAt(X, Y - R));
		const float4 B(HeightAt(X + H, Y + H), HeightAt(X - H, Y - H), HeightAt(X + H, Y - H), HeightAt(X - H, Y + H));
		return DreamWind::Hlsl::DSF_GroundLow(HeightAt(X, Y), A, B);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceContactGroundLowTest, "DreamSurface.ContactGroundLow", DreamSurfaceGroundLowTests::Flags)
bool FDreamSurfaceContactGroundLowTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceGroundLowTests;
	using namespace DreamSurface::GroundLow;
	FDreamWindTerrainGridData Grid = MakeGrid();
	const FDreamWindTerrainCpuData Baked = MakeBaked();
	if (!TestTrue(TEXT("the grid is whole"), Grid.IsValid()))
	{
		return false;
	}

	// Coverage: well inside the window (as DW_L1Weight > 0.99), not its outer eighth, not beyond.
	TestTrue(TEXT("the window's middle is covered"), RuntimeCovers(&Grid, 1600.0, 1600.0));
	TestTrue(TEXT("so is a point 2 m in from its edge"), RuntimeCovers(&Grid, 1600.0, 250.0));
	TestFalse(TEXT("not one 1 m in"), RuntimeCovers(&Grid, 1600.0, 100.0));
	TestFalse(TEXT("nor beyond"), RuntimeCovers(&Grid, 5000.0, 1600.0));
	TestFalse(TEXT("nor without a grid"), RuntimeCovers(nullptr, 1600.0, 1600.0));

	// The runtime grid's dip, where the baked map is flat: the contact finds it now (it found none before).
	const float Dip = LowAt(&Grid, &Baked, 1650.0, 1650.0, Radius);
	AddInfo(FString::Printf(TEXT("the grid's dip: %.3f cm (from the baked map alone it was %.3f)"), Dip, BakedOnlyBefore(Baked, 1650.0, 1650.0)));
	TestTrue(TEXT("the grid's dip lies low"), Dip > 15.0f);
	TestEqual(TEXT("which the baked map alone does not have"), BakedOnlyBefore(Baked, 1650.0, 1650.0), 0.0f);
	TestEqual(TEXT("flat swept ground is no dip"), LowAt(&Grid, &Baked, 800.0, 2400.0, Radius), 0.0f);

	// Heights: the grid's where it swept them (the ground's own, base and all), blended between known cells.
	bool bWhole = false;
	TestEqual(TEXT("a cell's centre: its height"), TerrainHeightAt(&Grid, &Baked, 1650.0, 1650.0, bWhole), Base - 20.0f);
	TestTrue(TEXT("(all four round it known)"), bWhole);
	TestEqual(TEXT("halfway between cell centres: the blend"), TerrainHeightAt(&Grid, &Baked, 1700.0, 1650.0, bWhole), Base - 10.0f, 1.0e-4f);

	// Not swept yet: the baked map stands in, height and lows alike.
	for (int32 Y = 8; Y < 13; ++Y)
	{
		for (int32 X = 8; X < 13; ++X)
		{
			Grid.Heights[Y * 32 + X] = NotSwept;
		}
	}
	TestEqual(TEXT("not swept: the baked map's height"), TerrainHeightAt(&Grid, &Baked, 1050.0, 1050.0, bWhole), Base, 1.0e-4f);
	TestTrue(TEXT("(a whole one)"), bWhole);
	TestEqual(TEXT("not swept, the baked map flat there: no dip"), LowAt(&Grid, &Baked, 1050.0, 1050.0, Radius), 0.0f, 1.0e-4f);
	// Not swept and beyond the baked map: no height to give.
	TestEqual(TEXT("not swept, no baked map: as the grid has it"), TerrainHeightAt(&Grid, nullptr, 1050.0, 1050.0, bWhole), NotSwept);
	TestFalse(TEXT("(not whole)"), bWhole);
	TestEqual(TEXT("and no dip"), LowAt(&Grid, nullptr, 1050.0, 1050.0, Radius), 0.0f);

	// Swept, nothing there: no ground, so no puddle, though the baked map has ground under it.
	Grid.Heights[24 * 32 + 24] = Unknown;
	TestEqual(TEXT("swept empty: no height"), TerrainHeightAt(&Grid, &Baked, 2450.0, 2450.0, bWhole), Unknown);
	TestEqual(TEXT("swept empty: no dip"), LowAt(&Grid, &Baked, 2450.0, 2450.0, Radius), 0.0f);
	// Right beside it the ground ends: the blend is not whole, and no dip is made of it.
	TestEqual(TEXT("beside empty ground: no dip"), LowAt(&Grid, &Baked, 2450.0, 2520.0, Radius), 0.0f);

	// Beyond the grid, the baked map alone: as before, its dip and its flats (the base cancels out, to rounding).
	for (const FVector2D& P : { FVector2D(5000.0, 5000.0), FVector2D(5150.0, 4900.0), FVector2D(4000.0, 4000.0) })
	{
		const float Now = LowAt(&Grid, &Baked, P.X, P.Y, Radius);
		const float Before = BakedOnlyBefore(Baked, P.X, P.Y);
		AddInfo(FString::Printf(TEXT("baked only at (%.0f, %.0f): %.4f cm, before %.4f"), P.X, P.Y, Now, Before));
		TestEqual(*FString::Printf(TEXT("baked only at (%.0f, %.0f): as before"), P.X, P.Y), Now, Before, 1.0e-3f);
	}
	TestTrue(TEXT("the baked map's dip lies low"), LowAt(&Grid, &Baked, 5000.0, 5000.0, Radius) > 5.0f);

	// Neither map: nothing.
	TestEqual(TEXT("no maps: no dip"), LowAt(nullptr, nullptr, 1650.0, 1650.0, Radius), 0.0f);
	TestEqual(TEXT("beyond both: no dip"), LowAt(&Grid, &Baked, 9000.0, 9000.0, Radius), 0.0f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
