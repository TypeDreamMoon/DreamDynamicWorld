// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectKey.h"

class ADreamWaterSurface;
class FSceneView;
class UMaterialInstanceDynamic;
class UTexture;
class UTextureRenderTarget2D;

// A surface owns one world-space image, not a copy of a player's framebuffer.
// The game thread records camera requests only. Rendering is deferred to the surface tick.
struct FDreamWaterReflectionView
{
	FObjectKey Surface;
	FVector Eye = FVector::ZeroVector;
	FVector Direction = FVector::ForwardVector;
	double Level = 0.;
	double MirrorLimit = 0.; // safe distance down to a virtual viewpoint
	double Score = 0.;
	int32 Player = INDEX_NONE;
};

struct FDreamWaterReflectionViews
{
	static constexpr int32 Limit = 2;
	void Observe(UWorld& World, const FSceneView& View);
	void Offer(uint64 Frame, const FDreamWaterReflectionView& Request);
	const FDreamWaterReflectionView* Find(uint64 Frame, const FObjectKey& Surface) const;
	bool Spend(uint64 Frame, double Seconds, int32 Quality);

private:
	TArray<FDreamWaterReflectionView, TInlineAllocator<Limit + 1>> Views;
	uint64 LastFrame = 0;
	uint64 LastSpend = MAX_uint64;
	int32 FrameCaptures = 0;
	double LastTime = -1.;
};

struct FDreamWaterReflection
{
	static constexpr float Fov = 124.f;
	static constexpr float Range = 24000.f;
	static constexpr float Aspect = 1.5f;

	struct FCamera
	{
		FVector Eye = FVector::ZeroVector;
		FVector Aim = FVector::ForwardVector;
		double Level = 0.;
		double Time = -1.;
		int32 Quality = 0;

		static FCamera FromView(const FDreamWaterReflectionView& Request, double Now, int32 InQuality);
		bool NeedsUpdate(const FCamera& Next) const;
		bool CanReuse(const FCamera& Next) const;
	};

	void Tick(ADreamWaterSurface& Water, UMaterialInstanceDynamic* Material);
	void Stop(UMaterialInstanceDynamic* Material);

private:
	FCamera ImageView;
	TWeakObjectPtr<UTextureRenderTarget2D> Target;
	TWeakObjectPtr<UTexture> DefaultTexture;
	bool bPublished = false;
	double LastVisible = -1.;

	void Publish(UMaterialInstanceDynamic& Material, bool bVisible);
	bool Capture(ADreamWaterSurface& Water, UMaterialInstanceDynamic& Material, const FCamera& Next);
};
