// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterShoreRelief.h"

#include "DreamWaterHydro.h"
#include "DreamWaterSurface.h"

namespace DreamWater::Strand
{
	static bool Valid(const FDreamWaterShoreDetail& D)
	{
		return !D.Center.ContainsNaN() && !D.Radii.ContainsNaN() && D.Radii.GetMin() >= 1.
			&& D.Radii.GetMax() <= 2500. && FMath::IsFinite(D.Rise) && FMath::Abs(D.Rise) > .001f;
	}

	static float Elevation(const FDreamWaterShoreDetail& D, double R2)
	{
		return FMath::Clamp(D.Rise, -35.f, 250.f) * (1.f - FMath::SmoothStep(.03f, 1.f, float(R2)));
	}
}

float FDreamWaterShoreDetail::Relief(FVector2D Local) const
{
	if (!DreamWater::Strand::Valid(*this) || Local.ContainsNaN()) { return 0.f; }
	return DreamWater::Strand::Elevation(*this, ((Local - Center) / Radii).SizeSquared());
}

void DreamWater::Strand::Apply(TConstArrayView<FDreamWaterShoreDetail> Details, const FTransform& Frame,
	FVector2D Local, FDreamWaterHydroSample& Column, FIntPoint* OutRange)
{
	if (OutRange) { *OutRange = FIntPoint(INDEX_NONE, 0); }
	if (Details.IsEmpty()) { return; }
	float Rock = 0.f, Hollow = 0.f;
	const float WaterDepth = Column.RestHeight - Column.BottomHeight;
	const FVector2D Current = Column.Velocity;
	const double Speed = Current.Size();
	FVector2D Turn(0., 0.);
	float Closest = 0.f;
	for (int32 I = 0; I < Details.Num(); ++I)
	{
		const FDreamWaterShoreDetail& D = Details[I];
		const FVector2D Q = Local - D.Center;
		if (FMath::Abs(Q.X) >= 3.6 * D.Radii.X || FMath::Abs(Q.Y) >= 3.6 * D.Radii.Y || !Valid(D)) { continue; }
		const FVector2D P = Q / D.Radii;
		const double R2 = P.SizeSquared();
		// Only positive relief can deflect a later flow beyond the footprint.
		// 缓存几何影响范围，不把当前静水、淹没或退潮状态固化到河口。
		if (OutRange && (R2 < 1. || (D.Rise > 0.f && R2 < 12.96)))
		{
			if (OutRange->X == INDEX_NONE) { OutRange->X = I; }
			OutRange->Y = I + 1 - OutRange->X;
		}
		const float Rise = Elevation(D, R2);
		Rock = FMath::Max(Rock, Rise);
		Hollow = FMath::Min(Hollow, Rise);
		if (D.Rise <= 0.f || Speed < .001 || R2 >= 12.96) { continue; }

		// Split the flow around the exposed rim. In the lee a short return
		// current closes the two flanks. Overtopping progressively drowns it.
		// Use the strongest local correction so overlapping flanks cannot pump.
		const float Exposure = 1.f - FMath::SmoothStep(.55f, 2.5f, WaterDepth / FMath::Min(250.f, D.Rise));
		const float Gain = Exposure * (1.f - FMath::SmoothStep(1.f, 12.96f, float(R2)));
		if (Gain <= Closest) { continue; }
		Closest = Gain;
		const FVector2D F = Current / Speed;
		const FVector2D N = FVector2D(Frame.TransformVectorNoScale(FVector(P, 0.))).GetSafeNormal();
		const double X = F | N;
		const double Lee = FMath::SmoothStep(.73, .989, X) * (1. - FMath::SmoothStep(3., 11., R2));
		const FVector2D Bend = (Current - N * (2. * (Current | N))) / FMath::Max(1., R2);
		Turn = FMath::Lerp(Bend, Current * -1.24, Lee) * Gain;
	}
	Column.BottomHeight += Rock + Hollow;
	Column.Velocity += Turn;
}

void DreamWater::Strand::FContacts::Advance(ADreamWaterSurface& Surface, float DeltaSeconds)
{
	const TArray<FDreamWaterShoreDetail>& Details = Surface.Coast->ShoreDetails;
	if (Traces.Num() != Details.Num())
	{
		Traces.Reset();
		Traces.SetNum(Details.Num());
		Elapsed = 0.f;
	}
	Elapsed += FMath::Clamp(DeltaSeconds, 0.f, .2f);
	if (Elapsed < 1.f / 20.f) { return; }
	const float Dt = Elapsed;
	Elapsed = 0.f;
	const FTransform& Frame = Surface.GetActorTransform();
	for (int32 I = 0; I < Details.Num(); ++I)
	{
		const FDreamWaterShoreDetail& D = Details[I];
		FTrace& T = Traces[I];
		if (D.Rise <= 0.f || !Valid(D)) { T = {}; continue; }
		const uint32 Key = HashCombineFast(GetTypeHash(D.Center), HashCombineFast(GetTypeHash(D.Radii), GetTypeHash(D.Rise)));
		// The +X axis of the authored shoreline faces the incident sea.
		const FVector Tip = Frame.TransformPosition(FVector(D.Center + FVector2D(1.09 * D.Radii.X, 0.), 0.));
		FDreamWaterSample Water;
		const bool bWet = Surface.SampleHullWater(Tip, nullptr, Water) && !Water.bLoadBearing;
		const float Depth = bWet ? FMath::Max(0.f, Water.Height - Water.BottomHeight) : 0.f;
		const float Cover = FMath::SmoothStep(0.f, FMath::Clamp(D.Rise, 2.f, 250.f), Depth);
		if (!T.bPrimed || T.Shape != Key)
		{
			T = { Cover, 0.f, 0.f, Key, true };
			continue;
		}
		T.Delay -= Dt;
		const float Delta = Cover - T.Fraction;
		T.Fraction = Cover;
		if (!bWet) { T.Pending = 0.f; continue; }
		T.Pending = FMath::Clamp(T.Pending * FMath::Exp(-3.4f * Dt) + Delta, -1.f, 1.f);
		if (FMath::Abs(T.Pending) < .16f || T.Delay > 0.f) { continue; }

		// The two disturbances share a bounded fraction of the incoming
		// displacement. Quiescent or fully submerged details have no source.
		const float Radius = FMath::Clamp(float(D.Radii.GetMin()) * .64f, 7.5f, 41.f);
		const float Amplitude = FMath::Min(2.4f, .15f * D.Rise) * T.Pending;
		for (const double Side : { -1., 1. })
		{
			const FVector SidePoint = Frame.TransformPosition(FVector(D.Center +
				FVector2D(.51 * D.Radii.X, Side * 1.03 * D.Radii.Y), 0.));
			Surface.SplashAt(FVector(SidePoint.X, SidePoint.Y, Water.Height), Radius, .5f * Amplitude);
		}
		T.Delay = .24f;
		T.Pending = 0.f;
	}
}
