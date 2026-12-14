// Copyright DreamMoon. All Rights Reserved.

#include "DreamSurfaceSetup.h"

#include "DreamDynamicWorldModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MeshDescription.h"
#include "UObject/Package.h"
#include "StaticMeshAttributes.h"

namespace DreamWorld::PlantSetup
{
	static FVector Direction(double A)
	{
		return FVector(FMath::Cos(A), FMath::Sin(A), 0.);
	}

	static FLinearColor Colour(uint8 R, uint8 G, uint8 B)
	{
		return FLinearColor::FromSRGBColor(FColor(R, G, B));
	}

	/** One opaque mesh per species. UV0 follows each strip. UV1 is the local root of its blade,
	 * even when the one draw contains a whole tuft. No card textures or outside assets. */
	struct FPlantMesh
	{
		FMeshDescription Mesh;
		FStaticMeshAttributes Attributes;
		FPolygonGroupID Group;
		FVector Root = FVector::ZeroVector;
		const FVector Up = FVector::UpVector;

		FPlantMesh() : Attributes(Mesh)
		{
			Attributes.Register();
			Attributes.GetVertexInstanceUVs().SetNumChannels(2);
			Group = Mesh.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Plant");
		}

		FVertexInstanceID Point(FVector P, FVector Normal, FLinearColor C, float X, float Y)
		{
			const FVertexID Vertex = Mesh.CreateVertex();
			Attributes.GetVertexPositions()[Vertex] = FVector3f(P);
			const FVertexInstanceID I = Mesh.CreateVertexInstance(Vertex);
			Attributes.GetVertexInstanceNormals()[I] = FVector3f(Normal.GetSafeNormal());
			// The static mesh builder packs with ToFColor(true). A vertex colour shader
			// sees the bytes directly, so preconvert to keep the authored linear palette.
			const FLinearColor Packed = FLinearColor::FromSRGBColor(C.ToFColor(false));
			Attributes.GetVertexInstanceColors()[I] = FVector4f(Packed.R, Packed.G, Packed.B, 1.0f);
			Attributes.GetVertexInstanceUVs().Set(I, 0, FVector2f(X, Y));
			Attributes.GetVertexInstanceUVs().Set(I, 1, FVector2f(float(Root.X), float(Root.Y)));
			return I;
		}

		void Quad(FVertexInstanceID A, FVertexInstanceID B, FVertexInstanceID C, FVertexInstanceID D)
		{
			Mesh.CreateTriangle(Group, { A, C, B });
			Mesh.CreateTriangle(Group, { A, D, C });
		}

		void Leaf(FVector From, FVector To, FVector Span, double Arch, FLinearColor C)
		{
			const FVector Middle = (From + To) * 0.5 + Up * Arch;
			FVector N = (Span ^ (To - From)).GetSafeNormal();
			if (N.Z < 0.)
			{
				Span = -Span;
				N = -N;
			}
			const FVector Fold = Span.GetSafeNormal() * 0.32;
			const FVertexInstanceID A = Point(From, N, C * 0.62f, 0.5f, 0.0f);
			const FVertexInstanceID B = Point(Middle + Span, N + Fold, C, 1.0f, 0.5f);
			const FVertexInstanceID D = Point(Middle - Span, N - Fold, C * 0.82f, 0.0f, 0.5f);
			const FVertexInstanceID E = Point(To, N, C * 1.18f, 0.5f, 1.0f);
			const FVertexInstanceID M = Point(Middle + Up * (0.14 * Span.Size()), N, C * 1.14f, 0.5f, 0.5f);
			Mesh.CreateTriangle(Group, { A, M, B });
			Mesh.CreateTriangle(Group, { A, D, M });
			Mesh.CreateTriangle(Group, { M, E, B });
			Mesh.CreateTriangle(Group, { M, D, E });
		}

		void Stem(const FVector& A, const FVector& B, double Radius, FLinearColor C)
		{
			FVector Right, Side;
			(B - A).GetSafeNormal().FindBestAxisVectors(Right, Side);
			for (int32 K = 0; K < 4; ++K)
			{
				const FVector N = (Right + Side).GetSafeNormal();
				Quad(Point(A + Right * Radius, N, C, 0, 0), Point(A + Side * Radius, N, C, 1, 0),
					Point(B + Side * Radius * 0.90, N, C, 1, 1), Point(B + Right * Radius * 0.90, N, C, 0, 1));
				const FVector Old = Right;
				Right = Side;
				Side = -Old;
			}
		}

		// Two rings around the stem. Short and rounded for fruit, long for a rush seed head.
		void Bud(FVector Base, FVector Axis, double Radius, FLinearColor Colour)
		{
			const FVector Along = Axis.GetSafeNormal();
			const double Taper = FMath::Min(Axis.Size() * 0.33, Radius * 0.7);
			const FVertexInstanceID Foot = Point(Base, -Along, Colour * 0.44f, 0.5f, 0.f);
			const FVertexInstanceID Tip = Point(Base + Axis, Along, Colour * 1.12f, 0.5f, 1.f);
			FVertexInstanceID Lower, Upper;
			for (int32 I = 0; I <= 7; ++I)
			{
				const FVector Out = Direction(I * UE_TWO_PI / 7.);
				const FVector R = (Out - Along * (Out | Along)).GetSafeNormal();
				const FVertexInstanceID A = Point(Base + R * Radius + Along * Taper, R - Along * 0.32, Colour * 0.76f, I / 7.f, 0.24f);
				const FVertexInstanceID B = Point(Base + R * Radius + Axis - Along * Taper, R + Along * 0.32, Colour, I / 7.f, 0.76f);
				if (I)
				{
					Mesh.CreateTriangle(Group, { Foot, Lower, A });
					Quad(Lower, A, B, Upper);
					Mesh.CreateTriangle(Group, { Tip, B, Upper });
				}
				Lower = A;
				Upper = B;
			}
		}

		void Grass()
		{
			for (int32 I = 0; I < 9; ++I)
			{
				const double A = I * 2.39996;
				const FVector Out = Direction(A);
				Root = Out * (0.55 + I * 0.68);
				const double H = 40.0 * (0.86 + 0.18 * FMath::Sin(7.37 * A) + 0.09 * FMath::Sin(I * 5.2));
				const double Width = 0.95 + 0.38 * FMath::Cos(I * 2.5);
				const FLinearColor LeafColour = FMath::Lerp(Colour(61, 119, 62), Colour(180, 188, 81), float(0.46 + 0.37 * FMath::Cos(I * 4.6)));
				FVector P = Root;
				FVertexInstanceID Left, Right;
				for (int32 J = 0; J <= 4; ++J)
				{
					const double T = 0.25 * J;
					const double Slant = (0.11 + I * 0.085) * (0.43 + 1.22 * T);
					const FVector Tangent = Up * FMath::Cos(Slant) + Out * FMath::Sin(Slant);
					if (J)
					{
						P += Tangent * (0.25 * H);
					}
					const FVector Edge = Direction(A + 1.41 + 0.65 * FMath::Sin(A * 3.) + T * 0.45);
					const FVector Side = (Edge - Tangent * (Edge | Tangent)).GetSafeNormal();
					const FVector N = ((Side ^ Tangent) + Up * (0.64 + T)).GetSafeNormal();
					const double R = Width * (1.0 - 0.965 * T * T);
					const FLinearColor C = LeafColour * float(0.12 + 0.55 * T + 0.48 * T * T);
					const FVertexInstanceID L = Point(P - Side * R, N - Side * 0.29, C * 0.87f, 0, float(T));
					const FVertexInstanceID Hinge = Point(P + Side * R, N + Side * 0.29, C * 1.08f, 1, float(T));
					if (J)
					{
						Quad(Left, Right, Hinge, L);
					}
					Left = L;
					Right = Hinge;
				}
			}
		}

		void Fern()
		{
			for (int32 I = 0; I < 9; ++I)
			{
				const FVector Out = Direction(2.4 * I);
				const FVector Across = Up ^ Out;
				const double Length = 54.0 * (0.93 + 0.15 * FMath::Cos(I * 4.));
				FVector A = Root;
				for (int32 J = 0; J < 10; ++J)
				{
					const double U = (J + 0.5) / 10.;
					const double Angle = (0.31 + 0.072 * I) * (0.38 + U * 1.87);
					const FVector T = Up * FMath::Cos(Angle) + Out * FMath::Sin(Angle);
					const FVector B = A + T * (Length * 0.1);
					const FLinearColor C = FMath::Lerp(Colour(28, 80, 43), Colour(129, 178, 61), float(U));
					Stem(A, B, 0.54 - 0.36 * U, C * 1.15f);
					if (J > 1)
					{
						for (int32 Side : { -1, 1 })
						{
							const FVector D = Across * double(Side);
							const FVector O = FMath::Lerp(A, B, Side > 0 ? 0.42 : 0.1);
							const double R = (0.056 + FMath::Sin(U * UE_PI) * 0.107) * Length * (1.0 - 0.59 * U * U);
							Leaf(O, O + D * R + T * (R * 0.68), (T - D * 0.22) * (1.0 + 1.12 * FMath::Sin(U * UE_PI)), R * 0.16, C);
						}
					}
					A = B;
				}
			}
		}

		void Reed()
		{
			FVector A = Root;
			for (int32 J = 0; J < 9; ++J)
			{
				const double U = (J + 0.5) / 9.;
				const FVector B = A + (Up + FVector(0.07 + U * 0.14, 0., 0.)).GetSafeNormal() * 12.5;
				const FLinearColor C = FMath::Lerp(Colour(64, 108, 50), Colour(218, 187, 95), float(U));
				Stem(A, B, 0.82 - 0.43 * U, C);
				const FVector D = Direction(J * 2.4);
				if (J >= 1 && J < 7)
				{
					const FVector Tip = A + D * (18. + 5.0 * FMath::Sin(J * 3.6)) + Up * (22. - J);
					Leaf(A, Tip, (Up ^ D) * 2.2, 8.0, C);
				}
				A = B;
			}
			const FVector Axis = (Up + FVector(0.21, 0., 0.)).GetSafeNormal();
			Bud(A, Axis * 15.5, 2.02, Colour(167, 88, 44));
			Stem(A + Axis * 15., A + Axis * 19.5, 0.34, Colour(239, 196, 119));
		}

		void Shrub()
		{
			for (int32 I = 0; I < 18; ++I)
			{
				const FVector D = Direction(I * 2.4);
				FVector A = Root;
				for (int32 J = 0; J < 5; ++J)
				{
					const double U = (J + 0.5) / 5.;
					const FVector T = (Up + D * ((0.19 + I * 0.067) * (0.56 + U * 0.6))).GetSafeNormal();
					const FVector B = A + T * (12. + 3.5 * FMath::Cos(I * 0.3) + 3. * FMath::Sin(I * 5.43));
					Stem(A, B, 1.52 - U, Colour(112, 67, 35));
					if (J >= 1)
					{
						for (int32 K = 0; K < 5; ++K)
						{
							const FVector O = FMath::Lerp(A, B, K * 0.2);
							const FVector Axis = Direction(2.4 * (K + 5 * J) + I);
							const FVector End = O + (Axis * 0.73 + T * 0.52).GetSafeNormal() * (11. + 2.5 * FMath::Cos(3. * I + K * 2.));
							const FLinearColor C = FMath::Lerp(Colour(20, 77, 50), Colour(124, 167, 66), float(0.27 + 0.47 * U + 0.24 * FMath::Sin(I * 1.88 + K * 2.7)));
							Leaf(O, End, (T ^ Axis).GetSafeNormal() * 4.1, 1.9, C);
						}
						if (J == 4 && I % 4 == 0)
						{
							Bud(B, Up * 4.9, 2.35, Colour(246, 88, 54));
						}
					}
					A = B;
				}
			}
		}

		void Litter()
		{
			// A folded blade with a central rib and a curled edge. Keep the shape
			// legible from the side when a foot lifts the leaf off the ground.
			const double Width[] = { 0., 2.1, 2.9, 2.35, 3.5, 2.3, 2.65, 1.25, 0. };
			const FLinearColor Rust = Colour(145, 57, 17);
			const FLinearColor Gold = Colour(227, 155, 42);
			FVertexInstanceID Left, Mid, Right;
			for (int32 I = 0; I <= 8; ++I)
			{
				const double U = I / 8.;
				const double W = Width[I];
				const FVector P(-5.5 + 12. * U, -0.56 * FMath::Sin(3.14 * U), 0.13 + U * U * U * 1.72);
				const FVector N(-0.4 * U * U, 0., 1.);
				const FLinearColor C = FMath::Lerp(Rust, Gold, float(U));
				const FVertexInstanceID M = Point(P + Up * (W * 0.23), N, C * 1.35f, 0.5f, float(U));
				if (!I)
				{
					Mid = M;
					continue;
				}
				if (I == 8)
				{
					Mesh.CreateTriangle(Group, { Left, M, Mid });
					Mesh.CreateTriangle(Group, { Mid, M, Right });
					break;
				}
				const FVertexInstanceID L = Point(P + FVector(0., -W, 0.34 * U), N + FVector(0., -0.38, 0.), C * 0.75f, 0.f, float(U));
				const FVertexInstanceID R = Point(P + FVector(0.15, W * 0.91, 1.1 * U), N + FVector(0., 0.32, 0.), C, 1.f, float(U));
				if (I == 1)
				{
					Mesh.CreateTriangle(Group, { Mid, L, M });
					Mesh.CreateTriangle(Group, { Mid, M, R });
				}
				else
				{
					Quad(Left, Mid, M, L);
					Quad(Mid, Right, R, M);
				}
				Left = L;
				Mid = M;
				Right = R;
			}
			Stem(FVector(-8.5, 0.4, 0.04), FVector(-5.5, 0., 0.13), 0.115, Rust * 0.5f);
		}
	};
}

bool DreamWorld::Setup::BuildPlantMeshes()
{
	using namespace DreamWorld::PlantSetup;
	UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Surface/M_DreamPlant.M_DreamPlant"));
	if (!Parent)
	{
		UE_LOG(LogDreamWorld, Error, TEXT("Compile M_DreamPlant before running -PlantMeshes."));
		return false;
	}
	// The little tufts would each invalidate a reed-sized square of shadow pages.
	// Use the same graph and parameters with a tighter bound on the short plants.
	UPackage* Package = SurfaceSetup::FreshPackage(TEXT("/DreamDynamicWorld/Surface/MI_DreamPlantLow"));
	UMaterialInstanceConstant* Short = NewObject<UMaterialInstanceConstant>(Package, TEXT("MI_DreamPlantLow"), RF_Public | RF_Standalone);
	Short->SetParentEditorOnly(Parent);
	Short->BasePropertyOverrides.bOverride_MaxWorldPositionOffsetDisplacement = true;
	Short->BasePropertyOverrides.MaxWorldPositionOffsetDisplacement = 108.f;
	Short->PostEditChange();
	FAssetRegistryModule::AssetCreated(Short);
	if (!SurfaceSetup::SaveAsset(Short))
	{
		return false;
	}

	auto Save = [](const TCHAR* Name, void (FPlantMesh::*Build)())
	{
		FPlantMesh Part;
		(Part.*Build)();
		const FString Asset = FString(TEXT("/DreamDynamicWorld/Surface/Meshes/SM_DreamPlant")) + Name;
		return SurfaceSetup::SaveMesh(*Asset, MoveTemp(Part.Mesh), TEXT("Plant"), 0.f, true, Build != &FPlantMesh::Litter) != nullptr;
	};
	bool bOk = Save(TEXT("Grass"), &FPlantMesh::Grass);
	bOk &= Save(TEXT("Fern"), &FPlantMesh::Fern);
	bOk &= Save(TEXT("Reed"), &FPlantMesh::Reed);
	bOk &= Save(TEXT("Shrub"), &FPlantMesh::Shrub);
	bOk &= Save(TEXT("Litter"), &FPlantMesh::Litter);
	return bOk;
}
