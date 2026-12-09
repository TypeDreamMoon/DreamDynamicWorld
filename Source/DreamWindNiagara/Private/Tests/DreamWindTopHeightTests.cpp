// Copyright DreamMoon. All Rights Reserved.

#include "NiagaraDataInterfaceDreamWind.h"
#include "DreamWindSubsystem.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWindTopHeightTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	constexpr float None = DW_TOP_NONE;
	constexpr float Unknown = FDreamWindTerrainGridData::Unknown;
	constexpr float NotSwept = FDreamWindTerrainGridData::NotSwept;

	/**
	 * The top-height lines of NiagaraDataInterfaceDreamWindTemplate.ush, step for step: the near level's texel where the
	 * near level reaches; the far's where the near has not swept the point (or does not reach); the baked map's where
	 * neither has; DW_TopHeight over them. (Kept beside the shader by hand: change one, change the other.)
	 */
	float GpuTop(bool bNearReaches, float Near, bool bFarReaches, float Far, bool bBakedInside, float Baked)
	{
		using namespace DreamWind::Hlsl;
		float Runtime = DW_HEIGHT_NOT_CAPTURED;
		if (bNearReaches)
		{
			Runtime = Near;
		}
		if (!DW_HeightCaptured(Runtime) && bFarReaches)
		{
			Runtime = Far;
		}
		const bool bInside = !DW_HeightCaptured(Runtime) && bBakedInside;
		return DW_TopHeight(Runtime, bInside, bInside ? Baked : None);
	}
}

// SampleWindDeviation's TopHeight, one rule on the CPU and the GPU (DW_TopHeight): the runtime terrain map's height where it
// has one; none where it swept the spot and found nothing; the baked map's where it has not swept it yet (or does not
// reach); none beyond the baked map.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWindTopHeightTest, "DreamWind.Niagara.TopHeight", DreamWindTopHeightTests::Flags)
bool FDreamWindTopHeightTest::RunTest(const FString& Parameters)
{
	using namespace DreamWindTopHeightTests;
	using DreamWind::Hlsl::DW_TopHeight;

	// The rule.
	TestEqual(TEXT("rule: a known height"), DW_TopHeight(420.0f, true, 150.0f), 420.0f);
	TestEqual(TEXT("rule: a known height deep down"), DW_TopHeight(-999999.0f, true, 150.0f), -999999.0f);
	TestEqual(TEXT("rule: swept, nothing there: none, not the baked map"), DW_TopHeight(Unknown, true, 150.0f), None);
	TestEqual(TEXT("rule: not swept yet: the baked map"), DW_TopHeight(NotSwept, true, 150.0f), 150.0f);
	TestEqual(TEXT("rule: not swept, beyond the baked map: none"), DW_TopHeight(NotSwept, false, 150.0f), None);

	// The GPU's order of the levels.
	TestEqual(TEXT("GPU: the near level's"), GpuTop(true, 420.0f, true, 380.0f, true, 150.0f), 420.0f);
	TestEqual(TEXT("GPU: the near has not swept it: the far's"), GpuTop(true, NotSwept, true, 380.0f, true, 150.0f), 380.0f);
	TestEqual(TEXT("GPU: the near swept nothing there: none (the far is not asked)"), GpuTop(true, Unknown, true, 380.0f, true, 150.0f), None);
	TestEqual(TEXT("GPU: neither has swept it: the baked map"), GpuTop(true, NotSwept, true, NotSwept, true, 150.0f), 150.0f);
	TestEqual(TEXT("GPU: only the far reaches"), GpuTop(false, 0.0f, true, 380.0f, true, 150.0f), 380.0f);
	TestEqual(TEXT("GPU: no level reaches: the baked map"), GpuTop(false, 0.0f, false, 0.0f, true, 150.0f), 150.0f);
	TestEqual(TEXT("GPU: nothing reaches: none"), GpuTop(false, 0.0f, false, 0.0f, false, 150.0f), None);

	// The CPU: a 4 x 4 grid of 4 m cells from the origin (a known cell, one swept with nothing there, one not swept yet, the
	// rest at 3 m) over a baked map of 32 m at 1 m above its base of 0.5 m.
	FDreamWindTerrainGridData Grid;
	Grid.WindowMin = FIntPoint(0, 0);
	Grid.Size = 4;
	Grid.CellSize = 400.0f;
	Grid.Derived.Init(FVector4f(1.0f, 0.0f, 0.0f, Unknown), 16);
	Grid.Heights.Init(300.0f, 16);
	Grid.Heights[0] = 500.0f;
	Grid.Heights[1] = Unknown;
	Grid.Heights[2] = NotSwept;
	FDreamWindTerrainCpuData Baked;
	Baked.Bounds = FBox2D(FVector2D(0.0, 0.0), FVector2D(3200.0, 3200.0));
	Baked.Width = 2;
	Baked.Height = 2;
	Baked.HeightBase = 50.0f;
	Baked.Texels.Init(FVector4f(1.0f, 0.0f, 0.0f, 100.0f), 8);
	if (!TestTrue(TEXT("the grid is whole"), Grid.IsValid()))
	{
		return false;
	}
	auto Cpu = [&](double X, double Y) { return UNiagaraDataInterfaceDreamWind::CpuTopHeight(&Grid, &Baked, X, Y); };
	TestEqual(TEXT("CPU: a known cell"), Cpu(200.0, 200.0), 500.0f);
	TestEqual(TEXT("CPU: swept with nothing there: none (it was the baked map's)"), Cpu(600.0, 200.0), None);
	TestEqual(TEXT("CPU: not swept yet: the baked map"), Cpu(1000.0, 200.0), 150.0f);
	TestEqual(TEXT("CPU: beyond the grid, on the baked map"), Cpu(2000.0, 2000.0), 150.0f);
	TestEqual(TEXT("CPU: beyond both"), Cpu(5000.0, 5000.0), None);
	TestEqual(TEXT("CPU: no grid: the baked map"), UNiagaraDataInterfaceDreamWind::CpuTopHeight(nullptr, &Baked, 600.0, 200.0), 150.0f);
	TestEqual(TEXT("CPU: neither"), UNiagaraDataInterfaceDreamWind::CpuTopHeight(nullptr, nullptr, 200.0, 200.0), None);
	TestEqual(TEXT("the grid's own: not swept beyond its window"), Grid.RuntimeTopAt(2000.0, 2000.0), NotSwept);
	TestEqual(TEXT("the grid's own: its cell inside"), Grid.RuntimeTopAt(600.0, 200.0), Unknown);
	return true;
}

#endif
