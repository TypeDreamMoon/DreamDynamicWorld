// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterSurface.h"

#include "DreamWaterBody.h"
#include "DreamWaterMesh.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#if WITH_EDITOR
#include "EngineUtils.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "LandscapeDataAccess.h"
#include "LandscapeEdit.h"
#include "LandscapeEditLayer.h"
#include "LandscapeInfo.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#endif

bool ADreamWaterRiver::BuildShape(DreamWaterMesh::FGeometry& Out) const
{
	if (!Path || !WaterBody) { return false; }
	const FTransform Relative = Path->GetRelativeTransform();
	if (Sections.IsEmpty() && !bSampleBed)
	{
		return DreamWaterMesh::BuildRiver(*Path, Width, GridSpacing, Out, Relative);
	}
	const int32 Count = Path->GetNumberOfSplinePoints();
	if (Count < 2 || Count > 4097) { return false; }
	TArray<FDreamWaterSection> Resolved;
	Resolved.SetNum(Count);
	if (bSampleBed) { BedKeys.SetNum(Count); }
	for (int32 I = 0; I < Count; ++I)
	{
		FDreamWaterSection& Point = Resolved[I];
		if (Sections.IsValidIndex(I)) { Point = Sections[I]; }
		if (Point.Depth > 0.f) { continue; }
		Point.Depth = WaterBody->Depth;
		if (!bSampleBed || !GetWorld() || !FMath::IsFinite(Point.Elevation)) { continue; }
		FVector Local = Relative.TransformPosition(Path->GetLocationAtSplinePoint(I, ESplineCoordinateSpace::Local));
		Local.Z += Point.Elevation;
		const FVector Centre = GetActorTransform().TransformPosition(Local);
		if (Centre.ContainsNaN()) { return false; }
		// The costly operation here is a world trace. Inserting, deleting, or dragging a key need
		// only trace changed positions. Undo and explicit refresh can invalidate the complete set.
		FBedKey& Cached = BedKeys[I];
		// Zero is an unsampled point. A miss (-1) is valid until the key moves or the user
		// requests a refresh, e.g. after loading additional landscape cells.
		if (Cached.Depth == 0.f || !Centre.Equals(Cached.Centre, 0.005))
		{
			Cached.Centre = Centre;
			Cached.Depth = -1.f;
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(DreamRiverbed), true, this);
			const FCollisionObjectQueryParams StaticGround(ECC_WorldStatic);
			if (GetWorld()->LineTraceSingleByObjectType(Hit, Centre + FVector(0., 0., 1.),
				Centre - FVector(0., 0., 50000.), StaticGround, Params))
			{
				Cached.Depth = FMath::Max(.1f, float(Centre.Z - Hit.ImpactPoint.Z));
			}
		}
		if (Cached.Depth > 0.f) { Point.Depth = Cached.Depth; }
	}
	return DreamWaterMesh::BuildRiver(*Path, Width, GridSpacing, Out, Relative, Resolved);
}

void ADreamWaterRiver::RefreshBedSamples()
{
	BedKeys.Reset();
	RebuildSurface();
}

#if WITH_EDITOR
void ADreamWaterRiver::PostEditUndo()
{
	Super::PostEditUndo();
	if (IsValid(this) && !IsTemplate() && !IsActorBeingDestroyed()) { RefreshBedSamples(); }
}

namespace DreamWater::Riverbed
{
	struct FStamp
	{
		FIntRect Vertices;
		TArray<uint16> Deltas;
		bool bChanged = false;
	};

	// Read the merged terrain first. The new additive layer contains *only the difference*
	// to the designed bed. Outside the banks a neutral sample leaves every lower layer intact.
	static bool Prepare(const ADreamWaterRiver& River, ALandscape& Landscape, ULandscapeInfo& Info, FStamp& Stamp)
	{
		const DreamWaterMesh::FGeometry& Geometry = *River.GetRestGeometry();
		const FTransform ToWorld = Landscape.LandscapeActorToWorld();
		const FTransform RiverFrame = River.GetActorTransform();
		if (!ToWorld.GetUnitAxis(EAxis::Z).Equals(FVector::UpVector, .00001)
			|| !RiverFrame.GetUnitAxis(EAxis::Z).Equals(FVector::UpVector, .00001)
			|| ToWorld.GetScale3D().GetMin() <= UE_KINDA_SMALL_NUMBER) { return false; }
		FIntRect Extent;
		if (!Info.GetLandscapeExtent(Extent)) { return false; }
		const FBox Bounds = Geometry.Bounds.TransformBy(RiverFrame).InverseTransformBy(ToWorld);
		const int32 X0 = FMath::Max(Extent.Min.X, FMath::FloorToInt(Bounds.Min.X));
		const int32 Y0 = FMath::Max(Extent.Min.Y, FMath::FloorToInt(Bounds.Min.Y));
		const int32 X1 = FMath::Min(Extent.Max.X, FMath::CeilToInt(Bounds.Max.X));
		const int32 Y1 = FMath::Min(Extent.Max.Y, FMath::CeilToInt(Bounds.Max.Y));
		const int32 Width = X1 - X0 + 1, Height = Y1 - Y0 + 1;
		if (Width < 1 || Height < 1 || int64(Width) * Height > 4194304) { return false; }
		Stamp.Vertices = FIntRect(X0, Y0, X1 + 1, Y1 + 1);
		Stamp.Deltas.Init(LandscapeDataAccess::GetTexHeight(0.f), Width * Height);
		FLandscapeEditDataInterface Existing(&Info, FGuid(), false);
		Existing.GetHeightDataFast(X0, Y0, X1, Y1, Stamp.Deltas.GetData(), Width);
		// The enclosing rectangle may include unloaded tiles or holes. Only count
		// vertices belonging to a loaded landscape component, including shared edges.
		TBitArray<> Present(false, Width * Height);
		for (const auto& Pair : Info.XYtoComponentMap)
		{
			if (!Pair.Value) { continue; }
			const FIntRect Part = Pair.Value->GetComponentExtent();
			const int32 First = FMath::Max(X0, Part.Min.X), Last = FMath::Min(X1, Part.Max.X);
			if (First > Last) { continue; }
			for (int32 Y = FMath::Max(Y0, Part.Min.Y); Y <= FMath::Min(Y1, Part.Max.Y); ++Y)
			{
				Present.SetRange((Y - Y0) * Width + (First - X0), Last - First + 1, true);
			}
		}
		bool bCovered = false;
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const int32 Index = (Y - Y0) * Width + (X - X0);
				uint16& Encoded = Stamp.Deltas[Index];
				const float Original = LandscapeDataAccess::GetLocalHeight(Encoded);
				Encoded = LandscapeDataAccess::GetTexHeight(0.f);
				if (!Present[Index]) { continue; }
				const FVector At = ToWorld.TransformPosition(FVector(X, Y, Original));
				const FVector Local = RiverFrame.InverseTransformPosition(At);
				DreamWaterMesh::FCrossing Cross;
				double Z, Edge;
				FVector2D Direction;
				if (!DreamWaterMesh::Sample(Geometry, FVector2D(Local), Z, Direction, Edge, nullptr, &Cross)) { continue; }
				const double Level = RiverFrame.TransformPosition(FVector(Local.X, Local.Y, Z)).Z
					- (River.WaterBody->bMoveOwner ? River.WaterBody->GetLevelOffset() : 0.f);
				float Depth = DreamWaterMesh::BedDepth(Cross, River.WaterBody->Depth, River.BankShoaling);
				if (!River.BedGrid.Depths.IsEmpty()) { River.BedGrid.Sample(FVector2D(Local), Depth); }
				const double Bed = Level - Depth;
				const double Feather = FMath::SmoothStep(0., FMath::Min(120., 0.22 * Cross.HalfWidth), Edge);
				if (Feather <= 0.) { continue; }
				// A bed that already matches is still a possible target. Choosing
				// another terrain just because it needs a cut would edit the wrong one.
				bCovered = true;
				const double Delta = (Bed - At.Z) * Feather / ToWorld.GetScale3D().Z;
				Encoded = LandscapeDataAccess::GetTexHeight(float(Delta));
				Stamp.bChanged |= Encoded != LandscapeDataAccess::GetTexHeight(0.f);
			}
		}
		return bCovered;
	}
}
#endif

void ADreamWaterRiver::StampRiverbedLayer()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (!World || World->WorldType != EWorldType::Editor || !GetRestGeometry() || !WaterBody || IsTemplate()) { return; }
	// Refuse to guess between stacked or overlapping landscapes. Previewing, loading, playing and
	// rebuilding a river never run this code. The explicit editor button is the only write path.
	ALandscape* Target = nullptr;
	DreamWater::Riverbed::FStamp Stamp;
	for (TActorIterator<ALandscape> It(World); It; ++It)
	{
		ULandscapeInfo* Info = It->GetLandscapeInfo();
		DreamWater::Riverbed::FStamp Candidate;
		if (!Info || !DreamWater::Riverbed::Prepare(*this, **It, *Info, Candidate)) { continue; }
		if (Target)
		{
			UE_LOG(LogTemp, Display, TEXT("DreamWater: overlapping landscapes. No layer created."));
			return;
		}
		Target = *It;
		Stamp = MoveTemp(Candidate);
	}
	if (!Target || !Stamp.bChanged)
	{
		UE_LOG(LogTemp, Display, TEXT("DreamWater: no changed bed in a supported landscape footprint (upright, up to 4194304 vertices)."));
		return;
	}
	// The merged heightmap can lag a frame behind the edit. Even after it has caught up,
	// stamping the feathered banks twice would deepen them. Respect user edits to the old
	// layer, including visibility and renames. Deleting it or undoing the stamp enables a new one.
	const FGuid Terrain = Target->GetLandscapeGuid();
	if (const FGuid* Previous = RiverbedLayers.Find(Terrain); Previous && Target->GetEditLayer(*Previous))
	{
		UE_LOG(LogTemp, Display, TEXT("DreamWater: %s already has a riverbed layer on %s. Undo or remove that layer before stamping again."),
			*GetActorNameOrLabel(), *Target->GetActorNameOrLabel());
		return;
	}
	FScopedTransaction Transaction(NSLOCTEXT("DreamWater", "StampRiverbed", "Create Dream Water riverbed layer"),
		!World->GetPackage()->HasAnyFlags(RF_Transient));
	const int32 Index = Target->CreateLayer(FName(*FString::Printf(TEXT("Riverbed %s"), *GetActorNameOrLabel())));
	if (Index == INDEX_NONE)
	{
		Transaction.Cancel();
		UE_LOG(LogTemp, Display, TEXT("DreamWater: landscape layer limit reached. No height data changed."));
		return;
	}
	const FGuid Guid = Target->GetEditLayer(Index)->GetGuid();
	Modify();
	RiverbedLayers.Add(Terrain, Guid);
	{
		const FIntRect& Rect = Stamp.Vertices;
		FLandscapeEditDataInterface Layer(Target->GetLandscapeInfo(), Guid);
		Layer.SetHeightData(Rect.Min.X, Rect.Min.Y, Rect.Max.X - 1, Rect.Max.Y - 1, Stamp.Deltas.GetData(), Rect.Width(), false);
	}
	Target->RequestLayersContentUpdateForceAll(ELandscapeLayerUpdateMode::Update_All, true);
	UE_LOG(LogTemp, Display, TEXT("DreamWater: independent bed layer %d on %s. Hide, remove or undo this layer to restore terrain."),
		Index, *Target->GetActorNameOrLabel());
#endif
}
