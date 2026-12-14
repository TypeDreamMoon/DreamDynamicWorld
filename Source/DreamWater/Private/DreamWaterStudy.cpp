// Copyright DreamMoon. All Rights Reserved.

// A temporary set for inspecting water in a running editor game. Distances in the set are metres.
#if WITH_EDITOR

#include "DreamWaterSurface.h"
#include "DreamWaterBody.h"
#include "DreamWaterInteraction.h"
#include "DreamWaterHydro.h"
#include "DreamWaterCoast.h"
#include "DreamWindSubsystem.h"
#include "DreamWaterfall.h"
#include "DreamWorldSubsystem.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWeatherPreset.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/GameViewportClient.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogDreamWaterStudy, Log, All);

namespace DreamWater::Study
{
	static const FVector Origin(0., 0., 12000.);
	static const FName StudyTag(TEXT("DreamWater.TransientStudy"));
	static constexpr double Turn = 2. * UE_DOUBLE_PI;
	static constexpr double BridgeY = -16.;
	static constexpr double RiverWidth = 22.;

	static double Noise(double X, double Y, double Scale)
	{
		return FMath::PerlinNoise2D(FVector2D(X / Scale + 7.41, Y / Scale + 13.72));
	}

	static double Ease(double Start, double End, double X)
	{
		return FMath::SmoothStep(Start, End, X);
	}

	static FVector Radial(double Angle)
	{
		return FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.);
	}

	static double Channel(double Y);
	static double Slope(double Y);

	// Project onto the nearest cross section. The ribbon falls two metres over 420 m of valley.
	static double SurfaceOffset(FVector P)
	{
		double Y = P.Y;
		if (FMath::Abs(P.X) < 48. && FMath::Abs(Y) < 230.)
		{
			for (int32 I = 0; I != 3; ++I)
			{
				const double D = Slope(Y);
				Y += ((P.X - Channel(Y)) * D + P.Y - Y) / (1. + D * D);
			}
		}
		return -FMath::Clamp(Y / 210., -1., 1.);
	}

	// One material and one section per batch. Share normals on the bed and the stones, split them at sawn edges.
	struct FBatch
	{
		struct FPoint
		{
			FVector3f Position;
			FVector3f Normal;
			FColor Albedo;
			float Level;
		};

		bool bSloping = false;
		float Layer = 1.f;
		float ReferenceZ = float(Origin.Z);
		TArray<FPoint> Points;
		TArray<FIntVector> Faces;

		int32 Add(FVector P, FLinearColor Tint)
		{
			const double Height = bSloping ? SurfaceOffset(P) : 0.;
			P.Z += Height;
			Tint.A = Layer;
			return Points.Add(FPoint{FVector3f(P * 100.), FVector3f::ZeroVector, Tint.ToFColor(false), float(ReferenceZ + Height * 100.)});
		}

		void Face(int32 A, int32 B, int32 C)
		{
			const FVector3f N = (Points[B].Position - Points[A].Position) ^ (Points[C].Position - Points[A].Position);
			Points[A].Normal += N;
			Points[B].Normal += N;
			Points[C].Normal += N;
			Faces.Emplace(A, C, B); // UE's front face uses edge 2 cross edge 1.
		}

		void Quad(int32 A, int32 B, int32 C, int32 D)
		{
			Face(A, B, C);
			Face(A, C, D);
		}

		void Panel(FVector A, FVector B, FVector C, FVector D, FLinearColor Tint)
		{
			const int32 First = Add(A, Tint);
			Add(B, Tint);
			Add(C, Tint);
			Add(D, Tint);
			Quad(First, First + 1, First + 2, First + 3);
		}

		void Band(int32 Bottom, int32 Top, int32 N)
		{
			for (int32 I = 0; I < N; ++I)
			{
				const int32 J = (I + 1) % N;
				Quad(Bottom + I, Bottom + J, Top + J, Top + I);
			}
		}

		void Cap(int32 Ring, int32 N, int32 Pole, bool bTop)
		{
			for (int32 I = 0; I < N; ++I)
			{
				const int32 A = Ring + I, B = Ring + (I + 1) % N;
				Face(Pole, bTop ? A : B, bTop ? B : A);
			}
		}

		bool Attach(AActor* Set, UMaterialInterface* Material, bool bShadow = true, UStaticMeshComponent** OutPart = nullptr)
		{
			FMeshDescription Mesh;
			FStaticMeshAttributes Attr(Mesh);
			Attr.Register();
			Mesh.ReserveNewVertices(Points.Num());
			Mesh.ReserveNewVertexInstances(Points.Num());
			Mesh.ReserveNewEdges(Faces.Num() * 2);
			Mesh.ReserveNewPolygons(Faces.Num());
			Mesh.ReserveNewTriangles(Faces.Num());
			const FName Slot(TEXT("Bank"));
			const FPolygonGroupID Group = Mesh.CreatePolygonGroup();
			Attr.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
			auto Positions = Attr.GetVertexPositions();
			auto Normals = Attr.GetVertexInstanceNormals();
			auto Tangents = Attr.GetVertexInstanceTangents();
			auto Signs = Attr.GetVertexInstanceBinormalSigns();
			auto Colours = Attr.GetVertexInstanceColors();
			auto UV = Attr.GetVertexInstanceUVs();
			UV.SetNumChannels(1);
			TArray<FVertexInstanceID> V;
			V.Reserve(Points.Num());
			for (const FPoint& P : Points)
			{
				const FVertexID Vertex = Mesh.CreateVertex();
				Positions[Vertex] = P.Position;
				const FVertexInstanceID Id = Mesh.CreateVertexInstance(Vertex);
				V.Add(Id);
				const FVector3f N = P.Normal.GetSafeNormal(1.e-9f, FVector3f::UpVector);
				Normals[Id] = N;
				Tangents[Id] = ((FMath::Abs(N.Y) < .95f ? FVector3f::YAxisVector : FVector3f::ZAxisVector) ^ N).GetSafeNormal();
				Signs[Id] = 1.f;
				UV.Set(Id, 0, FVector2f(P.Level, 0.f));
				// Fast static mesh build packs sRGB bytes. The material consumes the raw vertex colour as linear albedo.
				const FLinearColor C = FLinearColor::FromSRGBColor(P.Albedo);
				Colours[Id] = FVector4f(C.R, C.G, C.B, C.A);
			}
			Mesh.SuspendPolygonGroupIndexing();
			for (const FIntVector& F : Faces)
			{
				Mesh.CreateTriangle(Group, { V[F.X], V[F.Y], V[F.Z] });
			}
			Mesh.ResumePolygonGroupIndexing();
			Mesh.BuildIndexers();
			UStaticMesh* Model = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
			Model->GetStaticMaterials().Emplace(Material, Slot, Slot);
			// Visuals only. The skiff carries its own physics box.
			Model->CreateBodySetup();
			Model->GetBodySetup()->bNeverNeedsCookedCollisionData = true;
			UStaticMesh::FBuildMeshDescriptionsParams Build;
			Build.bFastBuild = true;
			Build.bMarkPackageDirty = false;
			Build.bCommitMeshDescription = false;
			Build.bBuildSimpleCollision = false;
			Build.PerLODOverrides.AddDefaulted_GetRef().bUseFullPrecisionUVs = true;
			const TArray<const FMeshDescription*> LODs{ &Mesh };
			if (!Model->BuildFromMeshDescriptions(LODs, Build)) return false;
			UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Set, NAME_None, RF_Transient);
			Part->SetupAttachment(Set->GetRootComponent());
			Part->SetMobility(EComponentMobility::Movable);
			Part->SetCanEverAffectNavigation(false);
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Part->SetGenerateOverlapEvents(false);
			Part->SetCastShadow(bShadow);
			Part->SetReceivesDecals(true);
			Part->SetStaticMesh(Model);
			Part->RegisterComponent();
			if (OutPart) *OutPart = Part;
			Points.Reset();
			Faces.Reset();
			return Part->IsRegistered();
		}
	};

	// These curves describe both the river spline and the bed. Extend the ribbon into the banks, allowing
	// for the angle between the cross sections and the spline normal, and bury both ends in the hills.
	static double Channel(double Y)
	{
		return 16. * FMath::Sin(Y / 29.) + 5. * FMath::Sin(Y / 15. + .3) + 3. * FMath::Cos(Y / 43.) - 5.;
	}

	static double Slope(double Y)
	{
		return (16. / 29.) * FMath::Cos(Y / 29.) + FMath::Cos(Y / 15. + .3) / 3. - (3. / 43.) * FMath::Sin(Y / 43.);
	}

	static double WidthScale(double Y)
	{
		return .95 + .15 * FMath::Cos((Y - 19.) / 24.) + .08 * FMath::Sin((Y + 5.) / 11.);
	}

	static double HalfBank(double Y)
	{
		return .37 * RiverWidth * WidthScale(Y) * FMath::Sqrt(1. + FMath::Square(Slope(Y)));
	}

	struct FLand
	{
		bool bRiver;
		FRandomStream Random;
		FBatch Geo;
		TArray<FDreamWaterObstacle> Obstacles;
		TFunction<double(double, double)> CustomBed, CustomShore;

		explicit FLand(bool bInRiver) : bRiver(bInRiver), Random(bInRiver ? 7183 : 3467) { Geo.bSloping = bRiver; }

		double Range(double Low, double High)
		{
			return Low + Random.FRand() * (High - Low);
		}

		// Positive on the wet side. The right-hand gravel spit sits in the lee of the first bend.
		double Shore(double X, double Y) const
		{
			if (CustomShore) return CustomShore(X, Y);
			if (bRiver)
			{
				const double Across = X - Channel(Y);
				const double Curve = (HalfBank(Y) - FMath::Abs(Across)) / FMath::Sqrt(1. + FMath::Square(Slope(Y)));
				const double Bar = FMath::Sqrt(FMath::Square(Across - 5.1 + .07 * (Y - 13.)) + FMath::Square((Y - 13.) * .24)) - 1.52;
				const double Delta = FMath::Min(Curve, Bar);
				return FMath::Min(Delta + .92 * Noise(X, Y, 5.7) + .31 * Noise(X, Y, 1.9), (196. - FMath::Abs(Y)) * .42);
			}
			const double Cove = 80. - Y - .04 * X - .009 * X * X + .60 * FMath::Sin(X * .41);
			const double Basin = 80. - FVector2D(1.17 * X, .98 * Y).Size() + 5.3 * Noise(X, Y, 25.) + 2.8 * Noise(X, Y, 9.);
			const double Island = FVector2D(X - 30. + .42 * Y, 1.23 * (Y + 7.)).Size() - 13. + 2.4 * Noise(X, Y, 6.5);
			return FMath::Lerp(FMath::Min(Island, Basin), Cove, Ease(55., 72., Y) * (1. - Ease(11., 26., FMath::Abs(X))));
		}

		double Bed(double X, double Y) const
		{
			if (CustomBed) return CustomBed(X, Y);
			const double D = Shore(X, Y);
			const double Gravel = .12 * Noise(X, Y, 1.8) + .045 * Noise(X, Y, .58);
			const double Shoal = .27 * Noise(X, Y, 4.2) + .1 * Noise(X, Y, 2.3);
			if (D > 0.)
			{
				const double Depth = bRiver ? 1.45 * (1. - FMath::Exp(-.29 * D)) + .53 * Ease(3., 8.5, D)
					: FMath::Min(5.75, .142 * D + 1.6 * Ease(11., 28., D));
				return Gravel + Shoal * Ease(0., 4., D) - Depth;
			}
			const double Inland = -D;
			const double Bank = FMath::Min(Inland, 41. + 19. * Noise(X, Y, 72.));
			const double Rise = .185 * Bank + (.16 + .31 * Noise(X, Y, 24.)) * FMath::Max(0., Bank - 6.);
			const double Hills = 12. * Noise(X, Y, 36.) + 4.8 * Noise(X, Y, 14.) + 1.7 * Noise(X, Y, 5.);
			double Land = FMath::Max(.09 * Bank, Rise + Shoal * Ease(0., 6., Inland) + Hills * Ease(7., 60., Inland));
			if (bRiver && FMath::Abs(Y - BridgeY) < 4.)
			{
				const double End = FMath::Abs(X - Channel(BridgeY));
				const double Ramp = Ease(10.8, 15., End) * (1. - Ease(17., 23., End)) * (1. - Ease(1.4, 3.7, FMath::Abs(Y - BridgeY)));
				Land = FMath::Max(Land, 1.51 * Ramp);
			}
			return Gravel + Land;
		}

		FLinearColor Soil(double X, double Y, double Z) const
		{
			const double Patch = Noise(X, Y, 6.) + .33 * Noise(X, Y, 1.4);
			const double Sand = Ease(-.38, .46, Patch - .07 * Z);
			FLinearColor C = FMath::Lerp(FLinearColor(.215f, .192f, .153f), FLinearColor(.52f, .415f, .276f), float(Sand));
			const double Lawn = Ease(.18, 1.5, Z + .53 * Noise(X, Y, 3.));
			const FLinearColor Moss = FMath::Lerp(FLinearColor(.055f, .074f, .028f), FLinearColor(.24f, .229f, .07f), float(Ease(-.63, .59, Patch)));
			C = FMath::Lerp(C, Moss, float(Lawn));
			C = FMath::Lerp(C, FLinearColor(.068f, .095f, .06f), float(.68 * Ease(2., 10., Z)));
			return C * float(1. + .28 * Noise(X, Y, .86) + .24 * Noise(X, Y, 13.));
		}

		void Ground()
		{
			// Non-uniform samples concentrate the triangles at the waterline and in the two diving areas.
			TArray<double> Cross, Along;
			auto Span = [](TArray<double>& Axis, double End, int32 Count)
			{
				const double Start = Axis.Last();
				for (int32 I = 1; I <= Count; ++I) Axis.Add(FMath::Lerp(Start, End, double(I) / Count));
			};
			Cross.Add(-330.);
			Span(Cross, -95., 34);
			Span(Cross, -18., 45);
			Span(Cross, -10., 12);
			Span(Cross, 10., 76);
			Span(Cross, 18., 12);
			Span(Cross, 95., 45);
			Span(Cross, 330., 34);
			Along.Add(-330.);
			if (bRiver)
			{
				Span(Along, -205., 16);
				Span(Along, -34., 58);
				Span(Along, 6., 60);
				Span(Along, 47., 129);
				Span(Along, 205., 59);
				Span(Along, 330., 16);
			}
			else
			{
				Span(Along, -99., 32);
				Span(Along, 59., 99);
				Span(Along, 87., 112);
				Span(Along, 330., 35);
			}
			const int32 Row = Cross.Num();
			Geo.Points.Reserve(Row * Along.Num());
			Geo.Faces.Reserve(Row * Along.Num() * 2);
			for (double Y : Along)
			{
				for (double U : Cross)
				{
					const double X = U + (bRiver ? Channel(Y) : 0.);
					const double Z = Bed(X, Y);
					const int32 D = Geo.Add(FVector(X, Y, Z), Soil(X, Y, Z));
					if (D >= Row && D % Row != 0)
					{
						Geo.Quad(D - Row - 1, D - Row, D, D - 1);
					}
				}
			}
		}

		// Keep the original position stream for boulders, docks and bridge planks. Shape detail
		// has its own stream so adding a shoot or a leaf won't move anything else on the set.
		void AdvanceLayout(int32 Draws)
		{
			for (int32 I = 0; I < Draws; ++I) (void)Random.GetUnsignedInt();
		}

		void Ranges()
		{
			AdvanceLayout(3 * 15 * 268); // The old backdrop consumed one tint sample per vertex.
			const FVector Pass = Radial(4.62);
			for (int32 K = 0; K != 3; ++K)
			{
				const double Radius = K == 0 ? 390. : K == 1 ? 890. : 1780.;
				const int32 Slices = K == 0 ? 528 : 704;
				const int32 Rows = K == 0 ? 15 : 12;
				const int32 First = Geo.Points.Num();
				for (int32 I = 0; I < Slices; ++I)
				{
					const FVector R = Radial(Turn * I / Slices);
					// Offset each watershed along the contour. Sampling in XY keeps the seam continuous.
					const double U = R.X + 4.7 * K, V = R.Y - 2.3 * K;
					const double W = Noise(U, V, .24);
					const double A = U - R.Y * .11 * W, B = V + R.X * .11 * W;
					const double PassHeight = .49 + .51 * Ease(.02, .74, (R - Pass).Size());
					const double Divide = .145 + .129 * Noise(A, B, .44) + .063 * Noise(A, B, .154)
						+ .034 * Noise(U, V, .068) + .014 * Noise(U, V, .027) + .006 * Noise(U, V, .013);
					const double Crest = FMath::Max(.086, Divide) * PassHeight * (.82 + .48 * K);
					const double Offset = .085 * Noise(U, V, .31) + .032 * Noise(A, B, .093);
					for (int32 J = 0; J <= Rows; ++J)
					{
						const double T = double(J) / Rows;
						const double Bend = (1. - T) * (.17 * W + .046 * Noise(U, V, .092));
						const double X = A - R.Y * Bend, Y = B + R.X * Bend;
						const double Spur = Noise(X + .14 * T, Y, .122);
						const double Cut = FMath::Abs(Noise(X, Y - .08 * T, .058));
						const double Scree = Noise(X + .06 * T, Y, .024);
						const double Ridge = .65 * Spur + .73 * (.25 - Cut) + .21 * Scree;
						const double Distance = .54 + .46 * T + Offset + .009 * Ridge;
						const double Relief = (.046 + .017 * K) * Ridge * FMath::Sin(T * UE_DOUBLE_PI);
						const double H = FMath::Lerp(-.056, Crest, T) + Relief;
						const FVector P = Radius * (R * Distance + FVector(0., 0., H));

						const FLinearColor Fir(.066f, .113f, .088f), StoneGrey(.228f, .241f, .258f);
						const double TreeLine = Ease(42., 224., P.Z + 54. * Ridge + 20. * Scree);
						FLinearColor Tint = FMath::Lerp(Fir, StoneGrey, float(TreeLine));
						Tint *= float(.99 + .36 * Ridge + .12 * Scree);
						if (K == 2)
						{
							const double Ice = Ease(348., 517., P.Z + 156. * (.20 - Cut) + 54. * Scree);
							Tint = FMath::Lerp(Tint, FLinearColor(.69f, .74f, .79f), float(Ice));
						}
						Tint = FMath::Lerp(Tint, FLinearColor(.276f, .354f, .44f), .088f * K);
						Geo.Add(P, Tint);
					}
				}
				for (int32 I = 0; I < Slices; ++I)
				{
					const int32 A = First + I * (Rows + 1);
					const int32 B = First + (I + 1) % Slices * (Rows + 1);
					for (int32 J = 0; J < Rows; ++J) Geo.Quad(A + J, A + J + 1, B + J + 1, B + J);
				}
			}
		}

		// Slice the finished, chipped stone at the local waterline. The oriented segments give
		// the centroid and equivalent radius without re-running or advancing the layout RNG.
		void RockAtWaterline(int32 FirstFace, FVector2D OriginXY)
		{
			double Area2 = 0.;
			FVector2D Moment = FVector2D::ZeroVector;
			for (int32 I = FirstFace; I < Geo.Faces.Num(); ++I)
			{
				const FIntVector& Face = Geo.Faces[I];
				FVector2D Cut[2] = {};
				int32 Hits = 0;
				for (int32 J = 0; J < 3; ++J)
				{
					const FBatch::FPoint& A = Geo.Points[Face[J]];
					const FBatch::FPoint& B = Geo.Points[Face[(J + 1) % 3]];
					const double ZA = A.Position.Z - (A.Level - Geo.ReferenceZ);
					const double ZB = B.Position.Z - (B.Level - Geo.ReferenceZ);
					if ((ZA < 0.) == (ZB < 0.)) continue;
					const FVector2D P(A.Position.X, A.Position.Y), Q(B.Position.X, B.Position.Y);
					Cut[ZA < 0. ? 0 : 1] = P + (Q - P) * (ZA / (ZA - ZB)) - OriginXY;
					++Hits;
				}
				if (Hits != 2) continue;
				const double Cross = Cut[0] ^ Cut[1];
				Area2 += Cross;
				Moment += (Cut[0] + Cut[1]) * Cross;
			}
			// Leave gravel to the bed material. Dry or fully submerged stones need no wake.
			if (FMath::Abs(Area2) < Turn * 50. * 50.) return;
			const FVector2D Center = OriginXY + Moment / (3. * Area2);
			if (Bed(Center.X * .01, Center.Y * .01) >= 0.) return;
			FDreamWaterObstacle& Rock = Obstacles.AddDefaulted_GetRef();
			Rock.Center = Center;
			Rock.Radius = float(FMath::Sqrt(FMath::Abs(Area2) / Turn));
		}

		// Rings share a tilted, chipped outline. Wetting is left to the material.
		void Stone(double X, double Y, double Size, double Lift)
		{
			const int32 N = Size > .5 ? 12 : Size > .12 ? 8 : 6;
			const int32 Layers = Size > .5 ? 5 : Size > .12 ? 3 : 2;
			const double Height = Size * Range(Size > 1.4 ? .64 : .37, .85);
			const FVector P(X, Y, Bed(X, Y) + Lift * Height);
			const double Angle = .56 + .7 * Noise(X, Y, 5.) + Range(-.65, .65);
			const FVector U = Radial(Angle) * Size, V = Radial(Angle + Turn * .25) * (Size * Range(.52, .95));
			const double Tilt = Range(-.31, .26);
			const double Lean = Range(-.24, .24);
			const FLinearColor Tints[] = { {.16f, .155f, .14f}, {.105f, .126f, .135f}, {.27f, .25f, .215f},
				{.325f, .236f, .168f}, {.39f, .355f, .30f}, {.222f, .237f, .235f} };
			const FLinearColor Tint = Tints[Random.RandRange(0, int32(UE_ARRAY_COUNT(Tints)) - 1)] * float(Range(.76, 1.07));
			const int32 FirstFace = Geo.Faces.Num();
			const int32 Base = Geo.Add(P - FVector::UpVector * Height, Tint * .32f);
			for (int32 J = 0; J < Layers; ++J)
			{
				const double T = double(J) / (Layers - 1), Z = T * 1.5 - .75;
				const int32 Ring = Geo.Points.Num();
				for (int32 I = 0; I < N; ++I)
				{
					const double A = Turn * (I + .25 * T + Range(-.11, .11)) / N;
					const double Radius = FMath::Pow(1. - Z * Z, .32) * (1. + .09 * FMath::Sin(3. * A + Angle) + Range(-.11, .10));
					const double SX = FMath::Cos(A) * Radius, SY = FMath::Sin(A) * Radius;
					const FVector Q = P + (SX + Lean * Z) * U + SY * V + FVector::UpVector * (Height * (Z + SX * Tilt + Range(-.085, .085)));
					const float Lichen = float(Ease(.1, .9, Q.Z) * Ease(.03, .65, Noise(Q.X, Q.Y, .7)) * T);
					const FLinearColor Colour = FMath::Lerp(Tint, FLinearColor(.16f, .185f, .056f), Lichen);
					Geo.Add(Q, Colour * float((.48 + .56 * T) * Range(.85, 1.12)));
				}
				if (J) Geo.Band(Ring - N, Ring, N);
				else Geo.Cap(Ring, N, Base, false);
			}
			const int32 Top = Geo.Add(P + Height * FVector::UpVector + U * Lean, Tint);
			Geo.Cap(Top - N, N, Top, true);
			if (bRiver && Size >= .4) RockAtWaterline(FirstFace, FVector2D(X, Y) * 100.);
		}

		void Outcrop(double X, double Y, double Size)
		{
			Stone(X, Y, Size, .29);
			for (int32 I = 0; I < 15; ++I)
			{
				const double T = (I + 1.) / 16.;
				const double A = 2.4 * I + X;
				const double D = Size * (.73 + 1.9 * T);
				Stone(X + D * FMath::Cos(A), Y + D * .64 * FMath::Sin(A), Size * (.55 - .48 * T) * Range(.66, 1.12), .22);
			}
		}

		void Stones()
		{
			for (int32 I = 0; I != 56; ++I)
			{
				const double A = Range(0., Turn), Y = Range(-105., 101.);
				const double Side = I % 2 ? -1. : 1.;
				const double X = bRiver ? Channel(Y) + Side * (HalfBank(Y) + Range(-1., 3.)) : Range(64., 72.) * FMath::Cos(A);
				const double AtY = bRiver ? Y : Range(75., 85.) * FMath::Sin(A);
				if (bRiver ? (AtY > 9. && AtY < 49.) || FMath::Abs(AtY - BridgeY) < 5. : AtY > 58. && FMath::Abs(X) < 22.) continue;
				Outcrop(X, AtY, Range(.43, 2.85));
			}
			if (bRiver)
			{
				Outcrop(5.5, 27., 1.58);
				Outcrop(22., 31., 1.1);
				Outcrop(18.3, 41., 1.42);
				Outcrop(8.9, 13.7, .93);
				Outcrop(17., 10., 1.23);
				Outcrop(Channel(BridgeY) + 8.8, BridgeY + 1.5, 1.34);
			}
			else
			{
				Outcrop(-6.8, 74., 1.45);
				Outcrop(8.9, 76.7, 1.24);
				Outcrop(4.3, 79., .67);
				Outcrop(-4.6, 68.3, 2.28);
				Outcrop(17., -1., 2.33);
				Outcrop(26., 5., 1.75);
			}
			// Small stones lie in patches of gravel, with pockets of clean sand between them for the caustics.
			for (int32 I = 0; I != 3100; ++I)
			{
				const double Y = bRiver ? Range(13., 42.) : Range(65., 81.);
				const double X = bRiver ? Channel(Y) + Range(-10., 10.) : Range(-6., 10.);
				if (Range(-.62, .76) > Noise(X, Y, 2.6) + .34 * Noise(X, Y, .6)) continue;
				const double T = Range(0., 1.);
				Stone(X, Y, .026 + .18 * T * T * T, .38);
			}
			for (int32 I = 0; I < 420; ++I)
			{
				const double Y = bRiver ? Range(25., 34.) : Range(71.5, 77.);
				const double X = bRiver ? Channel(Y) + Range(-3., 3.) : Range(1.5, 7.);
				Stone(X, Y, Range(.021, .084), .28);
			}
		}

		void Trunk(FVector A, FVector B, double Radius, double Tip, FLinearColor Tint, int32 Sides = 6)
		{
			const FVector Axis = (B - A).GetSafeNormal();
			const FVector U = ((FMath::Abs(Axis.Z) < .95 ? FVector::UpVector : FVector::YAxisVector) ^ Axis).GetSafeNormal();
			const FVector V = Axis ^ U;
			const int32 Base = Geo.Points.Num();
			for (int32 J = 0; J < 2; ++J)
			{
				for (int32 I = 0; I < Sides; ++I)
				{
					const double T = Turn * I / Sides;
					const FVector Offset = U * FMath::Cos(T) + V * FMath::Sin(T);
					Geo.Add((J ? B : A) + Offset * (J ? Tip : Radius), Tint * (I % 3 ? .89f : 1.f));
				}
			}
			Geo.Band(Base, Base + Sides, Sides);
			Geo.Cap(Base + Sides, Sides, Geo.Add(B, Tint * 1.23f), true);
			Geo.Cap(Base, Sides, Geo.Add(A, Tint * .7f), false);
		}

		// A small crown or a single spray of needles. The irregular rim and both caps share
		// leaf normals tilted toward the sky, so the lower tiers don't read as solid black wedges.
		void Spray(FVector Centre, FVector Along, double Length, double Width, double Height,
			double Pitch, FLinearColor Tint, int32 Sides)
		{
			const FVector Up = FVector::UpVector;
			const FVector Across = Up ^ Along;
			const int32 Ring = Geo.Points.Num();
			for (int32 I = 0; I < Sides; ++I)
			{
				const double A = Turn * (I + Range(-.16, .16)) / Sides;
				const double R = Range(.82, 1.16) * ((Sides >= 7 && I % 2) ? .71 : 1.);
				const double U = FMath::Cos(A) * R, V = FMath::Sin(A) * R;
				const FVector P = Centre + Along * (U * Length) + Across * (V * Width)
					+ Up * (Pitch * U + Height * Range(-.28, .33));
				Geo.Add(P, Tint * float(Range(.76, 1.21) + .10 * U));
			}
			const FVector Lift = Up * Height;
			const int32 Top = Geo.Add(Centre + Lift - Along * (.13 * Length), Tint * 1.19f);
			const int32 Low = Geo.Add(Centre - Lift * .86, Tint * .69f);
			Geo.Cap(Ring, Sides, Top, true);
			Geo.Cap(Ring, Sides, Low, false);
			for (int32 I = Ring; I <= Low; ++I)
			{
				FVector3f& N = Geo.Points[I].Normal;
				N = N.GetSafeNormal();
				N.Z = .56f + .34f * N.Z;
			}
		}

		void GrowTree(double X, double Y, double H, bool bNear)
		{
			const double Stand = Noise(X - 19., Y + 2., 18.) + .36 * Noise(X, Y, 7.);
			const double Inland = -Shore(X, Y);
			if (Inland < .7 || Range(0., 1.) > .78 + .39 * Stand) return;
			const bool bClose = bRiver ? FMath::Abs(Y) < 64. && FMath::Abs(X - Channel(Y)) < 36.
				: FMath::Square(X) + FMath::Square(Y - 72.) < 45. * 45.;
			const bool bMiddle = bNear || (bRiver && FMath::Abs(Y) < 85. && FMath::Abs(X) < 56.);
			const bool bLeafy = Range(0., 1.) < .19 + .26 * Noise(X + 8., Y, 25.) + .19 * (1. - Ease(2., 12., Inland));
			H *= Range(.57, .94) * (.76 + .24 * Ease(3., 16., Inland));
			const FVector Base(X, Y, Bed(X, Y));
			const FVector Up = FVector::UpVector;
			const FVector Axis = (Up + Radial(Range(0., Turn)) * Range(.025, .16)) * H;
			const double Bare = Range(.17, .36);
			const double Twist = Range(0., Turn);
			const FLinearColor Bark = bLeafy ? FLinearColor(.211f, .169f, .112f) : FLinearColor(.124f, .082f, .052f);
			Trunk(Base - Up * (bNear ? .48 : 1.72), Base + Axis * (bLeafy ? .82 : .982),
				H * Range(.011, .019), H * .002, Bark, bClose ? 6 : 3);

			// On the damp slopes small groups of lighter, forked broadleaf trees break up the fir stands.
			if (bLeafy)
			{
				const FLinearColor Leaf = FMath::Lerp(FLinearColor(.087f, .177f, .064f),
					FLinearColor(.298f, .322f, .083f), Random.FRand());
				const int32 Forks = bClose ? 7 : bMiddle ? 5 : 4;
				for (int32 I = 0; I < Forks; ++I)
				{
					const double T = double(I + 1) / Forks;
					const FVector Dir = Radial(Twist + I * 2.4 + Range(-.32, .32));
					const double R = Range(.105, .18) * H;
					const FVector P = Base + Axis * (.46 + .45 * T) + Dir * (H * (.22 - .19 * T));
					const FLinearColor Tint = Leaf * float(Range(.71, 1.01) + .22 * T);
					if (bMiddle || bClose) Trunk(Base + Axis * (.31 + .34 * T), P, H * .007, H * .002, Bark, 3);
					Spray(P, Dir, R, R * .92, R * 1.32, .27 * R, Tint, bClose ? 9 : 6);
					const int32 Lobes = bClose ? 4 : bMiddle ? 2 : 1;
					for (int32 J = 0; J < Lobes; ++J)
					{
						const FVector Off = Radial(Twist + J * 2.4 + I * .93);
						const FVector Q = P + Off * (.89 * R) + Up * (Range(-.71, .86) * R);
						Spray(Q, Off, .63 * R, .58 * R, .77 * R, .13 * R, Tint * float(Range(.82, 1.19)), 5);
					}
				}
				return;
			}

			// Unequal, overlapping whorls leave glimpses of the trunk through a living crown.
			const FLinearColor Green = FMath::Lerp(FLinearColor(.063f, .132f, .093f),
				FLinearColor(.162f, .233f, .084f), Random.FRand());
			const double Radius = H * Range(.14, .223);
			const double Taper = Range(.43, .77);
			const double Phase = Range(2.24, 2.63);
			const int32 Shoots = bClose ? 33 : bMiddle ? 21 : 12;
			for (int32 I = 0; I < Shoots; ++I)
			{
				const double T = (I + Range(.12, .88)) / Shoots;
				const double Angle = Twist + I * Phase + Range(-.31, .31);
				const FVector Dir = Radial(Angle);
				const FVector Root = Base + Axis * FMath::Lerp(Bare, .998, T);
				const double Span = Radius * (.18 + .98 * FMath::Pow(1. - T, Taper))
					* (.74 + .26 * Ease(0., .22, T)) * Range(.68, 1.27);
				const double Rise = Span * Range(-.46 + .45 * T, .05 + .55 * T);
				const FVector Reach = Dir * Span + Up * Rise;
				const double Thickness = H * (bClose ? .045 : bMiddle ? .059 : .084) * (1.14 - .55 * T);
				const double Width = Span * Range(.35, .63);
				const FLinearColor Tint = Green * float(Range(.63, .99) + .39 * T);
				Spray(Root + Reach * .43, Dir, Span * .58, Width, Thickness, Rise * .51, Tint, bClose ? 8 : bMiddle ? 5 : 4);
				if (bClose || (bMiddle && I % 3 == 0))
				{
					const double Sign = (I % 2) ? 1. : -1.;
					const FVector Off = Radial(Angle + Sign * Range(.53, 1.03));
					const FVector Tip = Root + Reach * .68 + Off * (.18 * Span) - Up * (.29 * Thickness);
					Spray(Tip, Off, .37 * Span, .45 * Width, .67 * Thickness, .24 * Rise, Tint * 1.09f, 5);
				}
			}
		}

		void Pine(double X, double Y, double Height, bool bNear)
		{
			const FRandomStream Layout = Random;
			GrowTree(X, Y, Height, bNear);
			Random = Layout;
			// Match the previous generator's fixed draws plus four samples per tier vertex.
			AdvanceLayout(bNear ? 7 + 12 * 11 * 4 : 6 + 4 * 6 * 4);
		}

		void Forest()
		{
			for (int32 I = 0; I != 1380; ++I)
			{
				const bool bNear = I < 260;
				const double Side = I % 2 ? -1. : 1.;
				double X, Y;
				if (bRiver)
				{
					Y = Range(-165., 165.);
					X = Channel(Y) + Side * (HalfBank(Y) + (bNear ? Range(4., 24.) : Range(21., 138.)));
					if (FMath::Abs(Y - BridgeY) < 2.8 && FMath::Abs(X - Channel(BridgeY)) < 25.) continue;
				}
				else
				{
					const double A = Range(0., Turn);
					const double D = bNear ? Range(86., 110.) : Range(106., 210.);
					X = D * FMath::Cos(A) * .87;
					Y = D * FMath::Sin(A);
					if (Y > 65. && FMath::Abs(X) < 6.) continue;
				}
				if (Shore(X, Y) > -2.6 || Noise(X, Y, 28.) < -.38 || (Y < -71. && FMath::Abs(X + 9.) < 17.)) continue;
				Pine(X, Y, Range(6.4, 16.8) + 3. * Noise(X, Y, 11.), bNear);
			}
			// A small group on the island gives the lake reflection a scale, even from the end of the jetty.
			if (!bRiver)
			{
				for (int32 I = 0; I < 21; ++I)
				{
					const double Y = Range(-13., .1);
					Pine(30. - .42 * Y + Range(-6., 6.), Y, Range(4., 12.), true);
				}
				Pine(13.1, 81., 13.3, true);
				Pine(-11.8, 82., 10.8, true);
			}
		}

		// The bank material is two-sided. One curved ribbon per blade avoids coincident back faces.
		void Blade(FVector Foot, FVector Edge, FVector Up, FVector Bend, FLinearColor Reed)
		{
			const FVector Mid = Foot + Up * .62 + Bend * .19;
			const int32 A = Geo.Add(Foot - Edge, Reed * .46f);
			Geo.Add(Foot + Edge, Reed * .55f);
			Geo.Add(Mid + Edge * .7, Reed * .98f);
			Geo.Add(Mid - Edge * .7, Reed * .82f);
			Geo.Add(Foot + Up + Bend, Reed * 1.29f);
			Geo.Quad(A, A + 1, A + 2, A + 3);
			Geo.Face(A + 3, A + 2, A + 4);
			for (int32 I = A; I <= A + 4; ++I)
			{
				FVector3f& N = Geo.Points[I].Normal;
				N = N.GetSafeNormal();
				N.Z = .54f + .27f * N.Z;
			}
		}

		void Understory()
		{
			// Uneven stands of short willow scrub, with a clear approach to the bridge and jetty.
			for (int32 I = 0; I < 240; ++I)
			{
				const double Side = I % 2 ? -1. : 1.;
				const double A = Range(0., Turn);
				const double Radius = Range(82., 99.);
				const double Y = bRiver ? Range(-114., 114.) : Radius * 1.02 * FMath::Sin(A);
				const double X = bRiver ? Channel(Y) + Side * (HalfBank(Y) + Range(1.8, 17.)) : .86 * Radius * FMath::Cos(A);
				if (Shore(X, Y) > -1.3 || Noise(X, Y, 11.) < -.27) continue;
				if (bRiver ? FMath::Abs(Y - BridgeY) < 3.5 : Y > 64. && FMath::Abs(X) < 5.) continue;
				const FLinearColor Bush = FMath::Lerp(FLinearColor(.086f, .152f, .064f),
					FLinearColor(.269f, .282f, .085f), Random.FRand());
				const double R = Range(.44, 1.52);
				const int32 Shoots = bRiver && FMath::Abs(Y) < 58. ? 10 : 6;
				for (int32 J = 0; J < Shoots; ++J)
				{
					const FVector Dir = Radial(A + J * 2.4);
					const FVector Offset = Dir * (R * Range(.06, 1.28));
					const double Size = R * Range(.34, .72);
					FVector P(X + Offset.X, Y + Offset.Y, 0.);
					P.Z = Bed(P.X, P.Y) + Size * .45;
					if (Shore(P.X, P.Y) < -.62) Spray(P, Dir, Size, Size * .86, Size, .22 * Size, Bush * float(Range(.69, 1.14)), 6);
				}
			}

			// Keep the actual waterline visible. Cluster the longer grass slightly upslope.
			const int32 Patches = bRiver ? 253 : 117;
			for (int32 I = 0; I < Patches; ++I)
			{
				const double Side = I % 2 ? -1. : 1.;
				const double Y = bRiver ? Range(-48., 59.) : Range(74., 86.);
				const double X = bRiver ? Channel(Y) + Side * (HalfBank(Y) + Range(.63, 7.)) : Range(-25., 25.);
				if (bRiver ? FMath::Abs(Y - BridgeY) < 2.4 : FMath::Abs(X) < 3.) continue;
				if (Noise(X, Y, 3.2) < -.22) continue;
				const FLinearColor Colour = FMath::Lerp(FLinearColor(.129f, .198f, .047f),
					FLinearColor(.418f, .323f, .107f), Random.FRand());
				const double H = Range(.19, .57);
				for (int32 J = 0; J < 6; ++J)
				{
					FVector P = FVector(X, Y, 0.) + Radial(Range(0., Turn)) * Range(.02, 1.13);
					P.Z = Bed(P.X, P.Y) - .078;
					if (P.Z < .01 || P.Z > 2.3) continue;
					const FLinearColor Tint = Colour * float(Range(.77, 1.23));
					for (int32 K = 0; K < 8; ++K)
					{
						const FVector Dir = Radial(K * 2.4 + Range(0., .9));
						const FVector Edge = (FVector::UpVector ^ Dir) * Range(.011, .025);
						const FVector Bend = (Dir * Range(.25, .84) + FVector(.24, .09, 0.)) * H;
						Blade(P + Dir * Range(.01, .13), Edge, FVector::UpVector * (Range(.67, 1.24) * H), Bend, Tint);
					}
				}
			}
		}

		void Rushes()
		{
			// Curved leaves in loose clumps. A few shorter ribbons grow underwater.
			for (int32 I = 0; I < 540; ++I)
			{
				const double Side = I % 2 ? -1. : 1.;
				const double Y = bRiver ? Range(-46., 62.) : Range(63., 85.);
				const double X = bRiver ? Channel(Y) + Side * (HalfBank(Y) + Range(-2., 3.)) : Range(-22., 23.);
				const double Z = Bed(X, Y);
				if (Z > .92 || Z < -.82 || (!bRiver && FMath::Abs(X) < 1.65)) continue;
				const bool bSubmerged = Z < -.14;
				if (bSubmerged && Random.FRand() < .78f) continue;
				const FVector Root(X, Y, Z - .07);
				const double H = bSubmerged ? Range(.14, .39) : Range(.34, 1.08);
				const FLinearColor Reed = FMath::Lerp(FLinearColor(.064f, .112f, .033f), FLinearColor(.34f, .289f, .065f), Random.FRand());
				for (int32 J = 0; J < 14; ++J)
				{
					const FVector Out = Radial(Range(0., Turn));
					const FVector Edge = (FVector::UpVector ^ Out) * Range(.009, .024);
					const FVector Foot = Root + Out * Range(.02, .18);
					const FVector Up(0., 0., Range(.54, 1.13) * H);
					const FVector Bend = Out * Range(.08, .58) * H + FVector(.08, 0., 0.);
					Blade(Foot, Edge, Up, Bend, Reed);
				}
			}
			const FRandomStream Layout = Random;
			Understory();
			Random = Layout;
		}

		void Timber(FVector A, FVector B, double Breadth, double Height, FLinearColor Tint)
		{
			const FVector T = (B - A).GetSafeNormal();
			const FVector U = ((FMath::Abs(T.Z) < .95 ? FVector::UpVector : FVector::YAxisVector) ^ T).GetSafeNormal();
			const FVector V = T ^ U;
			const FVector W = U * (.5 * Breadth), H = V * (.5 * Height);
			const FVector Corners[] = {-W - H, W - H, W + H, -W + H};
			for (int32 I = 0; I < 4; ++I)
			{
				const FVector L = Corners[I], R = Corners[(I + 1) % 4];
				Geo.Panel(A + L, A + R, B + R, B + L, Tint * (I == 2 ? 1.f : .75f));
			}
			Geo.Panel(A - W - H, A - W + H, A + W + H, A + W - H, Tint * .73f);
			Geo.Panel(B - W - H, B + W - H, B + W + H, B - W + H, Tint * .73f);
		}

		void Landing()
		{
			// Walk from the abutment on one side to the other, or from the end of the pier up the beach.
			const FVector Axis = bRiver ? FVector::XAxisVector : FVector::YAxisVector;
			const FVector Across = bRiver ? FVector::YAxisVector : FVector::XAxisVector;
			const FVector Start = bRiver ? FVector(Channel(BridgeY) - 15., BridgeY, 0.) : FVector(0., 68., 0.);
			const double Length = bRiver ? 30. : 17.;
			const double Half = bRiver ? 1.43 : 1.15;
			constexpr int32 Bays = 6;
			auto At = [&](double D, double Side, double Z)
			{
				const double Level = bRiver ? 1.43 + .92 * FMath::Sin(UE_DOUBLE_PI * D / Length) : .76;
				return Start + Axis * D + Across * Side + FVector(0., 0., Level + Z);
			};
			const FLinearColor Oak(.239f, .151f, .077f);
			const FLinearColor Aged(.138f, .087f, .051f);
			const FLinearColor Iron(.058f, .05f, .041f);
			const FLinearColor Cord(.338f, .236f, .119f);
			const int32 Boards = bRiver ? 127 : 74;
			const double Stride = Length / Boards;
			for (int32 I = 0; I < Boards; ++I)
			{
				const double D = Stride * (I + .5), Z = Range(-.009, .004);
				const FLinearColor Board = FMath::Lerp(Oak, FLinearColor(.276f, .22f, .164f), Random.FRand()) * float(Range(.72, 1.11));
				Timber(At(D, -Half + Range(-.02, .01), Z - .039), At(D, Half + Range(-.02, .02), Z - .039), Stride - .013, .078, Board);
				if (!bRiver)
				{
					for (double Side : { -.83, .83 })
					{
						Trunk(At(D, Side, Z - .01), At(D, Side, Z + .003), .015, .015, Iron);
					}
				}
			}
			for (int32 I = 0; I <= Bays; ++I)
			{
				const double D = .26 + (Length - .52) * I / Bays;
				const double Next = .26 + (Length - .52) * (I + 1) / Bays;
				Timber(At(D, -Half - .18, -.39), At(D, Half + .18, -.39), .25, .22, Aged);
				for (double Sign : { -1., 1. })
				{
					const double Post = Sign * (Half + .067);
					const double CapZ = bRiver ? 1.04 : Range(.5, .73);
					const FVector Base = At(D, Post, -5.);
					const FVector Top = At(D, Post, CapZ);
					Trunk(Base, Top, .172, .125, Aged * float(Range(.82, 1.18)), 12);
					if (bRiver && Base.Z < 0. && Top.Z > 0. && Bed(Base.X, Base.Y) < 0.)
					{
						FDreamWaterObstacle& Pier = Obstacles.AddDefaulted_GetRef();
						Pier.Center = FVector2D(Base) * 100.;
						Pier.Radius = float(FMath::Lerp(17.2, 12.5, -Base.Z / (Top.Z - Base.Z)));
					}
					Trunk(At(D, Post, CapZ - .12), At(D, Post, CapZ - .079), .134, .134, Iron, 14);
					if (I == Bays) continue;
					Timber(At(D - .26, .73 * Post, -.178), At(Next + .26, .73 * Post, -.178), .18, .210, Oak);
					if (bRiver)
					{
						Timber(At(D, Post, .94), At(Next, Post, .94), .145, .115, Oak);
						Timber(At(D, Post, .43), At(Next, Post, .43), .074, .086, Aged);
						for (int32 End = 0; End < 2; ++End)
						{
							const double Foot = End ? Next : D;
							Timber(At(Foot, Post, -1.52), At(Foot + (End ? -1.64 : 1.64), .74 * Post, -.27), .14, .18, Aged);
						}
					}
					else if (Sign < 0.)
					{
						// A rope with slack between the uprights. Keep the near side open to the camera.
						FVector Last = At(D, Post, .39);
						for (int32 Step = 1; Step <= 10; ++Step)
						{
							const double T = Step * .1;
							const FVector P = At(FMath::Lerp(D, Next, T), Post, .39 - .88 * T * (1. - T));
							Trunk(Last, P, .018, .018, Cord, 5);
							Last = P;
						}
					}
				}
			}
		}

		// Local +X is the bow. The keel sits 17 cm below the unloaded waterline. Keep the sole above
		// it so that the uncut sheet of water normally passes underneath the floorboards.
		void Skiff(bool bStowOars = true)
		{
			Geo.Layer = .18f;
			const FLinearColor Teak(.372f, .186f, .066f), Ash(.55f, .344f, .148f), Oak(.19f, .089f, .037f);
			const FLinearColor Paint(.022f, .112f, .118f), Stripe(.76f, .635f, .387f), Keel(.052f, .043f, .032f);
			const FLinearColor Planks[] = { Keel, Paint * .67f, Paint, Paint * .87f, Paint, Stripe, Paint, Teak };
			const double Heights[] = { 0., .18, .39, .56, .72, .823, .862, .95, 1. };
			auto Hull = [](double T, double Side, double H)
			{
				const double End = 2. * T - 1.;
				const double Beam = .023 + .71 * FMath::Pow(FMath::Max(0., FMath::Sin((.185 + .815 * T) * UE_DOUBLE_PI)), .68);
				const double Bottom = -.17 + .085 * FMath::Pow(End, 4.);
				const double Rail = .31 + .117 * End * End + .135 * FMath::Pow(T, 4.);
				return FVector(End * (1.925 + .15 * H), Side * Beam * FMath::Pow(H, .47), FMath::Lerp(Bottom, Rail, H));
			};
			constexpr int32 N = 26;
			for (int32 I = 0; I < N; ++I)
			{
				const double A = double(I) / N, B = double(I + 1) / N;
				for (double Side : { -1., 1. })
				{
					const double U = Side > 0. ? A : B, V = Side > 0. ? B : A;
					for (int32 J = 0; J < int32(UE_ARRAY_COUNT(Planks)); ++J)
					{
						const double L = Heights[J], H = Heights[J + 1];
						Geo.Panel(Hull(U, Side, L), Hull(U, Side, H), Hull(V, Side, H), Hull(V, Side, L), Planks[J]);
					}
					const double S = .957 * Side;
					Geo.Panel(Hull(U, S, .525), Hull(V, S, .525), Hull(V, S, 1.), Hull(U, S, 1.), Oak);
					Trunk(Hull(A, .979 * Side, 1.), Hull(B, .979 * Side, 1.), .028, .028, Teak, 8);
					if (I % 3 == 1) Timber(Hull(A, .90 * Side, .52), Hull(A, .93 * Side, .98), .034, .029, Ash);
				}
				for (int32 J = 0; J < 9; ++J)
				{
					const double L = -.96 + 1.92 * J / 9., R = L + 1.92 / 9.;
					Geo.Panel(Hull(A, L, .53), Hull(B, L, .53), Hull(B, R, .53), Hull(A, R, .53), Teak * (J % 2 ? .72f : .88f));
				}
			}
			for (double End : { 0., 1. })
			{
				for (double Side : { -1., 1. })
				{
					for (int32 J = 0; J < int32(UE_ARRAY_COUNT(Planks)); ++J)
					{
						const int32 Pole = Geo.Add(Hull(End, 0., 1.), Planks[J]);
						const int32 A = Geo.Add(Hull(End, Side, Heights[J]), Planks[J]);
						const int32 B = Geo.Add(Hull(End, Side, Heights[J + 1]), Planks[J]);
						const bool bFront = (Side > 0.) == (End > 0.);
						Geo.Face(Pole, bFront ? A : B, bFront ? B : A);
					}
				}
				const double T = End > 0. ? .987 : .013, S = End > 0. ? -.96 : .96;
				Geo.Panel(Hull(T, -S, .52), Hull(T, S, .52), Hull(T, S, 1.), Hull(T, -S, 1.), Oak);
				Trunk(Hull(End, -1., 1.), Hull(End, 1., 1.), .028, .028, Teak, 8);
			}
			for (double T : { .18, .46, .744 })
			{
				Timber(Hull(T, -.948, .79), Hull(T, .948, .79), .27, .045, Ash);
				for (double S : { -.81, .81 })
				{
					Trunk(Hull(T, S, .79), Hull(T, S, .79) + FVector(0., 0., .024), .012, .012, Keel);
				}
			}
			if (!bStowOars) return;
			// A pair of ash oars laid across the seats.
			for (double Side : { -1., 1. })
			{
				const FVector Handle(-1.38, .215 * Side, .301), Neck(.89, .12 * Side, .291), Blade(1.42, .095 * Side, .289);
				Trunk(Handle, Neck, .021, .025, Teak, 9);
				Trunk(Handle, Handle + FVector(.24, 0., 0.), .024, .024, Oak, 9);
				Timber(Neck, Blade, .134, .025, Ash);
			}
		}

		bool Build(AActor* Set, UMaterialInterface* Material)
		{
			// Vertex alpha selects the material response. Keep the shore and the skyline in separate shadow batches.
			Ground();
			if (!Geo.Attach(Set, Material)) return false;
			Geo.Layer = .65f;
			Ranges();
			if (!Geo.Attach(Set, Material, false)) return false;
			Stones();
			if (!Geo.Attach(Set, Material)) return false;
			Geo.Layer = .40f;
			Forest();
			Rushes();
			if (!Geo.Attach(Set, Material)) return false;
			Geo.Layer = .18f;
			Landing();
			return Geo.Attach(Set, Material);
		}
	};

	static void StopJourney(UWorld* World);

	static void Clear(UWorld* World)
	{
		StopJourney(World);
		if (auto* Wind = UDreamWindSubsystem::Get(World)) { Wind->ClearWindModifier(StudyTag); }
		// No persistent actor references and no shared state between two PIE sessions.
		TArray<AActor*> Old;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->HasAnyFlags(RF_Transient) && It->ActorHasTag(StudyTag)) Old.Add(*It);
		}
		for (AActor* Actor : Old)
		{
			if (IsValid(Actor)) Actor->Destroy();
		}
		UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study cleared %d actors"), Old.Num());
	}

	static FActorSpawnParameters SpawnParams()
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags = RF_Transient | RF_DuplicateTransient | RF_TextExportTransient;
		Params.bHideFromSceneOutliner = true;
		Params.bCreateActorPackage = false;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return Params;
	}

	static UMaterialInterface* Riverbed()
	{
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Water/M_DreamRiverbed.M_DreamRiverbed"));
	}

	static bool PlaceSurface(UWorld* World, const FActorSpawnParameters& Params, FLand& Land, bool bWindLake)
	{
		const bool bRiver = Land.bRiver;
		UClass* WaterClass = bRiver ? ADreamWaterRiver::StaticClass() : ADreamWaterSurface::StaticClass();
		ADreamWaterSurface* Surface = World->SpawnActor<ADreamWaterSurface>(WaterClass, Origin, FRotator::ZeroRotator, Params);
		if (!IsValid(Surface)) return false;
		Surface->Tags.Add(StudyTag);
		if (!Surface->WaterBody) return false;
		Surface->WaterBody->Depth = bRiver ? 230.f : 620.f;
		Surface->GridSpacing = bRiver ? 44.f : 85.f;
		if (bRiver) { Surface->WaveHeight = 4.f; }
		else { Surface->ApplyOpenWaterWaves(); }
		Surface->FlowSpeed = bRiver ? 112.f : 0.f;
		if (ADreamWaterRiver* River = Cast<ADreamWaterRiver>(Surface))
		{
			USplineComponent* Path = River->Path.Get();
			if (!Path) return false;
			River->Width = float(100. * RiverWidth);
			River->FlowObstacles = MoveTemp(Land.Obstacles);
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study river collected %d obstacles"), River->FlowObstacles.Num());
			Path->SetClosedLoop(false, false);
			Path->ClearSplinePoints(false);
			// Hermite tangents are derivatives with respect to the input key, one key per 10 m along Y.
			for (int32 I = 0; I <= 42; ++I)
			{
				const double Y = -210. + I * 10.;
				const FVector Position(Channel(Y) * 100., Y * 100., -Y * 100. / 210.);
				const FVector Tangent(Slope(Y) * 1000., 1000., -1000. / 210.);
				Path->AddPoint(FSplinePoint(float(I), Position, Tangent, Tangent, FRotator::ZeroRotator, FVector(1., WidthScale(Y), 1.)), false);
			}
			Path->UpdateSpline();
		}
		else
		{
			Surface->Extent = FVector2D(9000., 11200.);
			if (bWindLake && Surface->Coast)
			{
				// Use the same signed ground as the visible island and banks. No shelter masks.
				auto& Bed = Surface->BedGrid;
				Bed.LocalMin = -Surface->Extent;
				Bed.LocalMax = Surface->Extent;
				Bed.Size = FIntPoint(145, 181);
				Bed.Depths.Reset(Bed.Size.X * Bed.Size.Y);
				for (int32 Y = 0; Y < Bed.Size.Y; ++Y)
				{
					for (int32 X = 0; X < Bed.Size.X; ++X)
					{
						const FVector2D P = Bed.LocalMin + (Bed.LocalMax - Bed.LocalMin)
							* FVector2D(double(X) / (Bed.Size.X - 1), double(Y) / (Bed.Size.Y - 1));
						Bed.Depths.Add(float(-100. * Land.Bed(P.X * .01, P.Y * .01)));
					}
				}
				Surface->Coast->bLocalWind = true;
				Surface->Coast->RegionExtent = Surface->Extent;
				Surface->Coast->Resolution = 144;
			}
		}
		Surface->RebuildSurface();
		// A freshly edited post process can still resolve to the editor's diagnostic material
		// on the first frame at water level. Only the explicit photography command waits for it.
		if (Surface->UnderwaterMaterial) { Surface->UnderwaterMaterial->EnsureIsComplete(); }
		if (Surface->SurfaceMaterial) { Surface->SurfaceMaterial->EnsureIsComplete(); }
		return Surface->SurfaceMesh && Surface->SurfaceMesh->GetStaticMesh();
	}

	static bool ReadNumber(const FString& Text, float& Out)
	{
		return Text.IsNumeric() && LexTryParseString(Out, *Text) && FMath::IsFinite(Out);
	}

	static void Adjust(ADreamWaterSurface& Surface, const TArray<FString>& Args)
	{
		// The set owns this transient surface. Remember its clock state on the actor, never across PIE worlds.
		static const FName FrozenTag(TEXT("DreamWater.StudyFrozen"));
		float Time = Surface.GetWaveTime();
		bool bFrozen = Surface.ActorHasTag(FrozenTag);
		UMaterialInstanceDynamic* Top = Surface.SurfaceMesh ? Cast<UMaterialInstanceDynamic>(Surface.SurfaceMesh->GetMaterial(0)) : nullptr;
		FLinearColor Grid = Top ? Top->K2_GetVectorParameterValue(TEXT("FlowGrid")) : FLinearColor::Transparent;
		const bool bHadHydro = Surface.bHydrodynamics;
		bool bObstacles = Grid.B > 0.f && Grid.A > .5f;
		struct FControl
		{
			const TCHAR* Key;
			float* Scalar;
			float Max = 0.f;
			bool* Toggle = nullptr;
			float Min = 0.f;
			TOptional<float> Pending{};
		};
		FControl Controls[] = {
			{ TEXT("Time"), &Time },
			{ TEXT("Freeze"), nullptr, 0.f, &bFrozen },
			{ TEXT("Obstacles"), nullptr, 0.f, &bObstacles },
			{ TEXT("Caustics"), &Surface.Caustics, 4.f },
			{ TEXT("Detail"), &Surface.Detail, 3.f },
			{ TEXT("Foam"), &Surface.Foam, 3.f },
			{ TEXT("Refraction"), &Surface.Refraction, 1.5f },
			{ TEXT("AbsorbR"), &Surface.Absorption.R, 20.f },
			{ TEXT("AbsorbG"), &Surface.Absorption.G, 20.f },
			{ TEXT("AbsorbB"), &Surface.Absorption.B, 20.f },
			{ TEXT("ScatterR"), &Surface.Scattering.R, 20.f },
			{ TEXT("ScatterG"), &Surface.Scattering.G, 20.f },
			{ TEXT("ScatterB"), &Surface.Scattering.B, 20.f },
			{ TEXT("Speed"), &Surface.FlowSpeed, 2000.f, nullptr, -2000.f },
			{ TEXT("Hydro"), nullptr, 0.f, &Surface.bHydrodynamics },
			{ TEXT("ExitLens"), nullptr, 0.f, &Surface.bExitLens },
			{ TEXT("LocalReflections"), nullptr, 0.f, &Surface.bLocalReflections },
			{ TEXT("SSR"), nullptr, 0.f, &Surface.bSceneReflections },
			{ TEXT("Trace"), nullptr, 0.f, &Surface.bTraceRefraction },
			{ TEXT("LocalWind"), nullptr, 0.f, &Surface.Coast->bLocalWind },
			{ TEXT("WindTerrain"), nullptr, 0.f, &Surface.Coast->bWindTerrain },
			{ TEXT("WindSeaGain"), &Surface.Coast->WindSeaGain, 1.5f },
			{ TEXT("WindResponse"), &Surface.Coast->WindResponse, 60.f, nullptr, .05f },
			{ TEXT("WindDecay"), &Surface.Coast->WindDecay, 120.f, nullptr, .05f },
			{ TEXT("WaveHeight"), &Surface.WaveHeight, 250.f },
			{ TEXT("WavelengthScale"), &Surface.WavelengthScale, 20.f, nullptr, .15f },
			{ TEXT("Underwater"), nullptr, 0.f, &Surface.bUnderwater }
		};
		// Reject a bad take as a whole. It must not silently change the next comparison.
		for (int32 I = 1; I < Args.Num(); ++I)
		{
			FString Key, Text;
			float Value;
			FControl* Target = nullptr;
			if (Args[I].Split(TEXT("="), &Key, &Text))
			{
				for (FControl& Control : Controls)
				{
					if (Key.Equals(Control.Key, ESearchCase::IgnoreCase)) { Target = &Control; break; }
				}
			}
			if (!Target || !ReadNumber(Text, Value)
				|| (Target->Toggle && Value != 0.f && Value != 1.f)
				|| (Target->Max > 0.f && (Value < Target->Min || Value > Target->Max)))
			{
				UE_LOG(LogDreamWaterStudy, Warning, TEXT("Invalid water study setting '%s'. Nothing changed."), *Args[I]);
				return;
			}
			Target->Pending = Value;
		}
		for (FControl& Control : Controls)
		{
			if (!Control.Pending.IsSet()) continue;
			if (Control.Toggle) *Control.Toggle = Control.Pending.GetValue() != 0.f;
			else *Control.Scalar = Control.Pending.GetValue();
		}
		if (Args.Num() > 1)
		{
			// Preserve the texture and the original grid transform for a reversible same-frame comparison.
			if (Top && Grid.B > 0.f && bObstacles != (Grid.A > .5f))
			{
				Grid.A = bObstacles ? 1.f : 0.f;
				Top->SetVectorParameterValue(TEXT("FlowGrid"), Grid);
			}
			if (bHadHydro != Surface.bHydrodynamics) Surface.RebuildSurface();
			if (bFrozen) Surface.Tags.AddUnique(FrozenTag);
			else Surface.Tags.Remove(FrozenTag);
			Surface.SetWaveTime(Time, bFrozen); // Refresh the material immediately without rebuilding or clearing ripples.
		}
		UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study Time=%.4f Freeze=%d Caustics=%.3f Detail=%.3f Foam=%.3f Refraction=%.3f SSR=%d Trace=%d WaveHeight=%.3f Underwater=%d Obstacles=%d Hydro=%d"),
			Time, int32(bFrozen), Surface.Caustics, Surface.Detail, Surface.Foam, Surface.Refraction,
			int32(Surface.bSceneReflections), int32(Surface.bTraceRefraction), Surface.WaveHeight, int32(Surface.bUnderwater), int32(Grid.B > 0.f && Grid.A > .5f), int32(Surface.bHydrodynamics));
		UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study Speed=%.2f Absorption=%s Scattering=%s WavelengthScale=%.3f"), Surface.FlowSpeed,
			*Surface.Absorption.ToString(), *Surface.Scattering.ToString(), Surface.WavelengthScale);
	}

	static void Splash(ADreamWaterSurface& Surface, const TArray<FString>& Args)
	{
		float X, Y, Radius = 32.f, Strength = 4.f;
		if (Args.Num() < 3 || Args.Num() > 5 || !ReadNumber(Args[1], X) || !ReadNumber(Args[2], Y)
			|| (Args.Num() > 3 && !ReadNumber(Args[3], Radius)) || (Args.Num() > 4 && !ReadNumber(Args[4], Strength))
			|| Radius <= 0.f || Strength == 0.f)
		{
			UE_LOG(LogDreamWaterStudy, Warning, TEXT("DreamWater.Study splash WorldX WorldY [RadiusCm] [StrengthCm]"));
			return;
		}
		if (!Surface.SplashAt(FVector(X, Y, Origin.Z), Radius, Strength))
		{
			UE_LOG(LogDreamWaterStudy, Warning, TEXT("Water study cannot splash at %.2f %.2f"), X, Y);
			return;
		}
		UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study splash at %.2f %.2f requested radius=%.2f strength=%.2f"), X, Y, Radius, Strength);
	}

	static void Breeze(ADreamWaterSurface& Surface, const TArray<FString>& Args)
	{
		auto* Wind = UDreamWindSubsystem::Get(Surface.GetWorld());
		if (!Wind || !Wind->IsWindEnabled() || !Surface.Coast)
		{
			UE_LOG(LogDreamWaterStudy, Warning, TEXT("Enable DreamWind for the wind study"));
			return;
		}
		float P[7] = {};
		if (Args.Num() > 8) { return; }
		for (int32 I = 1; I < Args.Num(); ++I)
		{
			if (!ReadNumber(Args[I], P[I - 1])) { return; }
		}
		const FString Mode = Args[0].ToLower();
		if (Mode == TEXT("wind") && Args.Num() == 1) { Wind->ClearWindModifier(StudyTag); }
		else if (Mode == TEXT("wind") && Args.Num() == 3 && P[1] >= 0.f && P[1] <= 3500.f)
		{
			Wind->LockWind(StudyTag, FRotator(0., P[0], 0.).Vector(), P[1]);
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Breeze lock heading=%.1f speed=%.1f"), P[0], P[1]);
		}
		else if (Mode == TEXT("gust") && Args.Num() == 8 &&
			Surface.SweepWind(FVector2D(P[0], P[1]), FVector2D(P[2], P[3]), P[4], P[5], P[6]))
		{
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Breeze sweep speed=%.1f radius=%.1f duration=%.2f"), P[4], P[5], P[6]);
		}
		else if (Mode == TEXT("probe") && Args.Num() == 3)
		{
			const FVector At(P[0], P[1], Origin.Z);
			const auto C = Surface.Coast->SampleCoast(At);
			const auto V = Surface.SampleSurfaceWind(At);
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Breeze probe t=%.4f xy=%.0f,%.0f air=%.2f,%.2f bands=%.4f,%.4f,%.4f,%.4f z=%.3f gain=%.4f foam=%.4f spray=%d"),
				Surface.GetWaveTime(), P[0], P[1], V.X, V.Y, C.WindSea.X, C.WindSea.Y, C.WindSea.Z, C.WindSea.W,
				C.Swell.X, C.WaveFactor, C.Foam, Surface.GetSpindriftCount());
		}
		else { UE_LOG(LogDreamWaterStudy, Warning, TEXT("Study wind [yaw speed] | gust startX startY endX endY speed radius seconds | probe x y")); }
	}

	static void Boat(ADreamWaterSurface& Surface, const TArray<FString>& Args)
	{
		static const FName BoatTag(TEXT("DreamWater.StudyBoat"));
		UWorld* World = Surface.GetWorld();
		AActor* Old = nullptr;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->HasAnyFlags(RF_Transient) && It->ActorHasTag(StudyTag) && It->ActorHasTag(BoatTag))
			{
				Old = *It;
				break;
			}
		}
		if (Args.Num() == 2 && Args[1].Equals(TEXT("off"), ESearchCase::IgnoreCase))
		{
			if (Old) Old->Destroy();
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study boat off"));
			return;
		}
		if (Args.Num() == 2 && Args[1].Equals(TEXT("status"), ESearchCase::IgnoreCase))
		{
			const auto* Interaction = Old ? Old->FindComponentByClass<UDreamWaterInteractionComponent>() : nullptr;
			const auto* Hull = Old ? Cast<UBoxComponent>(Old->GetRootComponent()) : nullptr;
			if (!Hull || !Interaction)
			{
				UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study boat absent"));
				return;
			}
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study boat at %s speed=%.1f mass=%.1f immersion=%.3f splashes=%d"),
				*Old->GetActorLocation().ToString(), Hull->GetPhysicsLinearVelocity().Size2D(), Hull->GetMass(),
				Interaction->GetImmersion(), Interaction->GetSplashCount());
			const auto V = Interaction->GetHullWindVelocity();
			const auto Force = Interaction->GetHullWindForce();
			const auto L = Old->GetActorLocation();
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Breeze boat t=%.4f xyz=%.2f,%.2f,%.2f roll=%.3f air=%.2f,%.2f forceN=%.3f,%.3f spray=%d"),
				Surface.GetWaveTime(), L.X, L.Y, L.Z, Old->GetActorRotation().Roll, V.X, V.Y, Force.X, Force.Y, Surface.GetSpindriftCount());
			return;
		}
		float Speed = 0.f;
		const bool bWind = Args.Num() == 3 ? Args[2] == TEXT("1") : Surface.Coast && Surface.Coast->bLocalWind;
		if (Args.Num() > 3 || (Args.Num() == 3 && !bWind && Args[2] != TEXT("0"))
			|| (Args.Num() >= 2 && (!ReadNumber(Args[1], Speed) || Speed < 0.f || Speed > 800.f)))
		{
			UE_LOG(LogDreamWaterStudy, Warning, TEXT("DreamWater.Study boat [initial speed 0..800 cm/s [wind 0/1] | off | status]"));
			return;
		}
		const bool bRiver = Surface.IsA<ADreamWaterRiver>();
		FVector Place = bRiver ? FVector(1380., 2570., Origin.Z) : FVector(415., 6510., Origin.Z);
		const FRotator Facing(0., bRiver ? 84. : 261., 0.);
		FDreamWaterSample Water;
		UMaterialInterface* Material = Riverbed();
		if (!Material || !Surface.SampleWater(Place, Water))
		{
			UE_LOG(LogDreamWaterStudy, Warning, TEXT("Water study boat requires a valid study surface and material"));
			return;
		}
		Place.Z = Water.Height;
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), Place, Facing, SpawnParams());
		if (!IsValid(Actor)) return;
		Actor->Tags.Add(StudyTag);
		Actor->Tags.Add(BoatTag);

		// A unit-scale physics root keeps both the visual hull and the pontoon offsets in real centimetres.
		UBoxComponent* Hull = NewObject<UBoxComponent>(Actor, NAME_None, RF_Transient);
		Actor->SetRootComponent(Hull);
		Hull->SetMobility(EComponentMobility::Movable);
		Hull->SetHiddenInGame(true);
		Hull->SetCanEverAffectNavigation(false);
		Hull->InitBoxExtent(FVector(161., 59., 22.));
		Hull->SetGenerateOverlapEvents(false);
		Hull->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		Hull->SetCollisionObjectType(ECC_PhysicsBody);
		Hull->SetCollisionResponseToAllChannels(ECR_Ignore);
		Hull->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		Hull->SetWorldLocationAndRotation(Place, Facing, false, nullptr, ETeleportType::TeleportPhysics);
		Hull->RegisterComponent();
		Hull->SetSimulatePhysics(true);
		Hull->SetMassOverrideInKg(NAME_None, 102.f);
		Hull->SetLinearDamping(.05f);
		Hull->SetAngularDamping(2.2f);
		FLand Model(false);
		Model.Geo.ReferenceZ = float(Origin.Z + (bRiver ? SurfaceOffset(Place * .01) * 100. : 0.));
		Model.Skiff();
		if (!Actor->HasAuthority() || !Hull->IsSimulatingPhysics() || !Model.Geo.Attach(Actor, Material))
		{
			UE_LOG(LogDreamWaterStudy, Warning, TEXT("Water study boat could not create an active physics hull"));
			Actor->Destroy();
			return;
		}

		// Four half-immersed 23 cm spheres displace 102 kg in fresh water. Drive only the launch,
		// then let gravity, the current and point forces determine the motion and wake.
		auto* Buoyancy = NewObject<UDreamWaterInteractionComponent>(Actor, NAME_None, RF_Transient);
		Buoyancy->SetupAttachment(Hull);
		Buoyancy->bBuoyancy = true;
		// Compare identical water resistance even when the above-water profile is disabled.
		Buoyancy->bHullWind = bWind || (Surface.Coast && Surface.Coast->bLocalWind);
		if (!bWind) { Buoyancy->WindDragCoefficient = 0.f; }
		Buoyancy->LinearDrag = .7f;
		Buoyancy->QuadraticDrag = .065f;
		Buoyancy->SplashStrength = 6.f;
		Buoyancy->WakeSpacing = 18.f;
		Buoyancy->Pontoons.Reset();
		for (double X : { -108., 108. })
		{
			for (double Y : { -38., 38. })
			{
				FDreamWaterPontoon& Pontoon = Buoyancy->Pontoons.AddDefaulted_GetRef();
				Pontoon.Offset = FVector(X, Y, 0.);
				Pontoon.Radius = 23.f;
			}
		}
		Buoyancy->RegisterComponent();
		if (Old) Old->Destroy();
		Hull->SetPhysicsLinearVelocity(Facing.Vector() * Speed);
		UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study boat launched at %s initial speed=%.1f cm/s"), *Place.ToString(), Speed);
	}

	static void RunStudy(const TArray<FString>& Args, UWorld* World)
	{
		if (!World || World->bIsTearingDown || (World->WorldType != EWorldType::PIE && World->WorldType != EWorldType::Game)) return;
		const FString Mode = Args.IsEmpty() ? FString() : Args[0].ToLower();
		const bool bRiver = Mode == TEXT("river");
		const bool bBreeze = Mode == TEXT("wind") || Mode == TEXT("gust") || Mode == TEXT("probe");
		if (bBreeze || Mode == TEXT("set") || Mode == TEXT("splash") || Mode == TEXT("boat"))
		{
			for (TActorIterator<ADreamWaterSurface> It(World); It; ++It)
			{
				if (!It->HasAnyFlags(RF_Transient) || !It->ActorHasTag(StudyTag)) continue;
				if (bBreeze) Breeze(**It, Args);
				else if (Mode == TEXT("set")) Adjust(**It, Args);
				else if (Mode == TEXT("boat")) Boat(**It, Args);
				else Splash(**It, Args);
				return;
			}
			UE_LOG(LogDreamWaterStudy, Warning, TEXT("Create a water study first with DreamWater.Study lake or river"));
			return;
		}
		if (Mode == TEXT("clear") && Args.Num() == 1)
		{
			Clear(World);
			return;
		}
		if (Args.Num() != 1 || (!bRiver && Mode != TEXT("lake") && Mode != TEXT("windlake")))
		{
			UE_LOG(LogDreamWaterStudy, Display, TEXT("DreamWater.Study lake | river | clear | set [Key=Value ...] | splash WorldX WorldY [RadiusCm] [StrengthCm] | boat [SpeedCmPerSec | status | off]"));
			return;
		}
		UMaterialInterface* Material = Riverbed();
		if (!Material)
		{
			UE_LOG(LogDreamWaterStudy, Error, TEXT("Water study requires M_DreamRiverbed"));
			return;
		}
		Clear(World);
		const FActorSpawnParameters Params = SpawnParams();
		AActor* Set = World->SpawnActor<AActor>(AActor::StaticClass(), Origin, FRotator::ZeroRotator, Params);
		if (!IsValid(Set)) return;
		Set->Tags.Add(StudyTag);
		USceneComponent* Base = NewObject<USceneComponent>(Set, NAME_None, RF_Transient);
		Set->SetRootComponent(Base);
		Base->RegisterComponent();
		Base->SetWorldLocation(Origin);
		FLand Land(bRiver);
		if (!Land.Build(Set, Material) || !PlaceSurface(World, Params, Land, Mode == TEXT("windlake")))
		{
			UE_LOG(LogDreamWaterStudy, Error, TEXT("Could not build the %s water study"), *Mode);
			Clear(World);
			return;
		}
		UE_LOG(LogDreamWaterStudy, Display, TEXT("Water study %s ready at %s"), *Mode, *Origin.ToString());
	}

#include "DreamWaterJourney.inl"

	static FAutoConsoleCommandWithWorldAndArgs Command(
		TEXT("DreamWater.Study"),
		TEXT("DreamWater.Study lake | river | clear | set [Key=Value ...] | splash WorldX WorldY [RadiusCm] [StrengthCm] | boat [SpeedCmPerSec | status | off]. Wind study: windlake | wind [yaw speed] | gust x0 y0 x1 y1 speed radius duration | probe x y | boat speed [wind 0/1]. Use set WaveHeight=16 WavelengthScale=2.15 for open lake waves, or set Obstacles=0 or 1 to compare river flow. Transient game or PIE scenery at Z=12000."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunStudy));
}

#endif // WITH_EDITOR
