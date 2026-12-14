// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterFlow.h"
#include "DreamWaterBody.h"
#include "DreamWaterCoastRuntime.h"
#include "DreamWaterHydroTextures.h"
#include "DreamWaterSurface.h"

namespace DreamWater::ShoreTable
{
	// One texel on either side stores the constant extension past the end
	// knots. In between, the authored curve runs along Y, never along the
	// full extent of the ocean. Keep in sync with DreamWaterCoast.ush.
	constexpr int32 Columns = 2048;

	static FVector2f Split(double Cm)
	{
		const FFloat16 High(float(FMath::Clamp(Cm / 1024., -65000., 65000.)));
		return FVector2f(High.GetFloat(), float(FMath::Clamp(Cm - High.GetFloat() * 1024., -65000., 65000.)));
	}

	static bool Inside(const FDreamWaterCoastRuntime* R, const FTransform& Frame, const FDreamWaterTidePool& Pool)
	{
		if (!R || !R->N) { return false; }
		const double Radius = 1.32 * DreamWater::Coast::Safe(Pool.Radius, 20.f, 30000.f);
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const FVector2D P = Pool.Center + FVector2D(Corner & 1 ? Radius : -Radius, Corner & 2 ? Radius : -Radius);
			if (R->Foot(FVector2D(Frame.TransformVector(FVector(P, 0.)))).Edge < .999f) { return false; }
		}
		return true;
	}
}

void FDreamWaterChannel::RasterizeShore(const ADreamWaterSurface& Water, TObjectPtr<UTexture2D>& Texture)
{
	using namespace DreamWater::ShoreTable;
	const FTransform& Frame = Water.GetActorTransform();
	const auto& Settings = *Water.Coast;
	uint32 Key = HashCombineFast(BedSignature(Water), GetTypeHash(Frame.GetRotation()));
	Key = HashCombineFast(Key, GetTypeHash(Frame.GetScale3D()));
	if (bReady && Texture && Mapping.B < 0.f && Revision == Key) { return; }
	Revision = Key;
	Mouths.Reset();
	Guards.Reset();
	Projections.Reset();
	DetailPoints.Reset();

	TArray<const FDreamWaterTidePool*, TInlineAllocator<4>> Remote;
	for (const auto& Pool : Settings.Pools)
	{
		if (!Pool.Center.ContainsNaN() && !Inside(Settings.Runtime.Get(), Frame, Pool)) { Remote.Add(&Pool); }
	}
	// No new sampler. A negative mapping selects this static table instead of
	// the two flow panels. Stored pool descriptors are only needed outside the
	// detailed swash region. Ocean level, waves and sand are never baked here.
	const auto& Keys = Settings.Shore;
	const bool bCurve = !Keys.IsEmpty() && !Keys[0].Position.ContainsNaN() && !Keys.Last().Position.ContainsNaN();
	const FVector2D Start = bCurve ? Keys[0].Position : FVector2D::ZeroVector;
	const double Span = bCurve ? FMath::Max(.01, Keys.Last().Position.Y - Start.Y) : 0.;
	// When several knots fall in a few texels (e.g. a tiny headland on a
	// multi-kilometre shore), uniform sampling can erase an entire dry strip.
	// Keep the exact cubic keys instead. Ordinary coasts retain a single tap.
	const double Spacing = Span / (Columns - 3.);
	bool bFine = false;
	if (bCurve)
	{
		for (int32 I = 1; I < Keys.Num(); ++I)
		{
			const double Step = Keys[I].Position.Y - Keys[I - 1].Position.Y;
			if (!FMath::IsFinite(Step) || Step <= 0. || Keys[I].Position.ContainsNaN()) { bFine = false; break; }
			bFine |= Step < 8. * Spacing;
		}
	}

	RemotePools = Remote.Num();
	const int32 FirstPool = bFine ? (Keys.Num() + 1) * 2 : Columns;
	const int32 Count = FirstPool + RemotePools * 2;
	Size = FIntPoint(FMath::Min(Columns, Count), FMath::DivideAndRoundUp(Count, Columns));
	const int32 Area = Size.X * Size.Y;
	if (bFine)
	{
		Pixels.Reset();
		Precise.SetNumZeroed(Area);
		Mapping = FLinearColor(float(Size.X), 0.f, -float(Size.Y), -float(Keys.Num()));
		const FVector X = Frame.GetScaledAxis(EAxis::X), Y = Frame.GetScaledAxis(EAxis::Y);
		Precise[0] = FLinearColor(float(X.X), float(X.Y), float(Y.X), float(Y.Y));
		for (int32 I = 0; I < Keys.Num(); ++I)
		{
			const auto& K = Keys[I];
			Precise[2 * I + 2] = FLinearColor(float(K.Position.X), float(K.Position.Y),
				float(DreamWater::Coast::Tangent(Keys, I)), DreamWater::Coast::Safe(K.Slope, .005f, 4.f));
			Precise[2 * I + 3] = FLinearColor(DreamWater::Coast::Unit(K.Hardness), 0.f, 0.f, 0.f);
		}
	}
	else
	{
		Precise.Reset();
		Pixels.SetNumZeroed(Area);
		Mapping = FLinearColor(float(Start.X), float(Start.Y), -float(Size.Y), bCurve ? float(1. / Span) : 0.f);
	}
	if (bCurve && !bFine)
	{
		const FVector2D Across(Frame.GetScaledAxis(EAxis::X));
		const TConstArrayView<FDreamWaterTidePool> NoPools;
		for (int32 I = 0; I < Columns; ++I)
		{
			const double Y = I == 0 ? Start.Y - 1. : I == Columns - 1 ? Start.Y + Span + 1.
				: FMath::Lerp(Start.Y, Keys.Last().Position.Y, (I - 1.) / (Columns - 3.));
			const auto P = DreamWater::Coast::Profile(Keys, NoPools, Frame, FVector2D(Start.X, Y), 50000.f);
			const double Projection = Across | FVector2D(P.Outward);
			const FVector2f X = Split(FMath::Abs(Projection) > UE_SMALL_NUMBER ? -P.Distance / Projection : 0.);
			const float Rise = float(FMath::Clamp(Projection * P.Slope, -65000., 65000.));
			Pixels[I] = FFloat16Color(FLinearColor(X.X, X.Y, Rise, P.Hardness));
		}
	}
	for (int32 I = 0; I < Remote.Num(); ++I)
	{
		const auto& Pool = *Remote[I];
		const float Sill = DreamWater::Coast::Safe(Pool.Sill, -2000.f, 2000.f);
		const float Base = DreamWater::Coast::Safe(Pool.Floor, -3000.f, Sill - .1f);
		const float Radius = DreamWater::Coast::Safe(Pool.Radius, 20.f, 30000.f);
		const float Yaw = FMath::DegreesToRadians(DreamWater::Coast::Safe(Pool.MouthHeading, -36000.f, 36000.f));
		const int32 Slot = FirstPool + 2 * I;
		const FLinearColor Basin(Radius, Sill, Base, FMath::UnwindRadians(Yaw));
		if (bFine)
		{
			Precise[Slot] = FLinearColor(0.f, float(Pool.Center.X), 0.f, float(Pool.Center.Y));
			Precise[Slot + 1] = Basin;
		}
		else
		{
			const FVector2f X = Split(Pool.Center.X - Start.X), Y = Split(Pool.Center.Y - Start.Y);
			Pixels[Slot] = FFloat16Color(FLinearColor(X.X, X.Y, Y.X, Y.Y));
			Pixels[Slot + 1] = FFloat16Color(Basin);
		}
	}
	bReady = bFine ? DreamWater::Hydro::UploadPrecise(Texture, Size, Precise) : DreamWater::Hydro::Upload(Texture, Size, Pixels);
}
