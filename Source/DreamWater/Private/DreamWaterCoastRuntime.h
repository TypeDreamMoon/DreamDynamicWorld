// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamWaterCoast.h"
#include "DreamWaterRipples.h"
#include "DreamWindHlslShim.h"
#include "Math/Float16Color.h"

class ADreamWaterSurface;

namespace DreamWind::Hlsl
{
#define DWW_FN inline
#include "DreamWaterWaves.h"
#undef DWW_FN
#define DWW_COAST_FN inline
#include "DreamWaterCoastModel.h"
#undef DWW_COAST_FN
}

namespace DreamWater::Coast
{
	inline float Safe(float V, float Low, float High)
	{
		return FMath::IsFinite(V) ? FMath::Clamp(V, Low, High) : Low;
	}

	inline float Unit(float V) { return Safe(V, 0.f, 1.f); }
	inline float Ease(float A, float B, float Value) { return FMath::SmoothStep(A, B, Value); }
	inline float Response(float Dt, float Time) { return 1.f - FMath::Exp(-Dt / FMath::Max(0.001f, Time)); }
	inline FVector2D XY(FVector2f V) { return FVector2D(V.X, V.Y); }

	struct FProfile
	{
		float Height = 0.f;
		float Distance = 0.f;
		float Slope = 0.f;
		float Hardness = 0.f;
		float Exposure = 1.f;
		FVector2f Outward = FVector2f::ZeroVector;
		// Inward pool-wall normal weighted by shelter. Do not bend the incident sea with this normal.
		FVector2f PoolFace = FVector2f::ZeroVector;
		float Basin = 0.f;
		float Outlet = 0.f; // coverage of the low notch, independent of the retained basin
		int32 PoolIndex = INDEX_NONE;
	};

	double Tangent(TConstArrayView<FDreamWaterShorePoint> Keys, int32 I);
	uint32 InputHash(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface, bool bLegacy);
	float ProfileOffset(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface, FVector Position);
	/** The local shoreline mesh generator and all game queries use this same profile. */
	FProfile Profile(const UDreamWaterCoastComponent& Settings, const FTransform& Frame, FVector2D Local, float FallbackDepth);
	FProfile Profile(TConstArrayView<FDreamWaterShorePoint> Keys, TConstArrayView<FDreamWaterTidePool> Pools,
		const FTransform& Frame, FVector2D Local, float FallbackDepth);

	// Directional variance in (10 m/s)^2. Preserve opposing wave trains independently
	// so a change in wind never rotates or erases an existing crest.
	struct FWindSea
	{
		FVector2f Chop = FVector2f::ZeroVector;
		FLinearColor Energy = FLinearColor::Transparent; // +X, -X, +Y, -Y
		float Drive = 0.f;

		void Advance(FVector2f Target, float RippleAlpha, float Build, float Decay);
		FLinearColor Gains() const;
	};

	struct FCell
	{
		FProfile Bed;
		// cm from today's resting water to the bottom, excluding tide, weather and the sand film.
		float Depth = 0.f;
		float Bank = 0.f;
		float Shelter = 1.f;
		float Runnel = 0.f;
		FVector2f Current = FVector2f::ZeroVector;
		FVector2f Wind = FVector2f::ZeroVector; // air at the surface, cm/s, before wave fetch
		FWindSea Sea;
		bool bValid = false;
		bool bShoreCell = false;

		// State whose natural time unit is world hours.
		float Ice = 0.f;
		float Snow = 0.f;
		float Temperature = 0.f;
		// State whose natural time unit is seconds.
		float Wet = 0.f;
		float Foam = 0.f;
		float Puddle = 0.f;
		float Sand = 0.f;
		float Sediment = 0.f;
		float High = 0.f;
		float Previous = 0.f;
		float PreviousBreaker = 0.f;
		float Afterglow = 0.f; // seconds-scale wave excitation, independent of the wet sand and foam
		float Return = 0.f;

		float IceCapacity() const;
		void EvolveIce(float Hours, float Air, float Snowfall, float AboveBed);
		void Swash(float Dt, float Height, float Breaking, float Energy, float SandDepth);
	};

	struct FPool
	{
		float Level = 0.f;
		float Connection = 0.f;
		// Derived from this step's exchange. Only Level and Connection persist.
		FVector2f Spill = FVector2f::ZeroVector;
		float Lift = 0.f;
		void Exchange(const FDreamWaterTidePool& Geometry, float Sea, float Dt);
	};

	/** One folded sheet and the representative cluster of droplets that lands with it. */
	struct FJet
	{
		FDreamWaterCrest Crest;
		float Delay = 0.f;
		float Scale = 1.f;
		float Gain = 0.f;
		float Flight = 0.f;
		float LandTime = 0.f;
		float Deposit = 0.f;
		FVector2f Contact = FVector2f::ZeroVector;
	};

	struct FBlow
	{
		int32 Cell = 0;
		float Age = 0.f;
		float FootZ = 0.f;
		FVector2f Drift = FVector2f::ZeroVector;
		FJet Jets[2];

		FBlow(int32 Index, const FCell& C, float Power, float Seed);
		bool Sheet(int32 Branch, float Fraction, float Gain, const FCell& C, FDreamWaterSheet& Out) const;
	};

	struct FFlash
	{
		// Relative to the surface origin so a world-origin rebase does not move an older flash.
		FVector2D At = FVector2D::ZeroVector;
		FVector2D Current = FVector2D::ZeroVector;
		float Age = 0.f;
		float Energy = 0.f;
		float Radius = 0.f;
	};

	/** Address in the bilinear atlas. All seven planes share these offsets. */
	struct FFootprint
	{
		FIntPoint Origin;
		float X = 0.f;
		float Y = 0.f;
		float Edge = 0.f;
		FFootprint(FVector2D UV, int32 N);
		FLinearColor Read(const FFloat16Color* Data, int32 N) const;
	};
}

struct FDreamWaterCoastRuntime
{
	using FCell = DreamWater::Coast::FCell;
	using FProfile = DreamWater::Coast::FProfile;
	using FFootprint = DreamWater::Coast::FFootprint;
	using FFlash = DreamWater::Coast::FFlash;
	using FPool = DreamWater::Coast::FPool;
	using FModel = DreamWind::Hlsl::FDWW_Coast;

	static constexpr int32 PlaneCount = 7;
	static constexpr int32 UploadPlanes(bool bWind, bool bGlow) { return bWind ? PlaneCount : (bGlow ? 6 : 5); }
	static constexpr int32 WindSide = 25;
	static constexpr float Step = 1.f / 15.f;
	static constexpr int32 FlashLimit = 160;

	int32 N = 0;
	int32 Count = 0;
	uint32 ConfigHash = 0; // persistent grid and pool layout
	uint32 LegacyConfigHash = 0; // first-generation snapshots also hashed wind and bay settings
	uint32 HydroHash = 0;
	uint32 WindConfigHash = 0;
	FVector2D Centre = FVector2D::ZeroVector; // all offsets stay relative to the owner
	FVector2D Span = FVector2D::ZeroVector;
	FVector2D Bay = FVector2D::ZeroVector;
	double BaySpan = 100.;
	FVector2D Heading = FVector2D(1., 0.);
	float Seconds = 0.f;
	float Amplitude = 0.f;
	float SeaLevel = 0.f;
	float WaveScale = 1.f;
	float WaveWind = 0.f;
	float WindSeaGain = 1.f;
	FTransform Frame = FTransform::Identity;
	float Night = 0.f;
	FLinearColor Ocean = FLinearColor::Transparent;

	TArray<FCell> Cells;
	TArray<FPool> Pools;
	TArray<FFlash> Flashes;
	TArray<DreamWater::Coast::FBlow> Impacts;
	struct FWindSite
	{
		FVector2f Air = FVector2f::ZeroVector;
		FVector2f Drive = FVector2f::ZeroVector;
	};
	TArray<FWindSite> Winds;
	TArray<FFloat16Color> Pixels;
	TArray<float> Transport;
	TArray<int32> Foreshore;
	TArray<float> Colonies;
	double Remainder = 0.;
	double LastClock = -1.;
	float PendingHours = 0.f;
	float WindElapsed = 0.f;
	float WindSampleAge = 0.f;
	bool bRefresh = true;
	bool bDirty = true;
	bool bNew = true;
	bool bBayActive = false;
	bool bHasWind = false;
	bool bGrid = false;

	FVector2D Point(int32 I) const
	{
		return Centre + FVector2D((I % N + .5) / N - .5, (I / N + .5) / N - .5) * Span;
	}
	FFootprint Foot(FVector2D P) const { return FFootprint((P - Centre) / Span + FVector2D(.5, .5), N); }
	FVector2D BayUV(FVector2D P) const { return (P - Bay) / BaySpan + FVector2D(.5, .5); }
	int32 Closest(FVector2D P) const;
	FLinearColor Read(const FFootprint& F, int32 Plane) const { return F.Read(Pixels.GetData() + Plane * Count, N); }
	FFloat16Color& Pixel(int32 Plane, int32 I) { return Pixels[Plane * Count + I]; }
	float Level(const FCell& Cell) const;
	FLinearColor ResponseAt(const FCell& Cell) const;
	FLinearColor BedAt(const FCell& Cell) const;
	FVector2f SpillAt(const FCell& Cell) const;
	FVector2f DriftAt(const FCell& Cell) const;
	FLinearColor WindAt(const FCell& Cell) const;
	FVector2f AirAt(const FFootprint& F) const;
	void SampleWindGrid(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface);
	FModel Evaluate(FVector2D P, float Time, const FFootprint& F) const;
	FModel WaveAt(int32 I, float Time) const;

	bool Prepare(const UDreamWaterCoastComponent& Settings, const ADreamWaterSurface& Surface);
	void SetSea(const UDreamWaterCoastComponent& Settings, const ADreamWaterSurface& Surface);
	void UpdateWind(const UDreamWaterCoastComponent& Settings, const ADreamWaterSurface& Surface, float Dt);
	void GrowIce(float Hours, float Air, float Snowfall);
	void UpdateShore(const UDreamWaterCoastComponent& Settings, float Dt, float Time);
	void SettleSpray(float Dt);
	void UpdateBay(const UDreamWaterCoastComponent& Settings, float Dt);
	void Pack(const UDreamWaterCoastComponent& Settings);
};
