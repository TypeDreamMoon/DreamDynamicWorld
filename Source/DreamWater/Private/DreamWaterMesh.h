// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class USplineComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class ADreamWaterSurface;
struct FDreamWaterSection;

/** Shared by the water surface and its queries. All distances are local centimetres unless encoded in UVs. */
namespace DreamWaterMesh
{
	struct FRow
	{
		FVector Center = FVector::ZeroVector;
		FVector Right = FVector::RightVector;
		double HalfWidth = 0.0;
		double Distance = 0.0;
		float Depth = 0.f;
		float SpeedScale = 1.f;
		float Reflection = .32f;
		float GradeOffset = 0.f;
		float WidthOverride = 0.f;
		int32 Key = 0;

		FVector Point(double Side) const { return Center + Right * (Side * HalfWidth); }
		FVector2D Flow() const { return FVector2D(Right.Y, -Right.X); }
	};

	struct FGeometry
	{
		TArray<FRow> Rows;
		// Optional non-uniform local Y coordinates, inclusive of both shores, for large sheets.
		TArray<double> ColumnPositions;
		float MaxDepth = 0.f;
		int32 Across = 0; // number of cells, always even so the centre line has its own vertices
		bool bRiver = false;
		FBox Bounds = FBox(ForceInit);

		// Coarse rejection for height queries and exact distances to the two bank polylines.
		struct FBlock
		{
			FBox2D Area = FBox2D(ForceInit);
			FBox2D Left = FBox2D(ForceInit);
			FBox2D Right = FBox2D(ForceInit);
		};
		TArray<FBlock> Blocks;

		bool IsValid() const;
	};

	/** Centred on the origin, half extents in X and Y, flows along X. Spacing is a target subject to the mesh budget. */
	bool BuildSheet(FVector2D Extent, float Spacing, FGeometry& Out);

	/** Map spline keys into the surface frame. Point and component Y scales multiply the full width.
	 *  Sections remain horizontal across the banks. A failed build clears Out. */
	bool BuildRiver(const USplineComponent& Spline, float Width, float Spacing, FGeometry& Out,
		const FTransform& PathToSurface = FTransform::Identity, TConstArrayView<FDreamWaterSection> Sections = {});

	/** Transient render mesh, material slot Water. UV0: along/across (m), UV1: bank distance (m)/side, UV2: flow XY, UV3: local XY (m). */
	UStaticMesh* MakeMesh(UObject* Outer, const FGeometry& Geometry, int32 First = 0, int32 Last = INDEX_NONE,
		TConstArrayView<double> PreviewDistance = {});

#if WITH_EDITOR
	/** Render only changed reaches while editing. A game or cooked level always uses one section. */
	struct FPreviewCache
	{
		UStaticMesh* Update(ADreamWaterSurface& Owner, const FGeometry& Geometry, UMaterialInstanceDynamic* Material);
		void Reset(int32 Keep = 0);

		struct FPart
		{
			TWeakObjectPtr<UStaticMeshComponent> Mesh;
			uint32 Shape = 0;
		};
		TArray<FPart> Parts;
		TArray<double> DistanceKeys;
	};
#endif

	struct FCrossing
	{
		float Depth = 0.f;
		float SpeedScale = 1.f;
		float Reflection = .32f;
		float HalfWidth = 0.f;
		float Side = 0.f;
		float Along = 0.f;
		float Grade = 0.f;
		float Narrowing = 0.f;
	};

	inline float BedDepth(const FCrossing& Cross, float DefaultDepth, float Shoaling)
	{
		const float Depth = Cross.Depth > 0.f ? Cross.Depth : DefaultDepth;
		return Depth * (1.f - FMath::Clamp(Shoaling, 0.f, 1.f) * FMath::Square(Cross.Side));
	}

	/** Undisplaced triangle height, unit flow and horizontal distance to the shore. The two mouths of a river are open. */
	bool Sample(const FGeometry& Geometry, const FVector2D& LocalXY, double& OutHeight, FVector2D& OutDirection, double& OutEdge,
		FIntPoint* Cell = nullptr, FCrossing* Crossing = nullptr);

	/** Vertices and barycentric weights of the drawn triangle. Used at the lens where even a millimetre
	 * of error between the continuous field and the rendered tessellation moves the visible waterline. */
	struct FTriangle
	{
		FVector Corners[3];
		FVector Barycentric;
	};
	bool TriangleAt(const FGeometry& Geometry, const FVector2D& LocalXY, FTriangle& Out);
}
