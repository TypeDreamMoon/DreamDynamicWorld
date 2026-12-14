// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class ADreamWaterSurface;
class UMaterialInstanceDynamic;
class UTexture;
class UTextureRenderTarget2D;

// One footprint per surface. View callbacks only submit numbers. The next game tick consumes them.
struct FDreamWaterBedSchedule
{
	enum class EAction : uint8 { Release, Hide, Reuse, Capture };
	static constexpr float Width = 2048.f;
	static constexpr int32 Size = 512;

	void Request(const FVector& Eye, double Level, float WaterAboveEye, int32 Player, uint64 Frame);
	EAction Advance(uint64 Frame, double Now, bool bReflections, bool bUnderwater, bool bAvailable, bool bCinematic = false);
	bool HasWork() const { return bPending || bAnchored; }
	FVector Center = FVector::ZeroVector; // World position of the orthographic near plane, cm.

private:
	FVector Pending = FVector::ZeroVector;
	uint64 PendingFrame = 0;
	int32 PendingPlayer = INDEX_NONE;
	bool bPending = false;
	bool bAnchored = false;
	double LastCapture = 0.;
	double LastSeen = 0.;
};

// Each image is retained only by the corresponding MID. Hide keeps its footprint for a short absence.
struct FDreamWaterProbeImage
{
	FDreamWaterProbeImage(FName Texture, FName Mapping) : TextureName(Texture), MapName(Mapping) {}

	UTextureRenderTarget2D* Acquire(UMaterialInstanceDynamic& Material, bool bDepth);
	bool Publish(UMaterialInstanceDynamic& Material, UTextureRenderTarget2D& Image, const FVector& Center);
	void SetVisible(UMaterialInstanceDynamic& Material, const FVector& Center, bool bShow);
	void Stop(UMaterialInstanceDynamic* Material);

private:
	FName TextureName;
	FName MapName;
	TWeakObjectPtr<UTextureRenderTarget2D> Target;
	TWeakObjectPtr<UTexture> DefaultTexture;
	bool bPublished = false;
};

struct FDreamWaterBedProbe
{
	static constexpr float SunDistance = 4096.f;
	static constexpr int32 SunSize = 256;
	static bool SunFrame(const FLinearColor& Light, const FLinearColor& Color, FQuat& OutRotation);

	FDreamWaterBedSchedule Schedule;
	FDreamWaterProbeImage Bed{ TEXT("BedProbe"), TEXT("BedMap") };
	FDreamWaterProbeImage Sun{ TEXT("SunDepth"), TEXT("SunCenter") };

	void Tick(ADreamWaterSurface& Water, UMaterialInstanceDynamic* Material, UMaterialInstanceDynamic* Immersion);
	bool PublishSun(UMaterialInstanceDynamic& Immersion, UTextureRenderTarget2D& Image, const FQuat& Rotation);
	void Stop(UMaterialInstanceDynamic* Material, UMaterialInstanceDynamic* Immersion);
};
