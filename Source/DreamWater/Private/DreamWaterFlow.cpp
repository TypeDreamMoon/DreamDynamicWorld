// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterFlow.h"
#include "DreamWaterStats.h"
#include "Async/ParallelFor.h"
#include "DreamWaterCoastRuntime.h"
#include "Hash/xxhash.h"

#include "DreamWaterBody.h"
#include "DreamWaterCoast.h"
#include "DreamWaterShoreRelief.h"
#include "DreamWaterHydroTextures.h"
#include "DreamWaterMesh.h"
#include "DreamWaterSurface.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"

uint32 FDreamWaterBedGrid::ContentHash() const
{
	if (Depths.IsEmpty()) { return 0; }
	uint32 H = HashCombineFast(GetTypeHash(LocalMin), GetTypeHash(LocalMax));
	H = HashCombineFast(H, GetTypeHash(Reflection));
	H = HashCombineFast(H, GetTypeHash(Size));
	return HashCombineFast(H, GetTypeHash(FXxHash64::HashBuffer(Depths.GetData(), uint64(Depths.Num()) * sizeof(float))));
}

uint32 FDreamWaterChannel::BedSignature(const ADreamWaterSurface& Sheet)
{
	uint32 H = HashCombineFast(GetTypeHash(Sheet.WaterBody->Depth), Sheet.BedGrid.ContentHash());
	if (Sheet.Coast && (!Sheet.Coast->Shore.IsEmpty() || !Sheet.Coast->Pools.IsEmpty()))
	{
		H = HashCombineFast(H, DreamWater::Coast::InputHash(*Sheet.Coast, Sheet, false));
		// Editing small stones refreshes the pressure patches, without
		// erasing the coarser, slower ice, tide pool and sediment histories.
		if (!Sheet.Coast->Shore.IsEmpty() && !Sheet.Coast->ShoreDetails.IsEmpty())
		{
			H = HashCombineFast(H, GetTypeHash(Sheet.Coast->ShoreDetails.Num()));
			for (const FDreamWaterShoreDetail& Detail : Sheet.Coast->ShoreDetails)
			{
				H = HashCombineFast(H, GetTypeHash(Detail.Center));
				H = HashCombineFast(H, GetTypeHash(Detail.Radii));
				H = HashCombineFast(H, GetTypeHash(Detail.Rise));
			}
		}
	}
	return H;
}

bool FDreamWaterBedGrid::Sample(FVector2D XY, float& OutDepth) const
{
	if (Size.X < 2 || Size.Y < 2 || int64(Size.X) * Size.Y != Depths.Num() || LocalMin.ContainsNaN()
		|| LocalMax.ContainsNaN() || XY.ContainsNaN() || LocalMax.X <= LocalMin.X || LocalMax.Y <= LocalMin.Y
		|| XY.X < LocalMin.X || XY.X > LocalMax.X || XY.Y < LocalMin.Y || XY.Y > LocalMax.Y) { return false; }
	const FVector2D UV = (XY - LocalMin) / (LocalMax - LocalMin);
	const double X = UV.X * (Size.X - 1), Y = UV.Y * (Size.Y - 1);
	const int32 I = FMath::Min(Size.X - 2, int32(X)), J = FMath::Min(Size.Y - 2, int32(Y));
	const int32 A = J * Size.X + I, B = A + Size.X;
	const float Value = FMath::Lerp(FMath::Lerp(Depths[A], Depths[A + 1], float(X - I)),
		FMath::Lerp(Depths[B], Depths[B + 1], float(X - I)), float(Y - J));
	if (!FMath::IsFinite(Value)) { return false; }
	OutDepth = Value;
	return true;
}

namespace DreamWater::Flow
{
	// Rank by distance to the cell relative to the radius. Break ties geometrically so a reorder
	// in the details panel cannot change which four survive a crowded cell.
	static bool Before(const FLinearColor& A, const FLinearColor& B)
	{
		if (A.A != B.A) { return A.A < B.A; }
		if (A.R != B.R) { return A.R < B.R; }
		if (A.G != B.G) { return A.G < B.G; }
		return A.B > B.B;
	}

	static void Insert(FLinearColor* Cell, FLinearColor Candidate)
	{
		for (int32 I = 0; I < FDreamWaterFlowGrid::Slots; ++I)
		{
			if (Cell[I] == Candidate) { return; }
			if (Cell[I].B == 0.f) { Cell[I] = Candidate; return; }
			if (Before(Candidate, Cell[I])) { Swap(Candidate, Cell[I]); }
		}
	}
}

bool FDreamWaterFlowGrid::Build(TConstArrayView<FDreamWaterObstacle> Obstacles, const FBox& WaterBounds)
{
	*this = FDreamWaterFlowGrid();
	if (Obstacles.IsEmpty() || !WaterBounds.IsValid || WaterBounds.Min.ContainsNaN() || WaterBounds.Max.ContainsNaN())
	{
		return false;
	}

	// Mirror the six-radius shader cutoff in every direction. Reversing the current, moving the
	// actor or shifting the world origin does not require another bake.
	constexpr double Reach = 6.0;
	const FBox2D Water(FVector2D(WaterBounds.Min) * 0.01, FVector2D(WaterBounds.Max) * 0.01);
	FBox2D Area(ForceInit);
	double Largest = 0.0;
	TArray<FVector> Rocks;
	for (int32 I = 0; I < FMath::Min(Obstacles.Num(), MaxInputs); ++I)
	{
		const FDreamWaterObstacle& Rock = Obstacles[I];
		if (Rock.Center.ContainsNaN() || !FMath::IsFinite(Rock.Radius) || Rock.Radius < 1.f || Rock.Radius > 10000.f)
		{
			continue;
		}
		const FVector2D Center = Rock.Center * 0.01;
		const double Radius = Rock.Radius * 0.01;
		const double Range = Reach * Radius;
		const FBox2D Influence(Center - FVector2D(Range), Center + FVector2D(Range));
		if (!Water.Intersect(Influence) || Water.ComputeSquaredDistanceToPoint(Center) > Range * Range) { continue; }
		Area += Water.Overlap(Influence);
		Largest = FMath::Max(Largest, Radius);
		Rocks.Emplace(Center, Radius);
	}
	if (Rocks.IsEmpty() || !Area.bIsValid) { return false; }

	// One extra cell for padding. The side limit bounds the upload at 1 MiB and a quarter
	// of the largest radius keeps each candidate's loop below 50 x 50 cells.
	const double Step = FMath::Max3(0.5, Largest * 0.25, Area.GetSize().GetMax() / (MaxSide - 1));
	Cells.X = FMath::Min(MaxSide, 1 + FMath::CeilToInt(Area.GetSize().X / Step));
	Cells.Y = FMath::Min(MaxSide, 1 + FMath::CeilToInt(Area.GetSize().Y / Step));
	Mapping = FLinearColor(float(Area.Min.X - Step * 0.5), float(Area.Min.Y - Step * 0.5), float(1.0 / Step), 1.f);
	Pixels.SetNumZeroed(Cells.X * Cells.Y * Slots);

	// Reconstruct centres from the exact floats consumed by the shader.
	const FVector2D Min(Mapping.R, Mapping.G);
	const double CellSize = 1.0 / Mapping.B;
	for (const FVector& Rock : Rocks)
	{
		const FVector2D P(Rock);
		const double Range = Reach * Rock.Z;
		const FVector2D Low = (P - Min - FVector2D(Range)) * Mapping.B;
		const FVector2D High = (P - Min + FVector2D(Range)) * Mapping.B;
		const int32 X0 = FMath::Max(0, FMath::FloorToInt(Low.X)), X1 = FMath::Min(Cells.X - 1, FMath::FloorToInt(High.X));
		const int32 Y0 = FMath::Max(0, FMath::FloorToInt(Low.Y)), Y1 = FMath::Min(Cells.Y - 1, FMath::FloorToInt(High.Y));
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const FVector2D Corner = Min + FVector2D(X, Y) * CellSize;
				const FBox2D Box(Corner, Corner + FVector2D(CellSize));
				const double D2 = Box.ComputeSquaredDistanceToPoint(P);
				if (D2 > Range * Range) { continue; }
				const FVector2D Offset = P - Box.GetCenter();
				const float Rank = float(D2 / (Rock.Z * Rock.Z));
				DreamWater::Flow::Insert(&Pixels[(Y * Cells.X + X) * Slots],
					FLinearColor(float(Offset.X), float(Offset.Y), float(Rock.Z), Rank));
			}
		}
	}

	// Replace the build-time rank with the count on every lane. Empty cells stay all zero.
	for (int32 I = 0; I < Pixels.Num(); I += Slots)
	{
		int32 Count = 0;
		while (Count < Slots && Pixels[I + Count].B > 0.f) { ++Count; }
		for (int32 J = 0; J < Slots; ++J) { Pixels[I + J].A = float(Count); }
	}
	return true;
}

namespace DreamWater::Flow
{
	static float Finite(float Value, float Min, float Max)
	{
		return FMath::IsFinite(Value) ? FMath::Clamp(Value, Min, Max) : 0.f;
	}

	// The same pitch, grid coordinates and lanes used by the legacy flow shader. Relative to the
	// new incoming direction, a negative longitudinal velocity is a genuine turning pocket.
	static bool Deflect(const FDreamWaterFlowGrid& Bins, FVector2D Local, FVector2D Along, float Speed,
		FVector2D& RelativeVelocity, float& Rise, float& Foam, float& Bank)
	{
		if (Bins.Pixels.IsEmpty()) { return true; }
		const FVector2D P = (Local * .01 - FVector2D(Bins.Mapping.R, Bins.Mapping.G)) * Bins.Mapping.B;
		if (P.X < 0. || P.Y < 0. || P.X >= Bins.Cells.X || P.Y >= Bins.Cells.Y) { return true; }
		const int32 X = int32(P.X), Y = int32(P.Y);
		const FLinearColor* Cell = &Bins.Pixels[(Y * Bins.Cells.X + X) * FDreamWaterFlowGrid::Slots];
		const FVector2D Offset = (P - FVector2D(X + .5, Y + .5)) / Bins.Mapping.B;
		const int32 Count = FMath::Min(int32(Cell[0].A), FDreamWaterFlowGrid::Slots);
		for (int32 I = 0; I < Count; ++I)
		{
			const FLinearColor& Rock = Cell[I];
			const FVector2D Q = (Offset - FVector2D(Rock.R, Rock.G)) / Rock.B;
			const double R2 = Q.SizeSquared();
			if (R2 >= 36.) { continue; }
			if (R2 <= 1.) { Bank = 0.f; return false; }
			const float R = float(FMath::Sqrt(R2));
			Bank = FMath::Min(Bank, 100.f * Rock.B * (R - 1.f));
			if (Speed < .01f) { continue; }
			const float Fade = 1.f - FMath::SmoothStep(4.1f, 6.f, R);
			const float A = float(Q | Along), B = float(Along ^ Q);
			const FVector2D N(A / R, B / R);
			// Potential flow gives no through-wall velocity at r=1. A symmetric recirculation pair
			// closes the streamlines behind the cylinder, and dies away several radii downstream.
			const FVector2D Potential = (FVector2D(1., 0.) - 2. * N.X * N) / R2;
			const float Wake = FMath::SmoothStep(.65f, 1.35f, A) * (1.f - FMath::SmoothStep(2.4f, 4.9f, A));
			const float Core = Wake * FMath::Exp(-FMath::Square(B / .79f));
			const float Curl = Wake * FMath::Exp(-FMath::Square(B / 1.23f));
			const FVector2D Eddy(-1.12 * Core, Curl * B * .82 * (1.85f - A));
			RelativeVelocity += Fade * (Potential + Eddy);
			const float Head = (1.f - FMath::SmoothStep(-.8f, .28f, float(N.X))) * FMath::Exp(-FMath::Square((R - 1.2f) * 2.85f));
			const float Shoulder = (1.f - FMath::SmoothStep(1.02f, 2.1f, R)) * FMath::Abs(float(N.Y));
			const float Wave = FMath::Cos((A - 1.3f - FMath::Abs(B) * .55f) * 4.6f) * Curl;
			Rise += Fade * (.89f * Head - .24f * Shoulder + .19f * Wave);
			Foam = FMath::Max(Foam, Fade * FMath::Clamp(Head + .78f * Shoulder + .54f * Curl, 0.f, 1.f));
		}
		return true;
	}

	// A synchronous batch sees one wave phase and one published coast field.
	// The workers only read plain data. No actor, component or texture access.
	struct FReceiverView
	{
		const FDreamWaterCoastRuntime* Coast = nullptr;
		TConstArrayView<FDreamWaterShoreDetail> Details;
		TConstArrayView<FDetailProjection> DetailPoints;
		FTransform Frame = FTransform::Identity;
		FVector Origin = FVector::ZeroVector;
		FVector2D Velocity = FVector2D::ZeroVector;
		FVector4f Phase = FVector4f(0.f, 0.f, 0.f, 0.f);
		FVector2f Heading = FVector2f(1.f, 0.f);
		float Length = 0.f;
		float Level = 0.f;
		float Turbidity = 0.f;
		bool bMoves = false;
		bool bShelf = false;
		bool bBed = false;
	};

	// Intersect the same vertical line as QueryRestSurface. The probe's own
	// height must never move a sloping or rotated mouth sideways.
	struct FReceiver
	{
		FVector2D Velocity = FVector2D::ZeroVector;
		float Turbidity = 0.f;
		float Length = 0.f;
		float Top = 0.f;
		float Tide = 0.f;
		float Bed = 0.f;
		float Wave = 0.f;
		float Gap = 0.f;
		float Distance = FLT_MAX;
		bool bOwns = false;

		// Use the receiver's mean depth and live current, exactly as Source
		// does. The oscillatory crest affects ownership only in Resolve.
		// 两侧共用接收水体的静水深与实时回流，最后再叠加浪高判定归属。
		void Refine(TConstArrayView<FDreamWaterShoreDetail> Details, const FTransform& Frame,
			FVector2D Local, FIntPoint* OutRange = nullptr)
		{
			FDreamWaterHydroSample H;
			H.RestHeight = Top + Tide;
			H.BottomHeight = Bed;
			H.Velocity = Velocity;
			DreamWater::Strand::Apply(Details, Frame, Local, H, OutRange);
			Bed = H.BottomHeight;
			Velocity = H.Velocity;
		}

		void Resolve(float Edge, bool bShelf)
		{
			Gap = Bed - (Top + Tide + (bShelf ? Wave : 0.f));
			// A 1:5 taper turns vertical exposure into an along-bed blending
			// distance. On the zero-depth contour the receiver is still dry.
			Distance = FMath::Max(Edge, 5.f * Gap);
			bOwns = Edge <= 0.f && Gap < 0.f;
		}

		// False means the point is outside even the static reach. A dry point
		// inside that reach stays in the upload list: it can flood next frame.
		bool Read(const ADreamWaterSurface* Target, FVector At, float Reach, bool bRendering,
			FProjection* OutProjection = nullptr, TArray<FDetailProjection>* OutPoints = nullptr)
		{
			if (!Target) { return false; }
			const FTransform& Frame = Target->GetActorTransform();
			const FVector Normal = Frame.GetUnitAxis(EAxis::Z);
			const FVector Scale = Frame.GetScale3D();
			if (Scale.GetMin() <= UE_SMALL_NUMBER || FMath::Abs(Normal.Z * Scale.X * Scale.Y) <= UE_SMALL_NUMBER) { return false; }
			const FVector Delta = At - Frame.GetLocation();
			const double Elevation = -(Normal.X * Delta.X + Normal.Y * Delta.Y) / Normal.Z;
			At.Z = Frame.GetLocation().Z + Elevation;
			const FVector Local = Frame.InverseTransformPosition(At);
			const float Edge = float(FMath::Max((FMath::Abs(Local.X) - Target->Extent.X) * Scale.X,
				(FMath::Abs(Local.Y) - Target->Extent.Y) * Scale.Y));
			Length = FMath::Max(1.f, Finite(Reach, 1.f, 500000.f));
			if (Edge >= Length) { return false; }
			const float Level = Target->WaterBody->GetLevelOffset();
			const double Base = At.Z - (Target->WaterBody->bMoveOwner ? Level : 0.f);
			Top = float(Base + Level);
			const FVector2D P(FMath::Clamp(Local.X, -Target->Extent.X, Target->Extent.X),
				FMath::Clamp(Local.Y, -Target->Extent.Y, Target->Extent.Y));
			float Depth = Target->WaterBody->Depth;
			const bool bGrid = !Target->BedGrid.Depths.IsEmpty();
			if (bGrid) { Target->BedGrid.Sample(P, Depth); }
			const UDreamWaterCoastComponent* Coast = Target->Coast;
			const bool bShelf = bGrid || (Coast && (!Coast->Shore.IsEmpty() || !Coast->Pools.IsEmpty()));
			Tide = Coast ? Coast->WaterLevelOffset(At) : 0.f;
			// At the outer edge extrapolate the receiving bed from its nearest
			// column. Background waves keep their phase at the actual world XY.
			const FVector BedPoint = Edge > 0.f ? Frame.TransformPosition(FVector(P, 0.)) : At;
			Bed = float(Base - Depth) + (Coast ? Coast->BedOffset(BedPoint) : 0.f);
			if (OutProjection)
			{
				const float Profile = Coast ? DreamWater::Coast::ProfileOffset(*Coast, *Target, BedPoint) : 0.f;
				*OutProjection = {FVector2D(BedPoint), Elevation, Edge, Depth, Profile, INDEX_NONE};
			}
			if (bRendering || bShelf || Bed >= Top + Tide) { Wave = Target->BackgroundWave(At).X; }
			Velocity = FVector2D(Target->GetActorForwardVector()).GetSafeNormal() * Finite(Target->FlowSpeed, -2000.f, 2000.f)
				+ (Coast ? Coast->ReturnFlow(At) : FVector2D::ZeroVector);
			if (Coast && !Coast->Shore.IsEmpty() && !Coast->ShoreDetails.IsEmpty())
			{
				FIntPoint Range(INDEX_NONE, 0);
				// P is the projected local bed point, clamped at the rectangle.
				// Cache only affected cells, even when both links reach one texel.
				Refine(Coast->ShoreDetails, Frame, P, OutPoints ? &Range : nullptr);
				if (OutProjection && OutPoints && Range.Y > 0)
				{
					OutProjection->Detail = OutPoints->Add(FDetailProjection{P, Range});
				}
			}
			Turbidity = Target->WaterBody->GetTurbidity();
			Resolve(Edge, bShelf);
			return true;
		}

		void Refresh(const FReceiverView& V, const FProjection& P, FVector2D XY)
		{
			using namespace DreamWind::Hlsl;
			const FVector2D Delta = XY - FVector2D(V.Origin);
			const float2 Local(float(Delta.X), float(Delta.Y));
			const double Base = V.Origin.Z + P.Elevation - (V.bMoves ? V.Level : 0.f);
			Top = float(Base + V.Level);
			Length = V.Length;
			Turbidity = V.Turbidity;
			Velocity = V.Velocity;
			Wave = DWW_Swell(Local, float4(V.Phase.X, V.Phase.Y, V.Phase.Z, V.Phase.W), float2(V.Heading.X, V.Heading.Y)).x;
			float Offset = P.Profile;
			if (const FDreamWaterCoastRuntime* R = V.Coast)
			{
				const auto F = R->Foot(Delta);
				Tide = R->Ocean.B;
				if (!R->Pools.IsEmpty()) { Tide += F.Edge * R->Read(F, 1).B; }
				if (V.bBed)
				{
					const auto Sand = P.Edge > 0.f ? R->Foot(P.BedPoint - FVector2D(V.Origin)) : F;
					if (Sand.Edge > 0.f) { Offset += Sand.Edge * R->Read(Sand, 3).B; }
					if (F.Edge > 0.f)
					{
						const FLinearColor Drift = R->Read(F, 4);
						Velocity += FVector2D(Drift.B * F.Edge, Drift.A * F.Edge);
					}
				}
				const auto Swell = R->Evaluate(Delta, V.Phase.Z, F);
				Wave = Swell.Swell.x + Wave * Swell.WaveFactor;
			}
			Bed = float(Base - P.Depth) + Offset;
			if (P.Detail != INDEX_NONE && V.DetailPoints.IsValidIndex(P.Detail))
			{
				const auto& Point = V.DetailPoints[P.Detail];
				const FIntPoint Range = Point.Range;
				if (Range.X >= 0 && Range.Y > 0 && Range.X <= V.Details.Num() - Range.Y)
				{
					Refine(V.Details.Slice(Range.X, Range.Y), V.Frame, Point.Local);
				}
			}
			Resolve(P.Edge, V.bShelf);
		}
	};

	static bool Merge(const FReceiver& A, const FReceiver& B, bool bOutlet, bool bInlet,
		bool bIgnoreCoast, FDreamWaterHydroSample& Column, float* OutCoverage, float* OutLift, uint8* OutEnd)
	{
		if (!bOutlet && !bInlet) { return false; }
		const bool bStart = bInlet && (!bOutlet || (B.bOwns && !A.bOwns)
			|| (A.bOwns == B.bOwns && B.Distance * A.Length < A.Distance * B.Length));
		const FReceiver& To = bStart ? B : A;
		if (OutEnd) { *OutEnd = bStart ? 1 : 0; }
		if (OutCoverage)
		{
			// The shader rejects values below .5. Keep the two sides distinct
			// after conversion to half, including an exact rectangle boundary.
			const float Signed = (To.bOwns ? -1.f : 1.f) * FMath::Max(.125f, FMath::Abs(To.Distance));
			*OutCoverage = FMath::Min(*OutCoverage, FMath::Clamp(.5f + Signed * .003f, -1.f, 1.f));
		}
		Column.bOwnsColumn &= !To.bOwns;
		const float Weight = 1.f - FMath::SmoothStep(0.f, To.Length, To.Distance);
		const float ChannelDepth = Column.RestHeight - Column.BottomHeight;
		if (Weight <= 0.f || (To.Gap >= 0.f && ChannelDepth <= 0.f)) { return true; }
		Column.Mix = bStart ? -Weight : Weight;
		// A stranded receiver's land cannot plug a flowing channel. Let the
		// river shoal towards the *wet* contour, retaining a sub-centimetre
		// film on the last dry sample so exactly one column stays queryable.
		const float Bed = To.Gap < 0.f ? To.Bed : To.Top + To.Tide + To.Wave
			- FMath::Min(ChannelDepth, To.Gap + .125f);
		Column.RestHeight = FMath::Lerp(Column.RestHeight, To.Top + (bIgnoreCoast ? 0.f : To.Tide), Weight);
		Column.BottomHeight = FMath::Lerp(Column.BottomHeight, Bed, Weight);
		Column.Velocity = FMath::Lerp(Column.Velocity, To.Velocity, double(Weight));
		Column.Turbidity = FMath::Lerp(Column.Turbidity, To.Turbidity, Weight);
		Column.Whitewater *= 1.f - Weight;
		Column.WaveFactor *= 1.f - Weight;
		if (OutLift) { *OutLift = Weight * (To.Tide + To.Wave); }
		return true;
	}

	static bool Join(const ADreamWaterSurface* Outlet, const ADreamWaterSurface* Inlet, float OutletLength,
		float InletLength, FVector Position, bool bIgnoreCoast, FDreamWaterHydroSample& Column,
		float* OutCoverage, float* OutLift = nullptr, uint8* OutEnd = nullptr,
		TArray<FProjection>* Cache = nullptr, int32* Indices = nullptr, TArray<FDetailProjection>* Points = nullptr)
	{
		if (!Outlet && !Inlet) { return false; }
		FReceiver A, B;
		FProjection P, Q;
		const bool bOutlet = A.Read(Outlet, Position, OutletLength, OutLift != nullptr, Cache ? &P : nullptr, Points);
		const bool bInlet = B.Read(Inlet, Position, InletLength, OutLift != nullptr, Cache ? &Q : nullptr, Points);
		if (Cache)
		{
			if (bOutlet) { Indices[0] = Cache->Add(P); }
			if (bInlet) { Indices[1] = Cache->Add(Q); }
		}
		return Merge(A, B, bOutlet, bInlet, bIgnoreCoast, Column, OutCoverage, OutLift, OutEnd);
	}
}

const ADreamWaterSurface* FDreamWaterChannel::Receiver(const ADreamWaterSurface& Water, bool bInlet)
{
	const ADreamWaterRiver* River = Cast<ADreamWaterRiver>(&Water);
	const ADreamWaterSurface* Target = bInlet ? (River ? River->InletTarget.Get() : nullptr) : Water.ConfluenceTarget.Get();
	return IsValid(Target) && Target != &Water && Target->GetWorld() == Water.GetWorld()
		&& !Target->IsActorBeingDestroyed() && !Target->IsA<ADreamWaterRiver>() && Target->GetRestGeometry()
		&& Target->HasWater() ? Target : nullptr;
}

void FDreamWaterChannel::Invalidate()
{
	bReady = false;
	Mapping = FLinearColor::Transparent;
	Bins = FDreamWaterFlowGrid();
	Projections.Reset();
	DetailPoints.Reset();
	Mouths.Reset();
	Guards.Reset();
}

void FDreamWaterChannel::Prepare(const ADreamWaterSurface& Water)
{
	const ADreamWaterRiver* River = Cast<ADreamWaterRiver>(&Water);
	if (River && River->GetRestGeometry()) { Bins.Build(River->FlowObstacles, River->GetRestGeometry()->Bounds); }
}

bool FDreamWaterChannel::Source(const ADreamWaterSurface& Water, FVector Position, FDreamWaterHydroSample& Column,
	bool bIgnoreCoast, double* OutBase, float* OutCoverage) const
{
	using namespace DreamWater::Flow;
	Column = FDreamWaterHydroSample();
	DreamWaterMesh::FCrossing Cross;
	double Base, Edge;
	FVector2D Direction;
	if (!Water.HasWater() || !Water.QueryRestSurface(Position, Base, Direction, Edge, &Cross)) { return false; }
	const float Offset = Water.WaterBody->GetLevelOffset();
	if (OutBase) { *OutBase = Base + Offset; }
	if (OutCoverage) { *OutCoverage = 1.f; }
	const ADreamWaterRiver* River = Cast<ADreamWaterRiver>(&Water);
	const float Shoaling = River ? Finite(River->BankShoaling, 0.f, 1.f) : 0.f;
	// Sample profile, grid and local marks at the same projected bed point
	// as FReceiver::Read. Camera or pontoon Z must not shift a tilted seam.
	const FVector BedPoint(Position.X, Position.Y, Base + (Water.WaterBody->bMoveOwner ? Offset : 0.f));
	float Depth = DreamWaterMesh::BedDepth(Cross, Water.WaterBody->Depth, Shoaling);
	if (!Water.BedGrid.Depths.IsEmpty())
	{
		const FVector P = Water.GetActorTransform().InverseTransformPosition(BedPoint);
		if (Water.BedGrid.Sample(FVector2D(P), Depth)) { Cross.Reflection = Finite(Water.BedGrid.Reflection, 0.f, 1.f); }
	}
	Column.RestHeight = float(Base + Offset);
	Column.BottomHeight = float(Base - Depth);
	Column.DistanceToBank = float(FMath::Max(0., Edge));
	Column.BankReflection = Cross.Reflection;
	Column.Turbidity = Water.WaterBody->GetTurbidity();
	const float Rate = Finite(Water.FlowSpeed * Cross.SpeedScale, -2000.f, 2000.f);
	Column.Velocity = Direction * Rate;
	if (River && Water.bHydrodynamics)
	{
		const float Sign = Rate < 0.f ? -1.f : 1.f;
		const float RefWidth = FMath::Max(1.f, River->Width * .5f);
		const float CentreDepth = Cross.Depth > .1f ? Cross.Depth : Water.WaterBody->Depth;
		const float Area = FMath::Max(1.f, Cross.HalfWidth * FMath::Max(1.f, CentreDepth + Offset));
		// A moderated continuity law lets artists still prescribe speed at each key. Smooth
		// transitions remove the artificial velocity jump a rectangular bed would have at the bank.
		const float Capacity = FMath::Clamp(FMath::Sqrt(RefWidth * FMath::Max(1.f, Water.WaterBody->Depth) / Area), .62f, 1.85f);
		const float CrossFlow = (1.12f - .52f * Cross.Side * Cross.Side) * FMath::SmoothStep(0.f, 19.f, Column.DistanceToBank);
		const float Speed = FMath::Min(2000.f, FMath::Abs(Rate) * Capacity * CrossFlow);
		const FVector2D Along = Direction * Sign;
		const FVector2D Across(-Along.Y, Along.X);
		FVector2D Relative(1., -Cross.Side * FMath::Clamp(Cross.Narrowing, -.38f, .38f));
		float Head = 0.f, Foam = 0.f;
		const FTransform& Frame = Water.GetActorTransform();
		const FVector2D Local(Frame.InverseTransformPosition(FVector(Position.X, Position.Y, Base)));
		const FVector2D Tangent = FVector2D(Frame.InverseTransformVector(FVector(Along, 0.))).GetSafeNormal();
		if (!Deflect(Bins, Local, Tangent, Speed, Relative, Head, Foam, Column.DistanceToBank))
		{
			Column.bDry = true;
			Column.Velocity = FVector2D::ZeroVector;
			if (OutCoverage) { *OutCoverage = 0.f; }
			if (!OutBase) { return false; }
		}
		else
		{
			Column.Velocity = (Along * Relative.X + Across * Relative.Y) * Speed;
		}
		// The local Froude number gates standing hydraulic crests. The head is proportional to
		// kinetic energy, not to wave time. Reversing the water moves the upstream ridge with it.
		const float D = FMath::Max(1.f, Depth + Offset);
		const float Fr = Speed / FMath::Sqrt(980.f * D);
		const float Rough = FMath::SmoothStep(.23f, 1.12f, Fr);
		const float Chute = FMath::SmoothStep(.009f, .14f, Sign * Cross.Grade + .16f * FMath::Abs(Cross.Narrowing));
		const float Strength = Finite(Water.Rapids, 0.f, 2.f) * FMath::SmoothStep(10.f, 155.f, Speed);
		float Standing = 0.f;
		if (Strength > 0.f && (Rough > 0.f || Chute > 0.f))
		{
			// Short, intersecting hydraulic ridges are locked to the bed. Signed
			// metres across the channel keep the scale independent of the width.
			// The shared deflection bends the crest as it approaches a boulder.
			const float S = Cross.Along * (.01f * Sign);
			const float Y = Cross.Side * (Cross.HalfWidth * .01f);
			const float Bend = .98f * FMath::Sin(.52f * S + 1.46f * Y)
				+ .82f * FMath::Sin(.93f * S - .84f * Y + 1.39f)
				+ .74f * FMath::Square(Cross.Side) + .85f * FMath::Clamp(1.f - float(Relative.X), -.7f, 1.f);
			const float OffsetY = Y + .56f * FMath::Clamp(float(Relative.Y), -.8f, .8f);
			Standing = .50f * FMath::Cos(3.66f * S + 1.18f * OffsetY + Bend + .65f)
				+ .32f * FMath::Cos(4.61f * S - 1.83f * OffsetY - .57f * Bend + 2.39f)
				+ .18f * FMath::Cos(6.12f * S + 2.18f * OffsetY + .41f * Bend - .42f);
		}
		const float Ridge = (.24f * Rough + .36f * Chute) * Standing;
		const float Energy = FMath::Min3(39.f, .33f * D, .61f * Speed * Speed / 1960.f);
		Column.RestHeight += FMath::Clamp(Strength * Energy * (Head + Ridge), -.41f * D, 62.f);
		Column.Whitewater = FMath::Clamp(Strength * (Foam + (.54f + .43f * Standing) * (.79f * Rough + .68f * Chute)), 0.f, 1.f);
		Column.WaveFactor = FMath::SmoothStep(0.f, 37.f, D);
	}
	if (!bIgnoreCoast && Water.Coast)
	{
		Column.RestHeight += Water.Coast->WaterLevelOffset(Position);
		Column.BottomHeight += Water.Coast->BedOffset(BedPoint);
		Column.Velocity += Water.Coast->ReturnFlow(Position);
		if (!Water.Coast->Shore.IsEmpty())
		{
			Column.BankReflection = Water.Coast->ShoreReflection(BedPoint);
			if (!Water.Coast->ShoreDetails.IsEmpty())
			{
				const FTransform& Transform = Water.GetActorTransform();
				const FVector2D P(Transform.InverseTransformPosition(BedPoint));
				DreamWater::Strand::Apply(Water.Coast->ShoreDetails, Transform, P, Column);
			}
		}
	}
	Column.bOwnsColumn = !Column.bDry;
	return true;
}

bool FDreamWaterChannel::Evaluate(const ADreamWaterSurface& Water, FVector Position, FDreamWaterHydroSample& Column,
	bool bIgnoreCoast, double* OutBase, float* OutCoverage) const
{
	if (!Source(Water, Position, Column, bIgnoreCoast, OutBase, OutCoverage)) { return false; }
	if (Column.bOwnsColumn)
	{
		const ADreamWaterRiver* River = Cast<ADreamWaterRiver>(&Water);
		const ADreamWaterSurface* Outlet = Water.ConfluenceTarget ? Receiver(Water, false) : nullptr;
		const ADreamWaterSurface* Inlet = River && River->InletTarget ? Receiver(Water, true) : nullptr;
		DreamWater::Flow::Join(Outlet, Inlet, Water.ConfluenceLength, River ? River->InletLength : 0.f, Position,
			bIgnoreCoast, Column, OutCoverage);
	}
	const float WetDepth = Column.RestHeight - Column.BottomHeight;
	Column.WaveSpeed = FMath::Sqrt(980.f * FMath::Max(0.f, WetDepth));
	return Column.bOwnsColumn && WetDepth > 0.f;
}

void FDreamWaterChannel::Rasterize(const ADreamWaterSurface& Water, TObjectPtr<UTexture2D>& Texture)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, ChannelRaster);
	const ADreamWaterRiver* River = Cast<ADreamWaterRiver>(&Water);
	const ADreamWaterSurface* Outlet = Receiver(Water, false);
	const ADreamWaterSurface* Inlet = Receiver(Water, true);
	if ((!River || (!Water.bHydrodynamics && River->Sections.IsEmpty() && !River->bSampleBed)) && !Outlet && !Inlet
		&& Water.BedGrid.Depths.IsEmpty())
	{
		if (!River && Water.Coast && (!Water.Coast->Shore.IsEmpty() || !Water.Coast->Pools.IsEmpty()))
		{
			RasterizeShore(Water, Texture);
			return;
		}
		Mapping = FLinearColor::Transparent;
		bReady = false;
		return;
	}
	const FTransform Frame = Water.GetActorTransform();
	uint32 Stamp = 0;
	auto Add = [&Stamp](auto V) { Stamp = HashCombineFast(Stamp, GetTypeHash(V)); };
	auto Track = [&Add](const ADreamWaterSurface* Sheet)
	{
		Add(Sheet);
		if (!Sheet) { return; }
		// Invalidate both the owner and its links on bathymetry edits.
		// A changing receiver level, sand layer or flow stays incremental.
		Add(BedSignature(*Sheet));
		Add(FVector2D(Sheet->GetActorLocation()));
		Add(Sheet->GetActorQuat());
		Add(Sheet->GetActorScale3D());
		Add(Sheet->Extent);
	};
	Track(&Water);
	Track(Outlet);
	Track(Inlet);
	Add(Water.GetActorLocation().Z);
	Add(Water.FlowSpeed);
	Add(FMath::RoundToInt(Water.WaterBody->GetLevelOffset() * 4.f));
	Add(Water.Rapids);
	Add(uint32(Water.bHydrodynamics));
	Add(Water.ConfluenceLength);
	if (River) { Add(River->InletLength); Add(River->BankShoaling); }
	const float OriginZ = float(Water.GetActorLocation().Z) + (Water.WaterBody->bMoveOwner ? 0.f : Water.WaterBody->GetLevelOffset());
	const bool bRebuild = !bReady || Mapping.B < 0.f || Revision != Stamp;
	auto Flow = [](const FDreamWaterHydroSample& Column, float Base, float Lift)
	{
		return FFloat16Color(FLinearColor(float(Column.Velocity.X), float(Column.Velocity.Y),
			Column.RestHeight - Base + Lift, Column.Whitewater));
	};
	auto Blend = [OriginZ](const FDreamWaterHydroSample& Column, float Cover)
	{
		return FFloat16Color(FLinearColor(Column.Mix, FMath::Clamp(OriginZ - Column.BottomHeight, -60000.f, 60000.f),
			Cover, Column.WaveFactor));
	};
	if (bRebuild)
	{
		Revision = Stamp;
		Projections.Reset();
		DetailPoints.Reset();
		Mouths.Reset();
		Guards.Reset();
		const FBox Bounds = Water.GetRestGeometry()->Bounds.TransformBy(Frame);
		const FVector2D Span(Bounds.GetSize());
		const double Pitch = FMath::Max(12., Span.GetMax() / 380.);
		Size = FIntPoint(4 + FMath::CeilToInt(Span.X / Pitch), 4 + FMath::CeilToInt(Span.Y / Pitch));
		const FVector2D Corner = FVector2D(Bounds.Min) - FVector2D(1.5 * Pitch);
		Mapping = FLinearColor(float(Corner.X), float(Corner.Y), float(1. / (Pitch * Size.X)), float(1. / (Pitch * Size.Y)));
		const int32 Panel = Size.X * Size.Y;
		Pixels.SetNumUninitialized(2 * Panel);
		const FFloat16Color DefaultFlow(FLinearColor(0, 0, 0, 0)), DefaultMix(FLinearColor(0, 60000, 1, 1));
		const bool bProfile = Water.Coast && (!Water.Coast->Shore.IsEmpty() || !Water.Coast->Pools.IsEmpty());
		TBitArray<> Valid(false, Panel);
		TArray<int32> Owner;
		if (Outlet || Inlet) { Owner.Init(INDEX_NONE, Panel); }
		for (int32 Y = 0; Y < Size.Y; ++Y)
		{
			for (int32 X = 0; X < Size.X; ++X)
			{
				const int32 I = Y * Size.X + X;
				const FVector2D P = Corner + FVector2D(X + .5, Y + .5) * Pitch;
				const FVector At(P, Frame.GetTranslation().Z);
				FDreamWaterHydroSample Column;
				double Base = 0.;
				float Cover = 1.f;
				if (!Source(Water, At, Column, true, &Base, &Cover))
				{
					Pixels[I] = DefaultFlow;
					Pixels[Panel + I] = DefaultMix;
					continue;
				}
				Valid[I] = true;
				// The authored shoreline replaces the grid under it. Never
				// pre-clip an actual channel with an obsolete grid elevation.
				if (bProfile) { Column.BottomHeight += Water.Coast->BedOffset(At); }
				const FDreamWaterHydroSample Original = Column;
				float Lift = 0.f;
				uint8 End = 0;
				int32 Reach[2] = {INDEX_NONE, INDEX_NONE};
				if (Column.bOwnsColumn && DreamWater::Flow::Join(Outlet, Inlet, Water.ConfluenceLength,
					River ? River->InletLength : 0.f, FVector(P, OriginZ), true, Column, &Cover, &Lift, &End, &Projections, Reach, &DetailPoints))
				{
					Owner[I] = Mouths.Add(FMouth{I, P, Original, float(Base), End, {Reach[0], Reach[1]}});
				}
				Pixels[I] = Flow(Column, float(Base), Lift);
				Pixels[Panel + I] = Blend(Column, Cover);
			}
		}
		// Extend both panels by one texel. Retain the same copy relationship
		// at moving mouths so a high-tide halo cannot survive the ebb.
		for (int32 I = 0; I < Panel; ++I)
		{
			if (!Valid[I]) { continue; }
			for (int32 Offset : { -1, 1, -Size.X, Size.X, -Size.X - 1, -Size.X + 1, Size.X - 1, Size.X + 1 })
			{
				const int32 J = I + Offset;
				if (J < 0 || J >= Panel || Valid[J]) { continue; }
				Pixels[J] = Pixels[I];
				Pixels[J + Panel] = Pixels[I + Panel];
				if (!Owner.IsEmpty()) { Owner[J] = Owner[I]; }
			}
		}
		if (!Mouths.IsEmpty())
		{
			for (int32 J = 0; J < Panel; ++J)
			{
				if (Valid[J] || Owner[J] == INDEX_NONE) { continue; }
				const FMouth& M = Mouths[Owner[J]];
				Guards.Add(FGuard{J, M.Index, M.End});
			}
		}
		bReady = DreamWater::Hydro::Upload(Texture, FIntPoint(Size.X, 2 * Size.Y), Pixels);
		return;
	}

	if (Mouths.IsEmpty()) { return; }
	CSV_SCOPED_TIMING_STAT(DreamWater, MouthBlend);
	CSV_CUSTOM_STAT(DreamWater, MouthCells, Mouths.Num(), ECsvCustomStatOp::Accumulate);
	// A tide can change ownership at either end. Re-read the current bed
	// erosion, waves, wetness and velocity, even for previously hidden cells.
	auto Capture = [this](const ADreamWaterSurface* Sheet, float Length)
	{
		DreamWater::Flow::FReceiverView View;
		if (!Sheet) { return View; }
		View.Origin = Sheet->GetActorLocation();
		View.Level = Sheet->WaterBody->GetLevelOffset();
		View.bMoves = Sheet->WaterBody->bMoveOwner;
		View.Turbidity = Sheet->WaterBody->GetTurbidity();
		View.Velocity = FVector2D(Sheet->GetActorForwardVector()).GetSafeNormal()
			* DreamWater::Flow::Finite(Sheet->FlowSpeed, -2000.f, 2000.f);
		View.Length = FMath::Max(1.f, DreamWater::Flow::Finite(Length, 1.f, 500000.f));
		const UDreamWaterCoastComponent* Shore = Sheet->Coast;
		View.Coast = Shore ? Shore->Runtime.Get() : nullptr;
		if (!DetailPoints.IsEmpty() && Shore && !Shore->Shore.IsEmpty() && !Shore->ShoreDetails.IsEmpty())
		{
			// The arrays outlive this blocking ParallelFor. No pointers to an
			// actor or a resizable array are retained between updates.
			View.Frame = Sheet->GetActorTransform();
			View.Details = Shore->ShoreDetails;
			View.DetailPoints = DetailPoints;
		}
		const bool bProfile = Shore && (!Shore->Shore.IsEmpty() || !Shore->Pools.IsEmpty());
		View.bBed = bProfile || (View.Coast && View.Coast->bGrid);
		View.bShelf = bProfile || !Sheet->BedGrid.Depths.IsEmpty();
		CaptureWaves(*Sheet, View.Phase, View.Heading);
		return View;
	};
	const auto OutletView = Capture(Outlet, Water.ConfluenceLength);
	const auto InletView = Capture(Inlet, River ? River->InletLength : 0.f);

	// Cells in Mouths have unique destination indices. Each batch keeps its
	// own dirty bounds. Only after all writes finish do we extend the borders.
	const int32 Panel = Size.X * Size.Y;
	struct FDamage { FIntRect Rects[2][2]; };
	constexpr int32 MaxBatches = 32;
	const int32 Batches = FMath::Min(MaxBatches, FMath::DivideAndRoundUp(Mouths.Num(), 1024));
	FDamage Damage[MaxBatches];
	auto Write = [&](FDamage& Out, int32 Index, int32 Lane, uint8 End, const FFloat16Color& Next)
	{
		FFloat16Color& Previous = Pixels[Index + Lane * Panel];
		if (FMemory::Memcmp(&Previous, &Next, sizeof(Next)) == 0) { return; }
		Previous = Next;
		FIntRect& Rect = Out.Rects[End][Lane];
		const int32 X = Index % Size.X, Y = Index / Size.X + Lane * Size.Y;
		Rect.Min.X = FMath::Min(Rect.Min.X, X);
		Rect.Max.X = FMath::Max(Rect.Max.X, X + 1);
		Rect.Min.Y = FMath::Min(Rect.Min.Y, Y);
		Rect.Max.Y = FMath::Max(Rect.Max.Y, Y + 1);
	};
	auto Update = [&](int32 Batch)
	{
		FDamage& Out = Damage[Batch];
		for (auto& Pair : Out.Rects)
		{
			for (FIntRect& Rect : Pair) { Rect = FIntRect(Size.X, Size.Y * 2, 0, 0); }
		}
		const int32 Stop = Mouths.Num() * (Batch + 1) / Batches;
		for (int32 N = Mouths.Num() * Batch / Batches; N < Stop; ++N)
		{
			const FMouth& M = Mouths[N];
			DreamWater::Flow::FReceiver A, B;
			const bool bA = M.Reach[0] != INDEX_NONE;
			const bool bB = M.Reach[1] != INDEX_NONE;
			if (bA) { A.Refresh(OutletView, Projections[M.Reach[0]], M.XY); }
			if (bB) { B.Refresh(InletView, Projections[M.Reach[1]], M.XY); }
			FDreamWaterHydroSample Column = M.Channel;
			float Cover = 1.f, Lift = 0.f;
			DreamWater::Flow::Merge(A, B, bA, bB, true, Column, &Cover, &Lift, nullptr);
			Write(Out, M.Index, 0, M.End, Flow(Column, M.Base, Lift));
			Write(Out, M.Index, 1, M.End, Blend(Column, Cover));
		}
	};
	if (Batches > 1) { ParallelFor(Batches, Update); }
	else { Update(0); }
	FDamage& Total = Damage[0];
	for (int32 Batch = 1; Batch < Batches; ++Batch)
	{
		for (int32 End = 0; End < 2; ++End)
		{
			for (int32 Lane = 0; Lane < 2; ++Lane)
			{
				const FIntRect& From = Damage[Batch].Rects[End][Lane];
				FIntRect& To = Total.Rects[End][Lane];
				To.Min = To.Min.ComponentMin(From.Min);
				To.Max = To.Max.ComponentMax(From.Max);
			}
		}
	}
	for (const FGuard& G : Guards)
	{
		Write(Total, G.Index, 0, G.End, Pixels[G.From]);
		Write(Total, G.Index, 1, G.End, Pixels[G.From + Panel]);
	}
	for (const auto& Pair : Total.Rects)
	{
		for (const FIntRect& Rect : Pair)
		{
			if (Rect.Width() > 0 && Rect.Height() > 0
				&& !DreamWater::Hydro::Upload(Texture, FIntPoint(Size.X, 2 * Size.Y), Pixels, &Rect))
			{
				bReady = false;
				return;
			}
		}
	}
}

void FDreamWaterChannel::Bind(const ADreamWaterSurface& Water, UMaterialInstanceDynamic& Material, UTexture2D* Texture) const
{
	Material.SetVectorParameterValue(TEXT("HydroMap"), bReady && Texture ? Mapping : FLinearColor::Transparent);
	if (!bReady || !Texture) { return; }
	Material.SetTextureParameterValue(TEXT("HydroField"), Texture);
	if (Mapping.B < 0.f)
	{
		const FTransform& Frame = Water.GetActorTransform();
		Material.SetVectorParameterValue(TEXT("CoastPlane"), FLinearColor(float(Frame.GetScaledAxis(EAxis::X).Z),
			float(Frame.GetScaledAxis(EAxis::Y).Z), Water.WaterBody->GetLevelOffset(), float(RemotePools)));
		return;
	}
	auto Colour = [&](const ADreamWaterSurface* ReceiverSheet, FName Absorb, FName Scatter)
	{
		if (!ReceiverSheet) { return; }
		FLinearColor A = ReceiverSheet->Absorption;
		A.A = ReceiverSheet->WaterBody->GetTurbidity();
		Material.SetVectorParameterValue(Absorb, A);
		Material.SetVectorParameterValue(Scatter, ReceiverSheet->Scattering);
	};
	Colour(Receiver(Water, false), TEXT("HydroAbsorb"), TEXT("HydroScatter"));
	Colour(Receiver(Water, true), TEXT("HydroInletAbsorb"), TEXT("HydroInletScatter"));
}
