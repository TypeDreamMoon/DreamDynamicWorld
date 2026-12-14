// Copyright DreamMoon. All Rights Reserved.

#include "DDWInterfaceTestListener.h"
#include "DDWInterfaceNames.h"
#include "DreamDynamicWorldInterface.h"
#include "DreamSkyModifier.h"
#include "DreamSkySubsystem.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWeather.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWeatherSettings.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWindSettings.h"
#include "DreamWindSubsystem.h"
#include "DreamWindTerrainMap.h"
#include "DreamWorldConfig.h"
#include "DreamWorldInterior.h"
#include "DreamWorldParameters.h"
#include "DreamWorldSeason.h"
#include "DreamWorldSubsystem.h"
#include "DreamWorldTestVariables.h"

#include "Async/ParallelFor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DDWInterfaceTestListener)

void UDDWInterfaceTestListener::Bind(UDDWInterfaceSubsystem* Interface)
{
	Interface->OnTimeJumped.AddDynamic(this, &UDDWInterfaceTestListener::HandleTimeJumped);
	Interface->OnLightningStrike.AddDynamic(this, &UDDWInterfaceTestListener::HandleLightning);
	Interface->OnThunder.AddDynamic(this, &UDDWInterfaceTestListener::HandleThunder);
}

#if WITH_DEV_AUTOMATION_TESTS

namespace DDWInterfaceTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	/** A game world of its own, with the interface and the plugin's subsystems. */
	struct FTestWorld
	{
		UWorld* World = nullptr;
		UDDWInterfaceSubsystem* Interface = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;

		FTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!World)
			{
				return;
			}
			Interface = World->GetSubsystem<UDDWInterfaceSubsystem>();
			Clock = World->GetSubsystem<UDreamWorldSubsystem>();
			if (Clock)
			{
				FDreamWorldClockConfig Config;
				Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
				Config.bAnimate = true;
				Config.Seed = 41;
				Clock->ApplyClockConfig(Config, true);
				Clock->Tick(0.0f);
			}
		}
		~FTestWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
		template <typename T>
		T* Get() const { return World ? World->GetSubsystem<T>() : nullptr; }
	};

	FDDWShelterBox Box(const FVector& Where, const FVector& Extent, float Yaw = 0.0f, float Fade = 100.0f)
	{
		FDDWShelterBox B;
		B.Transform = FTransform(FRotator(0.0f, Yaw, 0.0f), Where);
		B.Extent = Extent;
		B.FadeDistance = Fade;
		return B;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceVersionTest, "DDW.Interface.Version", DDWInterfaceTests::Flags)
bool FDDWInterfaceVersionTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("the version the headers say is the one the module runs"), UDDWInterfaceLibrary::GetInterfaceVersion(), DREAMDYNAMICWORLD_INTERFACE_VERSION);
	TestEqual(TEXT("version 3"), DREAMDYNAMICWORLD_INTERFACE_VERSION, 3);
	DDWInterfaceTests::FTestWorld W;
	if (!TestNotNull(TEXT("the interface lives in a game world"), W.Interface))
	{
		return false;
	}
	TestTrue(TEXT("found from the world"), UDDWInterfaceSubsystem::Get(W.World) == W.Interface);
	TestNull(TEXT("nothing from nothing"), UDDWInterfaceSubsystem::Get(nullptr));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceSeasonTest, "DDW.Interface.Season", DDWInterfaceTests::Flags)
bool FDDWInterfaceSeasonTest::RunTest(const FString& Parameters)
{
	using namespace DreamWorld::Season;
	constexpr double North = 35.0;
	constexpr double South = -35.0;
	// Round the circle: 3.99 is as near 0 as 0.01.
	auto Near = [](float A, float B) { const float D = FMath::Abs(A - B); return FMath::Min(D, 4.0f - D); };
	auto Check = [&](const TCHAR* What, float Got, float Want, float Tolerance)
	{
		TestTrue(FString::Printf(TEXT("%s (%.4f, want %.4f)"), What, Got, Want), Near(Got, Want) <= Tolerance);
	};
	// In a straight line with the date: a quarter of the year a season, whole at each season's middle.
	Check(TEXT("mid April: spring"), At(FDateTime(2026, 4, 15), North), 0.0f, 0.01f);
	Check(TEXT("mid July: summer"), At(FDateTime(2026, 7, 15), North), 1.0f, 0.01f);
	Check(TEXT("mid October: autumn"), At(FDateTime(2026, 10, 15), North), 2.0f, 0.01f);
	Check(TEXT("mid January: winter"), At(FDateTime(2027, 1, 15), North), 3.0f, 0.01f);
	Check(TEXT("mid January south of the equator: summer"), At(FDateTime(2027, 1, 15), South), 1.0f, 0.01f);
	Check(TEXT("1 March: half way from winter to spring"), At(FDateTime(2026, 3, 1), North), 3.5f, 1e-5f);
	Check(TEXT("1 June: 92 days on"), At(FDateTime(2026, 6, 1), North), float(92.0 / 365.0 * 4.0 - 0.5), 1e-5f);

	// Day by day over three years: always in [0, 4), and the same step every day (a year's days, 365 or 366, to 4).
	float Previous = At(FDateTime(2026, 1, 1), North);
	float Largest = 0.0f;
	float Smallest = 4.0f;
	bool bInRange = true;
	for (int32 Day = 1; Day < 1096; ++Day)
	{
		const float S = At(FDateTime(2026, 1, 1) + FTimespan::FromDays(Day), North);
		bInRange &= S >= 0.0f && S < 4.0f;
		const float Step = Near(S, Previous);
		Largest = FMath::Max(Largest, Step);
		Smallest = FMath::Min(Smallest, Step);
		Previous = S;
	}
	TestTrue(TEXT("always in [0, 4)"), bInRange);
	TestTrue(FString::Printf(TEXT("no holding: every day the same step (%.5f .. %.5f)"), Smallest, Largest), Smallest > 4.0f / 366.0f - 1e-4f && Largest < 4.0f / 365.0f + 1e-4f);
	TestTrue(TEXT("never 4"), FromYearFraction(1.0 - 1e-12) < 4.0f && FromYearFraction(0.125 - 1e-12) < 4.0f);

	DDWInterfaceTests::FTestWorld W;
	if (TestNotNull(TEXT("interface"), W.Interface) && W.Clock)
	{
		W.Interface->SetDateTime(FDateTime(2026, 7, 15, 12, 0, 0));
		W.Clock->Tick(0.0f);
		TestNearlyEqual(TEXT("the world's season is its clock's"), W.Interface->GetSeason(), At(W.Clock->GetDateTime(), W.Clock->GetCelestialSettings().Latitude), 1e-6f);
		TestNearlyEqual(TEXT("and the frame's state has it"), W.Interface->GetWorldState().Season, W.Interface->GetSeason(), 1e-6f);

		// Overrides: the last set wins, wrapped into [0, 4); clearing gives back the one before, then the date's.
		const float Dated = W.Interface->GetSeason();
		W.Interface->SetSeasonOverride(TEXT("Dream"), 2.5f);
		W.Interface->SetSeasonOverride(TEXT("Scene"), 7.25f);
		TestNearlyEqual(TEXT("the last set wins, wrapped"), W.Interface->GetSeason(), 3.25f, 1e-5f);
		W.Interface->SetSeasonOverride(TEXT("Dream"), -0.5f);
		TestNearlyEqual(TEXT("set again, it is the last"), W.Interface->GetSeason(), 3.5f, 1e-5f);
		W.Interface->SetSeasonOverride(TEXT("Edge"), 4.0f);
		TestTrue(TEXT("4 is 0, never 4"), W.Interface->GetSeason() == 0.0f);
		W.Interface->ClearSeasonOverride(TEXT("Edge"));
		W.Interface->ClearSeasonOverride(TEXT("Dream"));
		TestNearlyEqual(TEXT("cleared: the one before"), W.Interface->GetSeason(), 3.25f, 1e-5f);
		W.Interface->ClearSeasonOverride(TEXT("Scene"));
		W.Interface->ClearSeasonOverride(TEXT("Nobody"));
		TestNearlyEqual(TEXT("all cleared: the date's"), W.Interface->GetSeason(), Dated, 1e-6f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceTimeTest, "DDW.Interface.Time", DDWInterfaceTests::Flags)
bool FDDWInterfaceTimeTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("clock"), W.Clock))
	{
		return false;
	}
	UDDWInterfaceTestListener* Listener = NewObject<UDDWInterfaceTestListener>();
	Listener->Bind(W.Interface);
	W.Interface->SetTimeOfDay(18.5f);
	W.Clock->Tick(0.0f);
	TestNearlyEqual(TEXT("set the hour"), W.Interface->GetTimeOfDay(), 18.5f, 1e-3f);
	TestTrue(TEXT("a jump is told"), Listener->Jumps > 0);
	const FDDWDate Date = W.Interface->GetDate();
	TestEqual(TEXT("the date"), Date.Hour, 18);
	TestTrue(TEXT("the minute"), Date.Minute == 29 || Date.Minute == 30);
	TestEqual(TEXT("sun direction as the clock has it"), W.Interface->GetSunDirection(), W.Clock->GetCelestial().SunDirection);
	TestEqual(TEXT("one sun: its disk where it is"), W.Interface->GetSunDiskDirection(), W.Interface->GetSunDirection());
	{
		// The sun's disk set apart for the picture: the disk told apart, the light (and its shadows) where they were.
		const FVector Light = W.Interface->GetSunDirection();
		FDreamSunSplit Split;
		FDreamSunSplit::FStep& Step = Split.Of(FDreamSunSplit::EWay::Picture).AddDefaulted_GetRef();
		Step.bOffset = true;
		Step.Azimuth = 30.0f;
		Step.Weight = 1.0f;
		W.Clock->SetSunSplit(Split);
		TestEqual(TEXT("split: the disk as the clock has it"), W.Interface->GetSunDiskDirection(), W.Clock->GetCelestial().SunDiskDirection);
		TestTrue(TEXT("split: the disk apart from the light"), FVector::DotProduct(W.Interface->GetSunDiskDirection(), Light) < 0.99);
		TestEqual(TEXT("split: the light where it was"), W.Interface->GetSunDirection(), Light);
		W.Clock->SetSunSplit(FDreamSunSplit());
		TestEqual(TEXT("one sun again"), W.Interface->GetSunDiskDirection(), W.Interface->GetSunDirection());
	}
	const FDDWDayPhase Phase = W.Interface->GetDayPhase();
	TestNearlyEqual(TEXT("day, twilight and night add up to 1"), Phase.Day + Phase.Twilight + Phase.Night, 1.0f, 1e-3f);

	// The frame's state is kept within a frame and worked out again when the clock moves.
	const FDDWWorldState& A = W.Interface->GetWorldState();
	TestTrue(TEXT("valid with a clock"), A.bValid);
	TestNearlyEqual(TEXT("the state's hour"), A.TimeOfDay, 18.5f, 1e-3f);
	W.Interface->SetTimeOfDay(6.0f);
	W.Clock->Tick(0.0f);
	TestNearlyEqual(TEXT("worked out again once the clock moved"), W.Interface->GetWorldState().TimeOfDay, 6.0f, 1e-3f);

	// An outside driver holds the clock.
	const UObject* Driver = Listener;
	W.Interface->BeginExternalDrive(Driver);
	TestFalse(TEXT("driven: not running on its own"), W.Interface->IsClockRunning());
	W.Interface->DriveWorldSeconds(W.Interface->GetWorldSeconds() + 60.0);
	W.Clock->Tick(0.0f);
	TestNearlyEqual(TEXT("follows the driver"), W.Interface->GetTimeOfDay(), 6.0f + 1.0f / 60.0f, 1e-3f);
	W.Interface->EndExternalDrive(Driver);
	TestTrue(TEXT("runs again once the driver ends"), W.Interface->IsClockRunning());

	// The rate, and pausing by source.
	W.Interface->SetTimeScale(72.0f);
	TestNearlyEqual(TEXT("72 game seconds a second"), W.Interface->GetTimeScale(), 72.0f, 1e-2f);
	W.Interface->SetTimeScale(0.0f);
	TestNearlyEqual(TEXT("0 changes nothing"), W.Interface->GetTimeScale(), 72.0f, 1e-2f);
	double Before = W.Interface->GetWorldSeconds();
	W.Clock->Tick(1.0f);
	TestNearlyEqual(TEXT("runs at that rate"), W.Interface->GetWorldSeconds() - Before, 72.0, 0.05);
	W.Interface->PauseClock(TEXT("Menu"));
	W.Interface->PauseClock(TEXT("Menu"));
	W.Interface->PauseClock(TEXT("Sleep"));
	TestFalse(TEXT("paused"), W.Interface->IsClockRunning());
	Before = W.Interface->GetWorldSeconds();
	W.Clock->Tick(1.0f);
	TestEqual(TEXT("does not run while paused"), W.Interface->GetWorldSeconds(), Before);
	W.Interface->ResumeClock(TEXT("Menu"));
	TestFalse(TEXT("one source still holds it (each counted once)"), W.Interface->IsClockRunning());
	W.Interface->ResumeClock(TEXT("Sleep"));
	TestTrue(TEXT("every source let go: runs"), W.Interface->IsClockRunning());
	W.Interface->SetTimeScale(1.0e6f);
	TestNearlyEqual(TEXT("14400 at most"), W.Interface->GetTimeScale(), 14400.0f, 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceWindSnapshotTest, "DDW.Interface.WindSnapshot", DDWInterfaceTests::Flags)
bool FDDWInterfaceWindSnapshotTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	UDreamWindSubsystem* Wind = W.Get<UDreamWindSubsystem>();
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("wind"), Wind))
	{
		return false;
	}
	TestFalse(TEXT("a default snapshot is not valid"), FDDWWindSnapshot().IsValid());
	TestEqual(TEXT("and answers no wind"), FDDWWindSnapshot().Sample(FVector(100, 200, 300)).Velocity, FVector::ZeroVector);

	FDreamWindGlobalWind G;
	G.Direction = FVector(1, 0.3, 0).GetSafeNormal();
	G.Speed = 700.0f;
	G.GustStrength = 0.6f;
	G.TurbulenceStrength = 0.4f;
	Wind->SetGlobalWind(G, 0.0f);
	Wind->AddRadialImpulse(FVector(2000, 0, 100), 1500.0f, 2500.0f, 10.0f);
	Wind->Tick(1.0f / 60.0f);
	Wind->Tick(1.0f / 60.0f);

	// Bit for bit what SampleWind answers (the analytic wind and the live sources; a test world has no terrain map).
	TArray<FVector> Points;
	for (int32 i = 0; i < 256; ++i)
	{
		Points.Add(FVector(-6000.0 + 47.3 * i, 3000.0 * FMath::Sin(i * 0.37), 50.0 + 13.0 * (i % 17)));
	}
	const FDDWWindSnapshot Snapshot = W.Interface->CaptureWindSnapshot();
	TestTrue(TEXT("a snapshot from a world with wind is valid"), Snapshot.IsValid());
	TArray<FDDWWindSample> Expected;
	int32 Moving = 0;
	for (const FVector& P : Points)
	{
		Expected.Add(W.Interface->SampleWind(P));
		Moving += Expected.Last().Speed > 1.0f ? 1 : 0;
	}
	TestTrue(TEXT("the wind blows"), Moving > 200);
	int32 Same = 0;
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		const FDDWWindSample S = Snapshot.Sample(Points[i]);
		Same += S.Velocity == Expected[i].Velocity && S.Gust == Expected[i].Gust && S.Speed == Expected[i].Speed ? 1 : 0;
	}
	TestEqual(TEXT("the snapshot answers exactly as SampleWind"), Same, Points.Num());

	// On worker threads too, and SampleMany the same.
	TArray<FDDWWindSample> Worker;
	Worker.SetNum(Points.Num());
	ParallelFor(Points.Num(), [&Snapshot, &Points, &Worker](int32 i) { Worker[i] = Snapshot.Sample(Points[i]); });
	TArray<FDDWWindSample> Many;
	Many.SetNum(Points.Num());
	Snapshot.SampleMany(Points, Many);
	int32 SameWorker = 0;
	int32 SameMany = 0;
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		SameWorker += Worker[i].Velocity == Expected[i].Velocity ? 1 : 0;
		SameMany += Many[i].Velocity == Expected[i].Velocity ? 1 : 0;
	}
	TestEqual(TEXT("worker threads read the same"), SameWorker, Points.Num());
	TestEqual(TEXT("SampleMany reads the same"), SameMany, Points.Num());

	// It keeps its frame: the wind changes, the snapshot does not.
	G.Direction = FVector(0, -1, 0);
	G.Speed = 200.0f;
	Wind->SetGlobalWind(G, 0.0f);
	Wind->Tick(1.0f / 60.0f);
	TestTrue(TEXT("the live wind turned"), W.Interface->SampleWind(Points[0]).Velocity != Expected[0].Velocity);
	TestEqual(TEXT("the snapshot kept its frame"), Snapshot.Sample(Points[0]).Velocity, Expected[0].Velocity);
	TestTrue(TEXT("a newer snapshot is a newer frame or the same"), W.Interface->CaptureWindSnapshot().GetFrameNumber() >= Snapshot.GetFrameNumber());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceWindSnapshotTerrainTest, "DDW.Interface.WindSnapshotTerrain", DDWInterfaceTests::Flags)
bool FDDWInterfaceWindSnapshotTerrainTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	UDreamWindSubsystem* Wind = W.Get<UDreamWindSubsystem>();
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("wind"), Wind))
	{
		return false;
	}
	if (!TestTrue(TEXT("the terrain is on in the wind's settings"), UDreamWindSettings::Get()->bTerrainEnabled))
	{
		return false;
	}
	// The runtime terrain on for this test whatever the console says, and back as it was after.
	DreamWorld::Tests::FScopedVariables Variables;
	Variables.Set(TEXT("DreamWind.RuntimeTerrain"), 1);

	// A steady wind along +X (no gusts, no turbulence), so a lee shows as a slower wind than the open beside it.
	FDreamWindGlobalWind G;
	G.Direction = FVector(1, 0, 0);
	G.Speed = 800.0f;
	G.GustStrength = 0.0f;
	G.TurbulenceStrength = 0.0f;
	Wind->SetGlobalWind(G, 0.0f);
	Wind->Tick(1.0f / 60.0f);

	// The near level: the runtime terrain map's CPU grid round the origin, flat ground with four blocks 12 m high.
	const FBox2D Blocks[] = {
		FBox2D(FVector2D(-4000, -3000), FVector2D(-3200, -1000)),
		FBox2D(FVector2D(-500, -500), FVector2D(500, 500)),
		FBox2D(FVector2D(2000, 1500), FVector2D(2600, 4000)),
		FBox2D(FVector2D(3500, -4500), FVector2D(5000, -3800)),
	};
	const FBox2D Window = Wind->PinTerrainGridForTest(FVector::ZeroVector, [&Blocks](const FVector2D& C)
	{
		for (const FBox2D& B : Blocks)
		{
			if (B.IsInside(C))
			{
				return 1200.0f;
			}
		}
		return 0.0f;
	});
	if (!TestTrue(TEXT("the grid is pinned round the origin"), Window.bIsValid && Window.IsInside(FVector2D(6000, 6000)) && Window.IsInside(FVector2D(-6000, -6000))))
	{
		return false;
	}

	// The far level: a baked map well beyond the grid's window, 64 x 64 texels of 1 m, with steering, speed-up and two
	// blocks 9 m high (one a wall across the wind).
	UDreamWindTerrainMap* Map = NewObject<UDreamWindTerrainMap>(GetTransientPackage());
	Map->AddToRoot();
	ON_SCOPE_EXIT
	{
		Map->RemoveFromRoot();
	};
	const FVector2D MapMin(Window.Max.X + 20000.0, -3200.0);
	Map->Version = UDreamWindTerrainMap::CurrentVersion;
	Map->Bounds = FBox2D(MapMin, MapMin + FVector2D(6400, 6400));
	Map->Width = Map->Height = 64;
	Map->HeightRange = FVector2D(0, 900);
	Map->Texels.SetNum(64 * 64);
	for (int32 y = 0; y < 64; ++y)
	{
		for (int32 x = 0; x < 64; ++x)
		{
			const bool bWall = x >= 30 && x <= 32 && y >= 10 && y <= 54;
			const bool bBlock = x >= 8 && x <= 14 && y >= 40 && y <= 47;
			Map->Texels[y * 64 + x] = FVector4f(1.0f + 0.3f * FMath::Sin(y * 0.2f), 0.25f * FMath::Cos(y * 0.15f), 0.2f * FMath::Sin(y * 0.1f), (bWall || bBlock) ? 900.0f : 0.0f);
		}
	}
	Wind->SetTerrainMap(Map);
	Wind->Tick(1.0f / 60.0f);
	Wind->Tick(1.0f / 60.0f);
	if (!TestTrue(TEXT("the frame holds the grid and the baked map"), Wind->GetFrameData().TerrainGrid.IsValid() && Wind->GetFrameData().TerrainCpu.IsValid() && Wind->GetFrameData().T1.X > 0.0f))
	{
		return false;
	}

	TArray<FVector> Near;
	TArray<FVector> Far;
	for (int32 i = 0; i < 256; ++i)
	{
		Near.Add(FVector(-6000.0 + 46.9 * i, 5500.0 * FMath::Sin(i * 0.41), 30.0 + 61.0 * (i % 23)));
		Far.Add(FVector(MapMin.X + 200.0 + 23.1 * i, MapMin.Y + 3200.0 + 2900.0 * FMath::Sin(i * 0.29), 30.0 + 47.0 * (i % 23)));
	}

	// The paths are the ones meant: the grid has the near points (and shelters some), the baked map the far ones.
	int32 OnGrid = 0;
	int32 Sheltered = 0;
	for (const FVector& P : Near)
	{
		OnGrid += Wind->GetFrameData().TerrainGrid->Weight(P.X, P.Y) > 0.0f ? 1 : 0;
		Sheltered += Wind->GetTerrainWindFactor(P) < 0.95f ? 1 : 0;
	}
	TestEqual(TEXT("every near point is on the grid"), OnGrid, Near.Num());
	TestTrue(FString::Printf(TEXT("the grid's blocks shelter some near points (%d)"), Sheltered), Sheltered >= 8);
	int32 OffGrid = 0;
	for (const FVector& P : Far)
	{
		OffGrid += Wind->GetFrameData().TerrainGrid->Weight(P.X, P.Y) <= 0.0f && Map->Bounds.IsInside(FVector2D(P)) ? 1 : 0;
	}
	TestEqual(TEXT("every far point is off the grid and on the baked map"), OffGrid, Far.Num());
	// The baked wall's lee (2 m behind it, 1 m up) against the open 10 m before it.
	const double WallBack = MapMin.X + 33.0 * 100.0;
	const float Open = W.Interface->SampleWind(FVector(WallBack - 1300.0, MapMin.Y + 3200.0, 100.0)).Speed;
	const float Lee = W.Interface->SampleWind(FVector(WallBack + 200.0, MapMin.Y + 3200.0, 100.0)).Speed;
	TestTrue(FString::Printf(TEXT("the baked wall shelters its lee (open %.1f, lee %.1f cm/s)"), Open, Lee), Lee < Open * 0.9f);

	const FDDWWindSnapshot Snapshot = W.Interface->CaptureWindSnapshot();
	auto Check = [this, &W, &Snapshot](const TCHAR* Level, const TArray<FVector>& Points)
	{
		TArray<FDDWWindSample> Expected;
		for (const FVector& P : Points)
		{
			Expected.Add(W.Interface->SampleWind(P));
		}
		auto Same = [](const FDDWWindSample& A, const FDDWWindSample& B)
		{
			return A.Velocity == B.Velocity && A.Direction == B.Direction && A.Gust == B.Gust && A.Speed == B.Speed;
		};
		int32 SameGame = 0;
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			SameGame += Same(Snapshot.Sample(Points[i]), Expected[i]) ? 1 : 0;
		}
		TArray<FDDWWindSample> Worker;
		Worker.SetNum(Points.Num());
		ParallelFor(Points.Num(), [&Snapshot, &Points, &Worker](int32 i) { Worker[i] = Snapshot.Sample(Points[i]); });
		TArray<FDDWWindSample> Many;
		Many.SetNum(Points.Num());
		ParallelFor(4, [&Snapshot, &Points, &Many](int32 Part)
		{
			const int32 Count = Points.Num() / 4;
			Snapshot.SampleMany(TConstArrayView<FVector>(Points).Slice(Part * Count, Count), TArrayView<FDDWWindSample>(Many).Slice(Part * Count, Count));
		});
		int32 SameWorker = 0;
		int32 SameMany = 0;
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			SameWorker += Same(Worker[i], Expected[i]) ? 1 : 0;
			SameMany += Same(Many[i], Expected[i]) ? 1 : 0;
		}
		TestEqual(FString::Printf(TEXT("%s: the snapshot answers exactly as SampleWind"), Level), SameGame, Points.Num());
		TestEqual(FString::Printf(TEXT("%s: on worker threads too"), Level), SameWorker, Points.Num());
		TestEqual(FString::Printf(TEXT("%s: SampleMany on worker threads too"), Level), SameMany, Points.Num());
	};
	Check(TEXT("the near level's grid"), Near);
	Check(TEXT("the far level's baked map"), Far);

	Wind->UnpinTerrainGridForTest();
	Wind->SetTerrainMap(nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceThunderTest, "DDW.Interface.Thunder", DDWInterfaceTests::Flags)
bool FDDWInterfaceThunderTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("clock"), W.Clock))
	{
		return false;
	}
	UDDWInterfaceTestListener* Listener = NewObject<UDDWInterfaceTestListener>();
	Listener->Bind(W.Interface);
	const float PerKm = UDreamWeatherSettings::Get()->ThunderSecondsPerKm;
	auto Mine = [](const FDDWThunder& T, const FVector& Where) { return FVector::Dist2D(T.Location, Where) < 1.0; };

	// 3 km away: the flash now, the thunder after Distance / 1 km * ThunderSecondsPerKm.
	const FVector Far(300000.0, 0.0, 0.0);
	W.Interface->StrikeLightning(Far, 1.0f);
	TestEqual(TEXT("the strike is told at once"), Listener->Strikes, 1);
	TestNearlyEqual(TEXT("its distance from the view"), Listener->LastStrike.Distance, 300000.0f, 1.0f);
	const float Delay = Listener->LastStrike.ThunderDelay;
	TestNearlyEqual(TEXT("its thunder's delay"), Delay, 3.0f * PerKm, 1e-3f);
	float Heard = -1.0f;
	float Elapsed = 0.0f;
	for (int32 i = 0; i < 80 && Heard < 0.0f; ++i)
	{
		W.Clock->Tick(0.25f);
		Elapsed += 0.25f;
		for (const FDDWThunder& T : Listener->Thunders)
		{
			if (Mine(T, Far))
			{
				Heard = Elapsed;
			}
		}
	}
	TestTrue(FString::Printf(TEXT("the thunder came after its delay (%.2f s for %.2f s)"), Heard, Delay), Heard >= Delay && Heard < Delay + 0.25f + 1e-3f);
	if (Listener->Thunders.Num() > 0)
	{
		const float Expected = 1.0f - 0.85f * FMath::SmoothStep(0.0f, 1.0f, 300000.0f / 1500000.0f);
		TestNearlyEqual(TEXT("loud as its distance has it"), Listener->Thunders.Last().Loudness, Expected, 1e-4f);
	}

	// Right here: the thunder with the flash. Beyond 15 km: none.
	Listener->Thunders.Reset();
	W.Interface->StrikeLightning(FVector(0, 0, 0), 0.5f);
	TestEqual(TEXT("a strike at the view thunders at once"), Listener->Thunders.Num(), 1);
	if (Listener->Thunders.Num() == 1)
	{
		TestNearlyEqual(TEXT("as loud as the strike"), Listener->Thunders[0].Loudness, 0.5f, 1e-4f);
	}
	Listener->Thunders.Reset();
	const FVector TooFar(2000000.0, 0.0, 0.0);
	W.Interface->StrikeLightning(TooFar, 1.0f);
	for (int32 i = 0; i < 260; ++i)
	{
		W.Clock->Tick(0.25f);
	}
	TestFalse(TEXT("no thunder from 20 km"), Listener->Thunders.ContainsByPredicate([&](const FDDWThunder& T) { return Mine(T, TooFar); }));

	// The sound's ThunderMaxDistance moved to 25 km: the interface hears as far, and fades over the new reach.
	const UClass* AudioSettings = FindObject<UClass>(FTopLevelAssetPath(TEXT("/Script/DreamWeatherAudio"), TEXT("DreamWeatherAudioSettings")));
	const FFloatProperty* MaxDistance = AudioSettings ? FindFProperty<FFloatProperty>(AudioSettings, TEXT("ThunderMaxDistance")) : nullptr;
	if (!TestNotNull(TEXT("the sound's ThunderMaxDistance"), MaxDistance))
	{
		return false;
	}
	float* Setting = MaxDistance->ContainerPtrToValuePtr<float>(AudioSettings->GetDefaultObject());
	const float Saved = *Setting;
	ON_SCOPE_EXIT { *Setting = Saved; };
	TestNearlyEqual(TEXT("the setting's default is the old 15 km"), Saved, 1500000.0f, 1.0f);
	*Setting = 2500000.0f;
	Listener->Thunders.Reset();
	W.Interface->StrikeLightning(TooFar, 1.0f);
	for (int32 i = 0; i < 260 && !Listener->Thunders.ContainsByPredicate([&](const FDDWThunder& T) { return Mine(T, TooFar); }); ++i)
	{
		W.Clock->Tick(0.25f);
	}
	const FDDWThunder* Heard20 = Listener->Thunders.FindByPredicate([&](const FDDWThunder& T) { return Mine(T, TooFar); });
	if (TestNotNull(TEXT("thunder from 20 km once the sound hears to 25 km"), Heard20))
	{
		const float Expected = 1.0f - 0.85f * FMath::SmoothStep(0.0f, 1.0f, 2000000.0f / 2500000.0f);
		TestNearlyEqual(TEXT("as loud as 20 of 25 km has it"), Heard20->Loudness, Expected, 1e-4f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceSheltersTest, "DDW.Interface.Shelters", DDWInterfaceTests::Flags)
bool FDDWInterfaceSheltersTest::RunTest(const FString& Parameters)
{
	using namespace DDWInterfaceTests;
	FTestWorld W;
	if (!TestNotNull(TEXT("interface"), W.Interface))
	{
		return false;
	}
	const FVector Hut(0, 0, 100);
	TestNearlyEqual(TEXT("open before"), W.Interface->GetExposureAt(Hut), 1.0f, 1e-6f);
	const FDDWHandle One = W.Interface->RegisterShelters({ Box(Hut, FVector(300, 300, 200), 45.0f) });
	TestTrue(TEXT("a handle"), One.IsValid());
	TestNearlyEqual(TEXT("no sky inside"), W.Interface->GetExposureAt(Hut), 0.0f, 1e-6f);
	TestTrue(TEXT("sheltered inside"), W.Interface->IsSheltered(Hut));
	TestNearlyEqual(TEXT("open sky away from it"), W.Interface->GetExposureAt(FVector(2000, 0, 100)), 1.0f, 1e-6f);
	// As the plugin's own shelter: turned 45 degrees, 350 cm along its X axis is half way across the 100 cm fade.
	const FVector Edge = Hut + FRotator(0, 45, 0).RotateVector(FVector(350, 0, 0));
	TestNearlyEqual(TEXT("fades out round the box"), W.Interface->GetExposureAt(Edge), 0.5f, 1e-3f);
	TestNearlyEqual(TEXT("the weather sample says so too"), W.Interface->SampleWeather(Hut).Exposure, 0.0f, 1e-6f);

	// Many at once: a grid of 2000, each looked up where it stands, the gaps between open.
	TArray<FDDWShelterBox> Many;
	for (int32 Y = 0; Y < 40; ++Y)
	{
		for (int32 X = 0; X < 50; ++X)
		{
			Many.Add(Box(FVector(50000.0 + X * 1000.0, -20000.0 + Y * 1000.0, 300.0), FVector(200, 200, 300)));
		}
	}
	const FDDWHandle Arcades = W.Interface->RegisterShelters(Many);
	int32 Inside = 0;
	int32 Gaps = 0;
	for (int32 i = 0; i < Many.Num(); i += 7)
	{
		const FVector At = Many[i].Transform.GetLocation();
		Inside += W.Interface->GetExposureAt(At) == 0.0f ? 1 : 0;
		Gaps += W.Interface->GetExposureAt(At + FVector(500, 500, 0)) == 1.0f ? 1 : 0;
	}
	const int32 Asked = (Many.Num() + 6) / 7;
	TestEqual(TEXT("every box shelters where it stands"), Inside, Asked);
	TestEqual(TEXT("the gaps between are open"), Gaps, Asked);
	// One big enough to reach over many cells of the lookup.
	const FDDWHandle Hall = W.Interface->RegisterShelters({ Box(FVector(-30000, -30000, 500), FVector(9000, 6000, 800), 30.0f) });
	const FVector HallCorner = FVector(-30000, -30000, 500) + FRotator(0, 30, 0).RotateVector(FVector(8900, -5900, 0));
	TestNearlyEqual(TEXT("a big hall's far corner is under it"), W.Interface->GetExposureAt(HallCorner), 0.0f, 1e-6f);

	// A box that only calms the wind leaves the weather alone.
	FDDWShelterBox WindOnly = Box(FVector(0, 9000, 100), FVector(300, 300, 300));
	WindOnly.bWeather = false;
	const FDDWHandle Calm = W.Interface->RegisterShelters({ WindOnly });
	TestNearlyEqual(TEXT("a wind-only box lets the rain in"), W.Interface->GetExposureAt(FVector(0, 9000, 100)), 1.0f, 1e-6f);

	W.Interface->Unregister(One);
	TestNearlyEqual(TEXT("gone when unregistered"), W.Interface->GetExposureAt(Hut), 1.0f, 1e-6f);
	TestNearlyEqual(TEXT("the others stay"), W.Interface->GetExposureAt(Many[0].Transform.GetLocation()), 0.0f, 1e-6f);
	W.Interface->Unregister(Arcades);
	W.Interface->Unregister(Hall);
	W.Interface->Unregister(Calm);
	TestNearlyEqual(TEXT("all gone"), W.Interface->GetExposureAt(Many[0].Transform.GetLocation()), 1.0f, 1e-6f);
	W.Interface->Unregister(Calm);
	W.Interface->Unregister(FDDWHandle());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceRoomsTest, "DDW.Interface.Rooms", DDWInterfaceTests::Flags)
bool FDDWInterfaceRoomsTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("clock"), W.Clock))
	{
		return false;
	}
	const FVector Center(5000, 0, 200);
	FDDWRoom Room;
	Room.Transform = FTransform(FRotator(0, 20, 0), Center);
	Room.Extent = FVector(400, 300, 200);
	FDDWOpening Door;
	Door.Transform = FTransform(FRotator(0, 20, 0), Center + FRotator(0, 20, 0).RotateVector(FVector(400, 0, -90)));
	Door.Openness = 0.0f;
	const FDDWHandle Handle = W.Interface->RegisterRooms({ Room }, { Door });
	TestTrue(TEXT("a handle"), Handle.IsValid());
	TestNearlyEqual(TEXT("the room is a room"), W.Clock->GetInteriorAt(Center, true), 1.0f, 1e-6f);
	TestNearlyEqual(TEXT("nothing falls in it"), W.Interface->GetExposureAt(Center), 0.0f, 1e-6f);
	TestNearlyEqual(TEXT("outside is open"), W.Interface->GetExposureAt(Center + FVector(3000, 0, 0)), 1.0f, 1e-6f);

	UDreamPortalComponent* Portal = nullptr;
	for (TActorIterator<AActor> It(W.World); It && !Portal; ++It)
	{
		Portal = It->FindComponentByClass<UDreamPortalComponent>();
	}
	if (TestNotNull(TEXT("the door is the plugin's own"), Portal))
	{
		TestNearlyEqual(TEXT("shut as registered"), Portal->Openness, 0.0f, 1e-6f);
		W.Interface->SetOpeningOpenness(Handle, 0, 0.7f);
		TestNearlyEqual(TEXT("opened"), Portal->Openness, 0.7f, 1e-6f);
		W.Interface->SetOpeningOpenness(Handle, 5, 1.0f);
		TestNearlyEqual(TEXT("an opening it does not have changes nothing"), Portal->Openness, 0.7f, 1e-6f);
	}
	W.Interface->Unregister(Handle);
	TestNearlyEqual(TEXT("gone when unregistered"), W.Clock->GetInteriorAt(Center, true), 0.0f, 1e-6f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceMoversTest, "DDW.Interface.Movers", DDWInterfaceTests::Flags)
bool FDDWInterfaceMoversTest::RunTest(const FString& Parameters)
{
	using namespace DDWInterfaceTests;
	FTestWorld W;
	UDreamWindSubsystem* Wind = W.Get<UDreamWindSubsystem>();
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("wind"), Wind))
	{
		return false;
	}
	Wind->Tick(1.0f / 60.0f);
	const int32 Before = Wind->GetFrameData().Movers.Num();
	int32 Asked = 0;
	const FDDWHandle Crowd = W.Interface->RegisterMoverProvider(FDDWMoverProvider::CreateLambda(
		[&Asked](const FVector& Center, float Radius, int32 Max, TArray<FDDWMover>& Out)
		{
			++Asked;
			for (int32 i = 0; i < 3; ++i)
			{
				FDDWMover& M = Out.AddDefaulted_GetRef();
				M.Location = Center + FVector(300.0 * i, 0, 0);
				M.Velocity = FVector(150, 0, 0);
			}
		}));
	Wind->Tick(1.0f / 60.0f);
	const int32 WithCrowd = Wind->GetFrameData().Movers.Num();
	TestEqual(TEXT("asked once a frame"), Asked, 1);
	TestTrue(FString::Printf(TEXT("the bodies reach the fluid (%d to %d)"), Before, WithCrowd), WithCrowd >= Before + 3);

	// Calm boxes near the view reach the fluid too (bWind), the weather-only ones do not.
	FDDWShelterBox Arcade = Box(FVector(500, 500, 200), FVector(400, 200, 200));
	FDDWShelterBox RainOnly = Box(FVector(-500, 500, 200), FVector(400, 200, 200));
	RainOnly.bWind = false;
	const FDDWHandle Boxes = W.Interface->RegisterShelters({ Arcade, RainOnly });
	Wind->Tick(1.0f / 60.0f);
	TestEqual(TEXT("one calm box more"), Wind->GetFrameData().Movers.Num(), WithCrowd + 1);

	W.Interface->Unregister(Crowd);
	W.Interface->Unregister(Boxes);
	Wind->Tick(1.0f / 60.0f);
	TestEqual(TEXT("asked no more once unregistered"), Asked, 2);
	TestEqual(TEXT("back to what it was"), Wind->GetFrameData().Movers.Num(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceDisturbancesTest, "DDW.Interface.Disturbances", DDWInterfaceTests::Flags)
bool FDDWInterfaceDisturbancesTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	UDreamSurfaceSubsystem* Surface = W.Get<UDreamSurfaceSubsystem>();
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("surface"), Surface) || !W.Clock)
	{
		return false;
	}
	const FVector View = W.Clock->GetViewLocation();
	Surface->TakePendingStamps();
	TArray<FDDWDisturbance> Steps;
	for (int32 i = 0; i < 10; ++i)
	{
		FDDWDisturbance& D = Steps.AddDefaulted_GetRef();
		D.Location = View + FVector(9000.0 + i * 10.0, 0, 0); // beyond the 51.2 m reach
	}
	for (int32 i = 0; i < 300; ++i)
	{
		FDDWDisturbance& D = Steps.AddDefaulted_GetRef();
		D.Location = View + FVector(4000.0 - i * 10.0, 0, 0); // the nearest last
		D.Radius = 30.0f;
	}
	W.Interface->PushDisturbances(Steps);
	const TArray<FVector4f>& Pending = Surface->GetPendingStamps();
	TestEqual(TEXT("256 a frame (two entries each)"), Pending.Num(), 512);
	bool bNoneFar = true;
	for (int32 i = 0; i < Pending.Num(); i += 2)
	{
		bNoneFar &= FVector2D::Distance(FVector2D(Pending[i].X, Pending[i].Y), FVector2D(View)) <= 5120.0;
	}
	TestTrue(TEXT("only those in reach"), bNoneFar);
	if (Pending.Num() >= 2)
	{
		TestNearlyEqual(TEXT("the nearest first"), double(Pending[0].X), View.X + 4000.0 - 299 * 10.0, 1.0);
	}
	W.Interface->PushDisturbances(Steps);
	TestEqual(TEXT("no more this frame"), Surface->GetPendingStamps().Num(), 512);
	Surface->TakePendingStamps();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfacePlantStepsTest, "DDW.Interface.PlantSteps", DDWInterfaceTests::Flags)
bool FDDWInterfacePlantStepsTest::RunTest(const FString& Parameters)
{
	DreamWorld::Tests::FScopedVariables Variables;
	Variables.Set(TEXT("r.DreamSurface.Plants"), 1);
	Variables.Set(TEXT("r.DreamSurface.Quality"), 3);
	DDWInterfaceTests::FTestWorld W;
	UDreamSurfaceSubsystem* Surface = W.Get<UDreamSurfaceSubsystem>();
	if (!W.Interface || !W.Clock || !TestNotNull(TEXT("surface"), Surface))
	{
		return false;
	}
	const FVector At = W.Clock->GetFocusLocation();
	FDDWDisturbance Step;
	Step.Location = At;
	Step.Location.Z = 0.;
	Step.Kind = EDDWDisturbanceKind::Wheel;
	Step.Velocity = FVector(200., 0., 0.);
	TArray<FDDWDisturbance> Steps{ Step };
	W.Interface->PushDisturbances(Steps);
	TestEqual(TEXT("one step for the ground"), Surface->GetPendingStamps().Num(), 2);
	TestEqual(TEXT("the same step once for plants"), Surface->GetPendingPlantCount(), 1);
	Steps[0].Location.X += 4500.;
	W.Interface->PushDisturbances(Steps);
	TestEqual(TEXT("still within the interface's reach"), Surface->GetPendingStamps().Num(), 4);
	TestEqual(TEXT("outside the plant window"), Surface->GetPendingPlantCount(), 1);
	Steps.Init(Step, 300);
	for (FDDWDisturbance& D : Steps)
	{
		D.Location.Z = 900.;
	}
	W.Interface->PushDisturbances(Steps);
	TestEqual(TEXT("the full ground queue"), Surface->GetPendingStamps().Num(), 512);
	TestEqual(TEXT("the bridge never consumes plant slots"), Surface->GetPendingPlantCount(), 1);
	Steps.Init(Step, 300);
	W.Interface->PushDisturbances(Steps);
	TestEqual(TEXT("plant capacity independent of ground"), Surface->GetPendingPlantCount(), 256);
	TestEqual(TEXT("no duplicate ground entries"), Surface->GetPendingStamps().Num(), 512);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceSkyGlowTest, "DDW.Interface.SkyGlow", DDWInterfaceTests::Flags)
bool FDDWInterfaceSkyGlowTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	UDreamSkySubsystem* Sky = W.Get<UDreamSkySubsystem>();
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("sky"), Sky))
	{
		return false;
	}
	const int32 Before = Sky->GetModifiers().Num();
	W.Interface->SetSkyGlow(0.5f);
	const TArray<UDreamSkyModifier*> Stack = Sky->GetModifiers();
	UDreamSkyModifier* Glow = nullptr;
	for (UDreamSkyModifier* M : Stack)
	{
		Glow = M && M->GetOuter() == W.Interface ? M : Glow;
	}
	TestEqual(TEXT("one modifier more"), Stack.Num(), Before + 1);
	if (TestNotNull(TEXT("the glow's modifier"), Glow))
	{
		TestTrue(TEXT("overrides the light pollution only"), Glow->Settings.bOverride_LightPollution);
		TestNearlyEqual(TEXT("0.5 is 0.15 of the sky's own measure"), Glow->Settings.LightPollution, 0.15f, 1e-6f);
		// The sky's next update takes it in full, at once.
		FDreamSkyLighting Lighting;
		FDreamSkyLook Look;
		Look.LightPollution = 0.0f;
		Sky->ApplyModifiers(Lighting, Look, 0.0f);
		TestNearlyEqual(TEXT("in full after the sky's update"), Sky->GetModifierAlpha(Glow), 1.0f, 1e-6f);
		TestNearlyEqual(TEXT("the sky draws that glow"), Look.LightPollution, 0.15f, 1e-5f);
		W.Interface->SetSkyGlow(3.0f);
		TestNearlyEqual(TEXT("1 at most"), Glow->Settings.LightPollution, 0.3f, 1e-6f);
		TestEqual(TEXT("still the one"), Sky->GetModifiers().Num(), Before + 1);
	}
	W.Interface->ClearSkyGlow();
	W.Interface->ClearSkyGlow();
	FDreamSkyLighting Lighting;
	FDreamSkyLook Look;
	Look.LightPollution = 0.0f;
	Sky->ApplyModifiers(Lighting, Look, 0.0f);
	TestNearlyEqual(TEXT("cleared: the sky's own glow"), Look.LightPollution, 0.0f, 1e-6f);
	TestEqual(TEXT("and out of the stack"), Sky->GetModifiers().Num(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceLeavesTest, "DDW.Interface.Leaves", DDWInterfaceTests::Flags)
bool FDDWInterfaceLeavesTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	UDreamWeatherSubsystem* Weather = W.Get<UDreamWeatherSubsystem>();
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("weather"), Weather))
	{
		return false;
	}
	// (The leaves are drawn by the weather's effects module, which reports every frame; here the report stands in for it.)
	Weather->NoteWindDebrisDrawn(true);
	TestTrue(TEXT("drawing when the effects say so"), W.Interface->IsDrawingLeaves());
	W.Interface->SuppressLeaves(TEXT("Game"), true);
	W.Interface->SuppressLeaves(TEXT("Game"), true);
	W.Interface->SuppressLeaves(TEXT("Scene"), true);
	TestTrue(TEXT("suppressed for the effects"), Weather->IsWindDebrisSuppressed());
	TestFalse(TEXT("not drawing while suppressed"), W.Interface->IsDrawingLeaves());
	W.Interface->SuppressLeaves(TEXT("Game"), false);
	TestTrue(TEXT("one source still asks (each counted once)"), Weather->IsWindDebrisSuppressed());
	W.Interface->SuppressLeaves(TEXT("Scene"), false);
	TestFalse(TEXT("every source let go"), Weather->IsWindDebrisSuppressed());
	Weather->NoteWindDebrisDrawn(false);
	TestFalse(TEXT("not drawing when the effects say not"), W.Interface->IsDrawingLeaves());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceQualityTest, "DDW.Interface.Library", DDWInterfaceTests::Flags)
bool FDDWInterfaceQualityTest::RunTest(const FString& Parameters)
{
	const int32 Wind = UDDWInterfaceLibrary::GetQualityLevel(EDDWQualityGroup::Wind);
	TestTrue(TEXT("a quality level 0..4"), Wind >= 0 && Wind <= 4);
	TestFalse(TEXT("the pass-wind tag has a name"), UDDWInterfaceLibrary::GetPassWindTag().IsNone());
	DDWInterfaceTests::FTestWorld W;
	if (!W.World)
	{
		return false;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Fence = W.World->SpawnActor<AActor>(Params);
	UDDWInterfaceLibrary::SetActorPassesWind(Fence, true);
	UDDWInterfaceLibrary::SetActorPassesWind(Fence, true);
	TestEqual(TEXT("tagged once"), Fence->Tags.Num(), 1);
	TestTrue(TEXT("with the tag"), Fence->ActorHasTag(UDDWInterfaceLibrary::GetPassWindTag()));
	UDDWInterfaceLibrary::SetActorPassesWind(Fence, false);
	TestEqual(TEXT("untagged"), Fence->Tags.Num(), 0);
	UDDWInterfaceLibrary::SetActorPassesWind(nullptr, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceAssetsTest, "DDW.Interface.Assets", DDWInterfaceTests::Flags)
bool FDDWInterfaceAssetsTest::RunTest(const FString& Parameters)
{
	// What materials and Niagara use by path and name: there, and the collection's parameter ids as the names make them.
	TestNotNull(TEXT("MF_DreamWindSample"), LoadObject<UMaterialFunction>(nullptr, TEXT("/DreamDynamicWorld/Wind/MaterialFunctions/MF_DreamWindSample.MF_DreamWindSample")));
	TestNotNull(TEXT("MF_DreamSurfaceSample"), LoadObject<UMaterialFunction>(nullptr, TEXT("/DreamDynamicWorld/Surface/MaterialFunctions/MF_DreamSurfaceSample.MF_DreamSurfaceSample")));
	TestNotNull(TEXT("the wind's Niagara data interface"), FindObject<UClass>(nullptr, TEXT("/Script/DreamWindNiagara.NiagaraDataInterfaceDreamWind")));
	const UMaterialParameterCollection* Collection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/DreamDynamicWorld/MPC_DreamDynamicWorld.MPC_DreamDynamicWorld"));
	if (!TestNotNull(TEXT("MPC_DreamDynamicWorld"), Collection))
	{
		return false;
	}
	static const TCHAR* Names[] = {
		TEXT("DDW_Time"), TEXT("DDW_SunDir"), TEXT("DDW_Weather0"), TEXT("DDW_Weather1"),
		TEXT("DreamWind_P0"), TEXT("DreamWind_P1"), TEXT("DreamWind_P2"),
		TEXT("DDW_SurfaceNear"), TEXT("DDW_SurfaceFar"), TEXT("DDW_Interior"), TEXT("DDW_Season"),
	};
	for (const TCHAR* Name : Names)
	{
		const FCollectionVectorParameter* Found = Collection->VectorParameters.FindByPredicate([Name](const FCollectionVectorParameter& P) { return P.ParameterName == FName(Name); });
		if (TestNotNull(FString::Printf(TEXT("%s in the collection"), Name), Found))
		{
			TestEqual(FString::Printf(TEXT("%s keeps its id"), Name), Found->Id, FDreamWorldParameters::MakeStableId(FName(Name)));
		}
		TestTrue(FString::Printf(TEXT("%s registered"), Name), FDreamWorldParameters::IsRegistered(FName(Name)));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceForceWeatherTest, "DDW.Interface.ForceWeather", DDWInterfaceTests::Flags)
bool FDDWInterfaceForceWeatherTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	UDreamWeatherSubsystem* Weather = W.Get<UDreamWeatherSubsystem>();
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("weather"), Weather) || !W.Clock)
	{
		return false;
	}
	UDreamWeatherPreset* Rain = LoadObject<UDreamWeatherPreset>(nullptr, TEXT("/DreamDynamicWorld/Weather/Presets/WP_Rain.WP_Rain"));
	UDreamWeatherPreset* Snow = LoadObject<UDreamWeatherPreset>(nullptr, TEXT("/DreamDynamicWorld/Weather/Presets/WP_Snow.WP_Snow"));
	if (!TestNotNull(TEXT("WP_Rain"), Rain) || !TestNotNull(TEXT("WP_Snow"), Snow))
	{
		return false;
	}
	// The weather runs (an actor, its schedule a light drizzle).
	UDreamWeatherPreset* Drizzle = NewObject<UDreamWeatherPreset>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UDreamWeatherPreset::StaticClass(), TEXT("Drizzle")));
	Drizzle->Channels.Add(DreamWeather::Tags::Channel_CloudCoverage, 0.8f);
	Drizzle->Channels.Add(DreamWeather::Tags::Channel_Precipitation, 0.2f);
	UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>();
	Fixed->Preset = Drizzle;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWeather* Actor = W.World->SpawnActor<ADreamWeather>(Spawn);
	Fixed->Rename(nullptr, Actor);
	Actor->Selector = Fixed;
	const FVector Here(0.0, 0.0, 100.0);
	auto Settle = [&W, Weather]()
	{
		Weather->TickForTest(*W.Clock, 0.1f);
		W.Clock->Tick(0.0f);
	};

	Settle();
	TestTrue(TEXT("the schedule's weather shows"), Weather->GetWeatherShown() == Drizzle);
	TestFalse(TEXT("nothing forced at first"), W.Interface->IsWeatherForced());
	TestFalse(TEXT("an unknown name is refused"), W.Interface->ForceWeather(TEXT("Scene"), TEXT("WP_NoSuchWeather"), 0.0f));
	TestFalse(TEXT("and changes nothing"), W.Interface->IsWeatherForced());
	TestNull(TEXT("the weather is not forced"), Weather->GetForcedWeather());

	// By the asset's name: the plugin's own weather follows (what the sky, the effects, the surfaces and the water read).
	TestTrue(TEXT("by name"), W.Interface->ForceWeather(TEXT("Scene"), TEXT("WP_Rain"), 0.0f));
	TestTrue(TEXT("forced"), W.Interface->IsWeatherForced());
	TestTrue(TEXT("the weather shows the rain"), Weather->GetWeatherShown() == Rain);
	TestEqual(TEXT("and the interface says so"), W.Interface->GetWeatherName(), FName(TEXT("WP_Rain")));
	Settle();
	TestTrue(FString::Printf(TEXT("it rains (%.2f)"), W.Interface->SampleWeather(Here).Precipitation), W.Interface->SampleWeather(Here).Precipitation > 0.1f);

	// None: no weather, every channel at its fair default.
	TestTrue(TEXT("None"), W.Interface->ForceWeather(TEXT("Story"), NAME_None, 0.0f));
	const UDreamWeatherPreset* Nothing = Weather->GetForcedWeather();
	if (TestNotNull(TEXT("None forces a preset"), Nothing))
	{
		TestEqual(TEXT("that sets nothing"), Nothing->Channels.Num(), 0);
	}
	TestEqual(TEXT("no weather has no name"), W.Interface->GetWeatherName(), FName());
	TestTrue(TEXT("nor one to show"), W.Interface->GetWeatherDisplayName().IsEmpty());
	Settle();
	const FDDWWeatherSample Fair = W.Interface->SampleWeather(Here);
	TestEqual(TEXT("no rain or snow"), Fair.Precipitation, 0.0f);
	TestEqual(TEXT("no fog"), Fair.Fog, 0.0f);
	TestEqual(TEXT("no lightning"), Fair.Lightning, 0.0f);

	// By object path; of several, the one set last shows.
	TestTrue(TEXT("by path"), W.Interface->ForceWeather(TEXT("Spell"), TEXT("/DreamDynamicWorld/Weather/Presets/WP_Snow.WP_Snow"), 0.0f));
	TestTrue(TEXT("the last set shows"), Weather->GetForcedWeather() == Snow);
	TestTrue(TEXT("set again, a source is the last"), W.Interface->ForceWeather(TEXT("Scene"), TEXT("WP_Rain"), 0.0f));
	TestTrue(TEXT("the rain again"), Weather->GetForcedWeather() == Rain);
	TestTrue(TEXT("each source counts once"), W.Interface->ForceWeather(TEXT("Scene"), TEXT("WP_Rain"), 0.0f));

	// Clearing gives back the one set before, then the schedule.
	W.Interface->ClearForcedWeather(TEXT("Scene"), 0.0f);
	TestTrue(TEXT("cleared: the snow set before"), Weather->GetForcedWeather() == Snow);
	W.Interface->ClearForcedWeather(TEXT("Nobody"), 0.0f);
	TestTrue(TEXT("clearing a source that never asked changes nothing"), Weather->GetForcedWeather() == Snow);
	W.Interface->ClearForcedWeather(TEXT("Spell"), 0.0f);
	TestTrue(TEXT("then no weather"), Weather->GetForcedWeather() == Nothing);
	W.Interface->ClearForcedWeather(TEXT("Story"), 0.0f);
	TestFalse(TEXT("all cleared"), W.Interface->IsWeatherForced());
	TestNull(TEXT("not forced"), Weather->GetForcedWeather());
	TestTrue(TEXT("the schedule's weather again"), Weather->GetWeatherShown() == Drizzle);

	// Holding what shows: the schedule's, or what another source forces.
	TestTrue(TEXT("hold the schedule's"), W.Interface->HoldWeather(TEXT("Hold")));
	TestTrue(TEXT("held"), Weather->GetForcedWeather() == Drizzle);
	W.Interface->ClearForcedWeather(TEXT("Hold"), 0.0f);
	W.Interface->ForceWeather(TEXT("Scene"), TEXT("WP_Snow"), 0.0f);
	TestTrue(TEXT("hold"), W.Interface->HoldWeather(TEXT("Hold")));
	W.Interface->ClearForcedWeather(TEXT("Scene"), 0.0f);
	TestTrue(TEXT("held after the source that forced it let go"), Weather->GetForcedWeather() == Snow);
	W.Interface->ClearForcedWeather(TEXT("Hold"), 0.0f);
	TestNull(TEXT("let go"), Weather->GetForcedWeather());

	// What the interface never forced it leaves alone.
	Weather->ForceWeather(Rain, 0.0f);
	W.Interface->ClearForcedWeather(TEXT("Hold"), 0.0f);
	TestTrue(TEXT("a forcing of the weather's own stays"), Weather->GetForcedWeather() == Rain);
	Weather->ClearForcedWeather(0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceWindModifiersTest, "DDW.Interface.WindModifiers", DDWInterfaceTests::Flags)
bool FDDWInterfaceWindModifiersTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	UDreamWindSubsystem* Wind = W.Get<UDreamWindSubsystem>();
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("wind"), Wind))
	{
		return false;
	}
	FDreamWindGlobalWind G;
	G.Direction = FVector(1, 0.3, 0).GetSafeNormal();
	G.Speed = 800.0f;
	G.GustStrength = 0.6f;
	G.TurbulenceStrength = 0.4f;
	Wind->SetGlobalWind(G, 0.0f);
	Wind->Tick(1.0f / 60.0f);
	TestFalse(TEXT("not modified at first"), W.Interface->IsWindModified());
	TestNearlyEqual(TEXT("the wind's speed"), W.Interface->GetGlobalWind().Speed, 800.0f, 1e-3f);

	TArray<FVector> Points;
	for (int32 i = 0; i < 128; ++i)
	{
		Points.Add(FVector(-5000.0 + 81.7 * i, 2500.0 * FMath::Cos(i * 0.41), 40.0 + 11.0 * (i % 13)));
	}
	auto SameAsSnapshot = [this, &W, &Points](const TCHAR* What)
	{
		const FDDWWindSnapshot Snapshot = W.Interface->CaptureWindSnapshot();
		int32 Same = 0;
		for (const FVector& P : Points)
		{
			const FDDWWindSample A = W.Interface->SampleWind(P);
			const FDDWWindSample B = Snapshot.Sample(P);
			Same += A.Velocity == B.Velocity && A.Speed == B.Speed && A.Gust == B.Gust ? 1 : 0;
		}
		TestEqual(FString::Printf(TEXT("%s: the snapshot answers exactly as SampleWind"), What), Same, Points.Num());
	};

	// Scales multiply, one per source.
	W.Interface->SetWindScale(TEXT("Scene"), 0.5f);
	W.Interface->SetWindScale(TEXT("Scene"), 0.5f);
	W.Interface->SetWindScale(TEXT("Story"), 0.5f);
	Wind->Tick(1.0f / 60.0f);
	TestTrue(TEXT("modified"), W.Interface->IsWindModified());
	TestNearlyEqual(TEXT("two halves: a quarter"), W.Interface->GetGlobalWind().Speed, 200.0f, 1e-3f);
	TestNearlyEqual(TEXT("the wind's own is untouched"), Wind->GetBaseGlobalWind().Speed, 800.0f, 1e-3f);
	SameAsSnapshot(TEXT("scaled"));

	// A lock: its direction and speed, the scales on top; the last set wins.
	const FVector North(0, 1, 0);
	const FVector West(-1, 0, 0);
	W.Interface->LockWind(TEXT("Spell"), North * 3.0, 600.0f);
	W.Interface->LockWind(TEXT("Gate"), West, 1000.0f);
	Wind->Tick(1.0f / 60.0f);
	TestNearlyEqual(TEXT("the last lock's speed, scaled"), W.Interface->GetGlobalWind().Speed, 250.0f, 1e-3f);
	TestTrue(TEXT("its direction"), W.Interface->GetGlobalWind().Direction.Equals(West, 1e-5));
	SameAsSnapshot(TEXT("locked"));
	W.Interface->ClearWindModifier(TEXT("Gate"));
	Wind->Tick(1.0f / 60.0f);
	TestNearlyEqual(TEXT("cleared: the lock before"), W.Interface->GetGlobalWind().Speed, 150.0f, 1e-3f);
	TestTrue(TEXT("its direction, made unit"), W.Interface->GetGlobalWind().Direction.Equals(North, 1e-5));

	// The weather may change the wind meanwhile: the lock holds, and the wind's own moves on underneath.
	G.Speed = 300.0f;
	Wind->SetGlobalWind(G, 0.0f);
	Wind->Tick(1.0f / 60.0f);
	TestNearlyEqual(TEXT("the lock holds over a new wind"), W.Interface->GetGlobalWind().Speed, 150.0f, 1e-3f);
	TestNearlyEqual(TEXT("the wind's own took it"), Wind->GetBaseGlobalWind().Speed, 300.0f, 1e-3f);

	// Off: no wind at any point.
	W.Interface->SetWindScale(TEXT("Calm"), 0.0f);
	Wind->Tick(1.0f / 60.0f);
	float Fastest = 0.0f;
	for (const FVector& P : Points)
	{
		Fastest = FMath::Max(Fastest, W.Interface->SampleWind(P).Speed);
	}
	TestEqual(TEXT("scale 0: calm everywhere"), Fastest, 0.0f);
	SameAsSnapshot(TEXT("calm"));

	// All let go: the wind as it was.
	for (const TCHAR* Source : { TEXT("Scene"), TEXT("Story"), TEXT("Spell"), TEXT("Calm"), TEXT("Nobody") })
	{
		W.Interface->ClearWindModifier(Source);
	}
	Wind->Tick(1.0f / 60.0f);
	TestFalse(TEXT("not modified"), W.Interface->IsWindModified());
	TestNearlyEqual(TEXT("the wind's own speed"), W.Interface->GetGlobalWind().Speed, 300.0f, 1e-3f);
	TestTrue(TEXT("and direction"), W.Interface->GetGlobalWind().Direction.Equals(G.Direction, 1e-5));
	W.Interface->SetWindScale(TEXT("Odd"), 7.0f);
	Wind->Tick(1.0f / 60.0f);
	TestNearlyEqual(TEXT("a scale above 1 is 1"), W.Interface->GetGlobalWind().Speed, 300.0f, 1e-3f);
	W.Interface->ClearWindModifier(TEXT("Odd"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceSeasonLooksTest, "DDW.Interface.SeasonLooks", DDWInterfaceTests::Flags)
bool FDDWInterfaceSeasonLooksTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("clock"), W.Clock))
	{
		return false;
	}
	W.Interface->SetDateTime(FDateTime(2026, 7, 15, 12, 0, 0));
	W.Clock->Tick(0.0f);
	const float Dated = DreamWorld::Season::At(W.Clock->GetDateTime(), W.Clock->GetCelestialSettings().Latitude);
	TestNearlyEqual(TEXT("the clock's season is the date's"), W.Clock->GetSeason(), Dated, 1e-6f);

	// Off by default: the override is the interface's alone (version 1).
	TestFalse(TEXT("off by default"), W.Interface->GetSeasonOverrideDrivesLooks());
	W.Interface->SetSeasonOverride(TEXT("Scene"), 2.5f);
	TestNearlyEqual(TEXT("the interface reports the override"), W.Interface->GetSeason(), 2.5f, 1e-6f);
	TestFalse(TEXT("the plugin's looks keep the date"), W.Clock->HasSeasonOverride());
	TestNearlyEqual(TEXT("the clock's season is still the date's"), W.Clock->GetSeason(), Dated, 1e-6f);

	// On: the plugin's own looks follow the override, the last set as it changes.
	W.Interface->SetSeasonOverrideDrivesLooks(true);
	TestTrue(TEXT("on"), W.Interface->GetSeasonOverrideDrivesLooks());
	TestTrue(TEXT("the clock holds the season"), W.Clock->HasSeasonOverride());
	TestNearlyEqual(TEXT("at the override"), W.Clock->GetSeason(), 2.5f, 1e-6f);
	W.Interface->SetSeasonOverride(TEXT("Story"), 5.25f);
	TestNearlyEqual(TEXT("the last set, wrapped"), W.Clock->GetSeason(), 1.25f, 1e-5f);
	W.Interface->ClearSeasonOverride(TEXT("Story"));
	TestNearlyEqual(TEXT("cleared: the one before"), W.Clock->GetSeason(), 2.5f, 1e-6f);
	W.Interface->ClearSeasonOverride(TEXT("Scene"));
	TestFalse(TEXT("all cleared: the date's again"), W.Clock->HasSeasonOverride());
	TestNearlyEqual(TEXT("the date's season"), W.Clock->GetSeason(), Dated, 1e-6f);

	// Turned off with an override set: the looks go back to the date, the interface keeps reporting the override.
	W.Interface->SetSeasonOverride(TEXT("Scene"), 3.0f);
	TestNearlyEqual(TEXT("held at winter"), W.Clock->GetSeason(), 3.0f, 1e-6f);
	W.Interface->SetSeasonOverrideDrivesLooks(false);
	TestFalse(TEXT("off: the clock lets go"), W.Clock->HasSeasonOverride());
	TestNearlyEqual(TEXT("the interface still reports it"), W.Interface->GetSeason(), 3.0f, 1e-6f);
	W.Interface->ClearSeasonOverride(TEXT("Scene"));

	// A season the clock was given by someone else is not the interface's to clear.
	W.Clock->SetSeasonOverride(0.5f);
	W.Interface->SetSeasonOverrideDrivesLooks(true);
	W.Interface->SetSeasonOverrideDrivesLooks(false);
	TestTrue(TEXT("the clock's own override stays"), W.Clock->HasSeasonOverride());
	TestNearlyEqual(TEXT("at its value"), W.Clock->GetSeason(), 0.5f, 1e-6f);
	W.Clock->ClearSeasonOverride();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceSeasonParameterTest, "DDW.Interface.SeasonParameter", DDWInterfaceTests::Flags)
bool FDDWInterfaceSeasonParameterTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	const UMaterialParameterCollection* Collection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/DreamDynamicWorld/MPC_DreamDynamicWorld.MPC_DreamDynamicWorld"));
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("clock"), W.Clock) || !TestNotNull(TEXT("MPC_DreamDynamicWorld"), Collection))
	{
		return false;
	}
	auto Read = [&W, Collection]()
	{
		FLinearColor Value(-1.0f, -1.0f, -1.0f, -1.0f);
		if (const UMaterialParameterCollectionInstance* Instance = W.World->GetParameterCollectionInstance(Collection))
		{
			Instance->GetVectorParameterValue(DDW::Interface::SeasonParameter, Value);
		}
		return Value;
	};
	const UDreamSurfaceSubsystem* Surface = W.Get<UDreamSurfaceSubsystem>();
	W.Interface->SetDateTime(FDateTime(2026, 10, 15, 12, 0, 0));
	W.Clock->Tick(0.016f);
	FLinearColor Value = Read();
	TestNearlyEqual(TEXT("x: the season the interface reports"), Value.R, W.Interface->GetSeason(), 1e-6f);
	if (Surface)
	{
		const FDreamSurfaceState& Ground = Surface->GetViewState();
		TestEqual(TEXT("y: the ground's wetness at the view"), Value.G, Ground.Wetness);
		TestEqual(TEXT("z: its standing water"), Value.B, Ground.Water);
		TestEqual(TEXT("w: its snow"), Value.A, Ground.Snow);
	}
	// The override shows whether or not it drives the looks.
	W.Interface->SetSeasonOverride(TEXT("Scene"), 3.25f);
	W.Clock->Tick(0.016f);
	TestNearlyEqual(TEXT("the override"), Read().R, 3.25f, 1e-6f);
	W.Interface->ClearSeasonOverride(TEXT("Scene"));
	W.Clock->Tick(0.016f);
	TestNearlyEqual(TEXT("the date's again"), Read().R, W.Interface->GetSeason(), 1e-6f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceWaterTest, "DDW.Interface.Water", DDWInterfaceTests::Flags)
bool FDDWInterfaceWaterTest::RunTest(const FString& Parameters)
{
	DDWInterfaceTests::FTestWorld W;
	if (!TestNotNull(TEXT("interface"), W.Interface) || !TestNotNull(TEXT("clock"), W.Clock))
	{
		return false;
	}
	// No water body in the world: no water anywhere (the water module's own query is DreamWater.Query).
	const FDDWWater None = W.Interface->SampleWater(FVector(0, 0, 0));
	TestFalse(TEXT("no water"), None.bWater);
	TestEqual(TEXT("and nothing in it"), None.SurfaceHeight + None.Depth + None.BottomHeight + None.Turbidity + None.LevelOffset, 0.0f);

	// What the clock's water query answers is what the interface gives, field for field.
	FVector Asked = FVector::ZeroVector;
	W.Clock->SetWaterQuery([&Asked](const FVector& Position, FDreamWorldWaterAt& Out)
	{
		Asked = Position;
		if (Position.X > 0.0)
		{
			return false;
		}
		Out.SurfaceHeight = -50.0f;
		Out.Depth = float(FMath::Max(-50.0 - Position.Z, 0.0));
		Out.BottomHeight = -250.0f;
		Out.Turbidity = 0.3f;
		Out.LevelOffset = 12.5f;
		return true;
	});
	const FDDWWater In = W.Interface->SampleWater(FVector(-100, 20, -80));
	TestEqual(TEXT("asked at the point"), Asked, FVector(-100, 20, -80));
	TestTrue(TEXT("water"), In.bWater);
	TestEqual(TEXT("its surface"), In.SurfaceHeight, -50.0f);
	TestEqual(TEXT("how deep the point is"), In.Depth, 30.0f);
	TestEqual(TEXT("its bottom"), In.BottomHeight, -250.0f);
	TestEqual(TEXT("its turbidity"), In.Turbidity, 0.3f);
	TestEqual(TEXT("its level"), In.LevelOffset, 12.5f);
	TestFalse(TEXT("none where the query finds none"), W.Interface->SampleWater(FVector(100, 0, 0)).bWater);
	W.Clock->SetWaterQuery(nullptr);
	TestFalse(TEXT("none without a query"), W.Interface->SampleWater(FVector(-100, 20, -80)).bWater);
	return true;
}

namespace DDWInterfaceTests
{
	/** What version 1 offers through reflection (functions with their parameters, events, fields, enum values). */
	static const TCHAR* const SurfaceV1[] = {
		TEXT("UDDWInterfaceSubsystem.Get(WorldContextObject)"),
		TEXT("UDDWInterfaceSubsystem.IsWeatherActive()"),
		TEXT("UDDWInterfaceSubsystem.GetDateTime()"),
		TEXT("UDDWInterfaceSubsystem.GetTimeOfDay()"),
		TEXT("UDDWInterfaceSubsystem.GetTimeScale()"),
		TEXT("UDDWInterfaceSubsystem.IsClockRunning()"),
		TEXT("UDDWInterfaceSubsystem.GetDate()"),
		TEXT("UDDWInterfaceSubsystem.SetTimeOfDay(Hours)"),
		TEXT("UDDWInterfaceSubsystem.SetDateTime(DateTime)"),
		TEXT("UDDWInterfaceSubsystem.PauseClock(Source)"),
		TEXT("UDDWInterfaceSubsystem.ResumeClock(Source)"),
		TEXT("UDDWInterfaceSubsystem.SetTimeScale(Scale)"),
		TEXT("UDDWInterfaceSubsystem.GetSeason()"),
		TEXT("UDDWInterfaceSubsystem.SetSeasonOverride(Source,Season)"),
		TEXT("UDDWInterfaceSubsystem.ClearSeasonOverride(Source)"),
		TEXT("UDDWInterfaceSubsystem.GetSunDirection()"),
		TEXT("UDDWInterfaceSubsystem.GetSunElevation()"),
		TEXT("UDDWInterfaceSubsystem.IsDaytime()"),
		TEXT("UDDWInterfaceSubsystem.GetDayPhase()"),
		TEXT("UDDWInterfaceSubsystem.SampleWeather(Position)"),
		TEXT("UDDWInterfaceSubsystem.GetTemperatureAt(Position)"),
		TEXT("UDDWInterfaceSubsystem.GetExposureAt(Position)"),
		TEXT("UDDWInterfaceSubsystem.IsSheltered(Position)"),
		TEXT("UDDWInterfaceSubsystem.GetWeatherName()"),
		TEXT("UDDWInterfaceSubsystem.GetWeatherDisplayName()"),
		TEXT("UDDWInterfaceSubsystem.StrikeLightning(Location,Intensity)"),
		TEXT("UDDWInterfaceSubsystem.IsDrawingLeaves()"),
		TEXT("UDDWInterfaceSubsystem.SuppressLeaves(Source,bSuppress)"),
		TEXT("UDDWInterfaceSubsystem.SampleSurface(Position)"),
		TEXT("UDDWInterfaceSubsystem.GetSnowDepthAt(Position)"),
		TEXT("UDDWInterfaceSubsystem.GetGripAt(Position)"),
		TEXT("UDDWInterfaceSubsystem.SampleWind(Position)"),
		TEXT("UDDWInterfaceSubsystem.SampleWindVisual(Key,Position)"),
		TEXT("UDDWInterfaceSubsystem.GetGlobalWind()"),
		TEXT("UDDWInterfaceSubsystem.K2_GetWorldState()"),
		TEXT("UDDWInterfaceSubsystem.RegisterTimeEvent(Name,Hour)"),
		TEXT("UDDWInterfaceSubsystem.UnregisterTimeEvent(Name)"),
		TEXT("UDDWInterfaceSubsystem.RegisterShelters(Shelters)"),
		TEXT("UDDWInterfaceSubsystem.RegisterRooms(Rooms,Openings)"),
		TEXT("UDDWInterfaceSubsystem.SetOpeningOpenness(Rooms,OpeningIndex,Openness)"),
		TEXT("UDDWInterfaceSubsystem.Unregister(Handle)"),
		TEXT("UDDWInterfaceSubsystem.PushDisturbanceArray(Disturbances)"),
		TEXT("UDDWInterfaceSubsystem.MarkObstaclesDirty(Bounds)"),
		TEXT("UDDWInterfaceSubsystem.SetSkyGlow(Glow)"),
		TEXT("UDDWInterfaceSubsystem.ClearSkyGlow()"),
		TEXT("UDDWInterfaceSubsystem.OnTimeJumped"),
		TEXT("UDDWInterfaceSubsystem.OnHourChanged"),
		TEXT("UDDWInterfaceSubsystem.OnMinuteChanged"),
		TEXT("UDDWInterfaceSubsystem.OnDateChanged"),
		TEXT("UDDWInterfaceSubsystem.OnSunrise"),
		TEXT("UDDWInterfaceSubsystem.OnSunset"),
		TEXT("UDDWInterfaceSubsystem.OnTimeEvent"),
		TEXT("UDDWInterfaceSubsystem.OnWeatherChanged"),
		TEXT("UDDWInterfaceSubsystem.OnPrecipitationStarted"),
		TEXT("UDDWInterfaceSubsystem.OnPrecipitationStopped"),
		TEXT("UDDWInterfaceSubsystem.OnLightningStrike"),
		TEXT("UDDWInterfaceSubsystem.OnThunder"),
		TEXT("UDDWInterfaceLibrary.GetInterfaceVersion()"),
		TEXT("UDDWInterfaceLibrary.GetQualityLevel(Group)"),
		TEXT("UDDWInterfaceLibrary.GetPassWindTag()"),
		TEXT("UDDWInterfaceLibrary.SetActorPassesWind(Actor,bPasses)"),
		TEXT("EDDWQualityGroup.Sky"), TEXT("EDDWQualityGroup.Surface"), TEXT("EDDWQualityGroup.Particles"), TEXT("EDDWQualityGroup.Fog"), TEXT("EDDWQualityGroup.Wind"),
		TEXT("EDDWDisturbanceKind.Foot"), TEXT("EDDWDisturbanceKind.Wheel"),
		TEXT("FDDWHandle.Id"),
		TEXT("FDDWDate.Year"), TEXT("FDDWDate.Month"), TEXT("FDDWDate.Day"), TEXT("FDDWDate.DayOfYear"), TEXT("FDDWDate.WeekDay"), TEXT("FDDWDate.Hour"), TEXT("FDDWDate.Minute"), TEXT("FDDWDate.MonthName"), TEXT("FDDWDate.WeekDayName"),
		TEXT("FDDWDayPhase.Day"), TEXT("FDDWDayPhase.Twilight"), TEXT("FDDWDayPhase.Night"),
		TEXT("FDDWWeatherSample.CloudCoverage"), TEXT("FDDWWeatherSample.CloudDarkness"), TEXT("FDDWWeatherSample.Precipitation"), TEXT("FDDWWeatherSample.SnowRatio"),
		TEXT("FDDWWeatherSample.Rain"), TEXT("FDDWWeatherSample.Snow"), TEXT("FDDWWeatherSample.Hail"), TEXT("FDDWWeatherSample.Sleet"), TEXT("FDDWWeatherSample.FreezingRain"),
		TEXT("FDDWWeatherSample.RainHere"), TEXT("FDDWWeatherSample.SnowHere"), TEXT("FDDWWeatherSample.HailHere"), TEXT("FDDWWeatherSample.SleetHere"),
		TEXT("FDDWWeatherSample.Fog"), TEXT("FDDWWeatherSample.Dust"), TEXT("FDDWWeatherSample.Wind"), TEXT("FDDWWeatherSample.Lightning"), TEXT("FDDWWeatherSample.Temperature"),
		TEXT("FDDWWeatherSample.Wetness"), TEXT("FDDWWeatherSample.SnowCover"), TEXT("FDDWWeatherSample.Exposure"), TEXT("FDDWWeatherSample.bSheltered"),
		TEXT("FDDWSurfaceSample.Wetness"), TEXT("FDDWSurfaceSample.Water"), TEXT("FDDWSurfaceSample.Snow"), TEXT("FDDWSurfaceSample.Dust"), TEXT("FDDWSurfaceSample.Ice"),
		TEXT("FDDWSurfaceSample.Frost"), TEXT("FDDWSurfaceSample.Rime"), TEXT("FDDWSurfaceSample.Hail"), TEXT("FDDWSurfaceSample.Flooded"),
		TEXT("FDDWWindSample.Velocity"), TEXT("FDDWWindSample.Speed"), TEXT("FDDWWindSample.Direction"), TEXT("FDDWWindSample.Gust"),
		TEXT("FDDWWorldState.bValid"), TEXT("FDDWWorldState.TimeOfDay"), TEXT("FDDWWorldState.DateTime"), TEXT("FDDWWorldState.Season"), TEXT("FDDWWorldState.SunDirection"),
		TEXT("FDDWWorldState.SunElevation"), TEXT("FDDWWorldState.DayPhase"), TEXT("FDDWWorldState.CloudCoverage"), TEXT("FDDWWorldState.Precipitation"), TEXT("FDDWWorldState.Rain"),
		TEXT("FDDWWorldState.Snow"), TEXT("FDDWWorldState.Hail"), TEXT("FDDWWorldState.Sleet"), TEXT("FDDWWorldState.Fog"), TEXT("FDDWWorldState.Dust"), TEXT("FDDWWorldState.Temperature"),
		TEXT("FDDWWorldState.WindVelocity"), TEXT("FDDWWorldState.WindGustStrength"), TEXT("FDDWWorldState.ViewWetness"), TEXT("FDDWWorldState.ViewWater"), TEXT("FDDWWorldState.ViewSnow"),
		TEXT("FDDWWorldState.ViewSnowDepth"), TEXT("FDDWWorldState.ViewInterior"), TEXT("FDDWWorldState.FrameNumber"),
		TEXT("FDDWLightning.Location"), TEXT("FDDWLightning.Intensity"), TEXT("FDDWLightning.Distance"), TEXT("FDDWLightning.ThunderDelay"),
		TEXT("FDDWThunder.Location"), TEXT("FDDWThunder.Loudness"), TEXT("FDDWThunder.Distance"),
		TEXT("FDDWShelterBox.Transform"), TEXT("FDDWShelterBox.Extent"), TEXT("FDDWShelterBox.FadeDistance"), TEXT("FDDWShelterBox.Strength"), TEXT("FDDWShelterBox.bWeather"), TEXT("FDDWShelterBox.bWind"),
		TEXT("FDDWRoom.Transform"), TEXT("FDDWRoom.Extent"), TEXT("FDDWRoom.FadeDistance"), TEXT("FDDWRoom.bWeather"), TEXT("FDDWRoom.bWind"),
		TEXT("FDDWOpening.Transform"), TEXT("FDDWOpening.Width"), TEXT("FDDWOpening.Height"), TEXT("FDDWOpening.Depth"), TEXT("FDDWOpening.Openness"), TEXT("FDDWOpening.bVentilate"),
		TEXT("FDDWMover.Location"), TEXT("FDDWMover.Rotation"), TEXT("FDDWMover.Velocity"), TEXT("FDDWMover.Radius"), TEXT("FDDWMover.HalfHeight"), TEXT("FDDWMover.Push"),
		TEXT("FDDWDisturbance.Location"), TEXT("FDDWDisturbance.Radius"), TEXT("FDDWDisturbance.Strength"), TEXT("FDDWDisturbance.Velocity"), TEXT("FDDWDisturbance.Kind"),
		TEXT("FDDWDisturbance.bSnowAndDust"), TEXT("FDDWDisturbance.bPuddles"),
	};

	/** What version 2 adds. */
	static const TCHAR* const SurfaceV2[] = {
		TEXT("UDDWInterfaceSubsystem.SetSeasonOverrideDrivesLooks(bDrive)"),
		TEXT("UDDWInterfaceSubsystem.GetSeasonOverrideDrivesLooks()"),
		TEXT("UDDWInterfaceSubsystem.ForceWeather(Source,Weather,TransitionSeconds)"),
		TEXT("UDDWInterfaceSubsystem.HoldWeather(Source,TransitionSeconds)"),
		TEXT("UDDWInterfaceSubsystem.ClearForcedWeather(Source,TransitionSeconds)"),
		TEXT("UDDWInterfaceSubsystem.IsWeatherForced()"),
		TEXT("UDDWInterfaceSubsystem.SampleWater(Position)"),
		TEXT("UDDWInterfaceSubsystem.SetWindScale(Source,Scale)"),
		TEXT("UDDWInterfaceSubsystem.LockWind(Source,Direction,Speed)"),
		TEXT("UDDWInterfaceSubsystem.ClearWindModifier(Source)"),
		TEXT("UDDWInterfaceSubsystem.IsWindModified()"),
		TEXT("FDDWWater.bWater"), TEXT("FDDWWater.SurfaceHeight"), TEXT("FDDWWater.Depth"), TEXT("FDDWWater.BottomHeight"), TEXT("FDDWWater.Turbidity"), TEXT("FDDWWater.LevelOffset"),
	};

	/** What version 3 adds. */
	static const TCHAR* const SurfaceV3[] = {
		TEXT("UDDWInterfaceSubsystem.GetSunDiskDirection()"),
	};

	void AddClass(const UClass* Class, TSet<FString>& Out)
	{
		const FString Owner = FString(Class->GetPrefixCPP()) + Class->GetName();
		for (TFieldIterator<UFunction> It(Class, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			TArray<FString> Params;
			for (TFieldIterator<FProperty> P(*It); P && P->HasAnyPropertyFlags(CPF_Parm); ++P)
			{
				if (!P->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					Params.Add(P->GetName());
				}
			}
			Out.Add(FString::Printf(TEXT("%s.%s(%s)"), *Owner, *It->GetName(), *FString::Join(Params, TEXT(","))));
		}
		for (TFieldIterator<FMulticastDelegateProperty> It(Class, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			Out.Add(FString::Printf(TEXT("%s.%s"), *Owner, *It->GetName()));
		}
	}

	void AddStruct(const UScriptStruct* Struct, TSet<FString>& Out)
	{
		const FString Owner = FString(TEXT("F")) + Struct->GetName();
		for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			Out.Add(FString::Printf(TEXT("%s.%s"), *Owner, *It->GetName()));
		}
	}

	void AddEnum(const UEnum* Enum, TSet<FString>& Out)
	{
		for (int32 i = 0; i < Enum->NumEnums() - 1; ++i)
		{
			Out.Add(FString::Printf(TEXT("%s.%s"), *Enum->GetName(), *Enum->GetNameStringByIndex(i)));
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceSurfaceTest, "DDW.Interface.ApiSurface", DDWInterfaceTests::Flags)
bool FDDWInterfaceSurfaceTest::RunTest(const FString& Parameters)
{
	using namespace DDWInterfaceTests;
	TSet<FString> Now;
	AddClass(UDDWInterfaceSubsystem::StaticClass(), Now);
	AddClass(UDDWInterfaceLibrary::StaticClass(), Now);
	AddEnum(StaticEnum<EDDWQualityGroup>(), Now);
	AddEnum(StaticEnum<EDDWDisturbanceKind>(), Now);
	for (const UScriptStruct* Struct : { FDDWHandle::StaticStruct(), FDDWDate::StaticStruct(), FDDWDayPhase::StaticStruct(), FDDWWeatherSample::StaticStruct(),
		FDDWSurfaceSample::StaticStruct(), FDDWWindSample::StaticStruct(), FDDWWorldState::StaticStruct(), FDDWLightning::StaticStruct(), FDDWThunder::StaticStruct(),
		FDDWShelterBox::StaticStruct(), FDDWRoom::StaticStruct(), FDDWOpening::StaticStruct(), FDDWMover::StaticStruct(), FDDWDisturbance::StaticStruct(),
		FDDWWater::StaticStruct() })
	{
		AddStruct(Struct, Now);
	}
	// Version 1 must stay whole (taking anything away or renaming it breaks those who use it); what is added is told.
	TSet<FString> V1;
	for (const TCHAR* Entry : SurfaceV1)
	{
		V1.Add(Entry);
	}
	TSet<FString> V2 = V1;
	for (const TCHAR* Entry : SurfaceV2)
	{
		V2.Add(Entry);
	}
	TSet<FString> V3 = V2;
	for (const TCHAR* Entry : SurfaceV3)
	{
		V3.Add(Entry);
	}
	TArray<FString> Missing = V3.Difference(Now).Array();
	TArray<FString> Added = Now.Difference(V3).Array();
	Missing.Sort();
	Added.Sort();
	for (const FString& Entry : Missing)
	{
		AddError(FString::Printf(TEXT("gone from version %d: %s"), V1.Contains(Entry) ? 1 : V2.Contains(Entry) ? 2 : 3, *Entry));
	}
	for (const FString& Entry : Added)
	{
		AddInfo(FString::Printf(TEXT("added since version 3: %s"), *Entry));
	}
	TestEqual(TEXT("everything of versions 1 to 3 is there"), Missing.Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
