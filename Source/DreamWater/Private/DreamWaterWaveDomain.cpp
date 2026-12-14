// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterWaveDomain.h"
#include "DreamWaterStats.h"

#include "DreamWaterBody.h"
#include "DreamWaterCoast.h"
#include "DreamWaterCoastRuntime.h"
#include "DreamWaterFlow.h"
#include "DreamWaterHydro.h"
#include "DreamWaterMesh.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSurface.h"
#include "DreamWaterShoreRelief.h"
#include "Async/ParallelFor.h"

namespace DreamWater::WaveDomain
{
	constexpr int32 N = FDreamWaterRipples::Side;
	constexpr float Step = FDreamWaterRipples::Step;
	// Leave headroom for the simultaneous shoreline loss and outer sponge at a corner.
	constexpr float Limit = .525f;
	static_assert(2.f * Limit * Limit < 1.f);
	enum : uint8
	{
		Wet = 1, West = 2, East = 4, South = 8, North = 16, Open = Wet | West | East | South | North
	};

	// At a submerged step the face flux uses the harmonic mean. The same weight is seen by
	// both adjacent cells, so a depth discontinuity cannot add momentum to the pair.
	static float Face(float A, float B)
	{
		return (2.f * A * B) / FMath::Max(.000001f, A + B);
	}

	// A horizontal sheet has a common datum and base current across the tile.
	// The authored profile and current atlas are still sampled at every node.
	// A tilted plane, an edge, a mixed profile or a junction uses the general path.
	struct FShorePass
	{
		const FDreamWaterCoastRuntime* Sea = nullptr;
		const FDreamWaterBedGrid* Grid = nullptr;
		double Datum = 0.;
		TConstArrayView<FDreamWaterShorePoint> Keys;
		TConstArrayView<FDreamWaterShoreDetail> Details;
		TConstArrayView<FDreamWaterTidePool> Pools;
		FDreamWaterHydroSample Base;
		float Depth = 0.f;

		bool Prepare(const ADreamWaterSurface& Water, const FDreamWaterChannel& Channel,
			const FDreamWaterCoastRuntime* Runtime, FVector2D Corner, float Pitch)
		{
			const FQuat Q = Water.GetActorQuat();
			if (!Runtime || Runtime->N < 2 || Water.Coast->GetOwner() != &Water
				|| Water.ConfluenceTarget || Q.X != 0. || Q.Y != 0.) { return false; }
			if (!Water.BedGrid.Depths.IsEmpty())
			{
				if (!Runtime->bGrid || !Water.Coast->Shore.IsEmpty() || !Water.Coast->Pools.IsEmpty()) { return false; }
				// Preserve the double-precision datum. Reconstructing it from a
				// rounded column height can move a thin, signed ridge by one ulp.
				double Edge;
				FVector2D Along;
				if (!Water.QueryRestSurface(FVector(Corner, Water.GetActorLocation().Z), Datum, Along, Edge)) { return false; }
				Grid = &Water.BedGrid;
			}
			else if (Water.Coast->Shore.IsEmpty()) { return false; }
			// The projected sheet is convex. Only an entirely contained patch can
			// share these inputs, including when it is rotated around Z.
			for (int32 I = 0; I < 4; ++I)
			{
				const FVector2D P = Corner + FVector2D(I & 1, I >> 1) * ((N - 1) * Pitch);
				Channel.Evaluate(Water, FVector(P, Water.GetActorLocation().Z), Base, true);
				if (!Base.bOwnsColumn) { return false; }
			}
			Sea = Runtime;
			Keys = Water.Coast->Shore;
			if (!Keys.IsEmpty()) { Details = Water.Coast->ShoreDetails; }
			Pools = Water.Coast->Pools;
			Depth = Water.WaterBody->Depth;
			return true;
		}

		void Sample(const FTransform& Frame, FVector2D P, FDreamWaterHydroSample& H) const
		{
			const FVector At(P, Frame.GetLocation().Z);
			const FVector2D Local(Frame.InverseTransformPosition(Grid ? FVector(P, Datum) : At));
			float Offset = 0.f;
			if (Grid)
			{
				float D = Depth;
				H.BankReflection = Grid->Sample(Local, D) ? DreamWater::Coast::Safe(Grid->Reflection, 0.f, 1.f)
					: DreamWaterMesh::FCrossing().Reflection;
				H.BottomHeight = float(Datum - D);
			}
			else
			{
				const auto Profile = DreamWater::Coast::Profile(Keys, Pools, Frame, Local, DreamWater::Coast::Safe(Depth, 0.f, 50000.f));
				H.BankReflection = Profile.Hardness;
				H.BottomHeight = Base.BottomHeight;
				Offset = Depth + Profile.Height;
			}
			const auto F = Sea->Foot(FVector2D(At - Frame.GetLocation()));
			// Same operations and rounding as WaterLevelOffset, BedOffset,
			// ReturnFlow and ShoreReflection. Read only the live atlas planes.
			float Tide = Sea->Ocean.B;
			if (!Sea->Pools.IsEmpty()) { Tide += F.Edge * Sea->Read(F, 1).B; }
			H.Velocity = Base.Velocity;
			if (F.Edge > 0.f)
			{
				Offset += F.Edge * Sea->Read(F, 3).B;
				const FLinearColor V = Sea->Read(F, 4);
				H.Velocity += FVector2D(V.B * F.Edge, V.A * F.Edge);
			}
			H.RestHeight = Base.RestHeight + Tide;
			H.BottomHeight += Offset;
			if (!Details.IsEmpty()) { DreamWater::Strand::Apply(Details, Frame, Local, H); }
			H.WaveSpeed = FMath::Sqrt(980.f * FMath::Max(0.f, H.RestHeight - H.BottomHeight));
			H.bOwnsColumn = true;
		}
	};

	// A signed bed can contain a narrow crest entirely between two pressure samples.
	// Walk only the crossed authoring cells, in grid coordinates, when caching a new
	// face. Along an axis the minimum is at a knot. On a rotated tile each bilinear
	// piece is a quadratic along this segment and can have an interior minimum too.
	struct FBed
	{
		const FDreamWaterBedGrid& Grid;
		FVector2D Corner, DX, DY, Last;
		bool bValid = false;
		bool bLocalLevel = false;
		float Gravity = 0.f;

		FBed(const ADreamWaterSurface& Water, FVector2D Start, float Pitch)
			: Grid(Water.BedGrid)
		{
			if (Grid.Size.X < 2 || Grid.Size.Y < 2 || int64(Grid.Size.X) * Grid.Size.Y != Grid.Depths.Num()
				|| Grid.LocalMin.ContainsNaN() || Grid.LocalMax.ContainsNaN()
				|| Grid.LocalMax.X <= Grid.LocalMin.X || Grid.LocalMax.Y <= Grid.LocalMin.Y
				|| (Water.Coast && !Water.Coast->Shore.IsEmpty())) { return; }
			const FTransform& Frame = Water.GetActorTransform();
			Last = FVector2D(Grid.Size.X - 1, Grid.Size.Y - 1);
			const FVector2D Scale = Last / (Grid.LocalMax - Grid.LocalMin);
			Corner = (FVector2D(Frame.InverseTransformPosition(FVector(Start, Frame.GetLocation().Z))) - Grid.LocalMin) * Scale;
			DX = FVector2D(Frame.InverseTransformVector(FVector(Pitch, 0., 0.))) * Scale;
			DY = FVector2D(Frame.InverseTransformVector(FVector(0., Pitch, 0.))) * Scale;
			Gravity = 980.f * FMath::Square(Step / Pitch);
			bValid = !Corner.ContainsNaN() && !DX.ContainsNaN() && !DY.ContainsNaN();
			bLocalLevel = Water.IsA<ADreamWaterRiver>() || (Water.Coast && (Water.Coast->bOcean || !Water.Coast->Pools.IsEmpty()));
		}

		double Depth(FVector2D P) const
		{
			const double X = FMath::Clamp(P.X, 0., Last.X), Y = FMath::Clamp(P.Y, 0., Last.Y);
			const int32 I = FMath::Min(int32(X), Grid.Size.X - 2), J = FMath::Min(int32(Y), Grid.Size.Y - 2);
			const int32 A = J * Grid.Size.X + I, B = A + Grid.Size.X;
			return FMath::Lerp(FMath::Lerp(double(Grid.Depths[A]), double(Grid.Depths[A + 1]), X - I),
				FMath::Lerp(double(Grid.Depths[B]), double(Grid.Depths[B + 1]), X - I), Y - J);
		}

		float Offset(FVector2D P, float Level, float Actual) const
		{
			if (!bLocalLevel || P.X < 0. || P.Y < 0. || P.X > Last.X || P.Y > Last.Y) { return Level; }
			const double D = Depth(P);
			return FMath::IsFinite(D) ? Actual - float(D) : Level;
		}

		float Conductance(FVector2D P, FVector2D Delta, float A, float B, float Base) const
		{
			const FVector2D Q = P + Delta;
			if (FMath::Max(P.X, Q.X) < 0. || FMath::Max(P.Y, Q.Y) < 0.
				|| FMath::Min(P.X, Q.X) > Last.X || FMath::Min(P.Y, Q.Y) > Last.Y) { return Base; }
			// The common case has no rotation or knot between endpoints. It
			// needs neither a depth read nor any segment clipping.
			if ((Delta.Y == 0. && FMath::FloorToDouble(P.X) == FMath::FloorToDouble(Q.X) && FMath::Max(P.X, Q.X) <= Last.X)
				|| (Delta.X == 0. && FMath::FloorToDouble(P.Y) == FMath::FloorToDouble(Q.Y) && FMath::Max(P.Y, Q.Y) <= Last.Y))
			{
				return Base;
			}
			auto First = [](double X, double D)
			{
				if (FMath::Abs(D) < 1.e-10) { return DBL_MAX; }
				return ((D > 0. ? FMath::FloorToDouble(X) + 1. : FMath::CeilToDouble(X) - 1.) - X) / D;
			};
			const bool bOblique = FMath::Min(FMath::Abs(Delta.X), FMath::Abs(Delta.Y)) >= 1.e-10;
			// Most edges of a regular bed are wholly inside one linear span.
			double U = 0., End = 1.;
			auto Clip = [&](double X, double D, double Stop)
			{
				if (FMath::Abs(D) < 1.e-10) { return; }
				const double Lo = -X / D, Hi = (Stop - X) / D;
				U = FMath::Max(U, FMath::Min(Lo, Hi));
				End = FMath::Min(End, FMath::Max(Lo, Hi));
			};
			Clip(P.X, Delta.X, Last.X);
			Clip(P.Y, Delta.Y, Last.Y);
			if (End <= U) { return Base; }
			double TX = U + First(P.X + Delta.X * U, Delta.X);
			double TY = U + First(P.Y + Delta.Y * U, Delta.Y);
			if (!bOblique && U == 0. && End == 1. && FMath::Min(TX, TY) >= 1.) { return Base; }
			const double IX = 1. / FMath::Max(1.e-10, FMath::Abs(Delta.X));
			const double IY = 1. / FMath::Max(1.e-10, FMath::Abs(Delta.Y));
			// At the clipped entry a knot a few ulps behind the line can
			// round back onto U. Start on the next span in that case.
			if (TX <= U) { TX += IX; }
			if (TY <= U) { TY += IY; }
			auto Height = [&](double T) { return Depth(P + Delta * T) + A + T * (B - A); };
			double Start = Height(U);
			double MinDepth = Start;
			while (U < End)
			{
				const double V = FMath::Min3(TX, TY, End);
				const double Finish = Height(V);
				MinDepth = FMath::Min(MinDepth, Finish);
				if (bOblique)
				{
					const double Mid = Height(.5 * (U + V));
					const double Bend = 2. * (Start + Finish - 2. * Mid);
					if (Bend > FMath::Abs(Finish - Start))
					{
						MinDepth = FMath::Min(MinDepth, Start - FMath::Square(Finish - Start - Bend) / (4. * Bend));
					}
				}
				if (MinDepth <= 0.) { return 0.f; }
				if (TX <= V) { TX += IX; }
				if (TY <= V) { TY += IY; }
				if (V <= U) { break; }
				U = V;
				Start = Finish;
			}
			// A submerged ridge slows the flux through this face. Apply the same
			// reduced coefficient to both sides to preserve the discrete energy bound.
			return FMath::IsFinite(MinDepth) ? FMath::Min(Base, float(MinDepth) * Gravity) : Base;
		}
	};
}

bool FDreamWaterWaveDomain::FMouth::Read(const ADreamWaterSurface* Target, float Length, FVector2D Centre, float Pitch,
	float Seconds, const FMouth& Old)
{
	if (Target)
	{
		const FTransform& Transform = Target->GetActorTransform();
		const FVector Size = Transform.GetScale3D();
		// Bound the same oriented, expanded rectangle used by the hydraulic
		// junction. Tides never invalidate patches out of reach of the mouth.
		const float Range = FMath::IsFinite(Length) ? FMath::Clamp(Length, 1.f, 500000.f) : 1.f;
		const FVector2D X = FVector2D(Transform.GetUnitAxis(EAxis::X)).GetAbs() * (Size.X * Target->Extent.X + Range);
		const FVector2D Y = FVector2D(Transform.GetUnitAxis(EAxis::Y)).GetAbs() * (Size.Y * Target->Extent.Y + Range);
		const FVector2D Distance = (Centre - FVector2D(Transform.GetLocation())).GetAbs() - X - Y;
		if (Size.GetMin() > UE_SMALL_NUMBER && Distance.GetMax() <= .5 * FDreamWaterRipples::Side * Pitch)
		{
			Key = FObjectKey(Target);
			Pose = Transform;
			Extent = Target->Extent;
			Reach = Range;
			Depth = Target->WaterBody->Depth;
			Bed = FDreamWaterChannel::BedSignature(*Target);
			Flow = Target->FlowSpeed;
			const auto* Coast = Target->Coast.Get();
			Stage = Target->WaterBody->GetLevelOffset() + (Coast ? Coast->WaterLevelOffset(FVector(Centre, 0.)) : 0.f);
			// The pool or shelf at a corner can change while the centre is still.
			bVariable = (Coast && (!Coast->Shore.IsEmpty() || !Coast->Pools.IsEmpty()
				|| (Coast->bOcean && (Coast->TideRange > 0.f || Coast->SwellHeight > 0.f))))
				|| (!Target->BedGrid.Depths.IsEmpty() && Target->WaveHeight > 0.f);
		}
	}
	if (Key != Old.Key) { return true; }
	if (Key == FObjectKey()) { return false; }
	if (Bed != Old.Bed || bVariable != Old.bVariable) { return true; }
	// Resolve jumps and reversals immediately. Coalesce continuous motion:
	// a point hit on every frame must not rebuild the whole tile on every hit.
	if ((Pose.GetLocation() - Old.Pose.GetLocation()).GetAbsMax() >= Pitch || FMath::Abs(Stage - Old.Stage) > 6.f
		|| FMath::Abs(Flow - Old.Flow) > 20.f || (Flow * Old.Flow < 0.f && FMath::Abs(Flow - Old.Flow) > 1.f)) { return true; }
	return (Seconds >= .5f && bVariable)
		|| (Seconds >= .25f && (!Pose.Equals(Old.Pose, .001) || Extent != Old.Extent || Reach != Old.Reach
			|| Depth != Old.Depth || Flow != Old.Flow || FMath::Abs(Stage - Old.Stage) > .01f));
}

void FDreamWaterWaveDomain::Update(const ADreamWaterSurface& Water, FVector2D Centre, float Pitch, float DeltaSeconds)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, WaveDomain);
	using namespace DreamWater::WaveDomain;
	Clock += DeltaSeconds;
	const float Level = Water.WaterBody->GetLevelOffset();
	const float Rate = Water.FlowSpeed;
	const float Depth = Water.WaterBody->Depth;
	const FVector2D Shift = (Centre - Origin) / Pitch;
	const ADreamWaterRiver* River = Cast<ADreamWaterRiver>(&Water);
	FMouth NextOut, NextIn;
	const bool bOutlet = NextOut.Read(Water.ConfluenceTarget ? FDreamWaterChannel::Receiver(Water, false) : nullptr,
		Water.ConfluenceLength, Centre, Pitch, Clock, Outlet);
	const bool bInlet = NextIn.Read(River && River->InletTarget ? FDreamWaterChannel::Receiver(Water, true) : nullptr,
		River ? River->InletLength : 0.f, Centre, Pitch, Clock, Inlet);
	const bool bTidal = Water.Coast && (!Water.Coast->Shore.IsEmpty() || !Water.Coast->Pools.IsEmpty()
		|| (Water.Coast->bOcean && Water.Coast->TideRange > 0.f));
	const uint32 BedKey = FDreamWaterChannel::BedSignature(Water);
	const bool bRefresh = Cells.Num() != N * N || BedKey != LastBed || LastPitch != Pitch || FMath::Abs(LastLevel - Level) > .8f || LastRate != Rate || LastDepth != Depth
		|| !Frame.Equals(Water.GetActorTransform(), .001) || (bTidal && Clock >= .5f) || bOutlet || bInlet;
	const FVector2D Corner = Centre - FVector2D(.5 * (N - 1) * Pitch);
	if (bRefresh || !Centre.Equals(Origin, .001))
	{
		const bool bSlide = !bRefresh && Shift.GetAbsMax() < N - 1
			&& FMath::IsNearlyEqual(Shift.X, FMath::RoundToDouble(Shift.X), .0001)
			&& FMath::IsNearlyEqual(Shift.Y, FMath::RoundToDouble(Shift.Y), .0001);
		const int32 SX = bSlide ? FMath::RoundToInt(Shift.X) : N;
		const int32 SY = bSlide ? FMath::RoundToInt(Shift.Y) : N;
		TArray<FCell> Old;
		if (bSlide) { Old = MoveTemp(Cells); }
		Cells.SetNum(N * N);
		StaticLinks.Init(0, N * N);
		bMoving = false;
		Origin = Centre;
		Frame = Water.GetActorTransform();
		LastPitch = Pitch;
		LastRate = Rate;
		LastDepth = Depth;
		if (bRefresh)
		{
			// Sliding a patch copies retained cells. Measure slow changes against
			// their last full build, not against the freshly acquired margin.
			LastLevel = Level;
			LastBed = BedKey;
			Clock = 0.f;
			Outlet = NextOut;
			Inlet = NextIn;
		}
		// The wave grid clips moving dry boxes separately at the actual level.
		// Sample the same river channel without testing every box at actor Z
		// for every node; that provisional bDry flag was always discarded.
		const FDreamWaterChannel* Channel = Water.GetWaveChannel();
		const FBed Bed(Water, Corner, Pitch);
		const bool bRiver = River != nullptr;
		FShorePass Shore;
		const bool bShore = Channel && !bRiver && !bSlide && Water.Coast
			&& Shore.Prepare(Water, *Channel, Water.Coast->Runtime.Get(), Corner, Pitch);
		auto BuildRows = [&](int32 Begin, int32 End)
		{
			bool bHasFlow = false;
			for (int32 Y = Begin; Y < End; ++Y)
			{
				for (int32 X = 0; X < N; ++X)
				{
					const int32 I = Y * N + X;
					FCell& Cell = Cells[I];
					if (uint32(X + SX) < uint32(N) && uint32(Y + SY) < uint32(N))
					{
						Cell = Old[(Y + SY) * N + X + SX];
					}
					else
					{
						Cell = FCell();
						const FVector2D P = Corner + FVector2D(X, Y) * Pitch;
						FDreamWaterHydroSample H;
						if (bShore) { Shore.Sample(Frame, P, H); }
						else if (Channel) { Channel->Evaluate(Water, FVector(P, Frame.GetLocation().Z), H, false); }
						// Dry exclusion boxes are applied separately at actual water height each step.
						// A closed compartment below the surface must never punch a hole above it.
						if (!H.bOwnsColumn || H.WaveSpeed <= .001f) { continue; }
						Cell.Level = H.RestHeight;
						Cell.bNearBank = bRiver && H.DistanceToBank <= Pitch;
						if (Bed.bValid)
						{
							Cell.GridOffset = Bed.Offset(Bed.Corner + Bed.DX * X + Bed.DY * Y, Level, H.RestHeight - H.BottomHeight);
						}
						Cell.Courant2 = FMath::Square(FMath::Min(Limit, H.WaveSpeed * Step / Pitch));
						const float Shallow = 1.f - FMath::SmoothStep(2.f, 74.f, H.RestHeight - H.BottomHeight);
						Cell.Damping = .06f * Shallow + .016f * H.Whitewater;
						Cell.Wall = FMath::Clamp(H.BankReflection, 0.f, 1.f);
						const FVector2f Current = FVector2f(H.Velocity) * (Step / Pitch);
						Cell.Flow = Current / FMath::Max(1.f, Current.GetAbsMax() / .91f);
					}
					bHasFlow |= Cell.Flow.SizeSquared() > .000001f;
				}
			}
			return bHasFlow;
		};
		if (bShore)
		{
			// Coast::Advance has completed. Workers touch only immutable arrays
			// and disjoint rows. Build shared faces after the synchronous join.
			constexpr int32 Bands = 16;
			bool Flowing[Bands];
			ParallelFor(TEXT("DreamWater.ShorePressure"), Bands, 1, [&](int32 Band)
			{
				Flowing[Band] = BuildRows(Band * N / Bands, (Band + 1) * N / Bands);
			});
			for (bool bFlow : Flowing) { bMoving |= bFlow; }
		}
		else { bMoving = BuildRows(0, N); }
		// Positive X and Y faces are shared by their two cells. During a slide
		// both samples and face weights in the retained interior stay untouched.
		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				const int32 I = Y * N + X;
				FCell& Cell = Cells[I];
				if (Cell.Courant2 <= 0.f) { continue; }
				StaticLinks[I] |= Wet;
				auto Link = [&](int32 J, bool bHorizontal, float& Weight, uint8 Here, uint8 There)
				{
					const FCell& Other = Cells[J];
					if (Other.Courant2 <= 0.f) { Weight = 0.f; return; }
					if (uint32(X + SX) >= uint32(N - int32(bHorizontal)) || uint32(Y + SY) >= uint32(N - int32(!bHorizontal)))
					{
						Weight = Face(Cell.Courant2, Other.Courant2);
						if (Bed.bValid)
						{
							Weight = Bed.Conductance(Bed.Corner + Bed.DX * X + Bed.DY * Y, bHorizontal ? Bed.DX : Bed.DY,
								Cell.GridOffset, Other.GridOffset, Weight);
						}
						if (Weight > 0.f && (Cell.bNearBank || Other.bNearBank))
						{
							const FVector2D P = Corner + FVector2D(X + (bHorizontal ? .5 : 0.), Y + (bHorizontal ? 0. : .5)) * Pitch;
							FDreamWaterHydroSample Mid;
							if (Channel) { Channel->Evaluate(Water, FVector(P, Frame.GetLocation().Z), Mid, false); }
							if (!Mid.bOwnsColumn || Mid.WaveSpeed <= .001f) { Weight = 0.f; }
						}
					}
					if (Weight > 0.f)
					{
						StaticLinks[I] |= Here;
						StaticLinks[J] |= There;
					}
				};
				if (X + 1 < N) { Link(I + 1, true, Cell.Flux.X, East, West); }
				if (Y + 1 < N) { Link(I + N, false, Cell.Flux.Y, North, South); }
			}
		}
		Links = StaticLinks;
	}
	else if (bHadBoxes) { Links = StaticLinks; }
	bHadBoxes = false;
	const UDreamWaterSubsystem* System = UDreamWaterSubsystem::Get(&Water);
	if (!System) { return; }
	for (const auto& Entry : System->GetDryVolumes())
	{
		const UDreamWaterDryVolumeComponent* Volume = Entry.Get();
		if (!Volume || !Volume->IsUsable()) { continue; }
		const FTransform& BoxFrame = Volume->GetComponentTransform();
		const FBox Local(-Volume->Extent, Volume->Extent);
		const FBox World = Local.TransformBy(BoxFrame);
		const FVector2D Low = (FVector2D(World.Min) - Corner) / Pitch, High = (FVector2D(World.Max) - Corner) / Pitch;
		if (High.X < 0. || High.Y < 0. || Low.X > N - 1 || Low.Y > N - 1) { continue; }
		bHadBoxes = true;
		const int32 X0 = FMath::Max(0, FMath::FloorToInt(Low.X) - 1), X1 = FMath::Min(N - 1, FMath::CeilToInt(High.X));
		const int32 Y0 = FMath::Max(0, FMath::FloorToInt(Low.Y) - 1), Y1 = FMath::Min(N - 1, FMath::CeilToInt(High.Y));
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const int32 I = Y * N + X;
				if (!(Links[I] & Wet)) { continue; }
				const FVector P(Corner + FVector2D(X, Y) * Pitch, Cells[I].Level);
				const FVector Q = BoxFrame.InverseTransformPosition(P);
				// A very thin moving bulkhead can cross a link while containing neither node.
				// Check only links in its projected bounds, in the tilted box's own frame.
				auto Cut = [&](int32 J, uint8 Here, uint8 There, FVector Offset)
				{
					if (!(Links[I] & Here)) { return; }
					Offset.Z = Cells[J].Level - Cells[I].Level;
					const FVector Dir = BoxFrame.InverseTransformVector(Offset);
					if (FMath::LineBoxIntersection(Local, Q, Q + Dir, Dir))
					{
						Links[I] &= ~Here;
						Links[J] &= ~There;
					}
				};
				if (X + 1 < N) { Cut(I + 1, East, West, FVector(Pitch, 0., 0.)); }
				if (Y + 1 < N) { Cut(I + N, North, South, FVector(0., Pitch, 0.)); }
				if (Local.IsInsideOrOn(Q)) { Links[I] = 0; }
			}
		}
	}
}

bool FDreamWaterWaveDomain::HasBarrier(int32 X0, int32 Y0, int32 X1, int32 Y1) const
{
	using namespace DreamWater::WaveDomain;
	// In open water a linear scan of the footprint replaces one ray per affected texel.
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 I = Y * N + X0; I <= Y * N + X1; ++I)
		{
			if (Links[I] != Open) { return true; }
		}
	}
	return false;
}

bool FDreamWaterWaveDomain::Connected(FVector2D From, int32 X, int32 Y) const
{
	using namespace DreamWater::WaveDomain;
	const FVector2D Delta = FVector2D(X, Y) - From;
	const int32 Count = FMath::Max(1, FMath::CeilToInt(Delta.GetAbsMax()));
	int32 PrevX = X, PrevY = Y;
	for (int32 J = Count; J >= 0; --J)
	{
		const FVector2D P = From + Delta * (double(J) / Count);
		const int32 SX = FMath::RoundToInt(P.X), SY = FMath::RoundToInt(P.Y);
		if (uint32(SX) >= uint32(N) || uint32(SY) >= uint32(N)) { return false; }
		const int32 I = PrevY * N + PrevX;
		if (!(Links[I] & Wet)) { return false; }
		const uint8 H = SX > PrevX ? East : West, V = SY > PrevY ? North : South;
		if ((SX != PrevX && !(Links[I] & H)) || (SY != PrevY && !(Links[I] & V))) { return false; }
		// A diagonal step must not slip through the corner between two sealed faces.
		if (SX != PrevX && SY != PrevY && (!(Links[PrevY * N + SX] & V) || !(Links[SY * N + PrevX] & H))) { return false; }
		PrevX = SX;
		PrevY = SY;
	}
	return true;
}

FVector3f FDreamWaterWaveDomain::Read(const TArray<float>& Height, int32 I, float Pitch) const
{
	using namespace DreamWater::WaveDomain;
	const uint8 S = Links[I];
	if (!(S & Wet)) { return FVector3f::ZeroVector; }
	const float H = Height[I];
	if (S == Open)
	{
		return FVector3f(H, (Height[I + 1] - Height[I - 1]) / (2.f * Pitch), (Height[I + N] - Height[I - N]) / (2.f * Pitch));
	}
	auto Slope = [&](int32 Stride, uint8 Minus, uint8 Plus)
	{
		const float Left = (S & Minus) ? Height[I - Stride] : H;
		const float Right = (S & Plus) ? Height[I + Stride] : H;
		return (Right - Left) / (((S & Minus) && (S & Plus)) ? 2.f * Pitch : Pitch);
	};
	return FVector3f(H, Slope(1, West, East), Slope(N, South, North));
}

FVector2f FDreamWaterWaveDomain::Filter(int32 I, FVector2f Fraction) const
{
	using namespace DreamWater::WaveDomain;
	if (!(Links[I] & Links[I + N] & East)) { Fraction.X = Fraction.X >= .5f ? 1.f : 0.f; }
	if (!(Links[I] & Links[I + 1] & North)) { Fraction.Y = Fraction.Y >= .5f ? 1.f : 0.f; }
	return Fraction;
}

void FDreamWaterWaveDomain::Transport(float* Height, float* Previous, float* Air) const
{
	using namespace DreamWater::WaveDomain;
	// All three tracers use the same departure point and sealed faces. Finish the
	// next row before committing the last one: advection reaches one cell at most.
	// This preserves the Jacobi update without three full scans or a tile-sized copy.
	struct FRow
	{
		float H[N], P[N], A[N];
	};
	FRow Pending[2];
	auto Commit = [&](int32 Y)
	{
		const int32 Start = Y * N + 1;
		const FRow& Row = Pending[Y & 1];
		constexpr int32 Bytes = (N - 2) * sizeof(float);
		FMemory::Memcpy(Height + Start, Row.H + 1, Bytes);
		FMemory::Memcpy(Previous + Start, Row.P + 1, Bytes);
		if (Air) { FMemory::Memcpy(Air + Start, Row.A + 1, Bytes); }
	};
	const FCell* Grid = Cells.GetData();
	const uint8* Faces = Links.GetData();
	for (int32 Y = 1; Y < N - 1; ++Y)
	{
		FRow& Row = Pending[Y & 1];
		for (int32 X = 1; X < N - 1; ++X)
		{
			const int32 I = Y * N + X;
			const FVector2f Flow = Grid[I].Flow;
			const int32 J = Flow.X < 0.f ? I + 1 : I - 1;
			const int32 K = Flow.Y < 0.f ? I + N : I - N;
			const uint8 H = J > I ? East : West, V = K > I ? North : South;
			const float SX = (Faces[I] & H) ? FMath::Abs(Flow.X) : 0.f;
			const float SY = (Faces[I] & V) ? FMath::Abs(Flow.Y) : 0.f;
			const int32 L = (Faces[J] & V) && (Faces[K] & H) ? J + K - I : I;
			auto Pull = [&](const float* Field)
			{
				return FMath::Lerp(FMath::Lerp(Field[I], Field[J], SX), FMath::Lerp(Field[K], Field[L], SX), SY);
			};
			Row.H[X] = Pull(Height);
			Row.P[X] = Pull(Previous);
			if (Air) { Row.A[X] = Pull(Air); }
		}
		if (Y > 1) { Commit(Y - 1); }
	}
	Commit(N - 2);
}

void FDreamWaterWaveDomain::Advance(TArray<float>& Height, TArray<float>& Previous, TArray<float>& Air, bool bLong)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, WaveSolve);
	using namespace DreamWater::WaveDomain;
	check(Height.Num() == N * N && Previous.Num() == N * N && Air.Num() == N * N);
	check(Cells.Num() == N * N && Links.Num() == N * N);
	float* Current = Height.GetData();
	float* Last = Previous.GetData();
	float* Bubbles = Air.GetData();
	if (bMoving) { Transport(Current, Last, bLong ? nullptr : Bubbles); }

	const FCell* Grid = Cells.GetData();
	const uint8* Faces = Links.GetData();
	const float Max = bLong ? 18.f : 25.f;
	const float Loss = bLong ? .994f : .961f;
	const int32 Rim = bLong ? 18 : 27;
	float Fringe[27];
	for (int32 I = 1; I < Rim; ++I) { Fringe[I] = FMath::Square(1.f - I / float(Rim)); }
	for (int32 Y = 1; Y < N - 1; ++Y)
	{
		const int32 EdgeY = FMath::Min(Y, N - 1 - Y);
		for (int32 X = 1; X < N - 1; ++X)
		{
			const int32 I = Y * N + X;
			const FCell& Cell = Grid[I];
			const uint8 S = Faces[I];
			if (!(S & Wet))
			{
				Current[I] = Last[I] = Bubbles[I] = 0.f;
				continue;
			}
			const float H = Current[I];
			// Symmetric divergence of g * depth * grad(height) refracts the wave
			// across the slope. Only the exposed side sees the shoreline damping.
			const float Flux = S == Open
				? Grid[I - 1].Flux.X * (Current[I - 1] - H) + Cell.Flux.X * (Current[I + 1] - H)
					+ Grid[I - N].Flux.Y * (Current[I - N] - H) + Cell.Flux.Y * (Current[I + N] - H)
				: ((S & West) ? Grid[I - 1].Flux.X * (Current[I - 1] - H) : 0.f)
					+ ((S & East) ? Cell.Flux.X * (Current[I + 1] - H) : 0.f)
					+ ((S & South) ? Grid[I - N].Flux.Y * (Current[I - N] - H) : 0.f)
					+ ((S & North) ? Cell.Flux.Y * (Current[I + N] - H) : 0.f);
			const float Wall = S == Open ? 0.f : 1.f - Cell.Wall;
			const int32 Edge = FMath::Min3(X, N - 1 - X, EdgeY);
			const float Sponge = Edge < Rim ? Fringe[Edge] : 0.f;
			const float Decay = FMath::Max(0.f, Loss - Cell.Damping - .35f * Sponge - .24f * Wall);
			const float Velocity = (H - Last[I]) * Decay;
			Last[I] = FMath::Clamp((H + Velocity + Flux) * (.9998f - .075f * Sponge - .015f * Wall), -Max, Max);
			Bubbles[I] *= .988f - .33f * Sponge;
		}
	}
	Swap(Height, Previous);
}
