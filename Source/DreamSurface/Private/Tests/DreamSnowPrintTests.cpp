// Copyright DreamMoon. All Rights Reserved.

#include "DreamSnowPrintHistory.h"
#include "DreamSurfaceSettings.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSettings.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWorldSubsystem.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSurface::SnowPrintTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	constexpr float Extent = 5120.0f;

	FDreamSurfaceDrive Cold(const FVector&, double)
	{
		FDreamSurfaceDrive D;
		D.Temperature = -12.0f;
		return D;
	}

	/** Read the same bin tables as TrailsCS for the texel under XY. Return the pressure of the requested shape. */
	float Pressure(const TArray<FVector4f>& Data, uint32 Grids, FVector2D XY, FVector2D At, FVector2f Sole,
		int32 Table = 0, int32* OutMatches = nullptr)
	{
		float Result = 0.0f;
		for (uint32 Side = 1; Side <= 32; Side *= 2)
		{
			if ((Side & Grids) == 0)
			{
				continue;
			}
			const int32 X = FMath::FloorToInt32((XY.X / Extent + 0.5) * Side);
			const int32 Y = FMath::FloorToInt32((XY.Y / Extent + 0.5) * Side);
			const int32 I = Table + Y * int32(Side) + X;
			if (!Data.IsValidIndex(I))
			{
				return -1.0f;
			}
			const int32 Offset = int32(Data[I].X);
			for (int32 J = 0; J < int32(Data[I].Y); ++J)
			{
				const int32 Entry = Offset + 2 * J;
				if (!Data.IsValidIndex(Entry) || !Data.IsValidIndex(Entry + 1))
				{
					return -1.0f;
				}
				const FVector4f& P = Data[Entry];
				const FVector4f& FlagsAndSole = Data[Entry + 1];
				if (FlagsAndSole.X != 1.0f || FlagsAndSole.Y != 0.0f)
				{
					return -1.0f;
				}
				if (P.X == float(At.X) && P.Y == float(At.Y) && FlagsAndSole.Z == Sole.X && FlagsAndSole.W == Sole.Y)
				{
					Result = FMath::Max(Result, P.W);
					if (OutMatches)
					{
						++*OutMatches;
					}
				}
			}
			Table += int32(Side * Side);
		}
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintReturnTest, "DreamSurface.SnowPrints.Return", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintReturnTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	FDreamSnowPrintHistory History;
	History.AdvanceTo(0.0, 1024);
	const FVector2D Home(1.0e11, -1.5e11);
	const FVector2D Far = Home + FVector2D(-2.0e8, 3.0e8);
	const FVector2D Offset(7.375, -13.125);
	const FVector2f Toe(0.6f, 0.8f);
	History.Remember(FVector(Home + Offset, 12.0), 16.0f, 0.95f, Toe, 1.0f);
	History.Remember(FVector(Home, 12.0), 16.0f, 1.0f, Toe, 0.0f);
	TestEqual(TEXT("bare ground not archived"), History.Num(), 1);
	TArray<FVector4f> Data = { FVector4f(0, 0, 4, 1), FVector4f(0, 1, 0, 0) };
	TestEqual(TEXT("no upload at rest"), History.AppendReplay(Home, Extent, &Home, Cold, Data), 0u);
	TestEqual(TEXT("nothing at the destination"), History.AppendReplay(Far, Extent, &Home, Cold, Data), 0u);
	TestEqual(TEXT("distance evicts nothing"), History.Num(), 1);
	uint32 Grids = History.AppendReplay(Home, Extent, &Far, Cold, Data);
	TestEqual(TEXT("pending water is untouched"), Data[1].Y, 1.0f);
	TestEqual(TEXT("sub-centimetre position, sole and pressure survive a long round trip"),
		Pressure(Data, Grids, Offset, Offset, Toe, 2), 0.95f);

	// The centre is in the previous map, but the left edge of the boot is in the new strip.
	const FVector2D HalfAway = Home + FVector2D(0.5 * Extent, 0.0);
	Data.Reset();
	Grids = History.AppendReplay(Home, Extent, &HalfAway, Cold, Data);
	TestEqual(TEXT("a boot across the boundary also reaches the other bin"),
		Pressure(Data, Grids, FVector2D(-2.0, Offset.Y), Offset, Toe), 0.95f);
	Data.Reset();
	Grids = History.AppendReplay(Home, Extent, nullptr, Cold, Data);
	TestEqual(TEXT("rebuilding the map keeps pressure"), Pressure(Data, Grids, Offset, Offset, Toe), 0.95f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintCrowdTest, "DreamSurface.SnowPrints.CrowdAndBudget", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintCrowdTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	FDreamSnowPrintHistory History;
	History.AdvanceTo(1000.0, 1024);
	const FVector2D Home = FVector2D::ZeroVector;
	const FVector2f Disc = FVector2f::ZeroVector;
	const FVector2D Earlier(4.0, 4.0);
	const FVector2D Later(130.0, 130.0);
	const FVector2D Large(-500.0, -500.0);
	History.Remember(FVector(Earlier, 0.0), 10.0f, 0.85f, Disc, 1.0f);
	for (int32 I = 0; I < 180; ++I)
	{
		History.Remember(FVector(40.0 + (I % 15) * 4.0, 40.0 + (I / 15) * 4.0, 0.0), 2.0f, 0.5f, Disc, 1.0f);
		History.Remember(FVector(Later, 0.0), 8.0f, I == 2 ? 0.8f : 0.35f, Disc, 1.0f);
	}
	History.Remember(FVector(Large, 0.0), 4000.0f, 0.9f, Disc, 1.0f);
	TArray<FVector4f> Data;
	uint32 Grids = History.AppendReplay(Home, Extent, nullptr, Cold, Data);
	TestTrue(TEXT("root and fine bins share the upload"), (Grids & 33u) == 33u);
	TestEqual(TEXT("a crowded crossing keeps its earlier neighbour"), Pressure(Data, Grids, Earlier, Earlier, Disc), 0.85f);
	int32 Matches = 0;
	TestEqual(TEXT("repeated marks keep the deepest pressure"), Pressure(Data, Grids, Later, Later, Disc, 0, &Matches), 0.8f);
	TestEqual(TEXT("identical shapes replay once in this bin"), Matches, 1);
	TestEqual(TEXT("large disc reaches another bin"), Pressure(Data, Grids, Later, Large, Disc), 0.9f);
	TestTrue(TEXT("no more than four pairs per unique mark"), Data.Num() <= 1365 + 183 * 8);

	History.AdvanceTo(1000.0, 2);
	TestEqual(TEXT("shrinking the budget keeps two"), History.Num(), 2);
	Data.Reset();
	Grids = History.AppendReplay(Home, Extent, nullptr, Cold, Data);
	TestEqual(TEXT("oldest released"), Pressure(Data, Grids, Earlier, Earlier, Disc), 0.0f);
	TestEqual(TEXT("latest small print survives, independent of pressure"), Pressure(Data, Grids, Later, Later, Disc), 0.35f);
	History.AdvanceTo(990.0, 2);
	TestEqual(TEXT("rewind releases the previous timeline"), History.Num(), 0);
	History.Remember(FVector(Earlier, 0.0), 10.0f, 1.0f, Disc, 1.0f);
	History.Clear();
	History.Remember(FVector(Later, 0.0), 10.0f, 1.0f, Disc, 1.0f);
	TestEqual(TEXT("a fresh contact on the clearing frame survives"), History.Num(), 1);
	History.AdvanceTo(990.0, 0);
	History.Remember(FVector(Earlier, 0.0), 10.0f, 1.0f, Disc, 1.0f);
	TestEqual(TEXT("zero budget opts out"), History.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintWeatherTest, "DreamSurface.SnowPrints.Weather", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintWeatherTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	FDreamSnowPrintHistory History;
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	const bool bKeep = S->bKeepSnowPrintsUntilThaw;
	S->bKeepSnowPrintsUntilThaw = false;
	ON_SCOPE_EXIT { S->bKeepSnowPrintsUntilThaw = bKeep; };
	const FVector2D Home = FVector2D::ZeroVector;
	const FVector2D Old(50, 50), Fresh(110, 110), Sheltered(-1100, -300);
	const FVector2f Disc = FVector2f::ZeroVector;
	History.AdvanceTo(0.0, 12);
	History.Remember(FVector(Old, 0.0), 10.0f, 1.0f, Disc, 1.0f);
	History.Remember(FVector(Sheltered, 0.0), 10.0f, 1.0f, Disc, 1.0f);
	const double Hours = 0.1 * FMath::Min3(S->PrintFadeHours, S->PrintWindHours, S->PrintFillHours);
	History.AdvanceTo(3600.0 * Hours, 12);
	History.Remember(FVector(Fresh, 0.0), 10.0f, 1.0f, Disc, 1.0f);
	auto Storm = [](const FVector& P, double T)
	{
		FDreamSurfaceDrive Drive = Cold(P, T);
		Drive.Snow = P.X > 0.0 ? 1.0f : 0.0f;
		Drive.Wind = P.X > 0.0 ? 0.8f : 0.0f;
		return Drive;
	};
	TArray<FVector4f> Data;
	uint32 Grids = History.AppendReplay(Home, Extent, nullptr, Storm, Data);
	const float Expected = float(FMath::Exp(-Hours * (1.0 / S->PrintFadeHours + 1.0 / S->PrintFillHours + 0.8 / S->PrintWindHours)));
	TestNearlyEqual(TEXT("snow and wind at the print"), Pressure(Data, Grids, Old, Old, Disc), Expected, 1.e-5f);
	TestNearlyEqual(TEXT("a different cell only settles"), Pressure(Data, Grids, Sheltered, Sheltered, Disc),
		float(FMath::Exp(-Hours / S->PrintFadeHours)), 1.e-5f);
	TestEqual(TEXT("a new contact is not aged retroactively"), Pressure(Data, Grids, Fresh, Fresh, Disc), 1.0f);
	Data.Reset();
	Grids = History.AppendReplay(Home, Extent, nullptr, Storm, Data);
	TestNearlyEqual(TEXT("a second visit at the same time applies no extra decay"), Pressure(Data, Grids, Old, Old, Disc), Expected, 1.e-5f);

	// One patch melts, another floods. New snow afterwards cannot bring either old print back.
	History.AdvanceTo(3600.0 * Hours + 2.0 * UDreamSurfaceSubsystem::StepSeconds(), 12);
	Data.Reset();
	Grids = History.AppendReplay(Home, Extent, nullptr, [S](const FVector& P, double T)
	{
		FDreamSurfaceDrive Drive = Cold(P, T);
		if (P.X > 0.0)
		{
			Drive.Temperature = 1000.0f * S->Rates.MeltHours;
			Drive.Rain = Drive.Sunlight = 1.0f;
		}
		else
		{
			Drive.Flood = 20.0f;
		}
		return Drive;
	}, Data);
	TestEqual(TEXT("thaw and flooding remove old marks"), Grids, 0u);
	History.AdvanceTo(3600.0 * Hours + 3.0 * UDreamSurfaceSubsystem::StepSeconds(), 12);
	TestEqual(TEXT("no print under new snow"), History.AppendReplay(Home, Extent, nullptr, Storm, Data), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintLocalWeatherTest, "DreamSurface.SnowPrints.LocalWeather", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintLocalWeatherTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	const bool bKeep = S->bKeepSnowPrintsUntilThaw;
	S->bKeepSnowPrintsUntilThaw = false;
	ON_SCOPE_EXIT { S->bKeepSnowPrintsUntilThaw = bKeep; };

	FDreamSnowPrintHistory History;
	History.AdvanceTo(0.0, 64);
	const FVector2D Home(0, 0), Previous(-0.5 * Extent, 0);
	const FVector2D Open(35, 35), Covered(55, 35);
	const FVector2f Disc(0, 0), Upper(1, 0);
	// All three positions share a 3.2 m cell. Only the contacts with identical XYZ may share a weather query.
	History.Remember(FVector(Open, 10.0), 8.0f, 1.0f, Disc, 1.0f);
	History.Remember(FVector(Open, 20.0), 8.0f, 1.0f, Upper, 1.0f);
	History.Remember(FVector(Covered, 10.0), 8.0f, 1.0f, Disc, 1.0f);
	for (int32 I = 0; I < 24; ++I)
	{
		History.Remember(FVector(Open, 10.0), 8.0f, 0.8f, Disc, 1.0f);
	}
	History.Remember(FVector(-300.0, 20.0, 0.0), 8.0f, 1.0f, Disc, 1.0f); // carried by the previous map
	History.Remember(FVector(5000.0, 20.0, 0.0), 8.0f, 1.0f, Disc, 1.0f); // outside this window
	int32 Calls = 0;
	auto Local = [&Calls](const FVector& P, double T)
	{
		++Calls;
		FDreamSurfaceDrive D = Cold(P, T);
		D.Snow = P.X < 50.0 ? 1.0f : 0.0f;
		D.Flood = P.Z > 15.0 ? 10.0f : 0.0f;
		return D;
	};
	const double Hours = FMath::Min(UDreamSurfaceSubsystem::StepSeconds() / 7200.0,
		0.1 * FMath::Min(S->PrintFadeHours, S->PrintFillHours));
	History.AdvanceTo(3600.0 * Hours, 64);
	TArray<FVector4f> Data;
	uint32 Grids = History.AppendReplay(Home, Extent, &Previous, Local, Data);
	TestEqual(TEXT("one query per entering XYZ and step"), Calls, 3);
	TestNearlyEqual(TEXT("the open print weathers in snow"), Pressure(Data, Grids, Open, Open, Disc),
		float(FMath::Exp(-Hours * (1.0 / S->PrintFillHours + 1.0 / S->PrintFadeHours))), 1.e-5f);
	TestNearlyEqual(TEXT("twenty centimetres away it stays sheltered"), Pressure(Data, Grids, Covered, Covered, Disc),
		float(FMath::Exp(-Hours / S->PrintFadeHours)), 1.e-5f);
	TestEqual(TEXT("another height at identical XY saw floodwater"), Pressure(Data, Grids, Open, Open, Upper), 0.0f);
	Data.Reset();
	History.AppendReplay(Home, Extent, &Previous, Local, Data);
	TestEqual(TEXT("paused time does not resample"), Calls, 3);
	History.AdvanceTo(3600.0 * (Hours + 8.0 * S->PrintFadeHours), 64);
	Data.Reset();
	Grids = History.AppendReplay(Home, Extent, &Previous, Local, Data);
	TestEqual(TEXT("already settled contacts need no queries"), Calls, 3);
	TestEqual(TEXT("no settled pressure returns"), Grids, 0u);
	TestEqual(TEXT("unchanged and distant cells were not touched"), History.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintRebaseTest, "DreamSurface.SnowPrints.Rebase", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintRebaseTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	FDreamSnowPrintHistory History;
	History.AdvanceTo(0.0, 8);
	const FVector2D Home(1.0e10, -1.5e10);
	const FVector2D A(-302.5, 87.125), B(14.375, -7.25);
	const FVector2f Sole(0.6f, 0.8f);
	const FVector Delta(-21000317.0, 32000103.0, -127.0);
	const FVector2D Shifted = Home + FVector2D(Delta);
	History.Remember(FVector(Home + A, 25.0), 18.0f, 0.8f, Sole, 1.0f);
	History.Remember(FVector(Home + B, 30.0), 16.0f, 0.9f, Sole, 1.0f);
	History.ShiftSnowPrints(Delta);
	TArray<FVector4f> Data;
	TestEqual(TEXT("the old numerical coordinates hold no prints"), History.AppendReplay(Home, Extent, nullptr, Cold, Data), 0u);
	uint32 Grids = History.AppendReplay(Shifted, Extent, nullptr, Cold, Data);
	TestEqual(TEXT("the translated print keeps its sub-texel position and sole"), Pressure(Data, Grids, A, A, Sole), 0.8f);
	TestEqual(TEXT("the other print crossed a different cell boundary"), Pressure(Data, Grids, B, B, Sole), 0.9f);

	History.AdvanceTo(0.5, 1);
	Data.Reset();
	TArray<FVector> Seen;
	Grids = History.AppendReplay(Shifted, Extent, nullptr, [&Seen](const FVector& P, double T)
	{
		Seen.Add(P);
		return Cold(P, T);
	}, Data);
	TestTrue(TEXT("sampling follows the shifted XY and height"), Seen.Num() == 1 && Seen[0] == FVector(Home + B, 30.0) + Delta);
	TestEqual(TEXT("the oldest contact was still evicted first"), Pressure(Data, Grids, A, A, Sole), 0.0f);
	History.ShiftSnowPrints(-Delta);
	Data.Reset();
	Grids = History.AppendReplay(Home, Extent, nullptr, Cold, Data);
	TestTrue(TEXT("the surviving record round-trips through the index"), Pressure(Data, Grids, B, B, Sole) > 0.8f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintUntilThawTest, "DreamSurface.SnowPrints.UntilThaw", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintUntilThawTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	const bool bKeep = S->bKeepSnowPrintsUntilThaw;
	const float OldMemory = S->MemoryHours, OldStep = S->StepMinutes, OldFade = S->PrintFadeHours;
	S->bKeepSnowPrintsUntilThaw = true;
	S->MemoryHours = 1.0f;
	S->StepMinutes = 15.0f;
	S->PrintFadeHours = 0.01f;
	ON_SCOPE_EXIT
	{
		S->bKeepSnowPrintsUntilThaw = bKeep;
		S->MemoryHours = OldMemory;
		S->StepMinutes = OldStep;
		S->PrintFadeHours = OldFade;
	};

	FDreamSnowPrintHistory History;
	const FVector2D Home(0, 0), Kept(40, 40), Melt(120, 40), Flood(205, 40), Bare(285, 40);
	const FVector2f Toe(1, 0);
	History.AdvanceTo(0.0, 12);
	for (const FVector2D& XY : { Kept, Melt, Flood, Bare })
	{
		History.Remember(FVector(XY, 20.0), 12.0f, 0.83f, Toe, 1.0f);
	}
	const double Step = UDreamSurfaceSubsystem::StepSeconds();
	const double First = 8.0 * Step;
	// Twelve full steps and a half: only steps 8..11 plus the partial step 12 are known.
	History.AdvanceTo(12.5 * Step, 12);
	int32 KeptSamples = 0;
	double Earliest = 1.e12;
	TArray<FVector4f> Data;
	uint32 Grids = History.AppendReplay(Home, Extent, nullptr, [&](const FVector& P, double T)
	{
		FDreamSurfaceDrive D = Cold(P, T);
		Earliest = FMath::Min(Earliest, T);
		KeptSamples += P.X == Kept.X ? 1 : 0;
		D.Wind = 1.0f;
		// First cold and dry. Then snow covers the ground again except on the bare patch.
		D.Snow = T > First && P.X != Bare.X ? 1.0f : 0.0f;
		if (T == First && P.X == Melt.X)
		{
			D.Temperature = 1000.0f * S->Rates.MeltHours;
			D.Rain = D.Sunlight = 1.0f;
		}
		if (T == First && P.X == Flood.X)
		{
			D.Flood = 10.0f;
		}
		return D;
	}, Data);
	TestEqual(TEXT("the earliest sample lies on the surface integral's first step"), Earliest, First);
	TestEqual(TEXT("one partial and four complete steps"), KeptSamples, 5);
	TestEqual(TEXT("fresh snow, wind and settling do not soften a protected impression"),
		Pressure(Data, Grids, Kept, Kept, Toe), 0.83f);
	TestEqual(TEXT("a known thaw cannot be undone by later snow"), Pressure(Data, Grids, Melt, Melt, Toe), 0.0f);
	TestEqual(TEXT("a known flood cannot be undone by later snow"), Pressure(Data, Grids, Flood, Flood, Toe), 0.0f);
	TestEqual(TEXT("the surface timeline has no snow left at the bare site"), Pressure(Data, Grids, Bare, Bare, Toe), 0.0f);
	TestEqual(TEXT("only the surviving print stays in memory"), History.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintRouteTest, "DreamSurface.SnowPrints.LongRoute", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintRouteTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	// Walk the entire 100 km at 80 cm per step without advancing the weather. A far teleport alone
	// would not exercise the memory budget, the cell index or the size of a returning upload.
	constexpr int32 Intervals = 125000;
	constexpr int32 Budget = 131072;
	const FVector2D Start(-8530000.375, 6240011.125);
	const FVector2f Toe(1.0f, 0.0f);
	auto Foot = [&](int32 I)
	{
		return Start + FVector2D(80.0 * I, (I & 1) ? 11.0 : -11.0);
	};
	FDreamSnowPrintHistory History;
	History.AdvanceTo(50.0, Budget);
	const double Begin = FPlatformTime::Seconds();
	for (int32 I = 0; I <= Intervals; ++I)
	{
		History.Remember(FVector(Foot(I), 0.0), 12.0f, I ? 0.78f : 0.94f, Toe, 1.0f);
	}
	const double Recorded = FPlatformTime::Seconds();
	TestEqual(TEXT("no distance eviction along a continuous route"), History.Num(), Intervals + 1);
	int32 Samples = 0;
	auto Drive = [&](const FVector& Position, double Time)
	{
		++Samples;
		return Cold(Position, Time);
	};
	TArray<FVector4f> Upload;
	for (const int32 I : { Intervals, Intervals / 2, 0 })
	{
		Upload.Reset();
		const FVector2D Here = Foot(I);
		const uint32 Grids = History.AppendReplay(Here, Extent, nullptr, Drive, Upload);
		TestEqual(TEXT("exact pressure in each returning window"), Pressure(Upload, Grids, FVector2D::ZeroVector, FVector2D::ZeroVector, Toe), I ? 0.78f : 0.94f);
		TestTrue(TEXT("transfer bounded by local marks and their bins"), Upload.Num() * sizeof(FVector4f) < 32 * 1024);
	}
	TestEqual(TEXT("a paused route needs no weather sampling"), Samples, 0);
	const double Returned = FPlatformTime::Seconds();
	AddInfo(FString::Printf(TEXT("%d contacts over 100 km, %.2f ms to record, %.2f ms for three window lookups, %d bytes in the last upload"),
		History.Num(), 1000.0 * (Recorded - Begin), 1000.0 * (Returned - Recorded), int32(Upload.Num() * sizeof(FVector4f))));
	History.AdvanceTo(50.0, Intervals);
	Upload.Reset();
	const FVector2D Home = Foot(0);
	const uint32 Trimmed = History.AppendReplay(Home, Extent, nullptr, Drive, Upload);
	TestEqual(TEXT("trimming one record removes the very first step"), Pressure(Upload, Trimmed, FVector2D::ZeroVector, FVector2D::ZeroVector, Toe), 0.0f);
	TestEqual(TEXT("the neighbouring step still exists"), Pressure(Upload, Trimmed, Foot(1) - Home, Foot(1) - Home, Toe), 0.78f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintRoundTripTest, "DreamSurface.SnowPrints.RoundTrip", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	TGuardValue<bool> Keep(S->bKeepSnowPrintsUntilThaw, true);

	// Two 100 km legs at 0.5 m per step and 1.5 m/s. Walk back on the same track in the
	// opposite direction. Newer steps must not substitute for the original pressure.
	constexpr int32 Intervals = 200000;
	constexpr int32 Budget = 524288;
	const FVector2D Start(-8530000.375, 6240011.125);
	const FVector2f Outward(1.0f, 0.0f), Inward(-1.0f, 0.0f);
	auto Point = [&](int32 I) { return Start + FVector2D(I * 50.0, (I & 1) ? 11.0 : -11.0); };
	FDreamSnowPrintHistory History;
	const double Begin = FPlatformTime::Seconds();
	for (int32 Step = 0; Step <= Intervals * 2; ++Step)
	{
		const bool bOut = Step <= Intervals;
		const int32 I = bOut ? Step : Intervals * 2 - Step;
		History.AdvanceTo(50.0 + Step / 3.0, Budget);
		History.Remember(FVector(Point(I), 0.0), 11.0f, bOut ? 0.94f : 0.71f, bOut ? Outward : Inward, 1.0f);
	}
	const double Recorded = FPlatformTime::Seconds();
	TestEqual(TEXT("unbroken return journey"), History.Num(), Intervals * 2 + 1);
	int32 Samples = 0;
	auto Snowing = [&](const FVector& P, double T)
	{
		++Samples;
		FDreamSurfaceDrive D = Cold(P, T);
		D.Snow = 0.5f;
		D.Wind = 0.8f;
		return D;
	};
	TArray<FVector4f> Upload;
	for (const int32 I : { Intervals - 1, Intervals / 2, 0 })
	{
		Upload.Reset();
		const uint32 Grids = History.AppendReplay(Point(I), Extent, nullptr, Snowing, Upload);
		TestEqual(TEXT("original print after a snowy round trip"), Pressure(Upload, Grids, FVector2D::ZeroVector, FVector2D::ZeroVector, Outward), 0.94f);
		TestEqual(TEXT("independent returning print"), Pressure(Upload, Grids, FVector2D::ZeroVector, FVector2D::ZeroVector, Inward), 0.71f);
		TestTrue(TEXT("only the nearby track transfers"), Upload.Num() * sizeof(FVector4f) < 64 * 1024);
	}
	TestTrue(TEXT("the clock advanced through the snowfall"), Samples > 0);
	AddInfo(FString::Printf(TEXT("%d contacts over 2 x 100 km, %.2f ms to record, %.2f ms to revisit three windows, %d weather samples, %d bytes at home"),
		History.Num(), 1000.0 * (Recorded - Begin), 1000.0 * (FPlatformTime::Seconds() - Recorded), Samples, int32(Upload.Num() * sizeof(FVector4f))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintDryWindowTest, "DreamSurface.SnowPrints.DryWindow", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintDryWindowTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	TGuardValue<bool> Keep(S->bKeepSnowPrintsUntilThaw, true);
	TGuardValue<float> Memory(S->MemoryHours, 1.0f);
	TGuardValue<float> StepMinutes(S->StepMinutes, 15.0f);
	TGuardValue<float> Settle(S->Rates.SettleHours, 6.0f);
	const double Step = UDreamSurfaceSubsystem::StepSeconds();
	const FVector2D Home(0, 0), Dry(40, 40), Snowy(90, 40);
	const FVector2f Sole(1, 0);
	FDreamSnowPrintHistory Frequent, Away;
	for (FDreamSnowPrintHistory* H : { &Frequent, &Away })
	{
		H->AdvanceTo(0.0, 8);
		H->Remember(FVector(Dry, 0.0), 10.0f, 0.9f, Sole, 1.0f);
		H->Remember(FVector(Snowy, 0.0), 10.0f, 0.8f, Sole, 1.0f);
	}

	int32 Samples = 0;
	auto Drive = [&](const FVector& P, double T)
	{
		++Samples;
		FDreamSurfaceDrive D = Cold(P, T);
		// One site receives snow in the second step. Both receive it again just after the dry window.
		D.Snow = (P.X == Snowy.X && T == Step) || T >= 4.0 * Step ? 1.0f : 0.0f;
		return D;
	};
	TArray<FVector4f> Data;
	auto Visit = [&](FDreamSnowPrintHistory& H, double T)
	{
		H.AdvanceTo(T, 8);
		Data.Reset();
		return H.AppendReplay(Home, Extent, nullptr, Drive, Data);
	};

	// Rebuilding at 30 game second intervals must not count partial steps as complete dry weather.
	uint32 Grids = 0;
	for (int32 I = 1; I < 120; ++I)
	{
		Grids = Visit(Frequent, I * 30.0);
	}
	TestEqual(TEXT("cold alone has not removed the original snow yet"), Pressure(Data, Grids, Dry, Dry, Sole), 0.9f);
	Grids = Visit(Frequent, 4.0 * Step);
	TestEqual(TEXT("a full dry window leaves bare ground"), Pressure(Data, Grids, Dry, Dry, Sole), 0.0f);
	TestEqual(TEXT("a local snowfall in the same cell keeps the other mark"), Pressure(Data, Grids, Snowy, Snowy, Sole), 0.8f);
	TestEqual(TEXT("one sample per site and update without rescanning the window"), Samples, 240);
	for (FDreamSnowPrintHistory* H : { &Frequent, &Away })
	{
		Grids = Visit(*H, 4.0 * Step + 30.0);
		TestEqual(TEXT("snow after a dry window cannot resurrect an old print"), Pressure(Data, Grids, Dry, Dry, Sole), 0.0f);
		TestEqual(TEXT("the neighbouring print retains its pressure"), Pressure(Data, Grids, Snowy, Snowy, Sole), 0.8f);
		TestEqual(TEXT("only the surviving contact is stored"), H->Num(), 1);
	}

	// The ground was already dry for two steps when these boots landed. Multiple impressions
	// at the exact same site share a single backward search, stopping at its last snowfall.
	FDreamSnowPrintHistory Late;
	Late.AdvanceTo(3.0 * Step + 10.0, 8);
	for (int32 I = 0; I < 4; ++I)
	{
		Late.Remember(FVector(Dry, 0.0), 10.0f, 0.7f, Sole, 1.0f);
	}
	Samples = 0;
	auto VisitLate = [&](double T)
	{
		Late.AdvanceTo(T, 8);
		Data.Reset();
		return Late.AppendReplay(Home, Extent, nullptr, [&](const FVector& P, double At)
		{
			++Samples;
			FDreamSurfaceDrive D = Cold(P, At);
			D.Snow = At == 0.0 || At >= 5.0 * Step ? 1.0f : 0.0f;
			return D;
		}, Data);
	};
	VisitLate(3.0 * Step + 30.0);
	TestEqual(TEXT("a partial step never scans earlier weather"), Samples, 1);
	Grids = VisitLate(4.0 * Step);
	TestEqual(TEXT("the last snowfall still supports the mark"), Pressure(Data, Grids, Dry, Dry, Sole), 0.7f);
	TestEqual(TEXT("the first complete step checks the real history once per location"), Samples, 5);
	VisitLate(4.0 * Step + 30.0);
	TestEqual(TEXT("a subsequent partial reuses the dry count"), Samples, 6);
	TestEqual(TEXT("the old support is gone before new snowfall"), VisitLate(5.0 * Step + 30.0), 0u);
	TestEqual(TEXT("the four expired contacts do not return"), Late.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintPartialStepsTest, "DreamSurface.SnowPrints.PartialSteps", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintPartialStepsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	TGuardValue<bool> Keep(S->bKeepSnowPrintsUntilThaw, false);
	TGuardValue<float> Memory(S->MemoryHours, 1.0f);
	TGuardValue<float> StepMinutes(S->StepMinutes, 15.0f);
	TGuardValue<float> Melt(S->Rates.MeltHours, 8.0f);
	TGuardValue<float> Fade(S->PrintFadeHours, 48.0f);
	TGuardValue<float> Wind(S->PrintWindHours, 4.0f);
	const FVector2D Home(0, 0);
	const FVector2f Sole(1, 0);
	auto Start = [&](FDreamSnowPrintHistory& H, float Snow)
	{
		H.AdvanceTo(0.0, 8);
		H.Remember(FVector::ZeroVector, 10.0f, 1.0f, Sole, Snow);
	};
	int32 Samples = 0;
	float Depth = 2.5f;
	float Temperature = -10.0f;
	auto Visit = [&](FDreamSnowPrintHistory& H, double Time)
	{
		H.AdvanceTo(Time, 8);
		TArray<FVector4f> Data;
		const uint32 Grids = H.AppendReplay(Home, Extent, nullptr, [&](const FVector& P, double T)
		{
			++Samples;
			FDreamSurfaceDrive D = Cold(P, T);
			D.Wind = 0.4f;
			D.Flood = T < 900.0 ? Depth : 0.0f;
			D.Temperature = T < 900.0 ? Temperature : 10.0f;
			return D;
		}, Data);
		return Pressure(Data, Grids, Home, Home, Sole);
	};

	// Half flooding followed by a slight thaw. Reapplying the same flood on each visit would
	// turn one half into a billionth, allowing the following five minutes of warmth to erase it.
	FDreamSnowPrintHistory Frequent, Once;
	Start(Frequent, 1.0f);
	Start(Once, 1.0f);
	for (int32 I = 1; I <= 40; ++I)
	{
		Visit(Frequent, I * 30.0);
	}
	const float Repeated = Visit(Frequent, 1200.0);
	TestEqual(TEXT("the paused partial is cached"), Samples, 40);
	const float Single = Visit(Once, 1200.0);
	TestTrue(TEXT("one shallow flood leaves snow after mild warming"), Single > 0.9f);
	TestNearlyEqual(TEXT("identical final pressure for one or forty visits"), Repeated, Single, 1.e-6f);

	// If the water recedes during a step, its provisional loss must not carry into the final sample.
	FDreamSnowPrintHistory Receding;
	Start(Receding, 0.02f);
	TestTrue(TEXT("a half flood is still supported"), Visit(Receding, 120.0) > 0.9f);
	Depth = 0.0f;
	Temperature = 16.0f;
	TestTrue(TEXT("a receding flood is not permanently counted"), Visit(Receding, 900.0) > 0.9f);

	FDreamSnowPrintHistory Washed;
	Start(Washed, 1.0f);
	Depth = 5.0f;
	TestEqual(TEXT("complete washout is immediate even within a step"), Visit(Washed, 30.0), 0.0f);
	Depth = 0.0f;
	TestEqual(TEXT("falling water cannot restore a washed out contact"), Visit(Washed, 60.0), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintObservedDryWindowTest, "DreamSurface.SnowPrints.ObservedDryWindow", DreamSurface::SnowPrintTests::Flags)
bool FDreamSnowPrintObservedDryWindowTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::SnowPrintTests;
	using namespace DreamWeather::Tags;
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	UDreamWeatherSettings* W = GetMutableDefault<UDreamWeatherSettings>();
	TGuardValue<bool> RunWeather(W->bRunWithoutWeatherActor, true);
	// The preset's temperature is an offset. Remove seasonal and daytime warming in this test.
	TGuardValue<float> Mean(W->MeanTemperature, 0.0f);
	TGuardValue<float> Seasonal(W->SeasonalAmplitude, 0.0f);
	TGuardValue<float> Diurnal(W->DiurnalAmplitude, 0.0f);
	TGuardValue<float> BaseHeight(W->BaseHeight, 0.0f);
	TGuardValue<bool> Enabled(S->bEnabled, true);
	TGuardValue<bool> NoDraw(S->bSurfaceMaps, false);
	TGuardValue<bool> Keep(S->bKeepSnowPrintsUntilThaw, true);
	TGuardValue<bool> NoDrift(S->bWindDrift, false);
	TGuardValue<float> Memory(S->MemoryHours, 1.0f);
	TGuardValue<float> StepMinutes(S->StepMinutes, 15.0f);
	TGuardValue<float> Settle(S->Rates.SettleHours, 6.0f);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("test world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamWeatherSubsystem* Weather = World->GetSubsystem<UDreamWeatherSubsystem>();
	UDreamSurfaceSubsystem* Surface = World->GetSubsystem<UDreamSurfaceSubsystem>();
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("weather"), Weather)
		|| !TestNotNull(TEXT("surface"), Surface) || !TestTrue(TEXT("active surface"), Surface->IsActive()))
	{
		return false;
	}

	// Two histories see exactly the same weather. One remains in view and the other
	// leaves immediately after the print, before its first step of weather completes.
	FDreamSnowPrintHistory Visible, Away;
	const FVector Site(10.0, 50.0, 0.0);
	const double Step = UDreamSurfaceSubsystem::StepSeconds();
	const double Start = FMath::FloorToDouble(Clock->GetWorldSeconds() / Step) * Step;
	auto Visit = [&](FDreamSnowPrintHistory& H)
	{
		TArray<FVector4f> Data;
		return H.AppendReplay(FVector2D::ZeroVector, Extent, nullptr,
			[Surface](const FVector& P, double T) { return Surface->DriveAt(P, T); }, Data, Surface);
	};

	// Snow in step 0, cold and dry in 1..5, new snow in 6..8. At step 5 the ground's
	// four complete steps are all dry. By step 8 the first contact step has aged out.
	for (int32 I = 0; I <= 8; ++I)
	{
		if (I == 0 || I == 1 || I == 6)
		{
			UDreamWeatherPreset* Preset = NewObject<UDreamWeatherPreset>(Weather);
			Preset->Channels.Add(Channel_CloudCoverage, 1.0f);
			Preset->Channels.Add(Channel_Precipitation, I == 1 ? 0.0f : 1.0f);
			Preset->Channels.Add(Channel_SnowRatio, 1.0f);
			Preset->Channels.Add(Channel_Temperature, -20.0f);
			Preset->Channels.Add(Channel_Wind, 0.0f);
			Weather->ForceWeather(Preset, 0.0f);
		}
		const double Now = Start + I * Step + 10.0;
		Clock->SetWorldSeconds(Now);
		Clock->Tick(0.0f);
		const FDreamSurfaceDrive Drive = Surface->DriveAt(Site, Start + I * Step);
		const bool bWet = I == 0 || I >= 6;
		if (!TestTrue(FString::Printf(TEXT("step %d has cold weather and expected snow (%.2f C, %.3f snow)"),
			I, Drive.Temperature, Drive.Snow), Drive.Temperature < -1.0f && (bWet ? Drive.Snow > 0.5f : Drive.Snow == 0.0f)))
		{
			return false;
		}
		if (I < 3)
		{
			continue;
		}
		const float Snow = Surface->SampleSurface(Site).Snow;
		for (FDreamSnowPrintHistory* H : { &Visible, &Away })
		{
			H->AdvanceTo(Now, 8);
			if (I == 3)
			{
				H->Remember(Site, 10.0f, 1.0f, FVector2f(1.0f, 0.0f), Snow);
			}
			H->UpdateWeather(*Surface);
		}
		const uint32 Local = Visit(Visible);
		if (I == 3)
		{
			TestTrue(TEXT("the original cover accepts both prints"), Snow > 0.0f && Local != 0 && Visit(Away) != 0);
		}
		if (I == 5)
		{
			TestEqual(TEXT("a complete observed dry window leaves bare ground"), Snow, 0.0f);
			TestEqual(TEXT("the visible mark is gone"), Local, 0u);
		}
		if (I == 8)
		{
			TestTrue(TEXT("the original site is covered in new snow"), Snow > 0.0f);
			TestEqual(TEXT("the visible mark stays erased"), Local, 0u);
			TestEqual(TEXT("the returning patch also stays erased"), Visit(Away), 0u);
			TestEqual(TEXT("the old pressure is released on return"), Away.Num(), 0);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
