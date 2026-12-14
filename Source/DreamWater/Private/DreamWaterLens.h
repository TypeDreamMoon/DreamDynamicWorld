// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamWaterReflection.h"
#include "Subsystems/WorldSubsystem.h"
#include "DreamWaterLens.generated.h"

class FSceneView;
class FDreamWaterLensExtension;

namespace DreamWater::Lens
{
	void Mark(FSceneView& View, const ADreamWaterSurface& Water);

	struct FObservation
	{
		double Now = 0.;
		FVector Position = FVector::ZeroVector;
		float Head = 0.f; // water above the eye, centimetres
		float Strength = 1.f;
		float Duration = 4.f;
		float Roll = 0.f;
		float Pitch = 0.f;
		uint32 Camera = 0;
		bool bHasColumn = true;
		bool bChangedColumn = false;
		bool bDry = false;
		bool bCut = false;
	};

	// No frame counters drive immersion, velocity or drying. Identical samples at one
	// time (pause, repeated view builds) cannot add water or age an existing film.
	struct FHistory
	{
		static constexpr float Enter = 2.f;
		static constexpr float Leave = -1.5f;
		static constexpr double SoakSeconds = .09;
		FObservation Last;
		FVector4f Film = FVector4f(0.f, 0.f, 0.f, 0.f);
		bool bHasLast = false;
		bool bWet = false;
		int32 Exits = 0;

		bool Advance(const FObservation& At);

	private:
		double Entered = 0.;
		double Exited = 0.;
		float Life = 0.f;
		float Peak = 0.f;
	};
}

/** Per-world view extension. Its only persistent lens data belongs to individual views. */
UCLASS()
class UDreamWaterLensSubsystem final : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	FDreamWaterReflectionViews Reflections;

private:
	TSharedPtr<FDreamWaterLensExtension, ESPMode::ThreadSafe> Extension;
};
