// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterCoastRuntime.h"
#include "DreamWaterStats.h"
#include "DreamWaterBody.h"
#include "DreamWaterSurface.h"

namespace DreamWater::Coast
{
	// A monotone Hermite section avoids a jump in the normal as a train crosses a control point.
	double Tangent(TConstArrayView<FDreamWaterShorePoint> Keys, int32 I)
	{
		const FVector2D P = Keys[I].Position;
		const FVector2D L = P - Keys[FMath::Max(0, I - 1)].Position;
		const FVector2D R = Keys[FMath::Min(I + 1, Keys.Num() - 1)].Position - P;
		const double A = L.Y > .001 ? L.X / L.Y : 0.;
		const double B = R.Y > .001 ? R.X / R.Y : 0.;
		if (I == 0) { return B; }
		if (I == Keys.Num() - 1) { return A; }
		return A * B <= 0. ? 0. : 2. * A * B / (A + B);
	}

	FProfile Profile(const UDreamWaterCoastComponent& Settings, const FTransform& Frame, FVector2D Local, float FallbackDepth)
	{
		return Profile(Settings.Shore, Settings.Pools, Frame, Local, FallbackDepth);
	}

	FProfile Profile(TConstArrayView<FDreamWaterShorePoint> Keys, TConstArrayView<FDreamWaterTidePool> Pools,
		const FTransform& Frame, FVector2D Local, float FallbackDepth)
	{
		FProfile Out;
		Out.Height = -FallbackDepth;
		if (!Keys.IsEmpty())
		{
			int32 A = 0, B = Keys.Num() - 1;
			while (B > A + 1)
			{
				const int32 M = (A + B) / 2;
				if (Keys[M].Position.Y < Local.Y) { A = M; }
				else { B = M; }
			}
			const FDreamWaterShorePoint& Start = Keys[A];
			const FDreamWaterShorePoint& End = Keys[B];
			if (!Start.Position.ContainsNaN() && !End.Position.ContainsNaN())
			{
				const double Width = FMath::Max(.01, End.Position.Y - Start.Position.Y);
				const double T = FMath::Clamp((Local.Y - Start.Position.Y) / Width, 0., 1.);
				const double D = (End.Position.X - Start.Position.X) / Width;
				const double First = Tangent(Keys, A);
				const double Last = Tangent(Keys, B);
				const double C2 = 3. * D - Last - 2. * First;
				const double C3 = First + Last - 2. * D;
				const double X = Start.Position.X + Width * T * (First + T * (C2 + T * C3));
				// A world-space round trip must not toggle the end tangent on an
				// exact knot. Extending the profile beyond it uses a flat tangent.
				const bool bOutside = Local.Y < Start.Position.Y - UE_KINDA_SMALL_NUMBER
					|| Local.Y > End.Position.Y + UE_KINDA_SMALL_NUMBER;
				const double S = bOutside ? 0. : First + T * (2. * C2 + T * 3. * C3);
				// Convert distances, normals and the authored rise to world units once.
				const FVector Along = Frame.TransformVector(FVector(S, 1., 0.));
				const FVector2D Normal = FVector2D(Along.Y, -Along.X).GetSafeNormal();
				const FVector2D Delta(Frame.TransformVector(FVector(Local.X - X, 0., 0.)));
				Out.Distance = float(Delta | Normal);
				Out.Outward = FVector2f(Normal);
				const float U = Ease(0.f, 1.f, float(T));
				Out.Slope = Safe(FMath::Lerp(Start.Slope, End.Slope, U), 0.005f, 4.f);
				Out.Hardness = Unit(FMath::Lerp(Start.Hardness, End.Hardness, U));
				Out.Exposure = Unit(FMath::Lerp(Start.Exposure, End.Exposure, U));
				float Height = -Out.Distance * Out.Slope;
				// Small fixed drainage channels guide the retreating water. Leave the
				// mean shoreline and the deep bottom fixed when changing the material.
				const float Shape = float(FMath::Sin(Local.Y * .021 + FMath::Sin(Local.X * .012))
					+ .48 * FMath::Sin(Local.X * .044 + Local.Y * .029));
				const float Ridge = Shape * (0.93f + 3.7f * Out.Hardness) * Ease(0.f, 13.f, FMath::Abs(Height));
				Height += Ridge * (1.f - Ease(55.f, 270.f, FMath::Abs(Height)));
				Out.Height = FMath::Clamp(Height, -FallbackDepth, 3000.f);
			}
		}

		for (int32 I = 0; I < Pools.Num(); ++I)
		{
			const FDreamWaterTidePool& P = Pools[I];
			if (P.Center.ContainsNaN()) { continue; }
			const FVector2D Delta = Local - P.Center;
			const float R = float(Delta.Size()) / Safe(P.Radius, 20.f, 30000.f);
			if (R >= 1.32f) { continue; }
			const float Angle = FMath::DegreesToRadians(Safe(P.MouthHeading, -36000.f, 36000.f));
			const float Dot = float(Delta.GetSafeNormal() | FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)));
			const float Gap = Ease(.76f, .977f, Dot);
			const float Sill = Safe(P.Sill, -2000.f, 2000.f);
			const float Floor = Safe(P.Floor, -3000.f, Sill - .1f);
			const float Rim = Sill + (1.f - Gap) * 23.f;
			float Bowl = FMath::Lerp(Floor, Rim, Ease(.44f, 1.f, R));
			const float Basin = 1.f - Ease(.77f, 1.09f, R);
			// The seaward notch joins the outside slope without producing a second, higher sill.
			Bowl = FMath::Lerp(Bowl, FMath::Min(Out.Height, Sill), Gap * Ease(1.f, 1.29f, R));
			Out.Height = FMath::Lerp(Bowl, Out.Height, Ease(1.05f, 1.32f, R));
			// Keep the outer half of the notch even where Basin has reached zero.
			// Each cell belongs to one pool, so neighbouring outlets cannot sum twice.
			const float Outlet = Gap * Ease(.32f, .94f, Gap) * Ease(.53f, .80f, R) * (1.f - Ease(1.09f, 1.32f, R));
			if (Basin > Out.Basin || (Basin == Out.Basin && Outlet > Out.Outlet))
			{
				Out.Basin = Basin;
				Out.Outlet = Outlet;
				Out.PoolIndex = I;
			}
			// The seaward notch throws water out. The sheltered walls behind it
			// return a much smaller fan into the bowl, following the local normal.
			const float Wall = Ease(.48f, .74f, R) * (1.f - Ease(1.02f, 1.29f, R)) * (1.f - .93f * Gap);
			if (Wall > 0.f && Wall * Wall > Out.PoolFace.SizeSquared())
			{
				const FVector2D X(Frame.InverseTransformVector(FVector::ForwardVector));
				const FVector2D Y(Frame.InverseTransformVector(FVector::RightVector));
				const FVector2D Inward(-(Delta | X), -(Delta | Y));
				Out.PoolFace = FVector2f(Inward.GetSafeNormal()) * Wall;
			}
			Out.Hardness = FMath::Lerp(Out.Hardness, 1.f, 1.f - Ease(1.f, 1.32f, R));
		}
		return Out;
	}

	// A signed lake bed can describe islands and several shorelines in one row.
	// Take the depth gradient in world space so the return film runs downslope
	// even if the level designer has turned or stretched the sheet.
	static void GridBank(FProfile& Bed, const FDreamWaterBedGrid& Grid, const FTransform& Frame, FVector2D Local, float Depth, float Pitch)
	{
		auto Gradient = [&](FVector Axis)
		{
			const FVector2D Step(Frame.InverseTransformVector(Axis * Pitch));
			float A = Depth, B = Depth;
			const bool bA = Grid.Sample(Local - Step, A);
			const bool bB = Grid.Sample(Local + Step, B);
			return (B - A) / ((bA && bB ? 2.f : 1.f) * Pitch);
		};
		const FVector2f G(Gradient(FVector::ForwardVector), Gradient(FVector::RightVector));
		Bed.Hardness = FMath::Max(Bed.Hardness, Unit(Grid.Reflection));
		Bed.Slope = G.Size();
		if (Bed.Slope > .005f)
		{
			Bed.Outward = G / Bed.Slope;
			Bed.Distance = Depth / Bed.Slope;
		}
	}

	FFootprint::FFootprint(FVector2D UV, int32 N)
	{
		Edge = 1.f - Ease(.445f, .5f, float((UV - FVector2D(.5, .5)).GetAbsMax()));
		const float XF = FMath::Clamp(float(UV.X), .015625f, .984375f) * N - .5f;
		const float YF = FMath::Clamp(float(UV.Y), .015625f, .984375f) * N - .5f;
		Origin.X = FMath::Clamp(FMath::FloorToInt(XF), 0, N - 2);
		Origin.Y = FMath::Clamp(FMath::FloorToInt(YF), 0, N - 2);
		X = XF - Origin.X;
		Y = YF - Origin.Y;
	}

	FLinearColor FFootprint::Read(const FFloat16Color* Data, int32 N) const
	{
		const FFloat16Color* A = Data + Origin.Y * N + Origin.X;
		const FLinearColor Row0 = FMath::Lerp(A[0].GetFloats(), A[1].GetFloats(), X);
		const FLinearColor Row1 = FMath::Lerp(A[N].GetFloats(), A[N + 1].GetFloats(), X);
		return FMath::Lerp(Row0, Row1, Y);
	}

	// Only the physical layout determines which cell a saved history belongs to.
	// The original signature is retained for snapshots written before that split.
	uint32 InputHash(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface, bool bLegacy)
	{
		uint32 H = GetTypeHash(S.Resolution);
		auto Add = [&H](const auto& Value) { H = HashCombineFast(H, GetTypeHash(Value)); };
		Add(S.RegionCenter); Add(S.RegionExtent);
		if (bLegacy) { Add(S.BayCenter); Add(S.BayRadius); }
		Add(S.bOcean); Add(S.bLakeIce);
		if (bLegacy) { Add(S.bLocalWind); }
		Add(S.InitialIce);
		Add(Surface.GetActorRotation().Yaw); Add(Surface.GetActorScale3D()); Add(Surface.WaterBody->Depth);
		Add(S.Shore.Num()); Add(S.Pools.Num());
		if (bLegacy) { Add(S.Shelters.Num()); }
		if (!Surface.BedGrid.Depths.IsEmpty())
		{
			Add(Surface.BedGrid.Size.X); Add(Surface.BedGrid.Size.Y); Add(Surface.BedGrid.Depths.Num());
			Add(Surface.BedGrid.LocalMin); Add(Surface.BedGrid.LocalMax); Add(Surface.BedGrid.Reflection);
		}
		for (const auto& P : S.Shore)
		{
			Add(P.Position); Add(P.Slope); Add(P.Hardness); Add(P.Exposure);
		}
		for (const auto& P : S.Pools)
		{
			Add(P.Center); Add(P.Floor); Add(P.Radius); Add(P.Sill); Add(P.InitialLevel); Add(P.MouthHeading);
		}
		if (bLegacy)
		{
			for (const auto& P : S.Shelters) { Add(P.Center); Add(P.Radius); Add(P.Exposure); }
		}
		return H;
	}

	static uint32 WindInputs(const UDreamWaterCoastComponent& S)
	{
		uint32 H = HashCombineFast(GetTypeHash(S.bLocalWind), GetTypeHash(S.Shelters.Num()));
		H = HashCombineFast(H, GetTypeHash(S.bWindTerrain));
		H = HashCombineFast(H, GetTypeHash(S.WindSeaGain));
		for (const auto& P : S.Shelters)
		{
			H = HashCombineFast(H, GetTypeHash(P.Center));
			H = HashCombineFast(H, GetTypeHash(P.Radius));
			H = HashCombineFast(H, GetTypeHash(P.Exposure));
		}
		return H;
	}

	static float ShelterAt(const UDreamWaterCoastComponent& S, FVector2D Local)
	{
		float Shelter = 1.f;
		for (const auto& Mask : S.Shelters)
		{
			if (Mask.Center.ContainsNaN()) { continue; }
			const float D = float((Local - Mask.Center).Size()) / Safe(Mask.Radius, 1.f, 1.e6f);
			Shelter *= FMath::Lerp(Unit(Mask.Exposure), 1.f, Ease(.35f, 1.f, D));
		}
		return Shelter;
	}
}

int32 FDreamWaterCoastRuntime::Closest(FVector2D P) const
{
	const FVector2D UV = (P - Centre) / Span + FVector2D(.5, .5);
	if (UV.X < 0. || UV.X >= 1. || UV.Y < 0. || UV.Y >= 1.) { return INDEX_NONE; }
	return int32(UV.X * N) + N * int32(UV.Y * N);
}

bool FDreamWaterCoastRuntime::Prepare(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, CoastPrepare);
	using namespace DreamWater::Coast;
	const uint32 NewHash = InputHash(S, Surface, false);
	// A brush may alter the existing array without changing its dimensions.
	// Refresh depths but keep the compatible ice and moisture history.
	const uint32 Hydro = HashCombineFast(HashCombineFast(GetTypeHash(Surface.FlowSpeed),
		GetTypeHash(Surface.Extent)), Surface.BedGrid.ContentHash());
	const uint32 Wind = WindInputs(S);
	const bool bRecreate = N == 0 || ConfigHash != NewHash;
	const bool bBed = bRefresh || bRecreate || Hydro != HydroHash;
	const bool bWind = Wind != WindConfigHash;
	const FVector2D Anchor = S.RegionCenter.ContainsNaN() ? FVector2D::ZeroVector : S.RegionCenter;
	const FVector2D NextBay(Surface.GetActorTransform().TransformVector(FVector(S.BayCenter.ContainsNaN() ? Anchor : S.BayCenter, 0.)));
	const double NextSpan = Safe(S.BayRadius, 50.f, 200000.f) * 2.;
	const bool bBay = bRecreate || NextBay != Bay || NextSpan != BaySpan;
	if (!bBed && !bWind && !bBay) { return false; }
	ConfigHash = NewHash;
	LegacyConfigHash = InputHash(S, Surface, true);
	HydroHash = Hydro;
	WindConfigHash = Wind;
	bRefresh = false;
	bDirty = true;
	Frame = Surface.GetActorTransform();
	if (bBay)
	{
		// Flashes already have world-relative positions. Rebuild density at
		// the new location and let UpdateBay discard events outside the mask.
		Bay = NextBay;
		BaySpan = NextSpan;
		Colonies.Reset();
	}
	if (bBed || bWind) { WindSampleAge = Step * 2.f; }
	if (bRecreate || !S.bLocalWind)
	{
		Winds.Reset();
		bHasWind = false;
		WindElapsed = WindSampleAge = 0.f;
	}
	if (!bBed)
	{
		if (bWind)
		{
			for (int32 I = 0; I < Count; ++I)
			{
				Cells[I].Shelter = ShelterAt(S, FVector2D(Frame.InverseTransformVector(FVector(Point(I), 0.))));
				if (!S.bLocalWind) { Cells[I].Wind = FVector2f::ZeroVector; Cells[I].Sea = {}; }
			}
		}
		return true;
	}
	if (bRecreate)
	{
		N = FMath::Clamp(S.Resolution, 32, 256);
		Count = N * N;
		Centre = FVector2D(Frame.TransformVector(FVector(Anchor, 0.)));
		const FVector U = Frame.TransformVector(FVector(Safe(float(S.RegionExtent.X), 50.f, 1.e6f), 0., 0.)).GetAbs();
		const FVector V = Frame.TransformVector(FVector(0., Safe(float(S.RegionExtent.Y), 50.f, 1.e6f), 0.)).GetAbs();
		Span = FVector2D(FMath::Max(1., 2. * (U.X + V.X)), FMath::Max(1., 2. * (U.Y + V.Y)));
		Cells.Init(FCell(), Count);
		Pixels.SetNumZeroed(Count * PlaneCount);
		FMemory::Memzero(Pixels.GetData(), Pixels.Num() * sizeof(FFloat16Color));
		Pools.SetNum(S.Pools.Num());
		for (int32 I = 0; I < Pools.Num(); ++I)
		{
			Pools[I] = { Safe(S.Pools[I].InitialLevel, Safe(S.Pools[I].Floor, -3000.f, 2000.f), 3000.f), 0.f };
		}
		Transport.SetNumZeroed(Count);
		Flashes.Reset();
		Impacts.Reset();
		bNew = true;
	}
	Foreshore.Reset();
	bGrid = !Surface.BedGrid.Depths.IsEmpty();
	const float Pitch = FMath::Max(1.f, float(FMath::Min(Span.X, Span.Y) * .5 / N));
	const float MeanDepth = Safe(Surface.WaterBody->Depth, 0.f, 50000.f);
	const float Weather = Surface.WaterBody->GetLevelOffset();
	for (int32 I = 0; I < Count; ++I)
	{
		FCell& C = Cells[I];
		const FVector2D P = Point(I);
		const FVector2D Local(Frame.InverseTransformVector(FVector(P, 0.)));
		const FVector At = Frame.GetTranslation() + FVector(P, 0.);
		FDreamWaterHydroSample H;
		// Dry hulls and temporarily exposed shoals must not cut permanent holes in the bed.
		Surface.QueryHydro(At, H, true);
		float GridDepth = 0.f;
		const bool bSampled = bGrid && Surface.BedGrid.Sample(Local, GridDepth);
		C.bValid = H.bOwnsColumn;
		C.Current = C.bValid ? FVector2f(H.Velocity) : FVector2f::ZeroVector;
		C.Bank = C.bValid ? FMath::Max(0.f, H.DistanceToBank) : 0.f;
		float Depth = C.bValid ? Safe(H.RestHeight - H.BottomHeight - Weather, -3000.f, 50000.f) : MeanDepth;
		if (bSampled) { Depth = S.Shore.IsEmpty() ? Safe(GridDepth, -3000.f, 50000.f) : MeanDepth; }
		C.Bed = Profile(S, Frame, Local, Depth);
		C.Depth = -C.Bed.Height;
		if (!S.Shore.IsEmpty()) { C.Bank = FMath::Max(0.f, C.Bed.Distance); }
		else if (bSampled)
		{
			GridBank(C.Bed, Surface.BedGrid, Frame, Local, GridDepth, Pitch);
			if (C.Bed.Slope > .005f) { C.Bank = FMath::Min(C.Bank, FMath::Max(0.f, C.Bed.Distance)); }
		}
		C.Shelter = ShelterAt(S, Local);
		if (!S.bLocalWind) { C.Wind = FVector2f::ZeroVector; C.Sea = {}; }
		C.Runnel = float(.5 + .3 * FMath::Sin(Local.Y * .021 + FMath::Sin(Local.X * .012))
			+ .2 * FMath::Sin(Local.X * .044 + Local.Y * .029));
		const float InitialColumn = C.Depth + Weather + Level(C);
		if (bRecreate && S.bLakeIce && C.bValid && InitialColumn > 0.f)
		{
			C.Ice = FMath::Min(Safe(S.InitialIce, 0.f, 100.f) * C.IceCapacity(), .92f * InitialColumn);
			C.Temperature = C.Ice > .001f ? 0.f : FMath::Lerp(0.15f, 3.9f, Ease(10.f, 440.f, C.Depth));
		}
		// Processing the littoral band only keeps a 10 km ocean's cost independent of its area.
		C.bShoreCell = C.bValid && (!S.Shore.IsEmpty() || !S.Pools.IsEmpty() || C.Bank < 275.f
			|| (bSampled && C.Bed.Slope > .005f) || C.Sediment > .0001f || C.Foam > .0001f)
			&& FMath::Abs(C.Depth) < 245.f + Safe(S.TideRange, 0.f, 500.f) + 3.f * Ocean.R;
		if (C.bShoreCell) { Foreshore.Add(I); }
	}
	return true;
}
