// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterCoast.h"
#include "DreamWaterBody.h"
#include "DreamWaterCoastRuntime.h"
#include "DreamWaterMesh.h"
#include "DreamWaterOcean.h"
#include "DreamWaterSprayComponent.h"
#include "DreamWaterSurface.h"
#include "DreamWorldSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "RHI.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::CoastTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	static ADreamWaterSurface* Spawn(UWorld& World, TFunctionRef<void(ADreamWaterSurface&, UDreamWaterCoastComponent&)> Configure)
	{
		const FTransform Pose(FVector(2300., -1400., 360.));
		ADreamWaterSurface* Owner = World.SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), Pose,
			nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Owner || !Owner->Coast || !Owner->WaterBody) { return nullptr; }
		Owner->WaterBody->bHold = true;
		Owner->WaterBody->Depth = 160.f;
		Owner->WaveHeight = 0.f;
		Owner->WaveHeading = 180.f;
		Owner->WeatherInfluence = 0.f;
		Owner->GridSpacing = 48.f;
		Owner->Extent = FVector2D(1250., 1250.);
		Owner->Coast->RegionExtent = FVector2D(1300., 1300.);
		Owner->Coast->Resolution = 48;
		Configure(*Owner, *Owner->Coast);
		Owner->FinishSpawning(Pose);
		return Owner;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterOceanGridTest, "DreamWater.Coast.OceanGrid", DreamWater::CoastTests::Flags)
bool FDreamWaterOceanGridTest::RunTest(const FString& Parameters)
{
	const FVector2D Extent(500000., 600000.);
	const FVector2D Focus(-494000., 0.);
	DreamWaterMesh::FGeometry G;
	if (!TestTrue(TEXT("10 km shelf with its centre of detail 60 m from the west edge"),
		DreamWaterOcean::BuildOcean(Extent, 45.f, 9500.f, Focus, G))) { return false; }
	TestTrue(TEXT("fits the original single-section budget"), G.Rows.Num() * (G.Across + 1) <= 65536);
	TestTrue(TEXT("continuous, watertight endpoints"), G.Rows[0].Center.X == -Extent.X && G.Rows.Last().Center.X == Extent.X
		&& G.ColumnPositions[0] == -Extent.Y && G.ColumnPositions.Last() == Extent.Y);
	bool bIncreasing = true;
	for (int32 I = 1; I < G.Rows.Num(); ++I) { bIncreasing &= G.Rows[I].Center.X > G.Rows[I - 1].Center.X; }
	for (int32 I = 1; I <= G.Across; ++I) { bIncreasing &= G.ColumnPositions[I] > G.ColumnPositions[I - 1]; }
	TestTrue(TEXT("no folded or duplicate strips"), bIncreasing);
	bool bSameTriangle = true;
	for (FVector2D P : { Focus, FVector2D(-500000., 0.), FVector2D(-499982., 7315.), FVector2D(-484501., -9500.),
		FVector2D(-473701., 12300.), FVector2D(381013., 510219.), Extent })
	{
		DreamWaterMesh::FTriangle F;
		if (!DreamWaterMesh::TriangleAt(G, P, F)) { bSameTriangle = false; break; }
		const FVector Hit = F.Corners[0] * F.Barycentric.X + F.Corners[1] * F.Barycentric.Y + F.Corners[2] * F.Barycentric.Z;
		bSameTriangle &= FVector2D(Hit).Equals(P, .001);
		if (P == Focus) { bSameTriangle &= (F.Corners[1] - F.Corners[0]).Size() < 210.; }
	}
	TestTrue(TEXT("lens queries use the drawn triangle in all three density ranges"), bSameTriangle);
	TestFalse(TEXT("degenerate ocean rejected"), DreamWaterOcean::BuildOcean(FVector2D::ZeroVector, 40.f, 1000.f, Focus, G));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterSeaModelTest, "DreamWater.Coast.SharedWave", DreamWater::CoastTests::Flags)
bool FDreamWaterSeaModelTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	const float4 Sea(37.f, 3900.f, 16.f, 0.f);
	const float4 Bottom(800.f, 0.f, 0.f, 0.f);
	const float4 Response(1.f, 1.f, 0.f, 0.f);
	const float2 Axis(-.8f, .6f);
	auto At = [&](float X, float Y, float T)
	{
		return DWW_CoastModel(float2(X, Y), T, Axis, Sea, Bottom, Response, float4(0.f), float4(0.f));
	};
	const FDWW_Coast Sample = At(31.f, -85.f, 4.7f);
	TestNearlyEqual(TEXT("tide is separate from wave displacement"), Sample.Level, 16.f);
	TestNearlyEqual(TEXT("offshore dH/dX matches the wave"), Sample.Swell.y,
		At(31.5f, -85.f, 4.7f).Swell.x - At(30.5f, -85.f, 4.7f).Swell.x, .0002f);
	TestNearlyEqual(TEXT("offshore dH/dY matches the wave"), Sample.Swell.z,
		At(31.f, -84.5f, 4.7f).Swell.x - At(31.f, -85.5f, 4.7f).Swell.x, .0002f);
	TestNearlyEqual(TEXT("continuous across the 2048 s material wrap"), At(31.f, -85.f, -1024.f).Swell.x,
		At(31.f, -85.f, 1024.f).Swell.x, .025f);
	// The crossing spectrum must join the incoming coastal packet with
	// its analytic slope intact. A unit shore gradient moves with X.
	auto Transition = [&](float X)
	{
		return DWW_CoastModel(float2(X, -85.f), 4.7f, Axis, Sea,
			float4(800.f, 3500.f + X, 1.f, 0.f), Response, float4(0.f), float4(0.f));
	};
	TestNearlyEqual(TEXT("the swash zone retains its original incident wave"), Transition(-1750.f).OpenSea, 0.f);
	TestNearlyEqual(TEXT("midway through the offshore spectrum blend"), Transition(0.f).OpenSea, .5f);
	TestNearlyEqual(TEXT("the optical spread is fully active offshore"), Transition(1800.f).OpenSea, 1.f);
	TestNearlyEqual(TEXT("crossing spectrum includes the derivative of its fade"), Transition(0.f).Swell.y,
		Transition(.5f).Swell.x - Transition(-.5f).Swell.x, .0002f);
	const float2 ViewPoint(57.f, 133.f);
	const float4 ShortWave(2.15f, 1.f, 3.17f, .8f);
	const float3 PointWave = DWW_Swell(ViewPoint, ShortWave, Axis);
	const float4 Distant = DWW_ViewedSwell(ViewPoint, ShortWave, Axis, float2(600.f, 0.f), float2(0.f, 600.f), 1.f);
	TestNearlyEqual(TEXT("pixel footprint never changes buoyancy height"), Distant.x, PointWave.x);
	TestTrue(TEXT("subpixel slope energy becomes surface roughness"), Distant.w > 0.f &&
		FMath::Abs(Distant.y) + FMath::Abs(Distant.z) < .000001f);
	// An east wind used to produce a constant height all the way along
	// (-0.0057, 0.0219). Its offshore crests should turn locally while the
	// incident phase, including the one used for wetting, stays put inshore.
	auto ChopAt = [&](float X, float Y, float Time, float Bank)
	{
		const float4 Shelf(800.f, Bank + X, 1.f, 0.f);
		return DWW_CoastModel(float2(X, Y), Time, Axis, float4(0.f, 0.f, 0.f, 1.f), Shelf, Response,
			float4(0.f), float4(1.f, 0.f, 0.f, 0.f)).Swell;
	};
	const float3 NearWave = DWW_SeaTrain(float2(31.f, -85.f), float2(.0219f, .0057f), 1.f, .87f, .45f);
	TestNearlyEqual(TEXT("the inshore wind phase is unchanged"), ChopAt(31.f, -85.f, .87f, 900.f).x, NearWave.x * 1.38f, .0001f);
	const float3 Turning = ChopAt(31.f, -85.f, .87f, 3500.f);
	TestNearlyEqual(TEXT("wind dH/dX includes the offshore fade"), Turning.y,
		ChopAt(31.5f, -85.f, .87f, 3500.f).x - ChopAt(30.5f, -85.f, .87f, 3500.f).x, .0001f);
	TestNearlyEqual(TEXT("wind dH/dY includes the turned phase"), Turning.z,
		ChopAt(31.f, -84.5f, .87f, 3500.f).x - ChopAt(31.f, -85.5f, .87f, 3500.f).x, .0001f);
	TestNearlyEqual(TEXT("wind displacement wraps with swell"), ChopAt(31.f, -85.f, -1024.f, 6100.f).x,
		ChopAt(31.f, -85.f, 1024.f, 6100.f).x, .005f);
	float Lowest = 2.f, Highest = -2.f;
	for (int32 I = 0; I < 32; ++I)
	{
		const float Height = ChopAt(-28.5f * I, 109.5f * I, .87f, 7000.f).x;
		Lowest = FMath::Min(Lowest, Height);
		Highest = FMath::Max(Highest, Height);
	}
	TestTrue(TEXT("steady offshore wind breaks up long straight crests"), Highest - Lowest > 1.5f);
	const auto Ice = DWW_CoastModel(float2(0.f), 6.f, Axis, Sea, Bottom, float4(0.f), float4(12.f, .1f, 0.f, 0.f), float4(0.f));
	TestTrue(TEXT("closed ice quenches both wave bands"), Ice.Detail == 0.f && Ice.Swell.x == 0.f);
	float Breaker = 0.f, Sheltered = 0.f, Different = 0.f, Wind = 0.f;
	float Silent = 0.f, Glints = 0.f;
	for (int32 I = 0; I < 200; ++I)
	{
		const float T = I * .1f;
		const float4 Rock(15.f, 130.f, 1.f, 0.f);
		const auto Beach = DWW_CoastModel(float2(16.f), T, Axis, Sea, Rock, Response, float4(0.f), float4(0.f));
		const auto Cover = DWW_CoastModel(float2(16.f), T, Axis, Sea, Rock, float4(.1f, 1.f, 0.f, 0.f), float4(0.f), float4(0.f));
		const auto Wall = DWW_CoastModel(float2(16.f), T, Axis, Sea, Rock, float4(1.f, 1.f, 0.f, 1.f), float4(0.f), float4(0.f));
		const auto Gust = DWW_CoastModel(float2(16.f), T, Axis, float4(0.f, 0.f, 0.f, 1.f), Bottom, Response, float4(0.f), float4(1.f, 0.f, 0.f, 0.f));
		Breaker = FMath::Max(Breaker, Beach.Breaker);
		Sheltered = FMath::Max(Sheltered, Cover.Breaker);
		Different = FMath::Max(Different, FMath::Abs(Wall.Swell.x - Beach.Swell.x));
		Wind = FMath::Max(Wind, FMath::Abs(Gust.Swell.x));
		const auto Bay = DWW_CoastModel(float2(16.f), T, Axis, Sea, float4(31.f, 515.f, 1.f, 0.f),
			Response, float4(0.f, 0.f, 1.f, 0.f), float4(0.f, 0.f, 80.f, 0.f));
		Silent = FMath::Max(Silent, DWW_Activation(1.f, 0.f, Bay.Flash));
		Glints = FMath::Max(Glints, DWW_Activation(1.f, 0.f, Beach.Flash));
	}
	TestTrue(TEXT("oblique shoaling is local, shelter attenuates it"), Breaker > .3f && Sheltered < Breaker * .3f);
	TestTrue(TEXT("the hard face sends a separate phase back"), Different > 2.f);
	TestTrue(TEXT("local wind can drive short chop in the absence of swell"), Wind > .9f);
	TestEqual(TEXT("residual foam alone cannot illuminate the open bay"), Silent, 0.f);
	TestTrue(TEXT("the advancing edge lights locally while an offshore paddle can excite dark water"),
		Glints > .01f && DWW_Activation(.71f, .53f, Silent) > .35f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterRetreatTest, "DreamWater.Coast.RetreatAndSill", DreamWater::CoastTests::Flags)
bool FDreamWaterRetreatTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::Coast;
	FDreamWaterTidePool Geometry;
	Geometry.Sill = 9.f;
	Geometry.Floor = -22.f;
	FPool Pool{ -15.f, 0.f };
	Pool.Exchange(Geometry, 6.f, 12.f);
	TestEqual(TEXT("a dry gap cannot feed a low pool"), Pool.Level, -15.f);
	Pool.Exchange(Geometry, 28.f, 9.f);
	TestTrue(TEXT("overtopping fills the pool"), Pool.Level > 26.f && Pool.Connection > .95f);
	Pool.Exchange(Geometry, -20.f, 16.f);
	TestTrue(TEXT("the lowest sill traps water at ebb"), Pool.Level >= 9.f && Pool.Level < 9.2f && Pool.Connection == 0.f);
	const float Kept = Pool.Level;
	Pool.Exchange(Geometry, -18.f, 60.f);
	TestTrue(TEXT("an isolated pool never follows offshore troughs"), Pool.Level <= Kept && Pool.Level >= 9.f);

	FCell Edge;
	Edge.bValid = Edge.bShoreCell = true;
	Edge.Bed.Outward = FVector2f(1.f, 0.f);
	Edge.Previous = 18.f;
	Edge.Depth = 46.f;
	Edge.Wind = FVector2f(550.f, 41.f);
	FBlow Burst(136, Edge, 1.f, .38f);
	FDreamWaterSheet Main, Fork;
	TestFalse(TEXT("the secondary jet waits for the crest to split"), Burst.Sheet(1, 0.f, 1.f, Edge, Fork));
	Edge.Previous = -2.f;
	Burst.Age = .24f;
	TestTrue(TEXT("a hard rising face produces two unequal outward arcs"),
		Burst.Sheet(0, .5f, 1.f, Edge, Main) && Burst.Sheet(1, .5f, 1.f, Edge, Fork)
		&& Main.Crest.Out.Y * Fork.Crest.Out.Y < 0.f && Main.Crest.Size > Fork.Crest.Size
		&& Main.Intensity > Fork.Intensity && Main.Crest.bReturnSpray);
	TestNearlyEqual(TEXT("the falling foot tracks the local waterline"), Main.Foot.Z, 9.3f, .001f);
	TestNearlyEqual(TEXT("the rescaled flight preserves gravity"), Main.Crest.Gravity / FMath::Square(Burst.Jets[0].Scale), 980.f, .001f);
	FCell Bowl = Edge;
	Bowl.Bed.PoolFace = FVector2f(0.f, -1.f);
	Bowl.Bed.Basin = 1.f;
	const FBlow Inside(136, Bowl, 1.f, .38f);
	TestTrue(TEXT("the lee wall returns a smaller arc into the bowl"),
		Inside.Jets[0].Crest.Out.Y < -.88f && Inside.Jets[0].Gain < .6f * Burst.Jets[0].Gain && Inside.Jets[1].Gain == 0.f);

	FDreamWaterCoastRuntime Patch;
	Patch.N = 16;
	Patch.Span = FVector2D(1000., 1000.);
	Patch.Cells.Init(Edge, Patch.N * Patch.N);
	const FJet& Jet = Burst.Jets[0];
	const int32 LandingIndex = Patch.Closest(Patch.Point(Burst.Cell) + XY(Jet.Contact));
	if (!TestTrue(TEXT("a representative cluster clears the sheet"), Jet.LandTime > .1f && Patch.Cells.IsValidIndex(LandingIndex))) { return false; }
	Burst.Age = Jet.LandTime;
	Burst.Jets[1].LandTime = 0.f;
	Patch.Impacts.Add(Burst);
	Patch.SettleSpray(Patch.Step);
	FCell& Hit = Patch.Cells[LandingIndex];
	const float Residue = Hit.Foam;
	Patch.SettleSpray(Patch.Step);
	TestTrue(TEXT("one short-lived deposit without a second crest or flash"),
		Residue > 0.f && Residue < .33f && Hit.Foam == Residue && Hit.Afterglow == 0.f && Patch.Impacts.Num() == 1);
	Hit.Depth = -64.f;
	Patch.Impacts.Add(Burst);
	Patch.SettleSpray(Patch.Step);
	TestEqual(TEXT("falling droplets leave no floating film on dry rock"), Hit.Foam, Residue);

	FCell Sand, Rock;
	Sand.Depth = Rock.Depth = -3.f;
	Sand.Runnel = Rock.Runnel = .04f;
	Rock.Bed.Hardness = 1.f;
	for (int32 I = 0; I < 8; ++I)
	{
		Sand.Swash(.05f, I * 2.f, 1.f, 1.f, 3.f);
		Rock.Swash(.05f, I * 2.f, 1.f, 1.f, 3.f);
	}
	TestTrue(TEXT("the rising film moves landward"), Sand.Return < 0.f);
	TestTrue(TEXT("a movable bed releases sediment but rock retains its height"), Sand.Sand < -.1f && Sand.Sediment > 0.f && Rock.Sand == 0.f);
	const float Cut = Sand.Sand;
	for (int32 I = 0; I < 7; ++I) { Sand.Swash(.05f, 13.f - I * 1.4f, .05f, 1.f, 3.f); }
	TestTrue(TEXT("backwash reverses the nearshore flow"), Sand.Return > 0.f);
	for (int32 I = 0; I < 80; ++I) { Sand.Swash(.05f, -8.f, 0.f, 0.f, 3.f); }
	TestTrue(TEXT("residual film, wet line and runnel water drain on different clocks"),
		Sand.Wet > .6f && Sand.Puddle > .15f && Sand.Foam < .1f && Sand.High > 10.f);
	TestTrue(TEXT("sediment settles in the absence of new energy"), Sand.Sand > Cut);
	for (int32 I = 0; I < 3000; ++I) { Sand.Swash(.1f, -8.f, 0.f, 0.f, 3.f); }
	TestTrue(TEXT("no permanent edit to the bed"), FMath::Abs(Sand.Sand) < .05f && Sand.Wet < .001f);
	Sand.Sediment = .7f;
	Sand.Foam = .7f;
	for (int32 I = 0; I < 120; ++I) { Sand.Swash(.1f, 0.f, 0.f, 0.f, 0.f); }
	TestTrue(TEXT("contact foam and silt clear even when bed movement is disabled"), Sand.Foam < .001f && Sand.Sediment < .001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterThermalTest, "DreamWater.Coast.ThermalHistory", DreamWater::CoastTests::Flags)
bool FDreamWaterThermalTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::Coast;
	FCell Shore;
	Shore.bValid = true;
	Shore.Depth = 18.f;
	Shore.Shelter = .15f;
	Shore.Temperature = .35f;
	FCell Deep = Shore, Rapid = Shore;
	Deep.Depth = 600.f;
	Deep.Bank = 2400.f;
	Deep.Temperature = 3.8f;
	Deep.Shelter = 1.f;
	Deep.Wind = FVector2f(1080.f, 0.f);
	Rapid.Current = FVector2f(115.f, 0.f);
	for (int32 I = 0; I < 48; ++I)
	{
		for (auto* C : { &Shore, &Deep, &Rapid }) { C->EvolveIce(.25f, -8.f, .85f, C->Depth); }
	}
	TestTrue(TEXT("shallow protected pocket seals first"), Shore.Ice > 4.f && Shore.Ice > 1.5f * Deep.Ice && Shore.Snow > .1f);
	TestTrue(TEXT("a fast channel remains open"), Rapid.Ice == 0.f && Rapid.Snow == 0.f);
	FCell Split = Shore;
	Shore.EvolveIce(.25f, -5.f, 0.f, 18.f);
	Split.EvolveIce(.125f, -5.f, 0.f, 18.f);
	Split.EvolveIce(.125f, -5.f, 0.f, 18.f);
	TestNearlyEqual(TEXT("same cold dose across a subdivided time step"), Shore.Ice, Split.Ice, .001f);
	for (int32 I = 0; I < 80; ++I) { Shore.EvolveIce(.25f, 12.f, 0.f, 18.f); }
	TestTrue(TEXT("thaw releases the open surface and the snow"), Shore.Ice == 0.f && Shore.Snow == 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterCoastStateTest, "DreamWater.Coast.SaveAndThaw", DreamWater::CoastTests::Flags)
bool FDreamWaterCoastStateTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	auto* Lake = DreamWater::CoastTests::Spawn(*World, [](ADreamWaterSurface& Water, UDreamWaterCoastComponent& C)
	{
		C.bLakeIce = true;
		C.InitialIce = 2.f;
		C.BearingThickness = 7.f;
		C.Shore.AddDefaulted_GetRef().Position = FVector2D(-600., 0.);
		Water.WaveHeight = 4.f;
	});
	if (!TestNotNull(TEXT("surface"), Lake) || !TestNotNull(TEXT("clock"), Clock)) { return false; }
	auto& C = *Lake->Coast;
	const FVector P = Lake->GetActorLocation() + FVector(-300., 0., 0.);
	FDreamWaterSample Sample;
	TestTrue(TEXT("thin ice does not imply support"), Lake->SampleWater(P, Sample)
		&& Sample.IceThickness > .2f && Sample.IceThickness < C.BearingThickness && !Sample.bLoadBearing);
	C.AdvanceClimate(18.f, -18.f);
	const FDreamWaterCoastSample Frozen = C.SampleCoast(P);
	TestTrue(TEXT("thick ice carries the gameplay flag and damps the waves"),
		Frozen.bLoadBearing && Frozen.WaveFactor < .01f && !Lake->SplashAt(P));
	const FDreamWorldSnapshot Kept = Clock->CaptureSnapshot();
	C.AdvanceClimate(32.f, 17.f);
	TestTrue(TEXT("after complete thaw normal interactions resume"), C.SampleCoast(P).IceThickness == 0.f && Lake->SplashAt(P));
	Clock->ApplySnapshot(Kept);
	const FDreamWaterCoastSample Restored = C.SampleCoast(P);
	TestNearlyEqual(TEXT("snapshot reconstructs the previous ice grid"), Restored.IceThickness, Frozen.IceThickness, .001f);
	TestEqual(TEXT("support state restored"), Restored.bLoadBearing, Frozen.bLoadBearing);

	// A moving wind shadow or a new light mask must not reset a frozen lake.
	auto Refresh = [&]() { C.Advance(0.f, Lake->GetWaveTime(), Lake->WaveHeight, FVector2D(-1.,0.), true); };
	C.bLocalWind = true;
	Refresh();
	TestNearlyEqual(TEXT("wind on preserves ice thickness"), C.SampleCoast(P).IceThickness, Frozen.IceThickness, .001f);
	C.Shelters.AddDefaulted_GetRef().Center = FVector2D(-300., 0.);
	Refresh();
	TestTrue(TEXT("new shelter keeps load-bearing ice"), C.SampleCoast(P).bLoadBearing);
	C.bLocalWind = false;
	C.BayCenter = FVector2D(-75., 360.);
	C.BayRadius = 650.f;
	Refresh();
	TestNearlyEqual(TEXT("wind off and a new bay preserve ice thickness"), C.SampleCoast(P).IceThickness, Frozen.IceThickness, .001f);
	C.ResetHistory();
	TestFalse(TEXT("initial ice is still thin under the shelter"), C.SampleCoast(P).bLoadBearing);
	Clock->ApplySnapshot(Kept);
	TestNearlyEqual(TEXT("snapshot still applies after wind and bay edits"), C.SampleCoast(P).IceThickness, Frozen.IceThickness, .001f);
	const FVector Dry = Lake->GetActorLocation() + FVector(-1190., 0., 0.);
	TestFalse(TEXT("exposed shore cannot generate an impact"), Lake->SplashAt(Dry));
	C.ResetHistory();
	TestTrue(TEXT("manual rollback reinstates the authored initial ice"), C.SampleCoast(P).IceThickness < 2.1f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterNightBayTest, "DreamWater.Coast.NightBay", DreamWater::CoastTests::Flags)
bool FDreamWaterNightBayTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Sea = DreamWater::CoastTests::Spawn(*World, [](ADreamWaterSurface& Water, UDreamWaterCoastComponent& C)
	{
		C.bOcean = C.bBioluminescence = true;
		C.SwellHeight = 0.f;
		C.NightOverride = 1.f;
		C.BayRadius = 750.f;
		Water.FlowSpeed = 145.f;
	});
	if (!TestNotNull(TEXT("surface"), Sea)) { return false; }
	auto& C = *Sea->Coast;
	const FVector Centre = Sea->GetActorLocation();
	TestEqual(TEXT("a dark, undisturbed bay is not self-lit"), C.SampleCoast(Centre).Glow, 0.f);
	TestTrue(TEXT("an ordinary water contact excites the bay"), Sea->SplashAt(Centre, 55.f, 6.f));
	for (int32 I = 0; I < 30; ++I) { C.Disturb(Centre, 55.f, 6.f); }
	C.Advance(1.f / 15.f, .067f, 0.f, FVector2D(-1., 0.), false);
	const float Initial = C.SampleCoast(Centre).Glow;
	TestTrue(TEXT("high-frequency contacts remain bounded"), Initial > .02f && Initial <= 1.f);
	TestEqual(TEXT("the bay mask is independent of the camera"), C.SampleCoast(Centre + FVector(820., 0., 0.)).Glow, 0.f);
	for (int32 I = 0; I < 15; ++I) { C.Advance(1.f / 15.f, (I + 2) / 15.f, 0.f, FVector2D(-1., 0.), false); }
	const float Moved = C.SampleCoast(Centre + FVector(155., 0., 0.)).Glow;
	TestTrue(TEXT("residual bubbles move with the current"), Moved > 0.f && Moved < Initial);
	for (int32 I = 0; I < 35; ++I) { C.Advance(1.f / 15.f, (I + 17) / 15.f, 0.f, FVector2D(-1., 0.), false); }
	TestEqual(TEXT("the trailing emission extinguishes completely"), C.SampleCoast(Centre + FVector(440., 0., 0.)).Glow, 0.f);
	C.Disturb(Centre, 48.f, 4.f);
	C.BayCenter = FVector2D(120., 0.);
	C.BayRadius = 470.f;
	C.Advance(0.f, 3.6f, 0.f, FVector2D(-1., 0.), true);
	TestTrue(TEXT("a live flash stays at its original point within the moved mask"), C.SampleCoast(Centre).Glow > 0.f);
	C.BayCenter = FVector2D(900., 0.);
	C.Advance(0.f, 3.6f, 0.f, FVector2D(-1., 0.), true);
	TestEqual(TEXT("the moved mask leaves the previous site dark"), C.SampleCoast(Centre).Glow, 0.f);
	TestEqual(TEXT("moving the mask cannot teleport a flash"), C.SampleCoast(Centre + FVector(900.,0.,0.)).Glow, 0.f);
	C.BayCenter = FVector2D::ZeroVector;
	C.BayRadius = 750.f;
	C.Advance(0.f, 3.6f, 0.f, FVector2D(-1., 0.), true);
	C.Disturb(Centre, 48.f, 4.f);
	C.NightOverride = 0.f;
	C.Advance(0.f, 4.f, 0.f, FVector2D(-1., 0.), true);
	TestEqual(TEXT("daylight suppresses emission"), C.SampleCoast(Centre).Glow, 0.f);
	C.NightOverride = 1.f;
	C.bBioluminescence = false;
	C.Advance(0.f, 4.f, 0.f, FVector2D(-1., 0.), true);
	TestEqual(TEXT("local switch suppresses emission"), C.SampleCoast(Centre).Glow, 0.f);
	C.bOcean = false;
	C.bBioluminescence = true;
	C.Advance(0.f, 4.f, 0.f, FVector2D(-1., 0.), true);
	C.Disturb(Centre, 60.f, 6.f);
	TestEqual(TEXT("a freshwater surface is always dark"), C.SampleCoast(Centre).Glow, 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterPoolExchangeTest, "DreamWater.Coast.TidalOutlet", DreamWater::CoastTests::Flags)
bool FDreamWaterPoolExchangeTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Sea = DreamWater::CoastTests::Spawn(*World, [](ADreamWaterSurface&, UDreamWaterCoastComponent& C)
	{
		// Isolate tidal exchange. No wind, short waves, swell or breaker foam.
		C.bOcean = true;
		C.SwellHeight = 0.f;
		C.TideRange = 27.f;
		C.TidePhase = -90.f;
		C.TidePeriod = 16.f;
		for (double Y : { -1200., 1200. })
		{
			auto& K = C.Shore.AddDefaulted_GetRef();
			K.Position = FVector2D(0., Y);
			K.Slope = .46f;
			K.Hardness = 1.f;
		}
		FDreamWaterTidePool P;
		P.Center = FVector2D(-195., -390.);
		P.Radius = 263.f;
		P.Sill = 12.f;
		P.Floor = -33.f;
		P.InitialLevel = 8.f;
		C.Pools.Add(P);
		P.Center = FVector2D(-168., 420.);
		P.MouthHeading = 30.f;
		C.Pools.Add(P);
	});
	if (!TestNotNull(TEXT("ocean"), Sea)) { return false; }
	auto& C = *Sea->Coast;
	const FVector Origin = Sea->GetActorLocation();
	const FVector Lip = Origin + FVector(68., -390., 0.);
	const FVector Other = Origin + FVector(-168. + 263. * FMath::Cos(UE_DOUBLE_PI / 6.), 551.5, 0.);
	const FVector Wall = Origin + FVector(-195., -653., 0.);
	const FVector Offshore = Origin + FVector(525., -390., 0.);
	const float Sill = C.ShoreHeight(Lip);
	TestNearlyEqual(TEXT("the surveyed lip is the actual low point of the rim"), Sill, float(Origin.Z + 12.), .02f);
	Sea->SetWaveTime(0.f, false);
	bool bIn = false, bOut = false, bAngled = false;
	float WallFoam = 0.f;
	for (int32 I = 1; I <= 240; ++I)
	{
		const float Before = C.GetPoolLevel(0);
		Sea->Tick(1.f / 15.f);
		const float After = C.GetPoolLevel(0);
		WallFoam = FMath::Max(WallFoam, C.SampleCoast(Wall).Foam);
		FDreamWaterSample Top;
		const bool bWet = Sea->SampleWater(Lip,Top);
		if (I == 30)
			TestTrue(TEXT("low water leaves a dry, quiet lip"), !bWet && After == 8.f && C.SampleCoast(Lip).Foam < .001f);
		if (!bWet || Top.Height <= Sill || C.SampleCoast(Lip).Foam < .025f) { continue; }
		const FVector2D Angled = C.ReturnFlow(Other);
		bIn |= After > Before && Top.Velocity.X < -30.;
		bAngled |= After > Before && Angled.X < -24. && Angled.Y < -12.;
		bOut |= After < Before && C.SampleCoast(Offshore).LevelOffset < 10.f && Top.Velocity.X > 24.;
	}
	TestTrue(TEXT("flood tide carries aerated water into the pool"), bIn);
	TestTrue(TEXT("a second pool follows its own oblique mouth"), bAngled);
	TestTrue(TEXT("ebb still drains over a wet lip with the sea below the sill"), bOut);
	TestTrue(TEXT("no white stripe on the dry wall"), WallFoam < .001f);
	TestTrue(TEXT("the film settles after drainage, leaving water trapped"), C.SampleCoast(Lip).Foam < .04f && C.GetPoolLevel(0) >= 12.f);

	// A submerged gap with equal heads must not inject current or fresh air.
	C.Shore.Reset();
	C.TideRange = 0.f;
	C.Pools[0].Sill = -10.f;
	C.Pools[0].InitialLevel = 0.f;
	for (int32 I = 0; I < 8; ++I) { Sea->Tick(1.f / 15.f); }
	TestTrue(TEXT("equal heads are quiet even at a submerged opening"),
		C.ReturnFlow(Lip).IsNearlyZero() && C.SampleCoast(Lip).Foam < .001f);
	C.TideRange = 27.f;
	Sea->SetWaveTime(8.f, false);
	Sea->Tick(1.f / 15.f);
	TestTrue(TEXT("a pool without an authored shoreline still exchanges current"), C.ReturnFlow(Lip).X < -15.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterCoastColumnTest, "DreamWater.Coast.SharedColumn", DreamWater::CoastTests::Flags)
bool FDreamWaterCoastColumnTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Sea = DreamWater::CoastTests::Spawn(*World, [](ADreamWaterSurface& Water, UDreamWaterCoastComponent& C)
	{
		C.bOcean = true;
		C.SwellHeight = 31.f;
		C.TideRange = 26.f;
		C.TidePeriod = 33.f;
		C.Shore.AddDefaulted_GetRef().Position = FVector2D(-150., -900.);
		C.Shore.AddDefaulted_GetRef().Position = FVector2D(125., 900.);
		C.Shore.Last().Hardness = .96f;
		auto& P = C.Pools.AddDefaulted_GetRef();
		P.Center = FVector2D(-200., 780.);
		P.Radius = 307.f;
		P.Floor = -38.f;
		P.Sill = 9.f;
		P.InitialLevel = 5.f;
		Water.WaterBody->Depth = 350.f;
	});
	if (!TestNotNull(TEXT("surface"), Sea)) { return false; }
	const auto& C = *Sea->Coast;
	const FVector Origin = Sea->GetActorLocation();
	const FVector At = Origin + FVector(930., -520., 0.);
	const FVector Pool = Origin + FVector(-200., 780., 0.);
	Sea->SetWaveTime(8.25f, true);
	FDreamWaterSample Sample;
	if (!TestTrue(TEXT("shelf has a water column"), Sea->SampleWater(At, Sample))) { return false; }
	const auto A = C.SampleCoast(At);
	TestNearlyEqual(TEXT("quarter cycle reaches high water"), A.LevelOffset, 26.f, .01f);
	TestNearlyEqual(TEXT("surface and queries share one displacement"), Sample.Height, float(Origin.Z) + A.LevelOffset + A.Swell.X, .02f);
	TestNearlyEqual(TEXT("physics bottom matches the authored shore before erosion"), Sample.BottomHeight, C.ShoreHeight(At), .01f);
	TestNearlyEqual(TEXT("pool floor and sill are geometric, not a colour decal"), C.ShoreHeight(Pool), float(Origin.Z) - 38.f, .01f);
	Sea->SetWaveTime(24.75f, true);
	TestNearlyEqual(TEXT("three quarter cycle reaches low water"), C.SampleCoast(At).LevelOffset, -26.f, .01f);
	TestTrue(TEXT("isolated pool keeps its water through an ebb"), C.SampleCoast(Pool).LevelOffset > 4.5f);
	if (FApp::CanEverRender() && !GUsingNullRHI)
	{
		auto* Top = Cast<UMaterialInstanceDynamic>(Sea->SurfaceMesh->GetMaterial(0));
		if (!TestNotNull(TEXT("runtime material"), Top)) { return false; }
		const auto* Atlas = Cast<UTexture2D>(Top->K2_GetTextureParameterValue(TEXT("CoastField")));
		TestTrue(TEXT("one correctly sized, bilinear, linear atlas"), Atlas && Atlas->GetSizeX() == C.Resolution
			&& Atlas->GetSizeY() == C.Resolution * 7 && !Atlas->SRGB && Atlas->Filter == TF_Bilinear);
		TestNearlyEqual(TEXT("material tide agrees with the gameplay level"), Top->K2_GetVectorParameterValue(TEXT("Ocean")).B, -26.f, .01f);
	}

	// Isolate the edit itself from tide exchange, erosion and wind integration.
	auto& Edit = *Sea->Coast;
	FDreamWaterCoastRuntime Patch;
	Patch.SetSea(Edit, *Sea);
	Patch.Prepare(Edit, *Sea);
	const int32 Site = Patch.Closest(FVector2D(50., 0.));
	if (!TestTrue(TEXT("shore edit fixture"), Patch.Cells.IsValidIndex(Site) && Patch.Pools.Num() == 1)) { return false; }
	Patch.Cells[Site].Wet = .64f;
	Patch.Cells[Site].Sand = -.53f;
	Patch.Cells[Site].Sediment = .37f;
	Patch.Pools[0].Level = 18.f;
	const uint32 Layout = Patch.ConfigHash;
	Edit.bLocalWind = true;
	auto& Shelter = Edit.Shelters.AddDefaulted_GetRef();
	Shelter.Center = Patch.Point(Site);
	Shelter.Radius = 100.f;
	Shelter.Exposure = .16f;
	Patch.Prepare(Edit, *Sea);
	TestNearlyEqual(TEXT("shelter applied to existing cells"), Patch.Cells[Site].Shelter, .16f, .001f);
	Patch.Cells[Site].Wind = FVector2f(410.f, 86.f);
	Edit.bLocalWind = false;
	Shelter.Center += FVector2D(220., 0.);
	Edit.BayRadius = 450.f;
	Edit.BayCenter = FVector2D(190., -40.);
	Patch.Prepare(Edit, *Sea);
	TestTrue(TEXT("wind shutdown clears gusts and updates moved shelter"),
		Patch.Cells[Site].Wind.IsZero() && Patch.Cells[Site].Shelter == 1.f);
	TestTrue(TEXT("bay mapping changes independently of the grid"),
		Patch.Bay.Equals(Edit.BayCenter, .001) && Patch.BaySpan == 900. && Layout == Patch.ConfigHash);
	TestTrue(TEXT("wind and bay edits preserve sand, moisture and trapped water"),
		Patch.Cells[Site].Wet == .64f && Patch.Cells[Site].Sand == -.53f && Patch.Cells[Site].Sediment == .37f
		&& Patch.Pools[0].Level == 18.f);
	Edit.Pools[0].Sill += 2.f;
	Patch.Prepare(Edit, *Sea);
	TestTrue(TEXT("a modified sill still invalidates the physical layout"),
		Patch.ConfigHash != Layout && Patch.Pools[0].Level == Edit.Pools[0].InitialLevel);

	auto* Lake = DreamWater::CoastTests::Spawn(*World, [](ADreamWaterSurface& Water, UDreamWaterCoastComponent& Coast)
	{
		Coast.bLakeIce = true;
		Water.BedGrid.Size = FIntPoint(2, 2);
		Water.BedGrid.LocalMin = FVector2D(-1000., -1000.);
		Water.BedGrid.LocalMax = FVector2D(1000., 1000.);
		Water.BedGrid.Depths = { -100.f, 100.f, -100.f, 100.f };
	});
	if (!TestNotNull(TEXT("grid lake"), Lake)) { return false; }
	const FVector Foot = Origin + FVector(300., 0., 0.);
	const FVector Bank = Origin - FVector(300., 0., 0.);
	TestNearlyEqual(TEXT("signed grid preserves exposed land"), Lake->Coast->ShoreHeight(Bank), float(Origin.Z + 30.), .01f);
	TestTrue(TEXT("coast applies signed bathymetry once"), Lake->SampleWater(Foot, Sample) &&
		FMath::IsNearlyEqual(Sample.BottomHeight, float(Origin.Z - 30.), .01f));
	FDreamWaterCoastRuntime Grid;
	Grid.SetSea(*Lake->Coast, *Lake);
	Grid.Prepare(*Lake->Coast, *Lake);
	const int32 Index = Grid.Closest(FVector2D(-300., 0.));
	TestTrue(TEXT("exposed grid cell retains its seaward normal"), Grid.Cells.IsValidIndex(Index)
		&& Grid.Cells[Index].bShoreCell && Grid.Cells[Index].Depth < 0.f && Grid.Cells[Index].Bed.Outward.X > .99f);
	// A freshwater bed does not need an active climate or wind override to
	// retain its own wet history. A zero-length settings edit is not a tide.
	Lake->Coast->bLakeIce = false;
	Lake->Coast->bLocalWind = true;
	const FVector2D Calm(-1.,0.);
	Lake->Coast->Advance(.2f, .2f, 0.f, Calm, false);
	const float Before = Lake->Coast->SampleCoast(Foot).Wetness;
	TestTrue(TEXT("signed bed wet state is live"), Before > .9f);
	Lake->Coast->bLocalWind = false;
	Lake->Coast->Advance(0.f, .2f, 0.f, Calm, false);
	TestNearlyEqual(TEXT("grid history survives turning off its last wind override"),
		Lake->Coast->SampleCoast(Foot).Wetness, Before, .001f);
	return true;
}

#endif
