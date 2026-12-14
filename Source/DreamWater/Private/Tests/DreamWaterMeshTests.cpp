// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterMesh.h"

#include "Components/SplineComponent.h"
#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"
#include "StaticMeshResources.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWaterMesh::Tests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	static USplineComponent* Line(const TArray<FVector>& Points)
	{
		auto* Spline = NewObject<USplineComponent>();
		Spline->SetSplinePoints(Points, ESplineCoordinateSpace::Local, false);
		for (int32 I = 0; I < Points.Num(); ++I)
		{
			Spline->SetSplinePointType(I, ESplinePointType::Linear, false);
		}
		Spline->UpdateSpline();
		return Spline;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterSheetMeshTest, "DreamWater.Mesh.Sheet", DreamWaterMesh::Tests::Flags)
bool FDreamWaterSheetMeshTest::RunTest(const FString& Parameters)
{
	using namespace DreamWaterMesh;
	DreamWaterMesh::FGeometry G;
	if (!TestTrue(TEXT("a small sheet retains its centre"), BuildSheet(FVector2D(500, 250), 2000.0f, G)
		&& G.Rows.Num() == 3 && G.Across == 2))
	{
		return false;
	}
	double Z, Edge;
	FVector2D Flow;
	TestTrue(TEXT("flat, positive X, distance to a side"), Sample(G, FVector2D::ZeroVector, Z, Flow, Edge)
		&& Z == 0.0 && Flow.Equals(FVector2D(1, 0)) && Edge == 250.0);
	TestTrue(TEXT("the short ends are shore too"), Sample(G, FVector2D(-480, 0), Z, Flow, Edge) && Edge == 20.0);
	TestTrue(TEXT("boundary belongs to the sheet"), Sample(G, FVector2D(500, 250), Z, Flow, Edge) && Edge == 0.0);
	TestFalse(TEXT("outside its box"), Sample(G, FVector2D(500.1, 0), Z, Flow, Edge));

	UStaticMesh* Mesh = MakeMesh(nullptr, G);
	if (!TestTrue(TEXT("transient, shared vertices, one LOD"), Mesh && Mesh->HasAnyFlags(RF_Transient)
		&& Mesh->GetRenderData() && Mesh->GetRenderData()->LODResources.Num() == 1))
	{
		return false;
	}
	const FStaticMeshLODResources& LOD = Mesh->GetRenderData()->LODResources[0];
	// The fast-build vertex view in 5.8 can pad out to MAX_STATIC_TEXCOORDS. Check the four authored channels.
	if (!TestTrue(TEXT("one water section with the four full precision UVs"), LOD.Sections.Num() == 1
		&& LOD.Sections[0].MaterialIndex == 0 && LOD.Sections[0].NumTriangles == 8 && LOD.GetNumVertices() == 9
		&& LOD.GetNumTexCoords() >= 4 && LOD.VertexBuffers.StaticMeshVertexBuffer.GetUseFullPrecisionUVs()))
	{
		return false;
	}
	const FStaticMeshVertexBuffer& V = LOD.VertexBuffers.StaticMeshVertexBuffer;
	TestTrue(TEXT("metres, signed side, shore distance and local flow"), V.GetVertexUV(0, 0).Equals(FVector2f(0, -2.5f))
		&& V.GetVertexUV(0, 1).Equals(FVector2f(0, -1)) && V.GetVertexUV(4, 0).Equals(FVector2f(5, 0))
		&& V.GetVertexUV(4, 1).Equals(FVector2f(2.5f, 0)) && V.GetVertexUV(4, 2).Equals(FVector2f(1, 0))
		&& V.GetVertexUV(8, 0).Equals(FVector2f(10, 2.5f)) && V.GetVertexUV(8, 1).Equals(FVector2f(0, 1)));
	TestTrue(TEXT("obstacle coordinates use local XY metres, independent of the flow origin"),
		V.GetVertexUV(0, 3).Equals(FVector2f(-5, -2.5f)) && V.GetVertexUV(4, 3).IsNearlyZero()
		&& V.GetVertexUV(8, 3).Equals(FVector2f(5, 2.5f)));
	TestTrue(TEXT("up-facing with a downstream tangent"), V.VertexTangentZ(4).Z > 0.99f && V.VertexTangentX(4).X > 0.99f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterRiverMeshTest, "DreamWater.Mesh.River", DreamWaterMesh::Tests::Flags)
bool FDreamWaterRiverMeshTest::RunTest(const FString& Parameters)
{
	using namespace DreamWaterMesh;
	DreamWaterMesh::FGeometry G;
	USplineComponent* Spline = DreamWaterMesh::Tests::Line({ FVector(0, 0, 300), FVector(400, 0, 0) });
	Spline->SetRelativeScale3D(FVector(3.0, 0.5, 2.0));
	Spline->SetScaleAtSplinePoint(1, FVector(1, 2, 1));
	if (!TestTrue(TEXT("build a widening downhill reach"), BuildRiver(*Spline, 200.0f, 60.0f, G)))
	{
		return false;
	}
	TestTrue(TEXT("local 3D distance and spline Y scale"), FMath::IsNearlyEqual(G.Rows.Last().Distance, 500.0, 0.001)
		&& G.Rows[0].HalfWidth == 100.0 && G.Rows.Last().HalfWidth == 200.0);
	double Z, Edge;
	FVector2D Flow;
	TestTrue(TEXT("inlet is not a bank"), Sample(G, FVector2D(0, 0), Z, Flow, Edge)
		&& FMath::IsNearlyEqual(Edge, 100.0, 0.001) && Flow.Equals(FVector2D(1, 0)));
	TestTrue(TEXT("the wider outlet includes the new width"), Sample(G, FVector2D(400, 190), Z, Flow, Edge)
		&& FMath::Abs(Z) < 0.001 && Edge > 0.0 && Edge <= 10.001);
	TestFalse(TEXT("no imaginary water after the last section"), Sample(G, FVector2D(401, 0), Z, Flow, Edge));
	TestFalse(TEXT("inside the box but outside the tapered reach"), Sample(G, FVector2D(0, 125), Z, Flow, Edge));

	Spline = DreamWaterMesh::Tests::Line({ FVector(0, 0, 110), FVector(500, 0, 70), FVector(500, 470, 10) });
	if (!TestTrue(TEXT("a descending right angle"), BuildRiver(*Spline, 260.0f, 82.0f, G) && G.Across >= 4))
	{
		return false;
	}
	// Test the actual diagonal on both sides of the centre. A projection on the nearest centre segment
	// instead of barycentric interpolation misses these heights on a sloping bend.
	bool bTriangles = true;
	auto CheckFace = [&](FVector A, FVector B, FVector C)
	{
		const FVector P = (A + B + C) / 3.0;
		bTriangles &= FVector::CrossProduct(C - A, B - A).Z > 0.0 && Sample(G, FVector2D(P), Z, Flow, Edge)
			&& FMath::IsNearlyEqual(Z, P.Z, 0.001) && FMath::IsNearlyEqual(Flow.Size(), 1.0, 0.001) && Edge > 0.0;
	};
	for (int32 I = 0; I + 1 < G.Rows.Num(); ++I)
	{
		const FRow& R = G.Rows[I];
		const FRow& S = G.Rows[I + 1];
		for (int32 J = 0; J < G.Across; ++J)
		{
			const double Lo = 2.0 * J / G.Across - 1.0, Hi = 2.0 * (J + 1) / G.Across - 1.0;
			CheckFace(R.Point(Lo), S.Point(Hi), S.Point(Lo));
			CheckFace(R.Point(Lo), R.Point(Hi), S.Point(Hi));
		}
	}
	TestTrue(TEXT("all cells face up and their samples match both triangles"), bTriangles);
	TestTrue(TEXT("turn carried by the flow"), G.Rows.Last().Flow().Equals(FVector2D(0, 1), 0.001));

	Spline->SetSplinePoints({ FVector(0, 0, 0), FVector(350, 100, 10), FVector(650, -100, 20), FVector(1000, 0, 10) },
		ESplineCoordinateSpace::Local);
	TestTrue(TEXT("a curved reach keeps its bends even with a coarse spacing"), BuildRiver(*Spline, 80.0f, 500.0f, G)
		&& G.Rows.Num() > 4 && Sample(G, FVector2D(350, 100), Z, Flow, Edge) && FMath::Abs(Z - 10.0) < 0.001);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterPathTransformTest, "DreamWater.Mesh.PathTransform", DreamWaterMesh::Tests::Flags)
bool FDreamWaterPathTransformTest::RunTest(const FString& Parameters)
{
	using namespace DreamWaterMesh;
	DreamWaterMesh::FGeometry G;
	USplineComponent* Path = DreamWaterMesh::Tests::Line({ FVector(0, 0, 100), FVector(400, 0, -100) });
	Path->SetRelativeTransform(FTransform(FRotator(0, 90, 0), FVector(1200, -950, 75), FVector(2, 0.5, 1.5)));
	TestTrue(TEXT("an omitted transform still builds in spline space"), BuildRiver(*Path, 200.f, 70.f, G)
		&& G.Rows[0].Center.Equals(FVector(0, 0, 100)) && G.Rows[0].HalfWidth == 100.0);
	if (!TestTrue(TEXT("build in the actor frame"), BuildRiver(*Path, 200.f, 70.f, G, Path->GetRelativeTransform())))
	{
		return false;
	}
	TestTrue(TEXT("transformed endpoints and 3D length"), G.Rows[0].Center.Equals(FVector(1200, -950, 225), 0.001)
		&& G.Rows.Last().Center.Equals(FVector(1200, -150, -75), 0.001)
		&& FMath::IsNearlyEqual(G.Rows.Last().Distance, FMath::Sqrt(730000.0), 0.001));
	const FVector2D P(1220, -550);
	FVector2D Flow;
	double Z, Edge;
	TestTrue(TEXT("rotated flow, elevation and scaled bank"), Sample(G, P, Z, Flow, Edge)
		&& Flow.Equals(FVector2D(0, 1), 0.001) && FMath::IsNearlyEqual(Z, 75.0, 0.001)
		&& FMath::IsNearlyEqual(Edge, 30.0, 0.001));
	TestFalse(TEXT("old footprint is dry"), Sample(G, FVector2D(200, 0), Z, Flow, Edge));
	TestFalse(TEXT("just outside the moved bank"), Sample(G, FVector2D(1251, -550), Z, Flow, Edge));
	FTriangle Face;
	if (TestTrue(TEXT("waterline triangle in the same frame"), TriangleAt(G, P, Face)))
	{
		const FVector Hit = Face.Corners[0] * Face.Barycentric.X + Face.Corners[1] * Face.Barycentric.Y
			+ Face.Corners[2] * Face.Barycentric.Z;
		TestTrue(TEXT("rendered triangle agrees with the query"), Hit.Equals(FVector(P, 75.0), 0.001));
	}
	Path->SetScaleAtSplinePoint(1, FVector(1, 2, 1));
	TestTrue(TEXT("point and component width scales compose"), BuildRiver(*Path, 200.f, 70.f, G, Path->GetRelativeTransform())
		&& G.Rows[0].HalfWidth == 50.0 && G.Rows.Last().HalfWidth == 100.0);

	// A curved section whose midpoint is well away from the chord exercises recursive samples as well as keys.
	Path->SetSplinePoints({ FVector(0, 0, 0), FVector(800, 0, 0) }, ESplineCoordinateSpace::Local, false);
	Path->SetTangentAtSplinePoint(0, FVector(800, 400, 0), ESplineCoordinateSpace::Local, false);
	Path->SetTangentAtSplinePoint(1, FVector(800, -400, 0), ESplineCoordinateSpace::Local, true);
	const FTransform Tilted(FRotator(-15, 35, 0), FVector(-270, 1300, 40), FVector(-1, -0.75, 1));
	const FVector Mid = Tilted.TransformPosition(FVector(400, 100, 0));
	TestTrue(TEXT("a tilted, mirrored bend retains its transformed midspan"), BuildRiver(*Path, 80.f, 500.f, G, Tilted)
		&& G.Rows.Num() > 2 && Sample(G, FVector2D(Mid), Z, Flow, Edge)
		&& FMath::IsNearlyEqual(Z, Mid.Z, 0.001) && Edge > 0.0 && G.Rows[0].HalfWidth == 30.0);
	// Keep a sub-metre obstacle address even many kilometres from the actor origin.
	const FTransform FarPath(FRotator(0, 90, 0), FVector(-1234567., 765432., 75.));
	if (!TestTrue(TEXT("distant reach"), BuildRiver(*Path, 80.f, 500.f, G, FarPath))) { return false; }
	UStaticMesh* Mesh = MakeMesh(nullptr, G);
	if (!TestTrue(TEXT("distant river mesh"), Mesh && Mesh->GetRenderData() && Mesh->GetRenderData()->LODResources.Num() == 1))
	{
		return false;
	}
	const FStaticMeshVertexBuffer& V = Mesh->GetRenderData()->LODResources[0].VertexBuffers.StaticMeshVertexBuffer;
	TestTrue(TEXT("UV3 retains the actor-local position after the spline transform"),
		V.GetNumTexCoords() >= 4 && V.GetVertexUV(G.Across / 2, 3).Equals(FVector2f(-12345.67f, 7654.32f), .002f));

	const FTransform Flat(FQuat::Identity, FVector::ZeroVector, FVector(1, 0, 1));
	TestFalse(TEXT("a collapsed path has no width"), BuildRiver(*Path, 80.f, 50.f, G, Flat));
	TestFalse(TEXT("no stale bounds after a bad transform"), G.IsValid() || !G.Rows.IsEmpty() || !G.Blocks.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterMeshLimitsTest, "DreamWater.Mesh.Limits", DreamWaterMesh::Tests::Flags)
bool FDreamWaterMeshLimitsTest::RunTest(const FString& Parameters)
{
	using namespace DreamWaterMesh;
	DreamWaterMesh::FGeometry G;
	TestTrue(TEXT("a large sheet coarsens before allocating a mesh"), BuildSheet(FVector2D(1000000, 750000), 0.1f, G)
		&& G.Rows.Num() * (G.Across + 1) <= 65536 && G.IsValid());
	TestFalse(TEXT("no zero step"), BuildSheet(FVector2D(100, 100), 0.0f, G));
	TestFalse(TEXT("failed builds clear the old geometry"), G.IsValid() || !G.Rows.IsEmpty());
	TestFalse(TEXT("no inverted sheet"), BuildSheet(FVector2D(-1, 100), 80.0f, G));
	const FVector A(0, 0, 0), B(500, 0, 0), C(500, 500, 0), D(0, 500, 0);
	TestTrue(TEXT("overlapping banks on the return leg pull apart"), BuildRiver(*DreamWaterMesh::Tests::Line({ A, B, C, D }), 600.0f, 100.0f, G)
		&& G.Rows[0].HalfWidth + G.Rows.Last().HalfWidth < 500.0);
	TestTrue(TEXT("a repeated knot is harmless"), BuildRiver(*DreamWaterMesh::Tests::Line({ A, A, B }), 100.0f, 50.0f, G));
	TestFalse(TEXT("a vertical drop is not a height field"), BuildRiver(*DreamWaterMesh::Tests::Line({ A, FVector(0, 0, 100) }), 100.0f, 50.0f, G));
	TestFalse(TEXT("reject exact reversal"), BuildRiver(*DreamWaterMesh::Tests::Line({ A, B, A }), 100.0f, 50.0f, G));
	TestFalse(TEXT("reject a crossing"), BuildRiver(*DreamWaterMesh::Tests::Line({ A, C, D, B }), 100.0f, 50.0f, G));
	TestTrue(TEXT("reversing a complete river reverses flow"), BuildRiver(*DreamWaterMesh::Tests::Line({ B, A }), 100.0f, 50.0f, G)
		&& G.Rows[0].Flow().Equals(FVector2D(-1, 0)) && G.Rows[0].Right.Equals(FVector(0, -1, 0)));
	USplineComponent* Spline = DreamWaterMesh::Tests::Line({ A, B, C });
	Spline->SetScaleAtSplinePoint(1, FVector(1, 0, 1));
	TestFalse(TEXT("reject a collapsed width"), BuildRiver(*Spline, 100.0f, 50.0f, G));
	Spline->SetScaleAtSplinePoint(1, FVector::OneVector);
	Spline->SetClosedLoop(true);
	TestFalse(TEXT("river mouths require an open spline"), BuildRiver(*Spline, 100.0f, 50.0f, G));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
