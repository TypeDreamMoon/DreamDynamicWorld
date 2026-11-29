// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "DreamSurfaceCaustics.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UTextureRenderTarget2D;

/**
 * A piece of glass or ice that throws caustics in the sun: the light that goes through it lands bent, focused and split
 * into colour on what lies under it (a rainbow patch under a glass, a bright line under an icicle). Put it on the actor:
 * its static meshes (those tagged DreamCaustics, or all of them) are the piece. UDreamSurfaceCausticsSubsystem draws the
 * few casters near the view in the sun (Project Settings > Dream Surface > Glass Caustics).
 *
 * The caster adds to its actor, at run time only: a proxy of each mesh the subsystem's captures see (its world normal,
 * M_DreamCausticNormal), and, with bCastShadow, a hidden opaque proxy that casts the piece's shadow (a translucent piece
 * casts none of its own, and the caustics' light lands in that shadow). Its meshes no longer take decals (the caustics'
 * decal would light the piece itself).
 */
UCLASS(ClassGroup = "Dream", meta = (BlueprintSpawnableComponent, DisplayName = "Dream Caustic Caster"))
class DREAMSURFACE_API UDreamCausticCasterComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	/** The piece's refractive index (green's): 1.5 glass, 1.31 ice. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Caustics", meta = (ClampMin = "1", UIMax = "2.5"))
	float Ior = 1.5f;

	/** How far it splits the light into colours: the spread between red's and blue's index (glass some 0.008; 0 white). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Caustics", meta = (ClampMin = "0", UIMax = "0.1"))
	float Spread = 0.02f;

	/** The share of the light it lets through (its faces reflect some). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Caustics", meta = (ClampMin = "0", ClampMax = "1"))
	float Transmission = 0.9f;

	/** How bright the caustics are (1: as the light that lands there). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Caustics", meta = (ClampMin = "0", UIMax = "4"))
	float Strength = 1.0f;

	/** Cast the piece's shadow (a hidden opaque proxy): the caustics' light lands in it. Off if the piece casts its own. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Caustics")
	bool bCastShadow = true;

	/** The piece's meshes (those of the owner tagged DreamCaustics, or all of its static meshes). */
	TArray<UStaticMeshComponent*> GetSources() const;

	/** The proxies the subsystem's captures see. */
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetNormalProxies() const { return NormalProxies; }

	/** The piece's bounds, world. */
	FBoxSphereBounds GetPieceBounds() const;

	static const FName SourceTag;

	//~ UActorComponent
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

private:
	void MakeProxies();
	void DropProxies();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> NormalProxies;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> ShadowProxies;
};

/** One caster drawn now: its captures, its maps and its decal. */
USTRUCT()
struct FDreamCausticSlot
{
	GENERATED_BODY()

	UPROPERTY(Transient) TWeakObjectPtr<UDreamCausticCasterComponent> Caster;
	UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> NormalCapture;
	UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> DepthCapture;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Normals;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Depth;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Caustics;
	UPROPERTY(Transient) TObjectPtr<UDecalComponent> Decal;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Material;

	/** What the last pictures were taken for: where the piece stood, the way to the sun, when. */
	FTransform Drawn;
	FVector DrawnSun = FVector::ZeroVector;
	double DrawnSeconds = -1.0e9;
	int32 Draws = 0;
	/** How far along the sun's way the scene under the piece lies from its middle (cm; found when pictures are taken). */
	double ReceiverDistance = 0.0;
};

/**
 * Glass and ice in the sun throw caustics in colour (UDreamCausticCasterComponent): for the few casters nearest the view
 * that the sun reaches, two small pictures from the sun's way (the piece's faces, the scene under it), a compute pass
 * that sends the light through the piece once a sample of the spectrum (DreamSurfaceCaustics.usf) and a decal that throws
 * the map on the scene (M_DreamGlassCaustics). Pictures are taken again only when the piece moves, the sun turns, or
 * CausticRefreshSeconds go by (what lies under it may move).
 */
UCLASS()
class DREAMSURFACE_API UDreamSurfaceCausticsSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDreamSurfaceCausticsSubsystem* Get(const UObject* WorldContextObject);

	void RegisterCaster(UDreamCausticCasterComponent* Caster);
	void UnregisterCaster(UDreamCausticCasterComponent* Caster);

	/**
	 * The casters to draw: in the sun (the way to it at least some degrees up), within MaxDistance of the view, the nearest
	 * first, at most Max of them.
	 */
	static TArray<UDreamCausticCasterComponent*> PickCasters(const TArray<UDreamCausticCasterComponent*>& Casters, const FVector& View,
		const FVector& ToSun, int32 Max, float MaxDistance);

	/** The casters drawn now, and how many pictures have been taken in all. */
	TArray<UDreamCausticCasterComponent*> GetDrawnCasters() const;
	int32 GetDrawCount() const { return DrawCount; }
	const TArray<FDreamCausticSlot>& GetSlots() const { return Slots; }

	//~ UTickableWorldSubsystem
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	void Draw(FDreamCausticSlot& Slot, UDreamCausticCasterComponent& Caster, const FVector& ToSun, bool bTakePictures);
	void Release(FDreamCausticSlot& Slot);

	TArray<TWeakObjectPtr<UDreamCausticCasterComponent>> Casters;

	UPROPERTY(Transient)
	TArray<FDreamCausticSlot> Slots;

	int32 DrawCount = 0;
};
