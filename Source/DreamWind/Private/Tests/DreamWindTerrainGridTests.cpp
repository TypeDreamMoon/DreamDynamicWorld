// Copyright DreamMoon. All Rights Reserved.

// The runtime terrain wind map's CPU grid: a wall across the wind shelters what stands behind it, up to the lee's wedge,
// and not what stands before it or above the wedge (within 5 %: the wall also nudges the blurred terrain's speed-up); cells
// not swept yet leave the sample to whatever stands in. Cells with nothing below (Unknown) take no part in the blurred
// terrain: what the known cells round one make of its wind is theirs alone.

#include "CoreMinimal.h"
#include "DreamWindHlslShim.h"
#include "DreamWindSettings.h"
#include "DreamWindSubsystem.h"
#include "DreamWindTerrainGrid.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWindTerrainGridTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** The wind along +x at 1000 cm/s, sampled through the grid at a point. */
	float SpeedAt(const FDreamWindTerrainGridData& Grid, const FVector& P)
	{
		using namespace DreamWind::Hlsl;
		FDreamWindSample S;
		S.Velocity = float3(1000.0f, 0.0f, 0.0f);
		S.Gust = 1.0f;
		const FDreamWindSample Out = Grid.Apply(S, float3(float(P.X), float(P.Y), float(P.Z)));
		return length(Out.Velocity);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWindTerrainGridShadowTest, "DreamWind.Terrain.GridShadow", DreamWindTerrainGridTests::Flags)
bool FDreamWindTerrainGridShadowTest::RunTest(const FString& Parameters)
{
	using namespace DreamWindTerrainGridTests;
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	TSharedRef<FDreamWindTerrainGrid, ESPMode::ThreadSafe> Builder = MakeShared<FDreamWindTerrainGrid, ESPMode::ThreadSafe>();
	const int32 N = Builder->GetSize();
	const float Cell = Builder->GetCellSize();
	// The window centred on the origin; flat ground at 0, a 3 m wall one cell thick across the wind at cell column N / 2.
	const FIntPoint Min(-N / 2, -N / 2);
	const int32 WallColumn = N / 2;
	TArray<float> Heights;
	Heights.Init(0.0f, N * N);
	for (int32 Y = 0; Y < N; ++Y)
	{
		Heights[Y * N + WallColumn] = 300.0f;
	}
	Builder->SetHeightsForTest(Min, Heights, FVector(1.0, 0.0, 0.0));
	const TSharedPtr<const FDreamWindTerrainGridData, ESPMode::ThreadSafe> Grid = Builder->GetSnapshot();
	if (!TestTrue(TEXT("a snapshot"), Grid.IsValid() && Grid->IsValid()))
	{
		return false;
	}
	const double WallX = (Min.X + WallColumn + 0.5) * Cell;
	const float Open = SpeedAt(*Grid, FVector(WallX - 2000.0, 0.0, 100.0));
	const float Behind = SpeedAt(*Grid, FVector(WallX + 1.5 * Cell, 0.0, 100.0));
	const float AboveWedge = SpeedAt(*Grid, FVector(WallX + 1.5 * Cell, 0.0, 600.0));
	// The wedge: 3 m high, falling Slope cm per cm downwind, so it ends 300 / Slope behind the wall.
	const double Reach = 300.0 / FMath::Max(Settings->OcclusionSlope, 0.01f);
	const float FarBehind = SpeedAt(*Grid, FVector(WallX + Reach + 3.0 * Cell, 0.0, 100.0));
	AddInfo(FString::Printf(TEXT("upwind %.0f, just behind at 1 m %.0f, just behind at 6 m %.0f, past the lee %.0f (cm/s)"), Open, Behind, AboveWedge, FarBehind));
	TestTrue(TEXT("upwind of the wall the wind is whole"), FMath::IsNearlyEqual(Open, 1000.0f, 50.0f));
	TestTrue(TEXT("just behind it, low down, the wind is sheltered by the shadow's strength"), Behind < 1000.0f * (1.0f - 0.8f * Settings->OcclusionStrength));
	TestTrue(TEXT("above the lee's wedge the wind is whole"), FMath::IsNearlyEqual(AboveWedge, 1000.0f, 50.0f));
	TestTrue(TEXT("past the wedge's reach the wind is whole again"), FMath::IsNearlyEqual(FarBehind, 1000.0f, 50.0f));
	TestEqual(TEXT("the wall's top is the cell's height"), Grid->HeightAt(WallX, 0.0), 300.0f);

	// The wind turns round: the lee moves to the other side.
	Builder->SetHeightsForTest(Min, Heights, FVector(-1.0, 0.0, 0.0));
	const TSharedPtr<const FDreamWindTerrainGridData, ESPMode::ThreadSafe> Turned = Builder->GetSnapshot();
	TestTrue(TEXT("with the wind from the other side, the lee is on the other side"),
		SpeedAt(*Turned, FVector(WallX - 1.5 * Cell, 0.0, 100.0)) < 1000.0f * (1.0f - 0.8f * Settings->OcclusionStrength)
		&& FMath::IsNearlyEqual(SpeedAt(*Turned, FVector(WallX + 1.5 * Cell, 0.0, 100.0)), 1000.0f, 50.0f));

	// Cells not swept yet: the grid does not cover them (the baked map, if any, stands in).
	TArray<float> Unswept;
	Unswept.Init(FDreamWindTerrainGridData::NotSwept, N * N);
	Builder->SetHeightsForTest(Min, Unswept, FVector(1.0, 0.0, 0.0));
	TestEqual(TEXT("an unswept grid covers nothing"), Builder->GetSnapshot()->Weight(0.0, 0.0), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWindTerrainGridUnknownTest, "DreamWind.Terrain.GridUnknown", DreamWindTerrainGridTests::Flags)
bool FDreamWindTerrainGridUnknownTest::RunTest(const FString& Parameters)
{
	using namespace DreamWindTerrainGridTests;
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	const FDreamWindTerrainBakeSettings& Shape = Settings->RuntimeShape;
	TSharedRef<FDreamWindTerrainGrid, ESPMode::ThreadSafe> Builder = MakeShared<FDreamWindTerrainGrid, ESPMode::ThreadSafe>();
	const int32 N = Builder->GetSize();
	const float Cell = Builder->GetCellSize();
	const int32 Radius = FMath::Clamp(FMath::RoundToInt(Shape.BlurRadius / Cell / 2.0f), 1, N / 2);
	constexpr float Unknown = FDreamWindTerrainGridData::Unknown;
	using FHeight = TFunction<float(int32, int32)>;
	auto Derive = [&Builder, N](const FHeight& Height)
	{
		TArray<float> Heights;
		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				Heights.Add(Height(X, Y));
			}
		}
		Builder->SetHeightsForTest(FIntPoint(-N / 2, -N / 2), Heights, FVector(1.0, 0.0, 0.0));
		return Builder->GetSnapshot();
	};
	auto Island = [N](int32 X, int32 Y) { return X >= N / 2 - 8 && X < N / 2 + 8 && Y >= N / 2 - 8 && Y < N / 2 + 8; };

	// Ground that shapes the wind, with nothing round it: each known cell's speed-up and steering from the plain mean of
	// every known height in the square round it and its neighbours (worked out in one go, in doubles).
	struct FGround
	{
		const TCHAR* Name;
		FHeight Height;
		bool bShapes;
	};
	const FGround Grounds[] = {
		{ TEXT("a slope 30 m up"), [=](int32 X, int32 Y) { return Island(X, Y) ? 3000.0f + 40.0f * X - 15.0f * Y : Unknown; }, true },
		{ TEXT("a step 30 m up"), [=](int32 X, int32 Y) { return Island(X, Y) ? (X < N / 2 ? 3000.0f : 3500.0f) : Unknown; }, true },
		{ TEXT("flat grounds 30 m apart in height"), [=](int32 X, int32 Y) { return Island(X, Y) ? 3000.0f : Y >= N / 2 + 16 && Y < N / 2 + 24 ? 0.0f : Unknown; }, false },
		{ TEXT("one cell"), [=](int32 X, int32 Y) { return X == N / 2 && Y == N / 2 ? 3000.0f : Unknown; }, false } };
	for (const FGround& G : Grounds)
	{
		const TSharedPtr<const FDreamWindTerrainGridData, ESPMode::ThreadSafe> Grid = Derive(G.Height);
		if (!TestTrue(*FString::Printf(TEXT("%s: a snapshot"), G.Name), Grid.IsValid() && Grid->IsValid()))
		{
			return false;
		}
		auto Known = [&](int32 X, int32 Y) { return X >= 0 && Y >= 0 && X < N && Y < N && G.Height(X, Y) > -1.0e6f; };
		auto Mean = [&](int32 X0, int32 Y0, double& Out)
		{
			double Sum = 0.0;
			int32 Count = 0;
			for (int32 Y = Y0 - Radius; Y <= Y0 + Radius; ++Y)
			{
				for (int32 X = X0 - Radius; X <= X0 + Radius; ++X)
				{
					if (Known(X, Y))
					{
						Sum += G.Height(X, Y);
						++Count;
					}
				}
			}
			Out = Count > 0 ? Sum / Count : 0.0;
			return Count > 0;
		};
		int32 KnownCells = 0, BadUnknown = 0, NeighboursMissing = 0, NotExact = 0;
		double WorstSpeed = 0.0, WorstSteer = 0.0;
		// (The window's edge repeats its last cells: kept out of the square's reach.)
		for (int32 Y = Radius + 1; Y < N - Radius - 1; ++Y)
		{
			for (int32 X = Radius + 1; X < N - Radius - 1; ++X)
			{
				const FVector4f& D = Grid->Derived[Y * N + X];
				if (!Known(X, Y))
				{
					BadUnknown += D.X != 1.0f || D.Y != 0.0f || D.Z != 0.0f ? 1 : 0;
					continue;
				}
				++KnownCells;
				double Here = 0.0, Xp = 0.0, Xm = 0.0, Yp = 0.0, Ym = 0.0;
				NeighboursMissing += Mean(X, Y, Here) && Mean(X + 1, Y, Xp) && Mean(X - 1, Y, Xm) && Mean(X, Y + 1, Yp) && Mean(X, Y - 1, Ym) ? 0 : 1;
				const double Speed = 1.0 + Shape.ExposureGain * FMath::Clamp((G.Height(X, Y) - Here) / FMath::Max(double(Shape.ExposureScale), 1.0), -1.0, 1.0);
				FVector2D Steer = FVector2D(Xp - Xm, Yp - Ym) * (-Shape.SteerGain / (2.0 * Cell));
				if (Steer.Size() > Shape.MaxSteer)
				{
					Steer *= Shape.MaxSteer / Steer.Size();
				}
				WorstSpeed = FMath::Max(WorstSpeed, FMath::Abs(Speed - D.X));
				WorstSteer = FMath::Max(WorstSteer, (Steer - FVector2D(D.Y, D.Z)).Size());
				NotExact += D.X != 1.0f || D.Y != 0.0f || D.Z != 0.0f ? 1 : 0;
			}
		}
		AddInfo(FString::Printf(TEXT("%s: %d known cells off the worked-out speed by up to %.6f, steering by up to %.6f; %d shape the wind"), G.Name, KnownCells, WorstSpeed, WorstSteer, NotExact));
		const FString At = FString(G.Name) + TEXT(": ");
		TestTrue(*(At + TEXT("there are known cells")), KnownCells > 0);
		TestEqual(*(At + TEXT("every known cell's neighbours have a mean")), NeighboursMissing, 0);
		TestEqual(*(At + TEXT("cells with nothing below: exactly 1, no steering")), BadUnknown, 0);
		TestTrue(*(At + TEXT("the speed-up is the known heights' own")), WorstSpeed < 1.0e-4);
		TestTrue(*(At + TEXT("the steering is the known heights' own")), WorstSteer < 1.0e-4);
		if (G.bShapes)
		{
			TestTrue(*(At + TEXT("control: it does shape the wind")), NotExact > 0);
		}
		else
		{
			TestEqual(*(At + TEXT("flat ground does not shape the wind")), NotExact, 0);
		}
	}

	// Flat ground is the same to the bit with gaps round it as without, at heights whose sums round too.
	for (const float H : { 0.0f, 20.0f, 123.456f, 9876.54f, -4321.987f })
	{
		const TSharedPtr<const FDreamWindTerrainGridData, ESPMode::ThreadSafe> Whole = Derive([H](int32, int32) { return H; });
		const TSharedPtr<const FDreamWindTerrainGridData, ESPMode::ThreadSafe> Gaps = Derive([=](int32 X, int32 Y) { return Island(X, Y) ? H : Unknown; });
		int32 Different = 0;
		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				const FVector4f& A = Whole->Derived[Y * N + X];
				const FVector4f& B = Gaps->Derived[Y * N + X];
				Different += Island(X, Y) && (A.X != B.X || A.Y != B.Y || A.Z != B.Z) ? 1 : 0;
			}
		}
		TestEqual(*FString::Printf(TEXT("flat ground at %g cm: gaps round it change nothing"), H), Different, 0);
	}

	// Nothing known anywhere; and ground deeper than 10 km, which is not supported: unknown.
	for (const float H : { Unknown, -2.0e6f })
	{
		const TSharedPtr<const FDreamWindTerrainGridData, ESPMode::ThreadSafe> Grid = Derive([=](int32 X, int32 Y) { return H + 1000.0f * float(X % 7); });
		int32 Bad = 0;
		for (const FVector4f& D : Grid->Derived)
		{
			Bad += D.X != 1.0f || D.Y != 0.0f || D.Z != 0.0f ? 1 : 0;
		}
		TestEqual(*FString::Printf(TEXT("only %g cm and thereabouts: no cell shapes the wind"), H), Bad, 0);
		TestFalse(*FString::Printf(TEXT("%g cm: not a known height"), H), DreamWind::Hlsl::DW_HeightKnown(H));
		TestTrue(*FString::Printf(TEXT("%g cm: swept all the same"), H), DreamWind::Hlsl::DW_HeightCaptured(H) && Grid->Weight(0.0, 0.0) == 1.0f);
	}
	TestTrue(TEXT("the deepest ground supported is known"), DreamWind::Hlsl::DW_HeightKnown(-999999.0f));
	TestFalse(TEXT("a cell not swept yet is neither known nor swept"),
		DreamWind::Hlsl::DW_HeightKnown(FDreamWindTerrainGridData::NotSwept) || DreamWind::Hlsl::DW_HeightCaptured(FDreamWindTerrainGridData::NotSwept));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
