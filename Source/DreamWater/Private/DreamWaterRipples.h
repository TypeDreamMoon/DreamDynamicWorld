// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/Float16Color.h"

class ADreamWaterSurface;
struct FDreamWaterWaveDomain;

/** A low-pass part of one impulse. The contact solver subtracts the same kernel that the
 * broad solver receives, so that there is never a second pressure centre in the overlap. */
struct FDreamWaterLongImpulse
{
	float Radius = 0.f;
	float Share = 0.f;
	static FDreamWaterLongImpulse Split(float ImpactRadius);
};

/** Signed hull coordinates at a water contact. A default record denotes an isolated impact. */
struct FDreamWaterContact
{
	FVector2f Forward = FVector2f::ZeroVector;
	FVector2f Foot = FVector2f::ZeroVector; // from pressure centre back to the waterline (cm)
	float Radius = 0.f;
	float Speed = 0.f; // relative to the water, cm/s
	float Side = 0.f;
	float Stern = 0.f;
	float Spacing = 0.f;
	float Gravity = 980.f;
	bool bReturnSpray = false;
	bool bStroke = false; // palm or boot touching the surface, two flanks of one entry
};

/** Short-lived, directional foam from one shoulder or quarter. All offsets
 *  are in cm relative to the travelling tile, including during origin shifts.
 */
struct FDreamWaterCrest
{
	FVector2f Origin = FVector2f::ZeroVector;
	FVector2f Out = FVector2f::ZeroVector;
	FVector2f Forward = FVector2f::ZeroVector;
	float Age = 0.f;
	float Size = 0.f;
	float Speed = 0.f;
	float Stern = 0.f;
	float Weight = 0.f;
	float Seed = 0.f;
	float Gravity = 980.f;
	bool bReturnSpray = false;
	bool bStroke = false; // palm or boot touching the surface, two flanks of one entry

	float Lifetime() const { return 1.18f + 0.30f * Seed + 0.50f * Stern; }
	float EjectionSpeed() const;
	FVector2f Centre() const;
};

/** A travelling height field for impacts. Created only after the first contact.
 *  The world-space patch follows the water, not the camera, so two views see the same wake.
 */
struct FDreamWaterRipples
{
	static constexpr int32 Side = 160;
	static constexpr float Cell = 7.5f;
	static constexpr float Span = Side * Cell;
	static constexpr double ClockStep = 1.0 / 45.0;
	static constexpr float Step = float(ClockStep);
	static constexpr float Speed = 172.0f;
	static constexpr float Lifetime = 7.0f;

	FVector2D Origin = FVector2D::ZeroVector;
	double Remainder = 0.0;
	float Idle = Lifetime;
	bool bLongWave = false;
	float Pitch() const { return bLongWave ? 4.f * Cell : Cell; }
	float PatchSpan() const { return Side * Pitch(); }

	/** Deposit a depression with a raised rim. Negative strength reverses the displacement. */
	void Impulse(FVector2D Position, float Radius, float Strength, const FDreamWaterContact& Contact = {},
		const FDreamWaterLongImpulse& Low = {}, const ADreamWaterSurface* Surface = nullptr);

	/** Count whole ticks without dropping sub-frame time. Carries a signed rounding residual. */
	static int32 ConsumeSteps(float DeltaSeconds, double& InOutRemainder);

	/** Fixed simulation steps. A long pause dissipates the wake rather than running an unbounded catch-up. */
	bool Advance(float DeltaSeconds, FVector2D Current, const ADreamWaterSurface* Surface = nullptr);
	FVector3f Sample(FVector2D Position) const;
	void Encode(TArray<FFloat16Color>& Out) const;
	bool Active() const { return Idle < Lifetime && Height.Num() == Side * Side; }

	static constexpr int32 MaxCrests = 128;
	TConstArrayView<FDreamWaterCrest> GetCrests() const { return Crests; }

private:
	void Shed(FVector2D Position, float Strength, const FDreamWaterContact& Contact);
	void WriteCrests(TArray<FFloat16Color>& Out) const;
	static float BorderWeight(int32 X, int32 Y)
	{
		const int32 Edge = FMath::Min(FMath::Min(X, Side - 1 - X), FMath::Min(Y, Side - 1 - Y));
		return FMath::SmoothStep(1.f, 19.f, float(Edge));
	}
	void Centre(FVector2D Position, bool bTravelling);
	FVector3f Read(int32 X, int32 Y) const;
	TArray<float> Height;
	TArray<float> Previous;
	TArray<float> Aeration;
	TArray<FDreamWaterCrest> Crests;
	TSharedPtr<FDreamWaterWaveDomain> Domain;
	uint32 Sequence = 0;
};

/** Four local fields in a single 2x2 texture. Storage is allocated on first contact. */
struct FDreamWaterAtlas
{
	static constexpr int32 Count = 4;
	static constexpr int32 Size = 2 * FDreamWaterRipples::Side;
	FDreamWaterRipples Tiles[Count];
	uint8 DirtyMask = 0;
	bool bLongWave = false;

	bool Active() const;
	/** Visit live fans in turns across tiles. Returning false rejects a fan without using a slot. */
	void VisitSpray(int32 Limit, TFunctionRef<bool(const FDreamWaterRipples&, const FDreamWaterCrest&)> Emit) const;
	void Impulse(FVector2D Position, float Radius, float Strength, const FDreamWaterContact& Contact = {},
		const FDreamWaterLongImpulse& Low = {}, const ADreamWaterSurface* Surface = nullptr);
	FVector3f Sample(FVector2D Position) const;
};
