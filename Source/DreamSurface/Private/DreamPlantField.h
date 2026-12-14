// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamWorldSharedTargets.h"

class UDreamWorldSubsystem;
class UDreamSurfaceSubsystem;
class UTextureRenderTarget2D;
class FDreamPlantRenderer;

namespace DreamSurface::Plants
{
	constexpr int32 Size = 512;
	constexpr float Texel = 12.5f;
	constexpr float Extent = Texel * Size;
	constexpr int32 Tile = 16;
	constexpr int32 Tiles = Size / Tile;
	constexpr int32 Capacity = 256;
	static_assert((Size & (Size - 1)) == 0 && Size % Tile == 0);

	/** Transfer of displacement and velocity about a fixed target for one step, in row-major order. */
	FVector4f Spring(float Frequency, float Damping, float Seconds);

	struct FContact
	{
		FVector A;
		FVector B;
		FVector Velocity;
		float Radius;
		float Strength;
		bool bRadial = false;
		bool bGrounded = false;
		bool bFootfall = false;
	};

	/** The new window's lower corner relative to the previous one, in whole cells.
	 * A shift of Size on either axis means there is no history to keep. */
	FIntPoint Shift(FIntPoint Before, FIntPoint Now, bool bReset);
}

/** The GT's local vegetation field. The weather and the trail map may both be off. */
class FDreamPlantField
{
public:
	~FDreamPlantField();
	bool IsRequested() const;
	void Request(UObject* User, bool bEnable);
	bool Add(const DreamSurface::Plants::FContact& Contact, const FVector& Focus, double Ground);
	void Ripple(FVector Location, float Radius, double Ground);
	void Update(UDreamSurfaceSubsystem& Surface, UDreamWorldSubsystem& Clock, float Seconds, double Ground);
	void AddReferencedObjects(FReferenceCollector& Collector);
	int32 Pending() const { return Contacts.Num(); }
	uint32 GetDrawCount() const;
	FVector2D GetCenter() const;
	bool IsLive() const { return bLive; }

private:
	bool Resolve();
	void Stop(UDreamWorldSubsystem& Clock);
	void UpdateWakes(UDreamWorldSubsystem& Clock, float Delta, float Response);

	struct FWake
	{
		FVector2D Center;
		FVector2D Drift;
		float Radius;
		float Strength;
		float Age;
	};
	TArray<FWake, TInlineAllocator<4>> Wakes;

	// Only inspect wave slopes in tiles reached by a splash on this floor.
	struct FSplash
	{
		FVector At;
		float Radius;
		double Until;
	};
	TArray<FSplash> Splashes;
	TArray<TWeakObjectPtr<UObject>> Users;
	TArray<DreamSurface::Plants::FContact> Contacts;
	TObjectPtr<UTextureRenderTarget2D> Low = nullptr;
	TObjectPtr<UTextureRenderTarget2D> Tall = nullptr;
	TSharedPtr<FDreamPlantRenderer, ESPMode::ThreadSafe> Renderer;
	DreamWorld::SharedTargets::FWriter Writer;
	FIntPoint Origin = FIntPoint::ZeroValue;
	double LastResolve = -1.e30;
	double LastWorldSeconds = 0.;
	double PreviousGround = 0.;
	float MotionTime = 0.0f;
	bool bLive = false;
	float LastWindTime = 0.0f;
	bool bWindOnly = false;
};
