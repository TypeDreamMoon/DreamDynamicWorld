// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterInteraction.h"
#include "DreamWaterStats.h"

#include "DreamWaterBody.h"
#include "DreamWaterHydro.h"
#include "DreamWaterHullWind.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSurface.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"

namespace DreamWater::Interaction
{
	constexpr int32 MaxPoints = 8;
	constexpr int32 MaxSplashes = 4;
	constexpr double MinWakeSpeed = 12.0;

	static double Safe(float Value, double Limit)
	{
		return FMath::IsFinite(Value) ? FMath::Clamp(double(Value), 0.0, Limit) : 0.0;
	}
}

double FDreamWaterPontoon::VolumeCubicMetres() const
{
	if (!FMath::IsFinite(Radius) || Radius < 1.0f || Radius > 1000.0f || Offset.ContainsNaN())
	{
		return 0.0;
	}
	const double R = Radius * 0.01;
	return (4.0 / 3.0) * UE_DOUBLE_PI * R * R * R;
}

double FDreamWaterPontoon::ImmersedFraction(double Surface, double Bed) const
{
	if (!FMath::IsFinite(Surface) || !FMath::IsFinite(Bed) || Surface <= Bed || VolumeCubicMetres() <= 0.0)
	{
		return 0.0;
	}
	// Spherical cap, normalised by the full volume. Subtract the part buried below the actual local bed.
	auto Below = [this](double Z)
	{
		const double T = FMath::Clamp(0.5 + Z / (2.0 * Radius), 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	};
	return FMath::Clamp(Below(Surface) - Below(Bed), 0.0, 1.0);
}

FVector UDreamWaterInteractionComponent::DragForce(FVector RelativeVelocity, double WetMass, double Linear, double Quadratic, double DeltaTime)
{
	if (RelativeVelocity.ContainsNaN() || !FMath::IsFinite(WetMass) || WetMass <= 0.0 || !FMath::IsFinite(Linear)
		|| !FMath::IsFinite(Quadratic) || !FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0)
	{
		return FVector::ZeroVector;
	}
	// Integrate dv/dt = -a v - b |v|v over this step and return equivalent force. Even for a hitch,
	// a point's drag impulse cannot carry its share of the hull through the velocity of the water.
	const double A = FMath::Max(0.0, Linear);
	const double B = FMath::Max(0.0, Quadratic) * RelativeVelocity.Size() * 0.01;
	const double E = FMath::Exp(-A * DeltaTime);
	const double Remaining = E / (1.0 + B * (A > 1.e-7 ? (1.0 - E) / A : DeltaTime));
	return RelativeVelocity * (WetMass * (1.0 - Remaining) / DeltaTime);
}

void UDreamWaterInteractionComponent::FSupport::Add(FVector Arm, FVector Force)
{
	Linear += Force;
	Moment += Arm ^ Force;
}

void UDreamWaterInteractionComponent::FSupport::Resolve(const FTransform& Frame, double ScaleOverMass)
{
	Linear *= ScaleOverMass;
	Air *= ScaleOverMass;
	Moment = Frame.InverseTransformVectorNoScale(Moment) * ScaleOverMass;
}

bool UDreamWaterInteractionComponent::FSupport::ChangedSince(const FSupport& Previous, FVector HalfSpan, double Gravity) const
{
	// A light crosswind can move a skiff well below the heave threshold. Compare against
	// the last awake load so even a slowly rising breeze can unseat a sleeping hull.
	if ((Air - Previous.Air).SizeSquared2D() >= FMath::Square(4.0)
		|| (Linear - Previous.Linear).SizeSquared() >= FMath::Square(FMath::Max(50.0, 0.15 * Gravity)))
	{
		return true;
	}
	// Convert a change of moment per kg to equivalent acceleration at the outer pontoons.
	// Use perpendicular lever arms in hull space: roll on a narrow boat must not be masked
	// by its much larger length. Dry points remain part of the reference footprint.
	const FVector Sq = HalfSpan * HalfSpan;
	const FVector ReachSq = FVector(Sq.Y + Sq.Z, Sq.X + Sq.Z, Sq.X + Sq.Y).ComponentMax(FVector(1.0));
	const FVector Delta = Moment - Previous.Moment;
	const FVector EdgeSq = Delta * Delta / ReachSq;
	return EdgeSq.X + EdgeSq.Y + EdgeSq.Z >= FMath::Square(FMath::Max(30.0, 0.08 * Gravity));
}

UDreamWaterInteractionComponent::UDreamWaterInteractionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	bWantsOnUpdateTransform = true;
	bAutoActivate = true;
	Pontoons.AddDefaulted();
}

bool UDreamWaterInteractionComponent::GetContactWater(float& DepthCm, FVector& CurrentCmPerSecond) const
{
	const bool bPresent = Immersion > 0.f;
	DepthCm = bPresent ? WaterDepth : 0.f;
	CurrentCmPerSecond = bPresent ? Current : FVector::ZeroVector;
	return bPresent;
}

void UDreamWaterInteractionComponent::ResetInteraction()
{
	++ContactRevision;
	Tracks.Reset();
	LastBody.Reset();
	SleepSupport = FSupport();
	HullWindForce = HullWindVelocity = FVector::ZeroVector;
	Immersion = IdleSeconds = 0.0f;
	SplashCount = FirstPoint = 0;
	bCanIdle = false;
}

void UDreamWaterInteractionComponent::OnRegister()
{
	ResetInteraction();
	Super::OnRegister();
}

void UDreamWaterInteractionComponent::Deactivate()
{
	Super::Deactivate();
	ResetInteraction();
}

void UDreamWaterInteractionComponent::OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	Super::OnUpdateTransform(UpdateTransformFlags, Teleport);
	if (Teleport != ETeleportType::None)
	{
		// An explicit short teleport is indistinguishable from one step by distance alone.
		++ContactRevision;
		Tracks.Reset();
		SleepSupport = FSupport();
		HullWindForce = HullWindVelocity = FVector::ZeroVector;
		IdleSeconds = 0.0f;
		bCanIdle = false;
	}
}

void UDreamWaterInteractionComponent::ApplyWorldOffset(const FVector& InOffset, bool bWorldShift)
{
	Super::ApplyWorldOffset(InOffset, bWorldShift);
	if (bWorldShift)
	{
		++ContactRevision;
		LastFrame.AddToTranslation(InOffset);
		for (FTrack& Track : Tracks)
		{
			Track.Position += InOffset;
		}
	}
}

UPrimitiveComponent* UDreamWaterInteractionComponent::SimulatingParent() const
{
	for (USceneComponent* Parent = GetAttachParent(); Parent && Parent->GetOwner() == GetOwner(); Parent = Parent->GetAttachParent())
	{
		UPrimitiveComponent* Hull = Cast<UPrimitiveComponent>(Parent);
		if (Hull && Hull->IsSimulatingPhysics())
		{
			return Hull;
		}
	}
	return nullptr;
}

struct UDreamWaterInteractionComponent::FProbe
{
	FVector Position = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	FVector Impact = FVector::ZeroVector;
	FVector RelativeVelocity = FVector::ZeroVector;
	UDreamWaterBodyComponent* Body = nullptr;
	ADreamWaterSurface* Surface = nullptr;
	double Top = 0.0;
	double Bed = 0.0;
	double BankDistance = 0.0;
	float Radius = 0.0f;
	float SplashRadius = 0.0f;
	bool bEntry = false;
	bool bLoadBearing = false;
	FDreamWaterContact Trail;

	// Pontoons inside their own dry box still provide buoyancy. Deposit each
	// pressure impulse and its visible crest at the outside of that same hull.
	// Work in world centimetres along a horizontal ray, even on a heeled ship.
	bool ClearHull(const UDreamWaterSubsystem& System, const AActor* Vessel, FVector Arm)
	{
		const auto Boxes = System.GetDryVolumes();
		if (!Vessel || Boxes.IsEmpty()) { return true; }
		const FVector Along(Trail.Forward.X, Trail.Forward.Y, 0.);
		const bool bShoulder = FMath::Abs(Trail.Side) > .01f && !Along.IsNearlyZero();
		const FVector Out = bShoulder ? FVector(-Along.Y, Along.X, 0.) * FMath::Sign(double(Trail.Side))
			: Arm.GetSafeNormal2D(UE_SMALL_NUMBER, Vessel->GetActorRightVector().GetSafeNormal2D());
		auto Push = [&](FVector& P)
		{
			const FVector Start = P;
			const double Limit = FMath::Min(BankDistance, 3. * Radius);
			// A taper can have several overlapping boxes. A ray leaves each
			// convex box at most once, regardless of component registration order.
			for (int32 Pass = 0; Pass <= Boxes.Num(); ++Pass)
			{
				double Distance = 0.;
				for (const auto& Entry : Boxes)
				{
					const auto* Box = Entry.Get();
					if (!Box || !Box->ContainsPosition(P)) { continue; }
					if (!Box->bHullInterior || Box->GetOwner() != Vessel) { return false; }
					const FTransform& T = Box->GetComponentTransform();
					const FVector Q = T.InverseTransformPosition(P);
					const FVector D = T.InverseTransformVector(Out);
					double Exit = Limit + 1.;
					for (int32 Axis = 0; Axis < 3; ++Axis)
					{
						if (FMath::Abs(D[Axis]) > UE_DOUBLE_SMALL_NUMBER)
						{
							const double Face = FMath::Sign(D[Axis]) * Box->Extent[Axis];
							Exit = FMath::Min(Exit, (Face - Q[Axis]) / D[Axis]);
						}
					}
					Distance = FMath::Max(Distance, Exit + FMath::Clamp(.26 * Radius, 2., 10.));
				}
				if (Distance <= 0.) { break; }
				P += Distance * Out;
				if ((P - Start).SizeSquared2D() > FMath::Square(Limit)) { return false; }
			}
			if (P == Start) { return true; }
			// A thin bulkhead, another boat or a dry dock must not be crossed.
			for (const auto& Entry : Boxes)
			{
				const auto* Box = Entry.Get();
				if (!Box || (Box->bHullInterior && Box->GetOwner() == Vessel) || !Box->IsUsable()) { continue; }
				const FVector A = Box->GetComponentTransform().InverseTransformPosition(Start);
				const FVector B = Box->GetComponentTransform().InverseTransformPosition(P);
				if (FMath::LineBoxIntersection(FBox(-Box->Extent, Box->Extent), A, B, B-A)) { return false; }
			}
			return true;
		};
		FVector Lip = Impact + FVector(Trail.Foot.X, Trail.Foot.Y, 0.);
		if (!Push(Impact)) { return false; }
		if (bShoulder)
		{
			// Suppress only the optical fan if its anchor is hidden by a second hull.
			if (Push(Lip)) { Trail.Foot = FVector2f(FVector2D(Lip - Impact)); }
			else { Trail.Side = 0.f; }
		}
		return true;
	}

	bool TouchesWater() const
	{
		return Body && Top > Position.Z - Radius && Bed < Position.Z + Radius;
	}

	void ReadColumn(UDreamWaterBodyComponent* Candidate, const AActor* Vessel)
	{
		if (Top <= Bed) { return; }
		// An independent pond component can be attached to the same actor. Only its own surface makes waves.
		ADreamWaterSurface* Owner = Cast<ADreamWaterSurface>(Candidate->GetOwner());
		if (Owner && Owner->WaterBody == Candidate)
		{
			FDreamWaterSample Reading;
			if (!Owner->SampleHullWater(Position, Vessel, Reading) || !FMath::IsFinite(Reading.Height) || Reading.Velocity.ContainsNaN()
				|| (Reading.bLoadBearing && !Vessel))
			{
				return;
			}
			Surface = Owner;
			Top = Reading.Height;
			Velocity = Reading.Velocity;
			bLoadBearing = Reading.bLoadBearing;
			BankDistance = FMath::Max(0.0, double(Reading.DistanceToBank));
		}
		if (Top > Bed && FMath::IsFinite(Top) && FMath::IsFinite(Bed))
		{
			Body = Candidate;
		}
	}

	void Sample(const UDreamWaterSubsystem& Water, const AActor* Vessel)
	{
		// Rank by the same rest level as FindWaterAt, except that an actual wet
		// cap takes precedence over an empty intersection. Keep a dry candidate
		// when all miss: FTrack needs it to see a fast crossing next frame.
		double Best = TNumericLimits<double>::Max();
		bool bWet = false;
		for (const TWeakObjectPtr<UDreamWaterBodyComponent>& Entry : Water.Bodies)
		{
			UDreamWaterBodyComponent* Candidate = Entry.Get();
			double Level, Floor;
			if (!Candidate || !Candidate->QueryHeightsAt(Position, Level, Floor, nullptr, Vessel)) { continue; }
			const double Distance = FMath::Abs(Position.Z - Level);
			if (bWet && Distance >= Best) { continue; }

			FProbe Other;
			Other.Position = Position;
			Other.Radius = Radius;
			Other.Top = Level;
			Other.Bed = Floor;
			Other.ReadColumn(Candidate, Vessel);
			const bool bContact = Other.TouchesWater();
			if ((bContact && !bWet) || (bContact == bWet && Distance < Best))
			{
				*this = Other;
				Best = Distance;
				bWet = bContact;
			}
		}
	}
};

float UDreamWaterInteractionComponent::FTrack::Advance(FProbe& Probe, double Dt, double Spacing, FVector Arm, EDreamWaterContactMode Mode, FVector CentreSpeed)
{
	using namespace DreamWater::Interaction;
	const FVector Delta = Probe.Position - Position;
	const double R = Probe.Radius;
	const double LastSplash = SinceSplash;
	const bool bContinuous = Mode == ModeLast && Radius == Probe.Radius && Dt <= 0.25 && Delta.SizeSquared() <= FMath::Square(FMath::Max(250.0, 7000.0 * Dt));
	const bool bSame = bContinuous && Probe.Body && Probe.Body->IsConnectedTo(Body.Get());
	const double Depth = Probe.Top - Probe.Position.Z;
	const bool bInColumn = Probe.Body && Probe.Position.Z + R > Probe.Bed;
	const bool bAtSurface = bInColumn && FMath::Abs(Depth) < R;
	const bool bCrossed = bSame && bInColumn && Submersion <= -R && Depth >= R;
	const bool bNewContact = bAtSurface && !(bSame && bTouching);

	ModeLast = Mode;
	Position = Probe.Position;
	Radius = Probe.Radius;
	Body = Probe.Body;
	Submersion = Depth;
	bTouching = bAtSurface;
	SinceSplash = bSame ? SinceSplash + Dt : 1.0;
	// Foot and hand probes can be submerged. Fade out the stroke with
	// depth instead of treating either side of a surface as a new impact.
	const bool bWasWet = bWet;
	bWet = Probe.TouchesWater();
	const bool bArticulated = Mode == EDreamWaterContactMode::Foot || Mode == EDreamWaterContactMode::Hand
		|| Mode == EDreamWaterContactMode::Torso || Mode == EDreamWaterContactMode::Paddle;
	if (bArticulated)
	{
		// A change of owner at a river mouth must not replay the entry.
		SinceSplash = bContinuous ? LastSplash + Dt : 1.;
		if (!bContinuous || !Probe.Surface || !Probe.Surface->bInteractive || !bWet)
		{
			Travel = Speed = 0.;
			return 0.f;
		}
		const bool bFoot = Mode == EDreamWaterContactMode::Foot;
		const bool bBody = Mode == EDreamWaterContactMode::Torso;
		const bool bBlade = Mode == EDreamWaterContactMode::Paddle;
		const FVector Motion = Delta / Dt;
		const FVector Relative = Motion - Probe.Velocity;
		const double Water = FMath::Clamp((Probe.Top - Probe.Bed) / FMath::Max(4., R * .62), 0., 1.);
		const double Reach = R * (bFoot ? 4. : bBody ? 1.5 : 3.);
		const double Open = 1. - FMath::SmoothStep(R * .7, Reach, Depth);
		const double Power = Water * Open;
		const bool bDown = Motion.Z < -16.;
		const bool bEntry = !bWasWet && (bDown || Motion.SizeSquared2D() > 900.) && SinceSplash >= (bFoot ? .18 : .12);
		const double Along = Relative.Size2D();
		const double Effort = bEntry ? FMath::Max(Along, -Relative.Z) : Along;
		if (!bEntry)
		{
			if (Power < .02 || Effort < 13. || (Motion.SizeSquared() < 64. && !bBody) || (bFoot && Motion.Z > 18.))
			{
				Travel = Speed = 0.;
				return 0.f;
			}
			Travel = FMath::Min(Travel + Effort * Dt, 1.6 * Spacing);
			if (Travel < Spacing || SinceSplash < (bFoot ? .21 : bBody ? .105 : .075)) { return 0.f; }
		}
		Probe.RelativeVelocity = Relative;
		Probe.bEntry = bEntry;
		Probe.Impact = FVector(Position.X, Position.Y, Probe.Top);
		Probe.SplashRadius = float(R * (bBody ? 1.33 : bEntry ? 1.55 : 1.19));
		const double Action = FMath::Clamp(Effort / (bBlade ? 256. : 330.), .08, 1.3);
		// A gliding hand or shin pushes water on both sides. Keep the primary
		// impulse at the sensor. Only the visible fringe and its fall-back split.
		const bool bLimb = !bBody && !bBlade;
		const bool bSkimming = bLimb && Depth < R * .96 && Along > 74. && Motion.Z < 32.;
		if ((bEntry && ((bBlade && Effort > 110.) || (bLimb && Effort > 48.))) || bSkimming)
		{
			const FVector F = Relative.GetSafeNormal2D(1.e-6, FVector::ForwardVector);
			Probe.Trail.Forward = FVector2f(float(F.X), float(F.Y));
			Probe.Trail.Side = (F.Y < 0.) ? -1.f : 1.f;
			Probe.Trail.Speed = float(FMath::Min(720., Effort));
			Probe.Trail.Radius = float(R);
			Probe.Trail.Spacing = float(R);
			Probe.Trail.bReturnSpray = true;
			Probe.Trail.bStroke = bLimb;
		}
		if (bEntry)
		{
			Travel = 0.;
			// A fast foot crossing the whole interface in a single step
			// must still disturb the point it crossed, even below Reach.
			if (bCrossed && Delta.Z < -1.e-3)
			{
				Probe.Impact -= FVector(Delta.X, Delta.Y, 0.) * FMath::Clamp(Depth / -Delta.Z, 0., 1.);
			}
			return float(Water * (.27 + .77 * Action));
		}
		const double Contact = FMath::SmoothStep(-R, .05 * R, Depth);
		return float(Power * Contact * Action * (bFoot ? .38 : bBody ? .51 : .76));
	}

	if (!bContinuous || !Probe.Surface || !Probe.Surface->bInteractive || (!bAtSurface && !bCrossed))
	{
		Travel = Speed = 0.0;
		return 0.0f;
	}

	Probe.Impact = FVector(Position.X, Position.Y, Probe.Top);
	Probe.SplashRadius = Probe.Radius;
	const double WaterColumn = Probe.Top - Probe.Bed;
	const double Shallow = FMath::Clamp(WaterColumn / FMath::Max(5.0, 0.5 * R), 0.0, 1.0);
	const FVector Motion = Delta / Dt;
	const FVector Relative = Motion - Probe.Velocity;
	Probe.RelativeVelocity = Relative;
	// A changing wave height alone must never feed a new impact back into the wave field.
	if ((bCrossed || bNewContact) && Motion.SizeSquared() >= 400.0 && SinceSplash >= 0.12)
	{
		Travel = Speed = 0.0;
		Probe.bEntry = Motion.Z <= 0.;
		const double Strength = FMath::Clamp(0.25 + FMath::Abs(Relative.Z) / 500.0 + Relative.Size2D() / 1800.0, 0.25, 1.5);
		return float(Shallow * Strength * (Motion.Z > 0.0 ? 0.55 : 1.0));
	}

	const double Now = Relative.Size2D();
	if (!bAtSurface || !bSame || Now < MinWakeSpeed)
	{
		Travel = Speed = 0.0;
		return 0.0f;
	}
	// Accumulate real travel through the water. Smooth amplitude only, preserving the spacing across frame rates.
	Speed = Speed > 0.0 ? FMath::Lerp(Speed, Now, 1.0 - FMath::Exp(-Dt * 12.0)) : Now;
	Travel = FMath::Min(Travel + Now * Dt, 2.0 * Spacing);
	const double Run = Arm.SizeSquared2D() > 1.0 ? FMath::SmoothStep(35.0, 175.0, Speed) : 0.0;
	if (Travel < Spacing || SinceSplash < FMath::Lerp(0.06, 0.025, Run))
	{
		return 0.0f;
	}
	const FVector Forward = Relative.GetSafeNormal2D();
	const double Behind = FMath::Min3(Travel - Spacing, R, Now * Dt);
	const double Section = FMath::Max(0.0, 1.0 - FMath::Square(Depth / R));
	FVector Offset = -Forward * Behind;
	double Power = FMath::Clamp(Speed / 700.0, 0.08, 0.70);
	if (Run > 0.0)
	{
		// Put each shoulder wave just outside its pontoon. The aft pair discharges farther
		// downstream. Use velocity through the water, including in reverse and in a cross-current.
		const FVector Side(-Forward.Y, Forward.X, 0.0);
		const double Across = FMath::Clamp((Arm | Side) / R, -1.0, 1.0);
		const double Aft = FMath::Clamp(-(Arm | Forward) / (2.0 * R), 0.0, 1.0);
		Offset += (Side * (0.97 * Across) - Forward * (0.28 + 0.78 * Aft)) * (R * Run);
		// Limit the shift near shore without another query. Emit only after all hull loads
		// are known, so these new depressions cannot affect the current buoyancy solve.
		Offset = Offset.GetClampedToMaxSize(0.94 * Probe.BankDistance);
		Probe.SplashRadius = float(R * (1.0 + (0.39 + 0.19 * Aft) * Run));
		const double Size = FMath::Clamp(R / 25.0, 0.36, 1.44);
		const double Separation = FMath::Clamp(Spacing / (0.8 * R), 0.30, 1.0);
		const double Wake = FMath::Min(0.82, 0.16 + 0.0024 * Speed) * FMath::Sqrt(Size * Separation);
		Power = FMath::Lerp(Power, Wake, Run);

		// The submerged pressure footprint and the visible sheet leave the
		// hull at different places. Keep the latter close to the waterline.
		Probe.Trail.Forward = FVector2f(float(Forward.X), float(Forward.Y));
		const FVector Foot = -Offset - Forward * Behind;
		Probe.Trail.Foot = FVector2f(float(Foot.X), float(Foot.Y));
		Probe.Trail.Radius = Probe.Radius;
		Probe.Trail.Speed = float(FMath::Min(Speed, 1600.0));
		Probe.Trail.Side = float(Across);
		Probe.Trail.Stern = float(Aft);
		Probe.Trail.Spacing = float(Spacing);
		if (Mode == EDreamWaterContactMode::Hull)
		{
			// Relative motion at each sample already includes yaw. The extra
			// speed on the outer quarter produces a longer fan, not a second
			// propeller trail down the centreline.
			const double Middle = (CentreSpeed - Probe.Velocity).Size2D();
			const double Bend = FMath::Clamp((Now - Middle) / FMath::Max(95., Middle), -.55, .55);
			const double Bow = FMath::Clamp((Arm | Forward) / (2. * R), 0., 1.);
			Power *= (1. + .42 * Bend) * (1. + .12 * Bow - .055 * Aft);
			Probe.Trail.Speed = float(FMath::Min(1600., Speed * (1. + .32 * Bend + .07 * Bow)));
			Probe.Trail.bReturnSpray = true;
		}
	}
	else if (Arm.SizeSquared2D() > 1.0)
	{
		// Continue to move clear water at a crawl. Do not fall back to a
		// full-strength isolated splash when transitioning out of the wake.
		Probe.Trail.Radius = Probe.Radius;
	}
	Probe.Impact += Offset;
	return float(Shallow * Section * Power);
}

void UDreamWaterInteractionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	// A delegate can synchronously tick its own sensor. 同一组件回调期间不再生成第二笔冲量。
	if (bNotifying) { return; }
	CSV_SCOPED_TIMING_STAT(DreamWater, ContactTick);
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	HullWindForce = FVector::ZeroVector;
	using namespace DreamWater::Interaction;
	if (!FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0f)
	{
		return;
	}
	const int32 Count = FMath::Min(Pontoons.Num(), MaxPoints);
	UWorld* World = GetWorld();
	const UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(this);
	if (!World || !Water || !Count)
	{
		Tracks.Reset();
		SleepSupport = FSupport();
		HullWindVelocity = FVector::ZeroVector;
		Immersion = 0.0f;
		return;
	}

	const FTransform Frame = GetComponentTransform();
	UPrimitiveComponent* Hull = bBuoyancy && GetOwner() && GetOwner()->HasAuthority() ? SimulatingParent() : nullptr;
	if (!Hull || !bHullWind) { HullWindVelocity = FVector::ZeroVector; }
	const bool bAwake = Hull && Hull->IsAnyRigidBodyAwake();
	const bool bChangedBody = LastBody.Get() != Hull;
	if (bChangedBody)
	{
		SleepSupport = FSupport();
		LastBody = Hull;
	}
	// Stationary probes still notice a tide. Moving bodies and live wakes never wait for this idle poll.
	const bool bStationary = Frame.Equals(LastFrame, 1.e-5);
	if (bCanIdle && !bChangedBody && !bAwake && Tracks.Num() == Count && bStationary
		&& IdleSeconds + DeltaTime < 0.1f)
	{
		IdleSeconds += DeltaTime;
		return;
	}
	// Only the last frame moved. Time spent idle must not dilute a footfall or turn a jump into a short step.
	const double Dt = (bStationary ? IdleSeconds : 0.0) + double(DeltaTime);
	if (!bStationary && IdleSeconds > 0.0f)
	{
		for (FTrack& Track : Tracks)
		{
			Track.SinceSplash += IdleSeconds;
		}
	}
	IdleSeconds = 0.0f;
	const FVector CentreSpeed = (Frame.GetLocation() - LastFrame.GetLocation()) / Dt;
	LastFrame = Frame;
	bCanIdle = !bAwake;
	Tracks.SetNum(Count);

	double FullVolume = 0.0;
	FVector HalfSpan = FVector::ZeroVector;
	for (int32 I = 0; I < Count; ++I)
	{
		const double Volume = Pontoons[I].VolumeCubicMetres();
		FullVolume += Volume;
		if (Hull && !bAwake && Volume > 0.0)
		{
			HalfSpan = HalfSpan.ComponentMax((Frame.GetScale3D() * Pontoons[I].Offset).GetAbs());
		}
	}

	const double Strength = Safe(SplashStrength, 16.0);
	const double Spacing = FMath::Max(5.0, Safe(WakeSpacing, 10000.0));
	// Check listeners only when a server needs tracking or a local wake is ready.
	// 本地无扰动时不查询委托，专服无订阅时不推进额外轨迹。
	const bool bEnabled = bRipples && Strength > 0.0;
	const bool bVisual = bEnabled && World->GetNetMode() != NM_DedicatedServer;
	const bool bTrack = bVisual || (bEnabled && OnWaterContact.IsBound());
	const double Mass = Hull ? Safe(Hull->GetMass(), 1.e9) : 0.0;
	const double Gravity = Safe(-World->GetGravityZ(), 1.e5);
	const double Density = Safe(WaterDensity, 5000.0);
	const double FlowShare = Safe(CurrentResponse, 1.0);
	struct FLoad { FVector Position; FVector Force; FVector Side = FVector::ZeroVector; };
	struct FWake
	{
		ADreamWaterSurface* Surface;
		FVector Position;
		FVector RelativeVelocity;
		int32 Index;
		float Radius;
		float Strength;
		FDreamWaterContact Trail;
		bool bEntry;
	};
	TArray<FLoad, TInlineAllocator<MaxPoints + 1>> Loads;
	TArray<FWake, TInlineAllocator<MaxSplashes>> Wakes;
	const AActor* Vessel = (bBuoyancy || ContactMode == EDreamWaterContactMode::Hull) ? GetOwner() : nullptr;
	double LargestWet = 0.;
	double WetVolume = 0.0;
	double Demand = 0.0;
	FSupport Support;
	FHullWind Wind;
	const FHullWind::FSideDrag BeamDrag(*this, Frame, Mass, Density);
	double SideDemand = 0.;
	const bool bReadWind = bHullWind && Hull && Mass > 0.0 && !FHullWind::HasWindDriver(*Hull);
	for (int32 N = 0; N < Count; ++N)
	{
		const int32 I = (FirstPoint + N) % Count;
		const FDreamWaterPontoon& Point = Pontoons[I];
		FTrack& Track = Tracks[I];
		const double Volume = Point.VolumeCubicMetres();
		if (Volume <= 0.0)
		{
			Track = FTrack();
			continue;
		}
		FProbe Probe;
		Probe.Position = Frame.TransformPosition(Point.Offset);
		Probe.Radius = Point.Radius;
		Probe.Sample(*Water, Vessel);
		if (bTrack)
		{
			const FVector Arm = Count > 1 ? Probe.Position - Frame.GetLocation() : FVector::ZeroVector;
			const double Ripple = Strength * Track.Advance(Probe, Dt, Spacing, Arm, ContactMode, CentreSpeed);
			if (Ripple > 0.01 && Wakes.Num() < MaxSplashes && Probe.ClearHull(*Water, Vessel, Arm))
			{
				Probe.Trail.Gravity = FMath::Abs(World->GetGravityZ());
				Wakes.Add(FWake{ Probe.Surface, Probe.Impact, Probe.RelativeVelocity, I, Probe.SplashRadius,
					float(Ripple), Probe.Trail, Probe.bEntry });
			}
			if (Track.bTouching && Probe.Surface && Probe.Surface->bInteractive && Probe.Velocity.SizeSquared2D() >= FMath::Square(MinWakeSpeed))
			{
				bCanIdle = false;
			}
		}
		else
		{
			Track = FTrack();
		}
		if (!Probe.Body)
		{
			continue;
		}
		const double Wet = Volume * Point.ImmersedFraction(Probe.Top - Probe.Position.Z, Probe.Bed - Probe.Position.Z);
		if (Wet > LargestWet)
		{
			LargestWet = Wet;
			Current = Probe.Velocity;
			WaterDepth = float(Probe.Top - Probe.Bed);
		}
		WetVolume += Wet;
		if (Wet <= 0.0 || Mass <= 0.0)
		{
			continue;
		}

		if (bReadWind && Probe.Surface && !Probe.bLoadBearing)
		{
			const FVector Waterline(Probe.Position.X, Probe.Position.Y, Probe.Top);
			Wind.Add(Probe.Surface->SampleSurfaceWind(Waterline), Probe.Top - Frame.GetLocation().Z, Wet);
		}

		// kg/m³ * m³ * cm/s² already has Chaos force units. Weight drag by the point's share of the
		// total sphere volume so adding four points does not quadruple the vessel's damping.
		const FVector Relative = Probe.Velocity * FlowShare - Hull->GetPhysicsLinearVelocityAtPoint(Probe.Position);
		const FVector Lift(0.0, 0.0, Wet * Density * Gravity);
		const double WetMass = Mass * Wet / FullVolume;
		const FVector Drag = DragForce(Relative, WetMass, LinearDrag, QuadraticDrag, DeltaTime);
		const FVector Force = Lift + Drag;
		const FVector Side = bHullWind && !Probe.bLoadBearing
			? BeamDrag.Force(Relative, Drag, WetMass, DeltaTime) : FVector::ZeroVector;
		if (!Force.ContainsNaN() && (!Force.IsNearlyZero() || !Side.IsNearlyZero()))
		{
			Loads.Add(FLoad{ Probe.Position, Force, Side });
			Support.Add(Probe.Position - Frame.GetLocation(), Force);
			Demand += Force.Size();
			SideDemand += Side.Size();
		}
	}
	Immersion = FullVolume > 0.0 ? float(FMath::Clamp(WetVolume / FullVolume, 0.0, 1.0)) : 0.0f;

	const double ForceLimit = Mass * Safe(MaxAcceleration, 1.e5);
	if (SideDemand > 0. && ForceLimit > Demand)
	{
		// A large sideways impact must not steal lift or change longitudinal drag.
		// Scale all points together to preserve the yaw moment from unequal currents.
		const double Share = FMath::Min(1., (ForceLimit - Demand) / SideDemand);
		for (FLoad& Load : Loads)
		{
			const FVector Resistance = Share * Load.Side;
			Load.Force += Resistance;
			Support.Add(Load.Position - Frame.GetLocation(), Resistance);
		}
		Demand += Share * SideDemand;
	}
	HullWindVelocity = FVector::ZeroVector;
	if (bReadWind)
	{
		const FHullWind::FPressure Pressure = Wind.Resolve(*this, Frame, FullVolume);
		HullWindVelocity = Pressure.Air;
		if (Pressure.Exposure > 0. && ForceLimit > Demand)
		{
			const FVector Speed = Hull->GetPhysicsLinearVelocityAtPoint(Pressure.Point);
			const FVector Air = Pressure.Force(*this, Speed, Mass, DeltaTime, ForceLimit - Demand);
			if (!Air.IsNearlyZero())
			{
				// One elevated pressure load supplies both leeway and heel. The existing
				// port and starboard buoyancy points right the hull as the squall passes.
				Loads.Add(FLoad{ Pressure.Point, Air });
				Support.Add(Pressure.Point - Frame.GetLocation(), Air);
				Support.Air = Air;
				Demand += Air.Size();
			}
		}
	}

	// Sample every point before writing any waves. The first disturbance cannot change the last point's lift.
	// Only bound listeners need a deferred notice. The wake list is fixed from here on.
	// 先提交全部触点，再通知监听者。回调期间不保留对可变触点数组的引用。
	struct FNotice { TWeakObjectPtr<ADreamWaterSurface> Surface; const FWake* Wake; };
	TArray<FNotice, TInlineAllocator<MaxSplashes>> Accepted;
	const bool bLegacy = !Wakes.IsEmpty() && bVisual && OnDisturbance.IsBound();
	const bool bReport = !Wakes.IsEmpty() && (!bVisual || OnWaterContact.IsBound());
	for (const FWake& Wake : Wakes)
	{
		FTrack& Track = Tracks[Wake.Index];
		// Dedicated servers validate the same impact without allocating a wave field.
		// 专服只做同一套落点校验，客户端与旧事件共用唯一一次写入。
		const bool bAccepted = bVisual
			? Wake.Surface->Inject(Wake.Position, Wake.Radius, Wake.Strength, Wake.Trail)
			: Wake.Surface->AcceptsImpulse(Wake.Position, Wake.Radius, Wake.Strength);
		if (bAccepted)
		{
			if (bLegacy || bReport) { Accepted.Add(FNotice{ TWeakObjectPtr<ADreamWaterSurface>(Wake.Surface), &Wake }); }
			Track.SinceSplash = 0.0;
			Track.Travel = FMath::Max(0.0, Track.Travel - Spacing);
			if (bVisual && SplashCount < MAX_int32)
			{
				++SplashCount;
			}
		}
	}
	FirstPoint = (FirstPoint + MaxSplashes) % Count;
	if (!Accepted.IsEmpty())
	{
		// Both callbacks may reset a sensor, unload the surface or destroy the owner.
		// 事件按采样时刻携带数据，重置、注销或销毁会终止当前批次。
		const double When = World->GetTimeSeconds();
		const EDreamWaterContactMode Kind = ContactMode;
		const uint32 Revision = ContactRevision;
		const TWeakObjectPtr<UDreamWaterInteractionComponent> Self(this);
		bNotifying = true;
		ON_SCOPE_EXIT { if (auto* Sensor = Self.Get()) { Sensor->bNotifying = false; } };
		auto CanContinue = [&]()
		{
			return Self.IsValid() && !IsBeingDestroyed() && IsRegistered() && IsActive()
				&& Revision == ContactRevision && IsValid(GetOwner()) && !GetOwner()->IsActorBeingDestroyed();
		};
		for (const FNotice& Notice : Accepted)
		{
			ADreamWaterSurface* Surface = Notice.Surface.Get();
			if (!Surface || Surface->IsActorBeingDestroyed()) { continue; }
			const FWake& Wake = *Notice.Wake;
			if (bLegacy)
			{
				OnDisturbance.Broadcast(Surface, Wake.Position, Kind, Wake.Strength, Wake.bEntry);
				if (!CanContinue()) { return; }
				Surface = Notice.Surface.Get();
			}
			if (bReport && Surface && !Surface->IsActorBeingDestroyed())
			{
				FDreamWaterContactRecord Record;
				Record.Source = this;
				Record.Surface = Surface;
				Record.PontoonIndex = Wake.Index;
				Record.Kind = Kind;
				Record.Position = Wake.Position;
				Record.WorldSeconds = When;
				Record.RelativeVelocity = Wake.RelativeVelocity;
				Record.RadiusCm = Wake.Radius;
				Record.ImpulseCm = Wake.Strength;
				Record.bEntry = Wake.bEntry;
				Record.bRippleApplied = bVisual;
				OnWaterContact.Broadcast(Record);
				if (!CanContinue()) { return; }
			}
		}
		Hull = LastBody.Get();
	}
	if (!IsValid(Hull) || Mass <= 0.0)
	{
		return;
	}

	// Scale all forces equally to keep their pitching and rolling moments. Only wake a resting hull
	// when its support changes materially, including a falling water level leaving it unsupported.
	const double Scale = Demand > 0.0 ? FMath::Min(1.0, ForceLimit / Demand) : 0.0;
	Support.Resolve(Frame, Scale / Mass);
	if (!bAwake)
	{
		if (!Support.ChangedSince(SleepSupport, HalfSpan, Gravity))
		{
			return;
		}
		Hull->WakeRigidBody();
	}
	SleepSupport = Support;
	if (Scale > 0.0)
	{
		HullWindForce = Support.Air * (Mass * .01);
		for (const FLoad& Load : Loads)
		{
			Hull->AddForceAtLocation(Load.Force * Scale, Load.Position);
		}
	}
}
