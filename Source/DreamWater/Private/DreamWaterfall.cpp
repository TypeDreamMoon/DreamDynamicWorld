// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterfall.h"
#include "DreamWaterfallMeshComponent.h"
#include "DreamWaterBody.h"
#include "DreamWaterSurface.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldQuality.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

ADreamWaterfall::ADreamWaterfall()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	Curtain = CreateDefaultSubobject<UDreamWaterfallMeshComponent>(TEXT("Curtain"));
	SetRootComponent(Curtain);
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Spray(TEXT("/DreamDynamicWorld/Water/M_DreamWaterSpray.M_DreamWaterSpray"));
	Curtain->SetMaterial(0, Spray.Get());
}

float ADreamWaterfall::FlightSeconds(float Height, float Gravity)
{
	if (!FMath::IsFinite(Height) || !FMath::IsFinite(Gravity) || Height <= 0.f || Gravity <= 0.f) { return 0.f; }
	return FMath::Sqrt(2.f * FMath::Min(20000.f, Height) / FMath::Clamp(Gravity, 50.f, 10000.f));
}

void ADreamWaterfall::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Refresh(0.f);
}

void ADreamWaterfall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (DeltaSeconds > 0.f && FMath::IsFinite(DeltaSeconds)) { Refresh(DeltaSeconds); }
}

FVector ADreamWaterfall::GetLandingPoint() const
{
	const FDreamWaterfallFrame& F = Curtain->Frame();
	return GetActorTransform().TransformPosition(FVector(F.Travel(), 0., -F.Height()));
}

float ADreamWaterfall::MistAt(FVector Position) const
{
	const FDreamWaterfallFrame& F = Curtain->Frame();
	if (F.Mist <= 0.f || Position.ContainsNaN() || !F.HasImpact()) { return 0.f; }
	FVector P = GetActorTransform().InverseTransformVector(Position - GetLandingPoint());
	P -= FVector(F.Wind) * .29;
	const double H = FMath::Clamp(.31 * F.Height(), 110., 580.);
	P.Z = (P.Z - .4 * H) / H;
	P.X /= FMath::Max(120., .58 * F.Width);
	P.Y /= FMath::Max(80., .95 * F.Width);
	return FMath::Clamp(F.Mist * F.Discharge * float(1. - FMath::SmoothStep(.12, 1., P.SizeSquared())), 0.f, 1.f);
}

void ADreamWaterfall::Refresh(float DeltaSeconds)
{
	const auto Value = [](float V, float Limit) { return FMath::IsFinite(V) ? FMath::Clamp(V, 0.f, Limit) : 0.f; };
	const UWorld* World = GetWorld();
	if (!World || !Curtain) { return; }
	const FTransform Xform = GetActorTransform();
	const FDreamWaterfallFrame Old = Curtain->Frame();
	FDreamWaterfallFrame F;
	F.Width = FMath::Max(10.f, Value(Width, 6000.f));
	F.Discharge = Value(Flow, 2.f);
	F.Gravity = FMath::Max(50.f, Value(-World->GetGravityZ(), 10000.f));
	F.Mist = Value(Mist, 2.f);
	F.Impact = Value(Impact, 2.f);
	F.bFine = UDreamWorldQuality::GetLevel(EDreamWorldQualityGroup::Particles) >= 2;
	F.Speed = Value(LipSpeed, 2000.f);
	if (IsValid(Upstream))
	{
		FDreamWaterSample Feed;
		const FVector Lip = GetActorLocation() - GetActorForwardVector() * 15.;
		// A valid XY column does not mean it reaches the ledge. Ignore local
		// impact rings and feather the last few centimetres of the moving sheet.
		const bool bFed = Upstream->SampleHullWater(Lip, nullptr, Feed) && !Feed.bLoadBearing
			&& Feed.BottomHeight < Lip.Z;
		F.Speed = bFed ? Value(float(Feed.Velocity | GetActorForwardVector()), 2000.f) : 0.f;
		const float Margin = FMath::Clamp(.26f * (Feed.Height - Feed.BottomHeight), 2.f, 18.f);
		F.Discharge *= bFed ? FMath::SmoothStep(-Margin, -.35f * Margin, float(Feed.Height - Lip.Z)) : 0.f;
	}
	F.Speed *= FMath::Sqrt(F.Discharge);
	const bool bInitial = DeltaSeconds == 0.f || Old.Width <= 0.f;
	const bool bRunning = F.Speed > .1f && F.Discharge > .001f;
	if (!bRunning && !bInitial)
	{
		F.Speed = Old.Speed;
		F.Discharge = Old.Discharge;
	}
	// Drop remains the authored landing for a standalone fall. With an
	// assigned receiver it is only a starting guess and a dry sheet length.
	// 未设接收潭时使用手工落差。指定后若落空，仅保留自由水帘和空中碎滴。
	float Depth = FMath::Max(10.f, Value(Drop, 20000.f));
	const double LipZ = Xform.GetLocation().Z;
	const auto ReadPool = [this](FVector At, FDreamWaterSample& Pool)
	{
		return Basin->SampleHullWater(At, nullptr, Pool) && !Pool.bLoadBearing
			&& FMath::IsFinite(Pool.Height) && Pool.Height > Pool.BottomHeight;
	};
	bool bCaught = !Basin;
	bool bDrowned = false;
	if (IsValid(Basin))
	{
		const double Vertical = Xform.GetScaledAxis(EAxis::Z).Z;
		// Retain the usual two height corrections, then verify the actual
		// end point. A correction can move the jet across a narrow bank.
		// A flat pool converges as soon as its sampled height is unchanged.
		const auto Intersect = [&](float Guess)
		{
			if (Vertical < .01 || !FMath::IsFinite(Guess) || Guess <= 0.f || Guess > 20000.f) { return false; }
			for (int32 I = 0; I < 4; ++I)
			{
				const float X = F.Speed * FlightSeconds(Guess, F.Gravity);
				const FVector End = Xform.TransformPosition(FVector(X, 0., -Guess));
				FDreamWaterSample Pool;
				if (!ReadPool(End, Pool)) { return false; }
				if (Pool.Height >= LipZ) { bDrowned = true; return false; }
				const float Next = float((Xform.TransformPosition(FVector(X, 0., 0.)).Z - Pool.Height) / Vertical);
				if (!FMath::IsFinite(Next) || Next <= 0.f || Next > 20000.f) { return false; }
				if (Next == Guess || (I >= 2 && FMath::Abs(End.Z - Pool.Height) <= 2.))
				{
					Depth = Guess;
					return true;
				}
				Guess = Next;
			}
			return false;
		};
		bCaught = Intersect(Depth);
		if (!bCaught && !bDrowned && Vertical >= .01 && IsValid(Basin->WaterBody.Get()))
		{
			// An approximate Drop can overshoot a narrow receiving pond.
			// Its mean plane seeds one retry, never an unverified contact.
			const double Mean = Basin->GetActorLocation().Z
				+ (Basin->WaterBody->bMoveOwner ? 0.f : Basin->WaterBody->GetLevelOffset());
			const float Guess = float((LipZ - Mean) / Vertical);
			if (Guess != Depth) { bCaught = Intersect(Guess); }
		}
		if (!bCaught && !bDrowned)
		{
			// Even the manual endpoint can miss a small pool covering the lip.
			FDreamWaterSample LipWater;
			bDrowned = ReadPool(Xform.GetLocation(), LipWater) && LipWater.Height >= LipZ;
		}
	}
	if (!bCaught)
	{
		// Do not paint a pool on dry ground. Old rock wetness still decays.
		// 潭面漫过崖口时没有自由落差，退水后从崖口重新开始下落。
		F.Mist = F.Impact = 0.f;
		if (bDrowned) { Depth = 0.f; }
	}
	F.Flight = FlightSeconds(Depth, F.Gravity);
	const float Step = DeltaSeconds / FMath::Max(.01f, F.Flight);
	F.Youngest = bRunning ? 0.f : bInitial ? 1.f : FMath::Min(1.f, Old.Youngest + Step);
	F.Oldest = bInitial ? 1.f : FMath::Min(1.f, (Old.Youngest >= 1.f && bRunning ? 0.f : Old.Oldest) + Step);
	if (bDrowned) { F.Youngest = F.Oldest = 1.f; }
	Clock += DeltaSeconds;
	F.Clock = float(FMath::Fmod(Clock, 2048.));
	const FVector End = Xform.TransformPosition(FVector(F.Travel(), 0., -Depth));
	if (const UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(this))
	{
		const FVector V = Wind->SampleWindVelocity(End + FVector(0, 0, 120));
		if (!V.ContainsNaN()) { F.Wind = FVector3f(Xform.InverseTransformVectorNoScale(V.GetClampedToMaxSize(900.))); }
	}
	// A gust entrains the suspended mist over a short interval. It must never
	// translate the lip, the main sheet, the impact strip or its wave impulses.
	if (!bInitial) { F.Wind = FMath::Lerp(Old.Wind, F.Wind, 1.f - FMath::Exp(-DeltaSeconds * 4.6f)); }
	const bool bLanding = F.HasImpact();
	const float Target = bLanding ? FMath::Clamp(F.Mist * F.Discharge, 0.f, 1.f) : 0.f;
	Wetness = bInitial ? Target : FMath::Lerp(Wetness, Target, 1.f - FMath::Exp(-DeltaSeconds * (Target > Wetness ? 1.9f : .075f)));
	Curtain->Publish(F);
	if (!bLanding || F.Impact <= 0.f || !IsValid(Basin) || !Basin->bInteractive || World->GetNetMode() == NM_DedicatedServer || DeltaSeconds <= 0.f)
	{
		PulseAge = 0.f;
		return;
	}

	const float Interval = FMath::Clamp(.115f / F.Discharge, .058f, .5f);
	PulseAge += FMath::Min(DeltaSeconds, .24f);
	for (int32 N = 0; N < 3 && PulseAge >= Interval; ++N)
	{
		PulseAge -= Interval;
		Pulse = (Pulse + 1) % 4096;
		const double T = FMath::Frac(double(Pulse) * .61803398875);
		const double Across = (T - .5) * .83 * F.Width;
		const double Forward = .045 * F.Travel() * FMath::Cos(11. * T);
		const FVector At = Xform.TransformPosition(FVector(F.Travel() + Forward, Across, -Depth));
		// SplashAt intentionally projects arbitrary heights onto the water.
		// Never project a wide strip onto another ledge beside the impact.
		const float Radius = FMath::Clamp(.145f * F.Width, 12.f, 96.f);
		FDreamWaterSample Pool;
		if (!ReadPool(At, Pool) || Pool.Height >= LipZ || FMath::Abs(At.Z - Pool.Height) > Radius) { continue; }
		const float Energy = FMath::Clamp(.0043f * F.Flight * F.Gravity * F.Discharge, .15f, 9.f);
		Basin->SplashAt(At, Radius, Energy * F.Impact);
	}
}
