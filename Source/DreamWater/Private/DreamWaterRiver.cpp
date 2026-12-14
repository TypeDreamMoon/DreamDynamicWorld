// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterSurface.h"

#include "DreamWaterBody.h"
#include "DreamWaterMesh.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"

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
#endif
