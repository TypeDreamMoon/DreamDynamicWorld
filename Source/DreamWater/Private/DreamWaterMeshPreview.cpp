// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterMesh.h"

#if WITH_EDITOR

#include "DreamWaterSurface.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace DreamWaterMesh
{
	void FPreviewCache::Reset(int32 Keep)
	{
		while (Parts.Num() > Keep)
		{
			const int32 Index = Parts.Num() - 1;
			// The primary Surface subobject belongs to the actor even after a failed rebuild.
			if (Index > 0)
			{
				if (UStaticMeshComponent* Mesh = Parts[Index].Mesh.Get()) { Mesh->DestroyComponent(); }
			}
			Parts.Pop(EAllowShrinking::No);
		}
		if (Keep == 0) { DistanceKeys.Reset(); }
	}

	UStaticMesh* FPreviewCache::Update(ADreamWaterSurface& Owner, const FGeometry& G, UMaterialInstanceDynamic* Material)
	{
		const ADreamWaterRiver* River = Cast<ADreamWaterRiver>(&Owner);
		if (!River || !River->bPreviewSections || !Owner.GetWorld() || Owner.GetWorld()->WorldType != EWorldType::Editor)
		{
			Reset();
			return MakeMesh(&Owner, G);
		}

		// Group by authored spline key, never by an arbitrary row index. Moving a knot can change
		// the number of tessellation rows locally without renumbering all downstream sections.
		TArray<int32> Keys;
		Keys.Add(0);
		for (int32 I = 1; I < G.Rows.Num(); ++I)
		{
			if (G.Rows[I].Key != G.Rows[I - 1].Key) { Keys.Add(I); }
		}
		if (Keys.Last() != G.Rows.Num() - 1) { Keys.Add(G.Rows.Num() - 1); }
		if (DistanceKeys.Num() != Keys.Num())
		{
			DistanceKeys.Reset();
			for (int32 Key : Keys) { DistanceKeys.Add(G.Rows[Key].Distance); }
		}
		// Keep the texture phase at the two ends of an edited reach fixed during preview. On
		// leaving preview the one runtime mesh uses true arc length along the whole river again.
		TArray<double> Preview;
		Preview.SetNumUninitialized(G.Rows.Num());
		for (int32 K = 1; K < Keys.Num(); ++K)
		{
			const int32 A = Keys[K - 1], B = Keys[K];
			const double Length = FMath::Max(.001, G.Rows[B].Distance - G.Rows[A].Distance);
			for (int32 I = A; I <= B; ++I)
			{
				Preview[I] = FMath::Lerp(DistanceKeys[K - 1], DistanceKeys[K], (G.Rows[I].Distance - G.Rows[A].Distance) / Length);
			}
		}

		const int32 Stride = FMath::DivideAndRoundUp(Keys.Num() - 1, 24);
		const int32 Count = FMath::DivideAndRoundUp(Keys.Num() - 1, Stride);
		Reset(Count);
		Parts.SetNum(Count);
		UStaticMesh* Primary = nullptr;
		for (int32 PartIndex = 0; PartIndex < Count; ++PartIndex)
		{
			const int32 First = Keys[PartIndex * Stride];
			const int32 Last = Keys[FMath::Min(Keys.Num() - 1, (PartIndex + 1) * Stride)];
			uint32 Signature = GetTypeHash(G.Across);
			for (int32 I = FMath::Max(0, First - 1); I <= FMath::Min(G.Rows.Num() - 1, Last + 1); ++I)
			{
				const FRow& Row = G.Rows[I];
				Signature = HashCombineFast(Signature, GetTypeHash(FVector3f(Row.Center)));
				Signature = HashCombineFast(Signature, GetTypeHash(FVector3f(Row.Right)));
				Signature = HashCombineFast(Signature, GetTypeHash(float(Row.HalfWidth)));
				Signature = HashCombineFast(Signature, GetTypeHash(float(Preview[I])));
			}
			FPart& Part = Parts[PartIndex];
			UStaticMeshComponent* Component = PartIndex == 0 ? Owner.SurfaceMesh.Get() : Part.Mesh.Get();
			if (!Component)
			{
				Component = NewObject<UStaticMeshComponent>(&Owner, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
				Component->SetupAttachment(Owner.SurfaceMesh);
				Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Component->SetGenerateOverlapEvents(false);
				Component->SetCanEverAffectNavigation(false);
				Component->SetCastShadow(false);
				Component->SetReceivesDecals(false);
				Component->SetTranslucentSortPriority(-2);
				Component->SetMobility(EComponentMobility::Movable);
			}
			UStaticMesh* Mesh = Component->GetStaticMesh();
			if (!Mesh || Part.Shape != Signature || Part.Mesh.Get() != Component)
			{
				Mesh = MakeMesh(&Owner, G, First, Last, Preview);
				Part.Shape = Signature;
				Part.Mesh = Component;
			}
			if (PartIndex == 0) { Primary = Mesh; }
			else
			{
				Component->SetStaticMesh(Mesh);
				Component->SetMaterial(0, Material);
				Component->SetVisibility(Mesh && Material);
				if (!Component->IsRegistered()) { Component->RegisterComponent(); }
			}
		}
		return Primary;
	}
}

#endif
