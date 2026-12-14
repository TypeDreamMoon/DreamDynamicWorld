// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterMesh.h"

#include "DreamWaterHydro.h"
#include "Components/SplineComponent.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"

namespace DreamWaterMesh
{
	// A single render section. Coarsen long straight runs before losing a bend or a width key.
	static constexpr int32 MaxVertices = 65536;
	static constexpr int32 MaxRows = 4097;
	static constexpr int32 MaxAcross = 512;
	static constexpr int32 BlockSize = 16;
	static constexpr double MaxSpan = 10000000.0;
	static constexpr double MinHalfWidth = 0.5;

	bool FGeometry::IsValid() const
	{
		return Bounds.IsValid && Rows.Num() >= 2 && Rows.Num() <= MaxRows && Across >= 2 && Across <= MaxAcross
			&& Rows.Num() * (Across + 1) <= MaxVertices && (!bRiver || Blocks.Num() == (Rows.Num() - 2) / BlockSize + 1)
			&& (ColumnPositions.IsEmpty() || (!bRiver && ColumnPositions.Num() == Across + 1));
	}

	static int32 EvenCells(double Size, double Spacing, int32 Limit)
	{
		return 2 * FMath::CeilToInt(FMath::Clamp(Size / (2.0 * Spacing), 1.0, double(Limit / 2)));
	}

	static double GridStep(double Length, double Width, double Spacing)
	{
		// Leave room for the end rows and rounding up to even tessellation.
		double Step = FMath::Max(Spacing, FMath::Sqrt(Length * Width / 64000.0));
		Step = FMath::Max(Step, Length / (MaxRows - 1));
		return FMath::Max(Step, Width / MaxAcross);
	}

	bool BuildSheet(FVector2D Extent, float Spacing, FGeometry& Out)
	{
		Out = FGeometry();
		if (Extent.ContainsNaN() || Extent.X < MinHalfWidth || Extent.Y < MinHalfWidth || Extent.GetAbsMax() > MaxSpan
			|| !FMath::IsFinite(Spacing) || Spacing <= 0.0f)
		{
			return false;
		}
		const double Step = GridStep(2.0 * Extent.X, 2.0 * Extent.Y, Spacing);
		const int32 Along = EvenCells(2.0 * Extent.X, Step, MaxRows - 1);
		Out.Across = EvenCells(2.0 * Extent.Y, Step, FMath::Min(MaxAcross, MaxVertices / (Along + 1) - 1));
		Out.Rows.Reserve(Along + 1);
		Out.Bounds = FBox(FVector(-Extent.X, -Extent.Y, 0.0), FVector(Extent.X, Extent.Y, 0.0));
		for (int32 I = 0; I <= Along; ++I)
		{
			const double Distance = 2.0 * Extent.X * (double(I) / Along);
			Out.Rows.Add(FRow{ FVector(Distance - Extent.X, 0.0, 0.0), FVector::RightVector, Extent.Y, Distance });
		}
		return true;
	}

	// The spline distance table includes world scale. Transform each sample into the surface frame first,
	// so the curve tolerance, 3D length, flow and bank limits all use the same units as the mesh.
	static void InterpolateProfile(FRow& Row, const FRow& A, const FRow& B, float Alpha)
	{
		Row.Depth = FMath::Lerp(A.Depth, B.Depth, Alpha);
		Row.SpeedScale = FMath::Lerp(A.SpeedScale, B.SpeedScale, Alpha);
		Row.Reflection = FMath::Lerp(A.Reflection, B.Reflection, Alpha);
		Row.GradeOffset = FMath::Lerp(A.GradeOffset, B.GradeOffset, Alpha);
		Row.WidthOverride = A.WidthOverride > 0.f || B.WidthOverride > 0.f
			? float(FMath::Lerp(A.HalfWidth, B.HalfWidth, double(Alpha))) : 0.f;
		Row.Key = A.Key;
	}

	static bool AtKey(const USplineComponent& Spline, const FTransform& Frame, float Key, double HalfWidth, FRow& Row)
	{
		Row.Center = Frame.TransformPosition(Spline.GetLocationAtSplineInputKey(Key, ESplineCoordinateSpace::Local));
		Row.Center.Z += Row.GradeOffset;
		Row.HalfWidth = Row.WidthOverride > 0.f ? Row.WidthOverride : HalfWidth * Spline.GetScaleAtSplineInputKey(Key).Y;
		return !Row.Center.ContainsNaN() && Row.Center.GetAbsMax() <= MaxSpan
			&& Row.HalfWidth >= MinHalfWidth && Row.HalfWidth <= MaxSpan;
	}

	static bool Flatten(const USplineComponent& Spline, const FTransform& Frame, double HalfWidth, double Tolerance,
		float First, float Last, const FRow& A, const FRow& B, int32 Depth, TArray<FRow>& Path)
	{
		// A midpoint alone misses the inflection of an S and the width variation through it.
		FRow Points[3];
		bool bSplit = false;
		for (int32 I = 0; I < 3; ++I)
		{
			const float T = (I + 1) * 0.25f;
			InterpolateProfile(Points[I], A, B, T);
			if (!AtKey(Spline, Frame, FMath::Lerp(First, Last, T), HalfWidth, Points[I]))
			{
				return false;
			}
			bSplit |= FVector::Dist(Points[I].Center, FMath::Lerp(A.Center, B.Center, double(T))) > Tolerance
				|| FMath::Abs(Points[I].HalfWidth - FMath::Lerp(A.HalfWidth, B.HalfWidth, double(T))) > Tolerance;
		}
		if (bSplit)
		{
			const float Middle = FMath::Lerp(First, Last, 0.5f);
			return Depth < 12 && Middle > First && Middle < Last
				&& Flatten(Spline, Frame, HalfWidth, Tolerance, First, Middle, A, Points[1], Depth + 1, Path)
				&& Flatten(Spline, Frame, HalfWidth, Tolerance, Middle, Last, Points[1], B, Depth + 1, Path);
		}
		const double Length = FVector::Dist(Path.Last().Center, B.Center);
		if (Length < 0.01)
		{
			return true; // repeated control point
		}
		const double Distance = Path.Last().Distance + Length;
		if (Distance > MaxSpan || Path.Num() >= MaxRows || FVector::Dist2D(Path.Last().Center, B.Center) < 0.01)
		{
			return false; // a vertical drop has no single height at a given XY
		}
		Path.Add(B);
		Path.Last().Distance = Distance;
		return true;
	}

	static FVector PathPoint(const TArray<FRow>& Rows, double Distance)
	{
		int32 A = 0, B = Rows.Num() - 1;
		while (B - A > 1)
		{
			const int32 Mid = (A + B) / 2;
			if (Rows[Mid].Distance < Distance)
			{
				A = Mid;
			}
			else
			{
				B = Mid;
			}
		}
		return FMath::Lerp(Rows[A].Center, Rows[B].Center, (Distance - Rows[A].Distance) / (Rows[B].Distance - Rows[A].Distance));
	}

	static bool FrameRows(TArray<FRow>& Rows, TArray<double>& Limits)
	{
		// Ease the section direction over a bank-sized neighbourhood. A linear corner should not pinch more
		// tightly just because the user asked for a finer grid. Never let the section turn back on either leg.
		const int32 Last = Rows.Num() - 1;
		for (int32 I = 0; I <= Last; ++I)
		{
			FRow& R = Rows[I];
			const FVector In = (R.Center - Rows[FMath::Max(0, I - 1)].Center).GetSafeNormal2D();
			const FVector Next = (Rows[FMath::Min(Last, I + 1)].Center - R.Center).GetSafeNormal2D();
			if (FVector::DotProduct(In, Next) < -0.9999)
			{
				return false;
			}
			FVector Along = (In + Next).GetSafeNormal2D();
			const double Reach = FMath::Min3(1.75 * R.HalfWidth, R.Distance, Rows.Last().Distance - R.Distance);
			if (Reach > 0.01)
			{
				const FVector Smooth = (PathPoint(Rows, R.Distance + Reach) - PathPoint(Rows, R.Distance - Reach)).GetSafeNormal2D();
				if (FVector::DotProduct(Smooth, In) > 0.25 && FVector::DotProduct(Smooth, Next) > 0.25)
				{
					Along = Smooth;
				}
			}
			R.Right = FVector(-Along.Y, Along.X, 0.0);
		}

		// Keep both ends of each section strictly in front of the previous one and behind the next. This
		// makes every strip convex in XY, including its subdivided cells on the inside of a bend.
		Limits.Init(MaxSpan, Rows.Num());
		for (int32 I = 1; I <= Last; ++I)
		{
			const FRow& A = Rows[I - 1];
			const FRow& B = Rows[I];
			const FVector2D Step(B.Center - A.Center);
			if ((Step | A.Flow()) <= 0.0 || (Step | B.Flow()) <= 0.0)
			{
				return false;
			}
			const double Turn = FMath::Abs(A.Flow() ^ B.Flow());
			if (Turn > 1.e-10)
			{
				Limits[I - 1] = FMath::Min(Limits[I - 1], 0.9 * (Step | B.Flow()) / Turn);
				Limits[I] = FMath::Min(Limits[I], 0.9 * (Step | A.Flow()) / Turn);
			}
		}
		return true;
	}

	static bool ApplyLimits(TArray<FRow>& Rows, TArray<double>& Limits)
	{
		// Feather only imposed limits along the path. Do not smooth an artist's authored width changes.
		for (int32 I = 1; I < Rows.Num(); ++I)
		{
			Limits[I] = FMath::Min(Limits[I], Limits[I - 1] + (Rows[I].Distance - Rows[I - 1].Distance) * 0.75);
		}
		for (int32 I = Rows.Num() - 1; I >= 0; --I)
		{
			if (I + 1 < Rows.Num())
			{
				Limits[I] = FMath::Min(Limits[I], Limits[I + 1] + (Rows[I + 1].Distance - Rows[I].Distance) * 0.75);
			}
			Rows[I].HalfWidth = FMath::Min(Rows[I].HalfWidth, Limits[I]);
			if (Rows[I].HalfWidth < MinHalfWidth)
			{
				return false;
			}
		}
		return true;
	}

	static void IndexBanks(FGeometry& G)
	{
		G.Blocks.Reset();
		G.Bounds = FBox(ForceInit);
		for (int32 I = 0; I + 1 < G.Rows.Num(); I += BlockSize)
		{
			FGeometry::FBlock& Block = G.Blocks.AddDefaulted_GetRef();
			const int32 End = FMath::Min(I + BlockSize, G.Rows.Num() - 1);
			for (int32 J = I; J <= End; ++J)
			{
				const FVector L = G.Rows[J].Point(-1.0), R = G.Rows[J].Point(1.0);
				Block.Left += FVector2D(L);
				Block.Right += FVector2D(R);
				G.Bounds += L;
				G.Bounds += R;
			}
			Block.Area = Block.Left + Block.Right;
		}
	}

	static double BankDistSq(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double T = FMath::Clamp(((P - A) | AB) / FMath::Max(AB.SizeSquared(), 1.e-16), 0.0, 1.0);
		return (P - (A + T * AB)).SizeSquared();
	}

	// Convex strip in counter-clockwise XY order. A separating edge suffices even for an oblique section.
	struct FStrip
	{
		FVector2D P[4];
		FBox2D Bounds;

		FStrip(const FRow& A, const FRow& B)
			: P{ FVector2D(A.Point(-1.0)), FVector2D(B.Point(-1.0)), FVector2D(B.Point(1.0)), FVector2D(A.Point(1.0)) }
			, Bounds(P, 4)
		{
		}

		bool Separates(const FStrip& Other) const
		{
			for (int32 I = 0; I < 4; ++I)
			{
				const FVector2D Edge = P[(I + 1) % 4] - P[I];
				bool bOutside = true;
				for (const FVector2D& Q : Other.P)
				{
					bOutside &= (Edge ^ (Q - P[I])) < 0.0;
				}
				if (bOutside)
				{
					return true;
				}
			}
			return false;
		}
	};

	static bool SeparateBends(FGeometry& G, TArray<double>& Limits)
	{
		// A meander may double back beside a different stretch. Only narrow the pairs that actually touch.
		// Tightening the end widths keeps every convex strip inside its previous footprint.
		bool bChanged = false;
		for (int32 I = 0; I + 3 < G.Rows.Num(); ++I)
		{
			const FStrip S(G.Rows[I], G.Rows[I + 1]);
			for (int32 K = (I + 2) / BlockSize; K < G.Blocks.Num(); ++K)
			{
				if (!S.Bounds.Intersect(G.Blocks[K].Area))
				{
					continue;
				}
				const int32 End = FMath::Min((K + 1) * BlockSize, G.Rows.Num() - 1);
				for (int32 J = FMath::Max(I + 2, K * BlockSize); J < End; ++J)
				{
					const FStrip T(G.Rows[J], G.Rows[J + 1]);
					if (!S.Bounds.Intersect(T.Bounds) || S.Separates(T) || T.Separates(S))
					{
						continue;
					}
					const FVector2D A(G.Rows[I].Center), B(G.Rows[I + 1].Center);
					const FVector2D C(G.Rows[J].Center), D(G.Rows[J + 1].Center);
					if (((B - A) ^ (C - A)) * ((B - A) ^ (D - A)) < 0.0 && ((D - C) ^ (A - C)) * ((D - C) ^ (B - C)) < 0.0)
					{
						return false; // crossing centre lines cannot describe a height field
					}
					const double GapSq = FMath::Min(FMath::Min(BankDistSq(A, C, D), BankDistSq(B, C, D)),
						FMath::Min(BankDistSq(C, A, B), BankDistSq(D, A, B)));
					const double Limit = 0.45 * FMath::Sqrt(GapSq);
					if (Limit < MinHalfWidth)
					{
						return false;
					}
					for (const int32 Index : { I, I + 1, J, J + 1 })
					{
						Limits[Index] = FMath::Min(Limits[Index], Limit);
					}
					bChanged = true;
				}
			}
		}
		if (bChanged)
		{
			if (!ApplyLimits(G.Rows, Limits))
			{
				return false;
			}
			IndexBanks(G);
		}
		return true;
	}

	bool BuildRiver(const USplineComponent& Spline, float Width, float Spacing, FGeometry& Out, const FTransform& PathToSurface,
		TConstArrayView<FDreamWaterSection> Sections)
	{
		Out = FGeometry();
		const int32 Count = Spline.GetNumberOfSplinePoints();
		if (Count < 2 || Count > MaxRows || Spline.IsClosedLoop() || !PathToSurface.IsValid()
			|| !FMath::IsFinite(Width) || Width <= 0.0f || !FMath::IsFinite(Spacing) || Spacing <= 0.0f)
		{
			return false;
		}
		TArray<FRow> Path;
		Path.Reserve(Count);
		const double Tolerance = FMath::Clamp(double(Spacing) * 0.04, 0.1, 4.0);
		const double HalfWidth = double(Width) * 0.5 * FMath::Abs(PathToSurface.GetScale3D().Y);
		auto Profile = [&](int32 Index, FRow& Row)
		{
			Row.Key = Index;
			if (Sections.IsValidIndex(Index))
			{
				const FDreamWaterSection& S = Sections[Index];
				if (!FMath::IsFinite(S.Depth) || !FMath::IsFinite(S.Elevation) || !FMath::IsFinite(S.Width)
					|| !FMath::IsFinite(S.SpeedScale) || !FMath::IsFinite(S.BankReflection)) { return false; }
				Row.Depth = FMath::Max(0.f, S.Depth);
				Row.SpeedScale = FMath::Clamp(S.SpeedScale, -8.f, 8.f);
				Row.Reflection = FMath::Clamp(S.BankReflection, 0.f, 1.f);
				Row.WidthOverride = float(FMath::Max(0.f, S.Width) * .5 * FMath::Abs(PathToSurface.GetScale3D().Y));
				Row.GradeOffset = S.Elevation;
			}
			return true;
		};
		float First = Spline.GetInputKeyValueAtSplinePoint(0);
		FRow A;
		if (!FMath::IsFinite(First) || !Profile(0, A) || !AtKey(Spline, PathToSurface, First, HalfWidth, A))
		{
			return false;
		}
		Path.Add(A);
		for (int32 I = 1; I < Count; ++I)
		{
			const float Last = Spline.GetInputKeyValueAtSplinePoint(I);
			FRow B;
			if (!FMath::IsFinite(Last) || Last <= First || Spline.GetSplinePointType(I - 1) == ESplinePointType::Constant
				|| !Profile(I, B) || !AtKey(Spline, PathToSurface, Last, HalfWidth, B)
				|| !Flatten(Spline, PathToSurface, HalfWidth, Tolerance, First, Last, A, B, 0, Path))
			{
				return false;
			}
			First = Last;
			A = B;
		}
		if (Path.Num() < 2)
		{
			return false;
		}
		double Widest = 0.0;
		for (const FRow& Row : Path)
		{
			Widest = FMath::Max(Widest, 2.0 * Row.HalfWidth);
		}
		FGeometry G;
		G.bRiver = true;
		const double Length = Path.Last().Distance;
		const double Step = FMath::Max(GridStep(Length, Widest, Spacing), Length / FMath::Max(1, MaxRows - Path.Num()));
		G.Rows.Reserve(Path.Num() + FMath::CeilToInt(Length / Step));
		G.Rows.Add(Path[0]);
		for (int32 I = 1; I < Path.Num(); ++I)
		{
			const FRow& Start = Path[I - 1];
			const FRow& End = Path[I];
			const int32 Parts = FMath::CeilToInt((End.Distance - Start.Distance) / Step);
			for (int32 J = 1; J < Parts; ++J)
			{
				const double T = double(J) / Parts;
				G.Rows.Add(FRow{ FMath::Lerp(Start.Center, End.Center, T), FVector::RightVector,
					FMath::Lerp(Start.HalfWidth, End.HalfWidth, T), FMath::Lerp(Start.Distance, End.Distance, T) });
				InterpolateProfile(G.Rows.Last(), Start, End, float(T));
			}
			G.Rows.Add(End);
		}
		TArray<double> Limits;
		if (G.Rows.Num() > MaxRows || !FrameRows(G.Rows, Limits) || !ApplyLimits(G.Rows, Limits))
		{
			return false;
		}
		G.Across = EvenCells(Widest, Step, FMath::Min(MaxAcross, MaxVertices / G.Rows.Num() - 1));
		for (const FRow& Row : G.Rows) { G.MaxDepth = FMath::Max(G.MaxDepth, Row.Depth); }
		IndexBanks(G);
		if (!SeparateBends(G, Limits) || !G.IsValid())
		{
			return false;
		}
		Out = MoveTemp(G);
		return true;
	}

	static double SideAt(const FGeometry& G, int32 Column)
	{
		return G.ColumnPositions.IsEmpty() ? (2.0 * Column) / G.Across - 1.0
			: G.ColumnPositions[Column] / G.Rows[0].HalfWidth;
	}

	static double EdgeDistance(const FGeometry& G, const FVector2D& P, double UpperBound)
	{
		if (!G.bRiver)
		{
			return FMath::Max(0.0, FMath::Min(G.Bounds.Max.X - FMath::Abs(P.X), G.Bounds.Max.Y - FMath::Abs(P.Y)));
		}

		// A tapered or curved bank can be closer than this row's lateral distance. Measure to line segments,
		// not just the row ends, and do not count the inlet/outlet as shore.
		double Best = UpperBound * UpperBound;
		for (int32 K = 0; K < G.Blocks.Num() && Best > 0.0; ++K)
		{
			const FGeometry::FBlock& Block = G.Blocks[K];
			for (int32 Bank : { -1, 1 })
			{
				const FBox2D& Box = Bank < 0 ? Block.Left : Block.Right;
				if (Box.ComputeSquaredDistanceToPoint(P) >= Best)
				{
					continue;
				}
				const int32 End = FMath::Min((K + 1) * BlockSize, G.Rows.Num() - 1);
				FVector2D A(G.Rows[K * BlockSize].Point(Bank));
				for (int32 I = K * BlockSize + 1; I <= End; ++I)
				{
					const FVector2D B(G.Rows[I].Point(Bank));
					Best = FMath::Min(Best, BankDistSq(P, A, B));
					A = B;
				}
			}
		}
		return FMath::Sqrt(Best);
	}

	static bool TriangleWeight(FVector2D P, FVector2D A, FVector2D B, FVector2D C, double& WeightA)
	{
		const double Det = (B - A) ^ (C - A);
		if (FMath::Abs(Det) < 1.e-12)
		{
			return false;
		}
		const double U = ((P - A) ^ (C - A)) / Det;
		const double V = ((B - A) ^ (P - A)) / Det;
		WeightA = 1.0 - U - V;
		return FMath::Min3(WeightA, U, V) >= -1.e-8;
	}

	bool Sample(const FGeometry& G, const FVector2D& P, double& OutHeight, FVector2D& OutDirection, double& OutEdge,
		FIntPoint* Cell, FCrossing* Crossing)
	{
		if (Crossing) { *Crossing = FCrossing(); }
		if (!G.IsValid() || P.ContainsNaN() || P.X < G.Bounds.Min.X || P.X > G.Bounds.Max.X || P.Y < G.Bounds.Min.Y || P.Y > G.Bounds.Max.Y)
		{
			return false;
		}
		if (!G.bRiver)
		{
			OutHeight = 0.0;
			OutDirection = FVector2D(1.0, 0.0);
			OutEdge = EdgeDistance(G, P, 0.0);
			if (Cell)
			{
				const int32 Along = G.Rows.Num() - 1;
				if (G.ColumnPositions.IsEmpty())
				{
					Cell->X = FMath::Clamp(int32((P.X / G.Bounds.Max.X + 1.) * 0.5 * Along), 0, Along - 1);
					Cell->Y = FMath::Clamp(int32((P.Y / G.Bounds.Max.Y + 1.) * 0.5 * G.Across), 0, G.Across - 1);
				}
				else
				{
					auto Find = [](double V, int32 End, auto Value)
					{
						int32 Start = 0;
						while (End - Start > 1)
						{
							const int32 Mid = (Start + End) / 2;
							if (Value(Mid) <= V) { Start = Mid; }
							else { End = Mid; }
						}
						return Start;
					};
					Cell->X = Find(P.X, Along, [&G](int32 I) { return G.Rows[I].Center.X; });
					Cell->Y = Find(P.Y, G.Across, [&G](int32 J) { return G.ColumnPositions[J]; });
				}
			}
			return true;
		}

		for (int32 K = 0; K < G.Blocks.Num(); ++K)
		{
			if (!G.Blocks[K].Area.IsInsideOrOn(P))
			{
				continue;
			}
			const int32 End = FMath::Min((K + 1) * BlockSize, G.Rows.Num() - 1);
			for (int32 I = K * BlockSize; I < End; ++I)
			{
				const FRow& R = G.Rows[I];
				const FRow& S = G.Rows[I + 1];
				if (((P - FVector2D(R.Center)) | R.Flow()) < -1.e-6 || ((P - FVector2D(S.Center)) | S.Flow()) > 1.e-6)
				{
					continue;
				}
				// Every longitudinal edge points downstream. Bisect to the two triangles under the query.
				int32 Lo = 0, Hi = G.Across;
				while (Hi - Lo > 1)
				{
					const int32 Mid = (Lo + Hi) / 2;
					const FVector2D A(R.Point(SideAt(G, Mid))), B(S.Point(SideAt(G, Mid)));
					if (((B - A) ^ (P - A)) >= 0.0)
					{
						Lo = Mid;
					}
					else
					{
						Hi = Mid;
					}
				}
				const FVector2D A(R.Point(SideAt(G, Lo))), C(R.Point(SideAt(G, Hi)));
				const FVector2D B(S.Point(SideAt(G, Lo))), D(S.Point(SideAt(G, Hi)));
				double T;
				if (TriangleWeight(P, A, D, B, T))
				{
					T = 1.0 - T;
				}
				else if (!TriangleWeight(P, D, A, C, T))
				{
					continue;
				}
				T = FMath::Clamp(T, 0.0, 1.0);
				OutHeight = FMath::Lerp(R.Center.Z, S.Center.Z, T);
				OutDirection = FMath::Lerp(R.Flow(), S.Flow(), T).GetSafeNormal();
				OutEdge = EdgeDistance(G, P, (P - FVector2D(R.Point(-1.0))).Size());
				if (Cell) { *Cell = FIntPoint(I, Lo); }
				if (Crossing)
				{
					const float Alpha = float(T);
					Crossing->Depth = FMath::Lerp(R.Depth, S.Depth, Alpha);
					Crossing->SpeedScale = FMath::Lerp(R.SpeedScale, S.SpeedScale, Alpha);
					Crossing->Reflection = FMath::Lerp(R.Reflection, S.Reflection, Alpha);
					Crossing->HalfWidth = float(FMath::Lerp(R.HalfWidth, S.HalfWidth, T));
					const FVector2D Mid(FMath::Lerp(R.Center, S.Center, T));
					Crossing->Side = FMath::Clamp(float((OutDirection ^ (P - Mid)) / Crossing->HalfWidth), -1.f, 1.f);
					Crossing->Along = float(FMath::Lerp(R.Distance, S.Distance, T));
					const double Run = FMath::Max(0.01, FVector::Dist2D(S.Center, R.Center));
					Crossing->Grade = float((R.Center.Z - S.Center.Z) / Run);
					Crossing->Narrowing = float((R.HalfWidth - S.HalfWidth) / Run);
				}
				return true;
			}
		}
		return false;
	}

	static bool UsesCrossDiagonal(const FGeometry& G, int32 I, int32 J)
	{
		return !G.bRiver && ((2 * I < G.Rows.Num() - 1) != (2 * J < G.Across));
	}

	bool TriangleAt(const FGeometry& G, const FVector2D& P, FTriangle& Out)
	{
		FIntPoint Cell;
		double Height, Edge;
		FVector2D Flow;
		if (!Sample(G, P, Height, Flow, Edge, &Cell)) { return false; }
		const FRow& R = G.Rows[Cell.X];
		const FRow& S = G.Rows[Cell.X + 1];
		const double Left = SideAt(G, Cell.Y), Right = SideAt(G, Cell.Y + 1);
		const FVector A = R.Point(Left), B = S.Point(Left), C = R.Point(Right), D = S.Point(Right);
		auto Try = [&](const FVector& V0, const FVector& V1, const FVector& V2)
		{
			const FVector2D U(V1 - V0), V(V2 - V0), Q = P - FVector2D(V0);
			const double Det = U ^ V;
			if (FMath::Abs(Det) < 1.e-12) { return false; }
			const double Y = (Q ^ V) / Det, Z = (U ^ Q) / Det;
			Out.Barycentric = FVector(1.0 - Y - Z, Y, Z);
			if (Out.Barycentric.GetMin() < -1.e-8) { return false; }
			Out.Corners[0] = V0;
			Out.Corners[1] = V1;
			Out.Corners[2] = V2;
			return true;
		};
		return UsesCrossDiagonal(G, Cell.X, Cell.Y) ? (Try(A, C, B) || Try(B, C, D)) : (Try(A, D, B) || Try(A, C, D));
	}

	UStaticMesh* MakeMesh(UObject* Outer, const FGeometry& G, int32 First, int32 Last, TConstArrayView<double> PreviewDistance)
	{
		if (Last == INDEX_NONE) { Last = G.Rows.Num() - 1; }
		if (!G.IsValid() || !IsInGameThread() || First < 0 || Last >= G.Rows.Num() || Last <= First
			|| (!PreviewDistance.IsEmpty() && PreviewDistance.Num() != G.Rows.Num()))
		{
			return nullptr;
		}
		const int32 Along = Last - First;
		const int32 Stride = G.Across + 1;
		const int32 Count = (Along + 1) * Stride;
		const int32 Cells = Along * G.Across;
		FMeshDescription Mesh;
		FStaticMeshAttributes Attributes(Mesh);
		Attributes.Register();
		Mesh.ReserveNewVertices(Count);
		Mesh.ReserveNewVertexInstances(Count);
		Mesh.ReserveNewEdges(3 * Cells + Along + G.Across);
		Mesh.ReserveNewTriangles(2 * Cells);
		Mesh.ReserveNewPolygons(2 * Cells);

		const FName Slot(TEXT("Water"));
		const FPolygonGroupID Group = Mesh.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
		auto Positions = Attributes.GetVertexPositions();
		auto Normals = Attributes.GetVertexInstanceNormals();
		auto Tangents = Attributes.GetVertexInstanceTangents();
		auto Signs = Attributes.GetVertexInstanceBinormalSigns();
		auto UVs = Attributes.GetVertexInstanceUVs();
		UVs.SetNumChannels(4);
		TArray<FVertexInstanceID> V;
		V.Reserve(Count);
		for (int32 I = First; I <= Last; ++I)
		{
			const FRow& Row = G.Rows[I];
			const FRow& Prev = G.Rows[FMath::Max(0, I - 1)];
			const FRow& Next = G.Rows[FMath::Min(G.Rows.Num() - 1, I + 1)];
			const double TextureU = PreviewDistance.IsEmpty() ? Row.Distance : PreviewDistance[I];
			for (int32 J = 0; J <= G.Across; ++J)
			{
				const double Side = SideAt(G, J);
				const FVector P = Row.Point(Side);
				// Use the actual slope on this side of the bend. Remove lateral drift as width changes.
				const FVector N = FVector::CrossProduct(Next.Point(Side) - Prev.Point(Side), Row.Right).GetSafeNormal();
				const FVector T = FVector::CrossProduct(Row.Right, N);
				const double Edge = EdgeDistance(G, FVector2D(P), Row.HalfWidth * (1.0 - FMath::Abs(Side)));
				const FVertexID Vertex = Mesh.CreateVertex();
				Positions[Vertex] = FVector3f(P);
				const FVertexInstanceID ID = Mesh.CreateVertexInstance(Vertex);
				V.Add(ID);
				Normals[ID] = FVector3f(N);
				Tangents[ID] = FVector3f(T);
				Signs[ID] = 1.0f;
				UVs.Set(ID, 0, FVector2f(float(TextureU * 0.01), float(Side * Row.HalfWidth * 0.01)));
				UVs.Set(ID, 1, FVector2f(float(Edge * 0.01), float(Side)));
				UVs.Set(ID, 2, FVector2f(Row.Flow()));
				UVs.Set(ID, 3, FVector2f(float(P.X * 0.01), float(P.Y * 0.01)));
			}
		}

		Mesh.SuspendPolygonGroupIndexing();
		for (int32 I = 0; I < Along; ++I)
		{
			for (int32 J = 0; J < G.Across; ++J)
			{
				const int32 A = I * Stride + J, B = A + Stride, C = A + 1, D = B + 1;
				// UE's front face is cross(edge2, edge1). On the sheet, run each corner's diagonal inward
				// so every shore triangle has an interior vertex. The river always uses AD as in Sample.
				if (UsesCrossDiagonal(G, First + I, J))
				{
					Mesh.CreateTriangle(Group, { V[A], V[C], V[B] });
					Mesh.CreateTriangle(Group, { V[B], V[C], V[D] });
				}
				else
				{
					Mesh.CreateTriangle(Group, { V[A], V[D], V[B] });
					Mesh.CreateTriangle(Group, { V[A], V[C], V[D] });
				}
			}
		}
		Mesh.ResumePolygonGroupIndexing();
		Mesh.BuildIndexers();

		auto* Result = NewObject<UStaticMesh>(Outer ? Outer : GetTransientPackage(), NAME_None, RF_Transient);
		Result->GetStaticMaterials().Emplace(nullptr, Slot);
		// A displaced render sheet has no collision. Chaos must not cook its triangles
		// after the fast mesh build has released the CPU index buffer.
		Result->CreateBodySetup();
		Result->GetBodySetup()->bNeverNeedsCookedCollisionData = true;
		// 250 cm, wind gain 1.65, crest sharpening up to 1.264 and a 25 cm interactive crest.
		const double Travel = G.ColumnPositions.IsEmpty() ? (G.bRiver ? 670.0 : 560.0) : 1800.0;
		Result->SetPositiveBoundsExtension(FVector(0.0, 0.0, Travel));
		Result->SetNegativeBoundsExtension(FVector(0.0, 0.0, Travel));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild = true;
		Params.bMarkPackageDirty = false;
		Params.bCommitMeshDescription = false;
		Params.bBuildSimpleCollision = false;
		// Long rivers need full precision both for phase and for local obstacles at cell boundaries.
		Params.PerLODOverrides.AddDefaulted_GetRef().bUseFullPrecisionUVs = true;
		const TArray<const FMeshDescription*> LODs{ &Mesh };
		return Result->BuildFromMeshDescriptions(LODs, Params) ? Result : nullptr;
	}
}
