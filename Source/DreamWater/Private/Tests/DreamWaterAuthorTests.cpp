// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterSurface.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DreamWaterBody.h"
#include "DreamWaterMesh.h"
#include "Components/BoxComponent.h"
#include "Engine/CollisionProfile.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterRiverPreviewReuseTest, "DreamWater.River.PreviewReachReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamWaterRiverPreviewReuseTest::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("idle game thread"), IsInGameThread() && !GUndo && !GIsTransacting)) { return false; }
	UPackage* Package = CreatePackage(nullptr);
	Package->SetFlags(RF_Transient);
	UWorld::InitializationValues Init;
	Init.CreateWorldPartition(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, NAME_None, Package, true, ERHIFeatureLevel::Num, &Init);
	if (!TestNotNull(TEXT("isolated preview world"), World)) { return false; }
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		Package->SetDirtyFlag(false);
	};
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags = RF_Transient;
	Spawn.bCreateActorPackage = false;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWaterRiver* River = World->SpawnActor<ADreamWaterRiver>(Spawn);
	if (!TestNotNull(TEXT("river"), River) || !River->WaterBody || !River->Path || !River->SurfaceMesh) { return false; }

	// 480 m, 48 authored intervals in 24 preview meshes. A point on a mesh boundary
	// will lengthen both adjoining intervals and add tessellation rows to each.
	constexpr int32 Intervals = 48, Knot = Intervals / 2;
	constexpr double Step = 1000.;
	River->WaterBody->bHold = true;
	River->bPreviewSections = true;
	River->Width = 360.f;
	River->GridSpacing = 100.f;
	TArray<FVector> Points;
	for (int32 I = 0; I <= Intervals; ++I) { Points.Emplace(I * Step, 0., 0.); }
	River->Path->SetSplinePoints(Points, ESplineCoordinateSpace::Local, false);
	for (int32 I = 0; I <= Intervals; ++I) { River->Path->SetSplinePointType(I, ESplinePointType::Linear, false); }
	River->Path->UpdateSpline();
	River->RebuildSurface();
	if (!TestNotNull(TEXT("straight reach"), River->GetRestGeometry())) { return false; }
	const int32 OldRows = River->GetRestGeometry()->Rows.Num();
	FDreamWaterHydroSample Before, After;
	const FVector At = River->GetActorTransform().TransformPosition(Points[Knot]);
	if (!TestTrue(TEXT("original centreline sample"), River->QueryHydro(At, Before))) { return false; }

	// Capture object identities from the live actor, not hashes or a second copy of the cache.
	auto Collect = [River]()
	{
		TInlineComponentArray<UStaticMeshComponent*> Components;
		River->GetComponents(Components);
		Components.RemoveAll([River](const UStaticMeshComponent* Part)
		{
			return Part != River->SurfaceMesh.Get() && Part->GetAttachParent() != River->SurfaceMesh.Get();
		});
		return Components;
	};
	const auto Parts = Collect();
	if (!TestEqual(TEXT("preview reaches are grouped"), Parts.Num(), 24)) { return false; }
	TArray<TWeakObjectPtr<UStaticMesh>> Meshes;
	for (const UStaticMeshComponent* Part : Parts)
	{
		if (!TestTrue(TEXT("registered preview mesh"), Part->IsRegistered() && IsValid(Part->GetStaticMesh()))) { return false; }
		Meshes.Emplace(Part->GetStaticMesh());
	}

	River->Path->SetLocationAtSplinePoint(Knot, Points[Knot] + FVector(0., 110., 26.), ESplineCoordinateSpace::Local, true);
	River->RebuildSurface();
	if (!TestTrue(TEXT("edit changes row count"), River->GetRestGeometry() && River->GetRestGeometry()->Rows.Num() > OldRows)
		|| !TestTrue(TEXT("same point is higher and nearer the bank"), River->QueryHydro(At, After)
			&& After.RestHeight > Before.RestHeight + 20.f && After.DistanceToBank < Before.DistanceToBank - 80.f)) { return false; }
	const auto Updated = Collect();
	if (!TestEqual(TEXT("no extra components"), Updated.Num(), Parts.Num())) { return false; }
	int32 Upstream = 0, Downstream = 0, Replaced = 0;
	for (int32 I = 0; I < Parts.Num(); ++I)
	{
		const UStaticMeshComponent* Part = Parts[I];
		if (!TestTrue(TEXT("same registered components"), Updated.Contains(Part) && Part->IsRegistered() && IsValid(Part->GetStaticMesh())))
		{
			return false;
		}
		const double Centre = Part->GetStaticMesh()->GetBounds().Origin.X;
		if (FMath::Abs(Centre - Points[Knot].X) < 2. * Step)
		{
			if (!TestTrue(TEXT("mesh touching moved point was rebuilt"), Part->GetStaticMesh() != Meshes[I].Get())) { return false; }
			++Replaced;
		}
		else
		{
			if (!TestTrue(TEXT("unchanged reach retained the actual mesh"), Part->GetStaticMesh() == Meshes[I].Get())) { return false; }
			if (Centre < Points[Knot].X) { ++Upstream; }
			else { ++Downstream; }
		}
	}
	TestEqual(TEXT("only the two adjoining reaches changed"), Replaced, 2);
	TestEqual(TEXT("all upstream reaches reused"), Upstream, 11);
	TestEqual(TEXT("all downstream reaches reused despite row renumbering"), Downstream, 11);
	AddInfo(FString::Printf(TEXT("RiverPreview intervals=%d span=%.1f knot=%d groups=%d upstream=%d rebuilt=%d downstream=%d rows=%d,%d rest=%.2f,%.2f bank=%.2f,%.2f"),
		Intervals, Points.Last().X, Knot, Parts.Num(), Upstream, Replaced, Downstream, OldRows, River->GetRestGeometry()->Rows.Num(),
		Before.RestHeight, After.RestHeight, Before.DistanceToBank, After.DistanceToBank));
	River->bPreviewSections = false;
	River->RebuildSurface();
	TestTrue(TEXT("exiting preview returns to one full mesh"), Collect().Num() == 1 && IsValid(River->SurfaceMesh->GetStaticMesh())
		&& River->SurfaceMesh->GetStaticMesh()->GetBounds().BoxExtent.X >= Intervals * Step * .5 - 1.);

	// Sample the same static collision from two keys. An explicit depth wins at one
	// of them, while a third key outside the footprint inherits the body default.
	AActor* GroundActor = World->SpawnActor<AActor>(Spawn);
	if (!TestNotNull(TEXT("sampling target"), GroundActor)) { return false; }
	UBoxComponent* Ground = NewObject<UBoxComponent>(GroundActor);
	Ground->SetBoxExtent(FVector(400., 300., 10.), false);
	Ground->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	GroundActor->SetRootComponent(Ground);
	Ground->RegisterComponent();
	Ground->SetWorldLocation(FVector(-300., 0., -145.));
	River->WaterBody->Depth = 211.f;
	River->bSampleBed = true;
	River->Sections.SetNum(5);
	River->Sections[2].Depth = 76.f;
	River->Path->ClearSplinePoints(false);
	for (int32 I = 0; I < 5; ++I)
	{
		River->Path->AddSplinePoint(FVector((I - 2) * 600., 0., 0.), ESplineCoordinateSpace::Local, false);
		River->Path->SetSplinePointType(I, ESplinePointType::Linear, false);
	}
	River->Path->UpdateSpline();
	River->RebuildSurface();
	auto ReadBed = [River](double X, float Depth, FDreamWaterHydroSample& H)
	{
		return River->QueryHydro(FVector(X, 0., 0.), H) && FMath::IsNearlyEqual(H.BottomHeight, -Depth, .1f);
	};
	FDreamWaterHydroSample Hit, Manual, Miss, Cached, Moved, Fresh;
	if (!TestTrue(TEXT("read the collision surface"), ReadBed(-600., 135.f, Hit))
		|| !TestTrue(TEXT("hand-authored depth has priority"), ReadBed(0., 76.f, Manual))
		|| !TestTrue(TEXT("empty ground uses body depth"), ReadBed(600., 211.f, Miss))) { return false; }
	Ground->SetWorldLocation(FVector(-300., 0., -190.));
	River->Path->SetLocationAtSplinePoint(3, FVector(50., 0., 0.), ESplineCoordinateSpace::Local, true);
	River->RebuildSurface();
	if (!TestTrue(TEXT("unchanged key retained its hit"), ReadBed(-600., 135.f, Cached))
		|| !TestTrue(TEXT("moved key no longer uses its cached miss"), ReadBed(50., 180.f, Moved))) { return false; }
	River->RefreshBedSamples();
	if (!TestTrue(TEXT("refresh picks up the changed collision"), ReadBed(-600., 180.f, Fresh))
		|| !TestTrue(TEXT("refresh preserves the manual key"), ReadBed(0., 76.f, Manual))) { return false; }
	AddInfo(FString::Printf(TEXT("RiverProbe hit=%.1f manual=%.1f fallback=%.1f cached=%.1f moved=%.1f refreshed=%.1f"),
		-Hit.BottomHeight, -Manual.BottomHeight, -Miss.BottomHeight, -Cached.BottomHeight, -Moved.BottomHeight, -Fresh.BottomHeight));
	return true;
}
#endif
