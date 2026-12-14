// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "DreamWaterInteraction.generated.h"

class UDreamWaterBodyComponent;
class UDreamWaterInteractionComponent;
class UPrimitiveComponent;
class ADreamWaterSurface;

/** The legacy mode retains the original sphere and pontoon response. */
UENUM(BlueprintType)
enum class EDreamWaterContactMode : uint8
{
	/** Keep the original sphere and pontoon response. */
	Automatic,
	/** Use water-relative hull motion to form a bow wave, turning wake and returning spray. */
	Hull,
	/** Emit a single main ring as the foot meets the surface. */
	Foot,
	/** Use stroke speed and immersion to disturb the water. */
	Hand,
	/** Use the immersed body while wading or swimming. */
	Torso,
	/** Disturb the water while the paddle moves through it. */
	Paddle
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FDreamWaterDisturbance, ADreamWaterSurface*, Surface,
	FVector, Position, EDreamWaterContactMode, Kind, float, StrengthCm, bool, bEntry);

/**
 * One accepted primary disturbance. The contact and the legacy event describe the same impulse.
 */
USTRUCT(BlueprintType)
struct DREAMWATER_API FDreamWaterContactRecord
{
	GENERATED_BODY()

	/** Emitting sensor. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact")
	TObjectPtr<UDreamWaterInteractionComponent> Source = nullptr;

	/** Receiving water. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact")
	TObjectPtr<ADreamWaterSurface> Surface = nullptr;

	/** Zero-based index when sampled. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact")
	int32 PontoonIndex = INDEX_NONE;

	/** Contact mode at sampling time. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact")
	EDreamWaterContactMode Kind = EDreamWaterContactMode::Automatic;

	/** World position of the impulse after hull clearance, cm. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact", meta = (Units = "cm"))
	FVector Position = FVector::ZeroVector;

	/** Game time at acceptance, seconds. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact", meta = (Units = "s"))
	double WorldSeconds = 0.;

	/** Point velocity minus the sampled current in world axes, cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact", meta = (Units = "cm/s"))
	FVector RelativeVelocity = FVector::ZeroVector;

	/** Input radius before grid sampling, cm. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact", meta = (Units = "cm"))
	float RadiusCm = 0.f;

	/** Displacement requested before splitting and clamping, in cm. This is a wave input, not a rigid body impulse. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact", meta = (Units = "cm"))
	float ImpulseCm = 0.f;

	/** Entry classification shared with OnDisturbance. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact")
	bool bEntry = false;

	/** True when written to local waves. Dedicated servers report the contact only. */
	UPROPERTY(BlueprintReadOnly, Category = "Water|Contact")
	bool bRippleApplied = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDreamWaterContactEvent, const FDreamWaterContactRecord&, Contact);

/** A spherical sample of the hull. Displaced volumes add up, so avoid overlapping spheres. */
USTRUCT(BlueprintType)
struct DREAMWATER_API FDreamWaterPontoon
{
	GENERATED_BODY()

	/** Centre in the interaction component's local space. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (Units = "cm"))
	FVector Offset = FVector::ZeroVector;

	/** World radius in cm, independent of the component scale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (Units = "cm", ClampMin = "1", ClampMax = "1000"))
	float Radius = 25.0f;

	double VolumeCubicMetres() const;

	/** Fraction between two horizontal planes, relative to this sphere's centre, all in cm. */
	double ImmersedFraction(double Surface, double Bed) const;
};

/**
 * Attach to a foot socket, a wheel or a hull near the waterline. Motion relative to the current disturbs
 * the water. For a boat, place a sphere on either side of the bow and stern and enable buoyancy on one
 * interaction component attached to the simulating hull. The buoyancy model does not create collision.
 */
UCLASS(ClassGroup = (Dream), meta = (BlueprintSpawnableComponent, DisplayName = "Dream Water Interaction"))
class DREAMWATER_API UDreamWaterInteractionComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UDreamWaterInteractionComponent();

	/** Up to eight spheres. The default is one at this component's origin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (TitleProperty = "Radius"))
	TArray<FDreamWaterPontoon> Pontoons;

	/** Attach a foot or hand to a socket. Use Hull for the directional bow, turning wake and spray return. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wake")
	EDreamWaterContactMode ContactMode = EDreamWaterContactMode::Automatic;

	/** Accepted contacts only. A surface crossing and the resulting wake never emit twice in one step. */
	UPROPERTY(BlueprintAssignable, Category = "Water|Wake")
	FDreamWaterDisturbance OnDisturbance;

	/**
	 * Accepted primary contacts with Ripples and Interactive enabled. Local to this world, never replicated.
	 * Dedicated servers only track subscribed contacts. They skip waves, OnDisturbance and the splash count.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Water|Wake")
	FDreamWaterContactEvent OnWaterContact;

	/** Most immersed point this step. Invalid after leaving the water. */
	UFUNCTION(BlueprintPure, Category = "Dream Water")
	bool GetContactWater(float& DepthCm, FVector& CurrentCmPerSecond) const;

	/** Make entry rings and a wake on interactive Dream Water surfaces. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wake")
	bool bRipples = true;

	/** Nominal surface displacement at impact. Shallower water and smaller motions make weaker waves. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wake", meta = (Units = "cm", ClampMin = "0", ClampMax = "16", EditCondition = "bRipples"))
	float SplashStrength = 4.0f;

	/** Travel relative to the current between disturbances, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Wake", meta = (Units = "cm", ClampMin = "5", EditCondition = "bRipples"))
	float WakeSpacing = 30.0f;

	/** Apply lift and drag to the nearest simulating parent on this actor, on authority only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Buoyancy")
	bool bBuoyancy = false;

	/** kg per cubic metre. A fully submerged sphere of radius 25 cm displaces about 65 kg of fresh water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Buoyancy", meta = (ClampMin = "0", ClampMax = "5000", EditCondition = "bBuoyancy"))
	float WaterDensity = 1000.0f;

	/** Damping per second when fully submerged. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Buoyancy", meta = (ClampMin = "0", UIMax = "12", EditCondition = "bBuoyancy"))
	float LinearDrag = 2.5f;

	/** Extra damping per metre of relative travel. Zero gives purely linear drag. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Buoyancy", meta = (ClampMin = "0", UIMax = "2", EditCondition = "bBuoyancy"))
	float QuadraticDrag = 0.35f;

	/** How much the flow carries the hull along. Zero still damps movement through still water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Buoyancy", meta = (ClampMin = "0", ClampMax = "1", EditCondition = "bBuoyancy"))
	float CurrentResponse = 1.0f;

	/** Limit on total applied force divided by mass, cm/s squared. Buoyancy and water drag have priority over air drag. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Buoyancy", meta = (ClampMin = "0", UIMax = "10000", EditCondition = "bBuoyancy"))
	float MaxAcceleration = 3000.0f;

	/**
	 * Apply wind once at a pressure centre above this component. Use on one buoyancy component per hull,
	 * at the design waterline with local X toward the bow. A ticking Dream Wind Force targeting the same
	 * primitive takes precedence. Keep multiple laterally spaced pontoons for a restoring roll moment.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Hull Wind", meta = (EditCondition = "bBuoyancy"))
	bool bHullWind = false;

	/** Frontal area above water at normal trim, square metres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Hull Wind", meta = (ClampMin = "0", UIMax = "20", EditCondition = "bBuoyancy && bHullWind"))
	float WindFrontArea = 0.55f;

	/** Broadside area above water at normal trim, square metres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Hull Wind", meta = (ClampMin = "0", UIMax = "50", EditCondition = "bBuoyancy && bHullWind"))
	float WindSideArea = 1.6f;

	/** Centre of the exposed profile above the design waterline in world cm along local Z, independent of scale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Hull Wind", meta = (Units = "cm", ClampMin = "1", UIMax = "500", EditCondition = "bBuoyancy && bHullWind"))
	float WindPressureHeight = 35.0f;

	/** Aerodynamic drag coefficient of the exposed hull. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Hull Wind", meta = (ClampMin = "0", UIMax = "2", EditCondition = "bBuoyancy && bHullWind"))
	float WindDragCoefficient = 1.0f;

	/** Underwater side projection at half pontoon immersion in m². Estimate as length times draft times profile fullness.
	 *  The default skiff uses 3.2 m x 0.20 m x 0.78. Zero disables the extra cross-flow resistance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Hull Wind", meta = (ClampMin = "0", UIMax = "20", EditCondition = "bBuoyancy && bHullWind"))
	float HullSideArea = 0.5f;

	/** Underwater drag coefficient across the beam only. Along-hull and vertical damping still use the buoyancy settings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Hull Wind", meta = (ClampMin = "0", UIMax = "2", EditCondition = "bBuoyancy && bHullWind"))
	float HullSideDragCoefficient = 1.1f;

	/** Horizontal force from this component after limiting, world newtons on the last physics step. Authority only. */
	UFUNCTION(BlueprintPure, Category = "Dream Water")
	FVector GetHullWindForce() const { return HullWindForce; }

	/** Air velocity after local shelter, weighted across wet pontoons, world cm/s at the last sample. Authority only. */
	UFUNCTION(BlueprintPure, Category = "Dream Water")
	FVector GetHullWindVelocity() const { return HullWindVelocity; }

	/** Share of all sphere volume that lies between the local river bed and the moving surface, 0..1. */
	UFUNCTION(BlueprintPure, Category = "Dream Water")
	float GetImmersion() const { return Immersion; }

	/** True while any part of a pontoon lies between the bed and the moving surface. */
	UFUNCTION(BlueprintPure, Category = "Dream Water")
	bool IsInWater() const { return Immersion > 0.0f; }

	/** Accepted local surface disturbances since the last reset. Dedicated servers skip visual waves. */
	UFUNCTION(BlueprintPure, Category = "Dream Water")
	int32 GetSplashCount() const { return SplashCount; }

	/** Forget the previous positions, immersion and count. Call after swapping hulls or changing the sampling layout. */
	UFUNCTION(BlueprintCallable, Category = "Dream Water")
	void ResetInteraction();

	/** Drag in kg cm/s^2 for a point carrying WetMass kg, relative velocity = water minus hull in cm/s. */
	static FVector DragForce(FVector RelativeVelocity, double WetMass, double Linear, double Quadratic, double DeltaTime);

	virtual void ApplyWorldOffset(const FVector& InOffset, bool bWorldShift) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void OnRegister() override;
	virtual void Deactivate() override;

protected:
	virtual void OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport) override;

private:
	struct FProbe;
	struct FTrack
	{
		float Advance(FProbe& Probe, double Dt, double Spacing, FVector Arm, EDreamWaterContactMode Mode, FVector CentreSpeed);
		TWeakObjectPtr<UDreamWaterBodyComponent> Body;
		FVector Position = FVector::ZeroVector;
		double Submersion = 0.0;
		double Travel = 0.0;
		double Speed = 0.0;
		double SinceSplash = 1.0;
		float Radius = 0.0f;
		bool bTouching = false;
		bool bWet = false;
		EDreamWaterContactMode ModeLast = EDreamWaterContactMode::Automatic;
	};

	// Keep the last awake support, including couples with zero net force.
	friend class FDreamWaterSupportTest;
	friend class FDreamWaterHullWindTest;
	struct FSupport
	{
		void Add(FVector Arm, FVector Force);
		void Resolve(const FTransform& Frame, double ScaleOverMass);
		bool ChangedSince(const FSupport& Previous, FVector HalfSpan, double Gravity) const;

		FVector Linear = FVector::ZeroVector;
		FVector Moment = FVector::ZeroVector;
		FVector Air = FVector::ZeroVector;
	};

	UPrimitiveComponent* SimulatingParent() const;
	TArray<FTrack> Tracks;
	FTransform LastFrame = FTransform::Identity;
	TWeakObjectPtr<UPrimitiveComponent> LastBody;
	FSupport SleepSupport;
	FVector HullWindForce = FVector::ZeroVector;
	FVector HullWindVelocity = FVector::ZeroVector;
	float Immersion = 0.0f;
	float WaterDepth = 0.f;
	FVector Current = FVector::ZeroVector;
	float IdleSeconds = 0.0f;
	int32 SplashCount = 0;
	int32 FirstPoint = 0;
	bool bCanIdle = false;
	bool bNotifying = false;
	uint32 ContactRevision = 0;
};
