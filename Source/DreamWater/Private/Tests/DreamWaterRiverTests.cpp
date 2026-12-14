// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterSurface.h"

#include "DreamWaterBody.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterRockDriftTest, "DreamWater.River.RockDrift",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamWaterRockDriftTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterRiver* River = World->SpawnActor<ADreamWaterRiver>();
	if (!TestNotNull(TEXT("river"), River) || !River->Path || !River->WaterBody) { return false; }
	River->bHydrodynamics = true;
	River->WeatherInfluence = River->WaveHeight = 0.f;
	River->WaterBody->bHold = true;
	River->WaterBody->Depth = 245.f;
	River->GridSpacing = 27.f;
	River->FlowSpeed = 237.f;
	River->BankShoaling = .68f;
	River->Rapids = 1.4f;
	// The branch stalled at this shoulder in the thawing reach. Nearby boulders and
	// a changing channel width contribute normal velocity even close to the boundary.
	const FVector Keys[] = {{1200.,0.,1100.}, {2000.,200.,1094.}, {2900.,140.,1088.}, {4000.,-200.,1079.}, {5000.,-200.,1065.}};
	const float Widths[] = {1500.f, 1300.f, 1200.f, 1400.f, 1240.f};
	const float Depths[] = {135.f, 120.f, 97.f, 110.f, 87.f};
	const float Speeds[] = {1.f, 1.06f, 1.18f, .96f, 1.22f};
	River->Path->ClearSplinePoints(false);
	for (int32 I = 0; I < 5; ++I)
	{
		const FVector T = (Keys[FMath::Min(4, I + 1)] - Keys[FMath::Max(0, I - 1)]) * (I == 0 || I == 4 ? 1. : .5);
		River->Path->AddPoint(FSplinePoint(float(I), Keys[I], T, T, FRotator::ZeroRotator, FVector::OneVector), false);
		FDreamWaterSection& Section = River->Sections.AddDefaulted_GetRef();
		Section.Width = Widths[I];
		Section.Depth = Depths[I];
		Section.SpeedScale = Speeds[I];
	}
	River->Path->UpdateSpline();
	const FVector Rocks[] = {{2900.,81.,105.91}, {3020.,489.,59.63}, {3200.,-196.,86.33}, {3600.,140.,72.09}};
	for (const FVector& Rock : Rocks)
	{
		FDreamWaterObstacle& Obstacle = River->FlowObstacles.AddDefaulted_GetRef();
		Obstacle.Center = FVector2D(Rock);
		Obstacle.Radius = float(Rock.Z);
	}
	River->RebuildSurface();
	FVector Twig(2937., -18.4, 1088.);
	for (int32 I = 0; I < 12; ++I)
	{
		if (!TestTrue(TEXT("sliding on the first bend"), River->DriftWithWater(Twig, .05f))) { return false; }
		for (const FVector& Rock : Rocks)
		{
			if (!TestTrue(TEXT("never enters a boulder"), (Twig - Rock).Size2D() > Rock.Z)) { return false; }
		}
	}
	TestTrue(TEXT("the branch clears the first shoulder"), Twig.X > 3010.);
	// The second stall was in the reverse core downstream, after clearing the shoulder.
	// Exercise consecutive game ticks as well as the larger steps used on a camera seek.
	for (const int32 Hz : {20, 30, 60})
	{
		FVector InWake(3011.9, 66.7, 1088.);
		for (int32 I = 0; I < 2 * Hz; ++I)
		{
			if (!TestTrue(TEXT("drifting out of the lee"), River->DriftWithWater(InWake, 1.f / Hz))) { return false; }
			for (const FVector& Rock : Rocks)
			{
				if (!TestTrue(TEXT("drift remains outside every stone"), (InWake - Rock).Size2D() > Rock.Z)) { return false; }
			}
		}
		TestTrue(TEXT("the downstream edge does not hold the branch"), InWake.X > 3100.);
	}

	River->Path->SetSplinePoints({FVector(-1200., 0., 0.), FVector(1200., 0., 0.)}, ESplineCoordinateSpace::Local, true);
	River->Sections.Reset();
	River->FlowObstacles.SetNum(1);
	River->FlowObstacles[0].Center = FVector2D::ZeroVector;
	River->FlowObstacles[0].Radius = 100.f;
	River->RebuildSurface();
	for (int32 Sign : {-1, 1})
	{
		River->FlowSpeed = Sign * 185.f;
		FVector Head(-101. * Sign, 0., 0.);
		TestTrue(TEXT("a head-on arrival chooses a side in either direction"),
			River->DriftWithWater(Head, .65f) && FMath::Abs(Head.Y) > 20. && Head.Size2D() > 100.);
		FVector Lee(186. * Sign, 0., 0.);
		TestTrue(TEXT("still turns back briefly inside the eddy"), River->DriftWithWater(Lee, .2f)
			&& Lee.X * Sign < 184. && FMath::Abs(Lee.Y) > 4.);
		TestTrue(TEXT("entrained branch returns to the main flow"), River->DriftWithWater(Lee, 2.f)
			&& River->DriftWithWater(Lee, 2.f) && Lee.X * Sign > 270.);
	}
	River->FlowSpeed = 0.f;
	FVector Still(-101., 0., 0.);
	TestTrue(TEXT("no artificial motion without current"), River->DriftWithWater(Still, .5f)
		&& FVector2D(Still).Equals(FVector2D(-101., 0.), .001));
	return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Editor/TransBuffer.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "LandscapeDataAccess.h"
#include "LandscapeEdit.h"
#include "LandscapeEditLayer.h"
#include "LandscapeInfo.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterRiverbedLayerTest, "DreamWater.River.LandscapeLayer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamWaterRiverbedLayerTest::RunTest(const FString& Parameters)
{
	// A separate, unsaved editor world with non-partitioned landscapes. No change
	// of the active editor map, selection or undo stack, including on a failed assertion.
	if (!TestTrue(TEXT("no editor transaction in progress"), IsInGameThread() && !GUndo && !GIsTransacting)) { return false; }
	UPackage* Package = CreatePackage(nullptr);
	Package->SetFlags(RF_Transient);
	UWorld::InitializationValues Init;
	Init.CreateWorldPartition(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, NAME_None, Package, true, ERHIFeatureLevel::Num, &Init);
	if (!TestNotNull(TEXT("isolated world"), World)) { return false; }
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		Package->SetDirtyFlag(false);
	};
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags = RF_Transient | RF_Transactional;
	Spawn.bCreateActorPackage = false;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ALandscape* Ground = World->SpawnActor<ALandscape>(Spawn);
	if (!TestNotNull(TEXT("landscape"), Ground)) { return false; }
	Ground->SetActorScale3D(FVector(50., 50., 128.)); // one encoded height step is one cm
	constexpr int32 Side = 32;
	const uint16 Flat = LandscapeDataAccess::GetTexHeight(0.f);
	TMap<FGuid, TArray<uint16>> Heights;
	TArray<uint16>& Source = Heights.Add(FGuid());
	for (int32 Y = 0; Y < Side; ++Y)
	{
		for (int32 X = 0; X < Side; ++X) { Source.Add(uint16(Flat + 30 + X + 2 * Y)); }
	}
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> Paint;
	Paint.Add(FGuid());
	Ground->Import(FGuid::NewGuid(), 0, 0, Side - 1, Side - 1, 1, Side - 1, Heights, TEXT(""), Paint,
		ELandscapeImportAlphamapType::Additive, TArrayView<const FLandscapeLayer>());
	ULandscapeInfo* Info = Ground->GetLandscapeInfo();
	if (!TestNotNull(TEXT("landscape info"), Info) || !TestEqual(TEXT("one source layer"), Ground->GetEditLayers().Num(), 1))
	{
		return false;
	}
	// Read each layer's own texture, independent of the asynchronous GPU merge.
	auto Read = [Info](const FGuid& Id, ULandscapeInfo* From = nullptr)
	{
		TArray<uint16> Data;
		Data.SetNumZeroed(Side * Side);
		FLandscapeEditDataInterface Layer(From ? From : Info, Id, false);
		Layer.GetHeightDataFast(0, 0, Side - 1, Side - 1, Data.GetData(), Side);
		return Data;
	};
	ULandscapeEditLayerBase* Original = Ground->GetEditLayer(0);
	const FGuid Base = Original->GetGuid();
	Original->SetName(TEXT("Riverbed Crossing"), false);
	if (!TestTrue(TEXT("imported non-flat terrain"), Read(Base) == Source && Read(FGuid()) == Source)) { return false; }
	auto MakeRiver = [&](int32 Y)
	{
		const FVector At = Ground->LandscapeActorToWorld().TransformPosition(FVector(16., Y, 24. / 128.));
		ADreamWaterRiver* River = World->SpawnActor<ADreamWaterRiver>(At, FRotator::ZeroRotator, Spawn);
		if (!River || !River->WaterBody || !River->Path) { return static_cast<ADreamWaterRiver*>(nullptr); }
		River->SetActorLabel(TEXT("Crossing"), false);
		River->WaterBody->bHold = true;
		River->GridSpacing = 50.f;
		River->Width = 440.f;
		River->Sections.SetNum(2);
		River->Sections[0].Depth = 120.f;
		River->Sections[1].Depth = 168.f;
		River->Path->SetSplinePoints({FVector(-600., 0., 0.), FVector(600., 0., 0.)}, ESplineCoordinateSpace::Local, false);
		River->Path->SetSplinePointType(0, ESplinePointType::Linear, false);
		River->Path->SetSplinePointType(1, ESplinePointType::Linear, true);
		River->RebuildSurface();
		return River;
	};
	ADreamWaterRiver* River = MakeRiver(16);
	if (!TestNotNull(TEXT("river"), River)) { return false; }
	River->RefreshBedSamples();
	TestEqual(TEXT("preview leaves the landscape alone"), Ground->GetEditLayers().Num(), 1);

	// The transient package disables the button's own FScopedTransaction. A private transactor
	// records the same Modify() calls without installing itself on GEditor or using its history.
	// Keep Begin/End synchronous. No world tick, save, editor commands or latent work in between.
	if (!TestTrue(TEXT("only transactional actors in this unsaved test map"), World->GetPackage() == Package
		&& Package->HasAnyFlags(RF_Transient) && Ground->GetPackage() == Package && River->GetPackage() == Package
		&& Ground->HasAllFlags(RF_Transient | RF_Transactional) && River->HasAllFlags(RF_Transient | RF_Transactional)))
	{
		return false;
	}
	{
		TStrongObjectPtr<UTransBuffer> History(NewObject<UTransBuffer>());
		History->Initialize(16 * 1024 * 1024);
		ON_SCOPE_EXIT { History->Reset(FText::GetEmpty()); };
		auto Record = [&](const TCHAR* Title, auto&& Edit)
		{
			if (!TestTrue(TEXT("no transaction to interrupt"), !GUndo && !GIsTransacting && !History->IsActive())) { return false; }
			if (!TestEqual(TEXT("private transaction began"), History->Begin(TEXT("DreamWater.River"), FText::FromString(Title)), 0))
			{
				return false;
			}
			ON_SCOPE_EXIT { History->End(); };
			Edit();
			return true;
		};
		auto SameColumn = [](const FDreamWaterHydroSample& A, const FDreamWaterHydroSample& B)
		{
			return FMath::IsNearlyEqual(A.RestHeight, B.RestHeight, .01f)
				&& FMath::IsNearlyEqual(A.BottomHeight, B.BottomHeight, .01f)
				&& FMath::IsNearlyEqual(A.DistanceToBank, B.DistanceToBank, .01f)
				&& FMath::IsNearlyEqual(A.WaveSpeed, B.WaveSpeed, .01f)
				&& A.Velocity.Equals(B.Velocity, .01) && A.bDry == B.bDry && A.bOwnsColumn == B.bOwnsColumn;
		};
		const FVector SampleAt = River->GetActorLocation();
		FDreamWaterHydroSample Before, Edited, AfterStampUndo, Restored;
		if (!TestTrue(TEXT("wet centre before editing"), River->QueryHydro(SampleAt, Before))) { return false; }
		// Keep the measured profile and editor history visible in the normal automation report.
		auto Describe = [&](const TCHAR* Stage, const FDreamWaterHydroSample& H)
		{
			AddInfo(FString::Printf(TEXT("RiverColumn stage=%s layers=%d rest=%.3f bed=%.3f bank=%.3f current=%.3f,%.3f wave=%.3f"),
				Stage, Ground->GetEditLayers().Num(), H.RestHeight, H.BottomHeight, H.DistanceToBank,
				H.Velocity.X, H.Velocity.Y, H.WaveSpeed));
		};
		Describe(TEXT("start"), Before);
		if (!Record(TEXT("Change test river section"), [&]()
		{
			River->Modify();
			FDreamWaterSection& Section = River->Sections[1];
			Section.Depth += 96.f;
			Section.Elevation += 20.f;
			Section.SpeedScale += .75f;
			Section.Width = 320.f;
		})) { return false; }
		River->RebuildSurface();
		if (!TestTrue(TEXT("section edit changes the same wet column"), River->QueryHydro(SampleAt, Edited)
			&& Edited.RestHeight > Before.RestHeight + 5.f && Edited.BottomHeight < Before.BottomHeight - 25.f
			&& Edited.DistanceToBank < Before.DistanceToBank - 10.f && !Edited.Velocity.Equals(Before.Velocity, 1.)))
		{
			return false;
		}

		Describe(TEXT("edit"), Edited);
		if (!Record(TEXT("Stamp test riverbed"), [&]() { River->StampRiverbedLayer(); })
			|| !TestTrue(TEXT("two distinct undo records"), !GUndo && History->GetQueueLength() == 2
				&& Ground->GetEditLayers().Num() == 2 && Ground->GetEditLayer(1))) { return false; }
		const FGuid StampId = Ground->GetEditLayer(1)->GetGuid();
		// NullRHI never runs the asynchronous GPU merge. Read the actual additive height data
		// and verify that the new bed at this vertex differs from the source and matches the query.
		const int32 Vertex = 16 * Side + 16;
		const TArray<uint16> StampHeights = Read(StampId);
		const int32 Delta = int32(StampHeights[Vertex]) - Flat;
		if (!TestTrue(TEXT("edited bed is present on its own layer"), Delta < -1 && Read(Base) == Source
			&& FMath::Abs(float(int32(Source[Vertex]) - Flat + Delta) - Edited.BottomHeight) <= 1.f)) { return false; }

		FString TerrainSlice, DeltaSlice;
		for (int32 Y = 0; Y < Side; ++Y)
		{
			const int32 At = Y * Side + 16;
			TerrainSlice.Appendf(TEXT("%s%d"), Y ? TEXT(",") : TEXT(""), int32(Source[At]) - Flat);
			DeltaSlice.Appendf(TEXT("%s%d"), Y ? TEXT(",") : TEXT(""), int32(StampHeights[At]) - Flat);
		}
		AddInfo(FString::Printf(TEXT("RiverSlice layers=%d samples=%d step=%.1f centre=%d base=%s delta=%s"),
			Ground->GetEditLayers().Num(), Side, Ground->LandscapeActorToWorld().GetScale3D().Y, Vertex / Side, *TerrainSlice, *DeltaSlice));
		if (!TestTrue(TEXT("undo stamp on private history"), History->Undo(false))
			|| !TestTrue(TEXT("old terrain and layer identity restored"), Ground->GetLandscapeInfo() == Info
				&& Ground->GetEditLayers().Num() == 1 && Ground->GetEditLayer(0) == Original && !Ground->GetEditLayer(StampId)
				&& Read(Base) == Source && Read(FGuid()) == Source)
			|| !TestTrue(TEXT("undoing only the stamp preserves the profile"), River->QueryHydro(SampleAt, AfterStampUndo)
				&& SameColumn(Edited, AfterStampUndo))) { return false; }

		Describe(TEXT("unstamp"), AfterStampUndo);
		// Do not refresh manually here. The actor's undo path must restore the live query itself.
		if (!TestTrue(TEXT("undo section on private history"), History->Undo(false))
			|| !TestTrue(TEXT("original query and terrain restored"), River->QueryHydro(SampleAt, Restored)
				&& SameColumn(Before, Restored) && Read(Base) == Source && Read(FGuid()) == Source)
			|| !TestTrue(TEXT("no private transaction left over"), !GUndo && !GIsTransacting && History->GetQueueLength() == 0))
		{
			return false;
		}
		Describe(TEXT("restored"), Restored);
		AddInfo(TEXT("Private editor undo restored the 32 x 32 terrain and the original wet column after two edits."));
	}

	River->StampRiverbedLayer();
	if (!TestEqual(TEXT("a separate layer despite a matching user layer name"), Ground->GetEditLayers().Num(), 2)) { return false; }
	ULandscapeEditLayerBase* Bed = Ground->GetEditLayer(1);
	const FGuid BedId = Bed->GetGuid();
	const TArray<uint16> Cut = Read(BedId);
	const int32 Centre = 16 * Side + 16, Edge = 20 * Side + 16;
	TestTrue(TEXT("centre reaches the interpolated bed at 24 - 144 cm"),
		FMath::Abs(int32(Source[Centre]) + Cut[Centre] - 2 * int32(Flat) + 120) <= 1);
	TestTrue(TEXT("the last wet row blends back to the existing bank"), Cut[Centre] < Cut[Edge] && Cut[Edge] < Flat);
	int32 Outside = 0;
	for (int32 I = 0; I < Cut.Num(); ++I)
	{
		if ((I % Side < 4 || I % Side > 28 || FMath::Abs(I / Side - 16) > 4) && Cut[I] != Flat) { ++Outside; }
	}
	TestEqual(TEXT("no changes beyond either bank or spline end"), Outside, 0);
	Bed->SetName(TEXT("Hand refined"), false);
	River->StampRiverbedLayer();
	TestTrue(TEXT("second click before a merge cannot deepen the bed, even after renaming"),
		Ground->GetEditLayers().Num() == 2 && Read(BedId) == Cut && Read(Base) == Source);
	ADreamWaterRiver* Other = MakeRiver(5);
	if (!TestNotNull(TEXT("second river"), Other)) { return false; }
	Other->StampRiverbedLayer();
	if (!TestEqual(TEXT("another identically labelled river owns a different layer"), Ground->GetEditLayers().Num(), 3)) { return false; }
	const FGuid OtherId = Ground->GetEditLayer(2)->GetGuid();
	const TArray<uint16> OtherCut = Read(OtherId);
	TestTrue(TEXT("distinct cuts"), OtherCut[5 * Side + 16] < Flat && OtherCut[Centre] == Flat && Read(BedId) == Cut);
	// Remove only the temporary test's own layer and exercise an edited re-stamp.
	if (!TestTrue(TEXT("remove test cut"), Ground->DeleteLayer(1))) { return false; }
	River->Sections[1].Depth = 216.f;
	River->RebuildSurface();
	River->StampRiverbedLayer();
	if (!TestEqual(TEXT("new stamp after removal"), Ground->GetEditLayers().Num(), 3)) { return false; }
	const FGuid Revised = Ground->GetEditLayer(2)->GetGuid();
	TestTrue(TEXT("only the edited river changes"), Revised != BedId && Read(Revised)[Centre] < Cut[Centre]
		&& Read(OtherId) == OtherCut && Read(Base) == Source && Ground->GetEditLayer(Base) == Original);

	// A second real landscape begins halfway across the first one. Its flat top
	// exactly matches the probe's bed. A fresh river has no prior layer on either.
	const FTransform FirstFrame = Ground->LandscapeActorToWorld();
	const FVector Start = FirstFrame.TransformPosition(FVector(16., 0., 0.));
	ALandscape* Shelf = World->SpawnActor<ALandscape>(Start, FRotator::ZeroRotator, Spawn);
	if (!TestNotNull(TEXT("overlapping landscape"), Shelf)) { return false; }
	Shelf->SetActorScale3D(Ground->GetActorScale3D());
	TMap<FGuid, TArray<uint16>> ShelfHeights;
	TArray<uint16>& Plane = ShelfHeights.Add(FGuid());
	Plane.Init(Flat, Side * Side);
	Shelf->Import(FGuid::NewGuid(), 0, 0, Side - 1, Side - 1, 1, Side - 1, ShelfHeights, TEXT(""), Paint,
		ELandscapeImportAlphamapType::Additive, TArrayView<const FLandscapeLayer>());
	ULandscapeInfo* ShelfInfo = Shelf->GetLandscapeInfo();
	if (!TestTrue(TEXT("independent flat source"), ShelfInfo && ShelfInfo != Info && Shelf->GetEditLayers().Num() == 1
		&& Shelf->GetEditLayer(0) && Read(FGuid(), ShelfInfo) == Plane)) { return false; }
	const FGuid ShelfBase = Shelf->GetEditLayer(0)->GetGuid();
	const TArray<uint16> PreviousCut = Read(Revised);
	ADreamWaterRiver* Probe = MakeRiver(25);
	if (!TestNotNull(TEXT("unstamped river"), Probe)
		|| !TestTrue(TEXT("both fixtures share the isolated transient map"), Probe->GetPackage() == Package
			&& Shelf->GetPackage() == Package && !GUndo && !GIsTransacting)) { return false; }
	Probe->SetActorScale3D(FVector(.25, 1., 1.)); // three grid intervals on either side of centre
	const FTransform ShelfFrame = Shelf->LandscapeActorToWorld();
	auto Place = [&](int32 X, float Depth)
	{
		const FVector At = ShelfFrame.TransformPosition(FVector(X, 25., 120. / 128.));
		Probe->SetActorLocation(At);
		Probe->Sections[0].Depth = Probe->Sections[1].Depth = Depth;
		Probe->RebuildSurface();
		FDreamWaterHydroSample H;
		return FirstFrame.InverseTransformPosition(At).Equals(FVector(X + 16, 25., 120. / 128.), .001)
			&& Probe->QueryHydro(At, H) && FMath::IsNearlyEqual(H.BottomHeight, 120.f - Depth, .01f);
	};
	auto Unchanged = [&]()
	{
		return Ground->GetEditLayers().Num() == 3 && Shelf->GetEditLayers().Num() == 1
			&& Read(Base) == Source && Read(OtherId) == OtherCut && Read(Revised) == PreviousCut
			&& Read(ShelfBase, ShelfInfo) == Plane && !GUndo && !GIsTransacting;
	};
	if (!TestTrue(TEXT("probe lies on the flat terrain only"), Place(23, 120.f))) { return false; }
	Probe->StampRiverbedLayer();
	if (!TestTrue(TEXT("zero delta alone needs no layer"), Unchanged())) { return false; }
	if (!TestTrue(TEXT("both terrains under the channel, only one would change"), Place(8, 120.f))) { return false; }
	Probe->StampRiverbedLayer();
	if (!TestTrue(TEXT("a matching bed cannot redirect a stamp onto the other terrain"), Unchanged())) { return false; }
	if (!TestTrue(TEXT("both terrains would change"), Place(8, 140.f))) { return false; }
	Probe->StampRiverbedLayer();
	if (!TestTrue(TEXT("ambiguous cuts leave both terrains alone"), Unchanged())) { return false; }
	if (!TestTrue(TEXT("move the same cut clear of the overlap"), Place(23, 140.f))) { return false; }
	Probe->StampRiverbedLayer();
	if (!TestTrue(TEXT("only the unambiguous terrain receives a layer"), Shelf->GetEditLayers().Num() == 2
		&& Shelf->GetEditLayer(1) && Ground->GetEditLayers().Num() == 3)) { return false; }
	const TArray<uint16> ShelfCut = Read(Shelf->GetEditLayer(1)->GetGuid(), ShelfInfo);
	TestTrue(TEXT("the new layer contains the 20 cm cut without changing either source"),
		int32(Flat) - ShelfCut[25 * Side + 23] == 20 && Read(ShelfBase, ShelfInfo) == Plane
		&& Read(Base) == Source && Read(OtherId) == OtherCut && Read(Revised) == PreviousCut && !GUndo && !GIsTransacting);
	return true;
}
#endif
