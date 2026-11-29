// Copyright DreamMoon. All Rights Reserved.

#include "DreamSurfaceCaustics.h"
#include "DreamSurfaceModule.h"
#include "DreamSurfaceSettings.h"
#include "DreamWorldSubsystem.h"

#include "Components/DecalComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalShader.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "ShaderParameterStruct.h"
#include "TextureResource.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamSurfaceCaustics)

DECLARE_CYCLE_STAT(TEXT("DreamSurface Caustics"), STAT_DreamSurfaceCaustics, STATGROUP_Game);

namespace DreamSurface::Caustics
{
	constexpr int32 GroupSize = 8;
	static const TCHAR* NormalMaterialPath = TEXT("/DreamDynamicWorld/Surface/M_DreamCausticNormal.M_DreamCausticNormal");
	static const TCHAR* DecalMaterialPath = TEXT("/DreamDynamicWorld/Surface/M_DreamGlassCaustics.M_DreamGlassCaustics");

	static bool CanDraw(const UWorld* World)
	{
		return World && World->IsGameWorld() && World->Scene && FApp::CanEverRender() && !IsRunningDedicatedServer();
	}

	/** The samples of the spectrum, by the quality level (DreamSurface.Dispersion.Samples). */
	static int32 Samples()
	{
		static const IConsoleVariable* const Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSurface.Dispersion.Samples"));
		const int32 Wanted = Variable ? Variable->GetInt() : 7;
		return Wanted >= 7 ? 7 : (Wanted >= 5 ? 5 : 3);
	}

	/** The frame the pictures are taken in: from the sun's way over the piece. */
	struct FCausticFrame
	{
		FVector Origin;      // the pictures' plane, its middle
		FVector Right;
		FVector Up;
		FVector ToSun;
		FRotator Rotation;   // looking down the sun's way
		double Width = 100.0;
		double CasterDistance = 50.0;
	};

	/**
	 * The square: Footprint piece widths at the least, wider by Reach per cm the scene under the piece lies from it along
	 * the sun's way (ReceiverDistance; the light bent off the sun's way lands further out the further it falls), at most
	 * MaxWidth.
	 */
	static FCausticFrame MakeFrame(const FBoxSphereBounds& Bounds, const FVector& ToSun, float Footprint, double ReceiverDistance, float Reach, float MaxWidth)
	{
		FCausticFrame F;
		const double Radius = FMath::Max(Bounds.SphereRadius, 5.0);
		F.ToSun = ToSun.GetSafeNormal();
		F.CasterDistance = Radius + 50.0;
		F.Origin = Bounds.Origin + F.ToSun * F.CasterDistance;
		const FMatrix Look = FRotationMatrix::MakeFromX(-F.ToSun);
		F.Rotation = Look.Rotator();
		F.Right = Look.GetUnitAxis(EAxis::Y);
		F.Up = Look.GetUnitAxis(EAxis::Z);
		const double Least = 2.0 * Radius * FMath::Max(Footprint, 1.0f);
		const double Reached = 2.0 * Radius + double(FMath::Max(Reach, 0.0f)) * FMath::Max(ReceiverDistance, 0.0);
		F.Width = FMath::Max(Least, FMath::Min(Reached, double(MaxWidth)));
		return F;
	}

	/**
	 * How far along the sun's way from the piece's middle the scene under it lies (cm), by its collision (complex: a
	 * ground mesh's own triangles). 0 when nothing with collision is hit: the square stays Footprint widths (a wider one
	 * for a ground that could not be found would only coarsen the light).
	 */
	static double FindReceiver(const UWorld& World, const AActor* Piece, const FBoxSphereBounds& Bounds, const FVector& ToSun, double Range)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(DreamSurfaceCausticsReceiver), true, Piece);
		FHitResult Hit;
		const FVector Down = -ToSun.GetSafeNormal();
		const FVector From = Bounds.Origin + Down * Bounds.SphereRadius;
		if (World.LineTraceSingleByChannel(Hit, From, From + Down * Range, ECC_Visibility, Params))
		{
			return Bounds.SphereRadius + Hit.Distance;
		}
		return 0.0;
	}

	static UTextureRenderTarget2D* MakeTarget(UObject* Outer, int32 Size, ETextureRenderTargetFormat Format, const FLinearColor& Clear, bool bUav)
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Outer, NAME_None, RF_Transient);
		Target->RenderTargetFormat = Format;
		Target->ClearColor = Clear;
		Target->bCanCreateUAV = bUav;
		// (Read between its texels: the decal's light comes out smooth, not in the texels' squares.)
		Target->Filter = TF_Bilinear;
		Target->InitAutoFormat(Size, Size);
		Target->UpdateResourceImmediate(true);
		return Target;
	}
}

// ---- The passes ------------------------------------------------------------------------------------------------------

class FDreamCausticsSmoothCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamCausticsSmoothCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamCausticsSmoothCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FUintVector2, CausticResolution)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, CasterNormals)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, SmoothNormalsOut)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), DreamSurface::Caustics::GroupSize);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDreamCausticsSmoothCS, "/Plugin/DreamDynamicWorld/Private/DreamSurfaceCaustics.usf", "SmoothCS", SF_Compute);

class FDreamCausticsSplatCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamCausticsSplatCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamCausticsSplatCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FUintVector2, CausticResolution)
		SHADER_PARAMETER(float, OrthoWidth)
		SHADER_PARAMETER(FVector3f, AxisRight)
		SHADER_PARAMETER(FVector3f, AxisUp)
		SHADER_PARAMETER(FVector3f, ToSun)
		SHADER_PARAMETER(float, CasterDistance)
		SHADER_PARAMETER(float, MaxDepth)
		SHADER_PARAMETER(float, Ior)
		SHADER_PARAMETER(float, Spread)
		SHADER_PARAMETER(uint32, Samples)
		SHADER_PARAMETER(uint32, SubSamples)
		SHADER_PARAMETER(float, Transmission)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, SmoothNormals)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, ReceiverDepth)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<uint>, SumR)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<uint>, SumG)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<uint>, SumB)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), DreamSurface::Caustics::GroupSize);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDreamCausticsSplatCS, "/Plugin/DreamDynamicWorld/Private/DreamSurfaceCaustics.usf", "SplatCS", SF_Compute);

class FDreamCausticsResolveCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamCausticsResolveCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamCausticsResolveCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FUintVector2, CausticResolution)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, SumRIn)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, SumGIn)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, SumBIn)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutCaustics)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), DreamSurface::Caustics::GroupSize);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDreamCausticsResolveCS, "/Plugin/DreamDynamicWorld/Private/DreamSurfaceCaustics.usf", "ResolveCS", SF_Compute);

namespace DreamSurface::Caustics
{
	struct FPassArgs
	{
		FTextureRenderTargetResource* Normals = nullptr;
		FTextureRenderTargetResource* Depth = nullptr;
		FTextureRenderTargetResource* Out = nullptr;
		int32 Size = 256;
		FCausticFrame Frame;
		float MaxDepth = 2000.0f;
		float Ior = 1.5f;
		float Spread = 0.02f;
		float Transmission = 0.9f;
		int32 Samples = 7;
		/** Points a side each texel of the piece sends its light from. */
		int32 SubSamples = 3;
	};

	static void AddPasses(FRDGBuilder& GraphBuilder, const FPassArgs& Args)
	{
		FRHITexture* NormalsRHI = Args.Normals ? Args.Normals->GetRenderTargetTexture() : nullptr;
		FRHITexture* DepthRHI = Args.Depth ? Args.Depth->GetRenderTargetTexture() : nullptr;
		FRHITexture* OutRHI = Args.Out ? Args.Out->GetRenderTargetTexture() : nullptr;
		if (!NormalsRHI || !DepthRHI || !OutRHI || !EnumHasAnyFlags(OutRHI->GetFlags(), TexCreate_UAV))
		{
			return;
		}
		const FIntPoint Resolution(Args.Size, Args.Size);
		FRDGTextureRef Normals = RegisterExternalTexture(GraphBuilder, NormalsRHI, TEXT("DreamSurface.CausticNormals"));
		FRDGTextureRef Depth = RegisterExternalTexture(GraphBuilder, DepthRHI, TEXT("DreamSurface.CausticDepth"));
		FRDGTextureRef Out = RegisterExternalTexture(GraphBuilder, OutRHI, TEXT("DreamSurface.Caustics"));
		const FRDGTextureDesc SumDesc = FRDGTextureDesc::Create2D(Resolution, PF_R32_UINT, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV);
		FRDGTextureRef Sums[3] = {
			GraphBuilder.CreateTexture(SumDesc, TEXT("DreamSurface.CausticSumR")),
			GraphBuilder.CreateTexture(SumDesc, TEXT("DreamSurface.CausticSumG")),
			GraphBuilder.CreateTexture(SumDesc, TEXT("DreamSurface.CausticSumB")) };
		for (FRDGTextureRef Sum : Sums)
		{
			AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(Sum), 0u);
		}

		const FRDGTextureDesc SmoothDesc = FRDGTextureDesc::Create2D(Resolution, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV);
		FRDGTextureRef Smooth = GraphBuilder.CreateTexture(SmoothDesc, TEXT("DreamSurface.CausticSmoothNormals"));
		FDreamCausticsSmoothCS::FParameters* Smoothing = GraphBuilder.AllocParameters<FDreamCausticsSmoothCS::FParameters>();
		Smoothing->CausticResolution = FUintVector2(uint32(Args.Size), uint32(Args.Size));
		Smoothing->CasterNormals = Normals;
		Smoothing->SmoothNormalsOut = GraphBuilder.CreateUAV(Smooth);
		TShaderMapRef<FDreamCausticsSmoothCS> SmoothShader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("DreamSurfaceCaustics.Smooth"), SmoothShader, Smoothing,
			FComputeShaderUtils::GetGroupCount(Resolution, GroupSize));

		FDreamCausticsSplatCS::FParameters* Splat = GraphBuilder.AllocParameters<FDreamCausticsSplatCS::FParameters>();
		Splat->CausticResolution = FUintVector2(uint32(Args.Size), uint32(Args.Size));
		Splat->OrthoWidth = float(Args.Frame.Width);
		Splat->AxisRight = FVector3f(Args.Frame.Right);
		Splat->AxisUp = FVector3f(Args.Frame.Up);
		Splat->ToSun = FVector3f(Args.Frame.ToSun);
		Splat->CasterDistance = float(Args.Frame.CasterDistance);
		Splat->MaxDepth = Args.MaxDepth;
		Splat->Ior = Args.Ior;
		Splat->Spread = Args.Spread;
		Splat->Samples = uint32(Args.Samples);
		Splat->SubSamples = uint32(FMath::Clamp(Args.SubSamples, 1, 4));
		Splat->Transmission = Args.Transmission;
		Splat->SmoothNormals = Smooth;
		Splat->ReceiverDepth = Depth;
		Splat->SumR = GraphBuilder.CreateUAV(Sums[0]);
		Splat->SumG = GraphBuilder.CreateUAV(Sums[1]);
		Splat->SumB = GraphBuilder.CreateUAV(Sums[2]);
		TShaderMapRef<FDreamCausticsSplatCS> SplatShader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("DreamSurfaceCaustics.Splat %dx%d, %d samples, %dx%d points", Args.Size, Args.Size, Args.Samples, Args.SubSamples, Args.SubSamples),
			SplatShader, Splat, FComputeShaderUtils::GetGroupCount(Resolution, GroupSize));

		FDreamCausticsResolveCS::FParameters* Resolve = GraphBuilder.AllocParameters<FDreamCausticsResolveCS::FParameters>();
		Resolve->CausticResolution = Splat->CausticResolution;
		Resolve->SumRIn = Sums[0];
		Resolve->SumGIn = Sums[1];
		Resolve->SumBIn = Sums[2];
		Resolve->OutCaustics = GraphBuilder.CreateUAV(Out);
		TShaderMapRef<FDreamCausticsResolveCS> ResolveShader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("DreamSurfaceCaustics.Resolve"), ResolveShader, Resolve,
			FComputeShaderUtils::GetGroupCount(Resolution, GroupSize));
		GraphBuilder.SetTextureAccessFinal(Out, ERHIAccess::SRVMask);
	}
}

// ---- The caster ------------------------------------------------------------------------------------------------------

const FName UDreamCausticCasterComponent::SourceTag(TEXT("DreamCaustics"));

TArray<UStaticMeshComponent*> UDreamCausticCasterComponent::GetSources() const
{
	TArray<UStaticMeshComponent*> All, Tagged;
	if (const AActor* Owner = GetOwner())
	{
		Owner->GetComponents(All);
	}
	All.RemoveAll([this](const UStaticMeshComponent* Mesh)
	{
		return !Mesh || !Mesh->GetStaticMesh() || NormalProxies.Contains(Mesh) || ShadowProxies.Contains(Mesh);
	});
	for (UStaticMeshComponent* Mesh : All)
	{
		if (Mesh->ComponentHasTag(SourceTag))
		{
			Tagged.Add(Mesh);
		}
	}
	return Tagged.Num() > 0 ? Tagged : All;
}

FBoxSphereBounds UDreamCausticCasterComponent::GetPieceBounds() const
{
	const TArray<UStaticMeshComponent*> Sources = GetSources();
	if (Sources.Num() == 0)
	{
		return FBoxSphereBounds(GetComponentLocation(), FVector(10.0), 10.0);
	}
	FBoxSphereBounds Piece = Sources[0]->Bounds;
	for (int32 i = 1; i < Sources.Num(); ++i)
	{
		Piece = Piece + Sources[i]->Bounds;
	}
	return Piece;
}

void UDreamCausticCasterComponent::OnRegister()
{
	Super::OnRegister();
	if (UDreamSurfaceCausticsSubsystem* Subsystem = UDreamSurfaceCausticsSubsystem::Get(this))
	{
		Subsystem->RegisterCaster(this);
	}
	if (DreamSurface::Caustics::CanDraw(GetWorld()))
	{
		MakeProxies();
	}
}

void UDreamCausticCasterComponent::OnUnregister()
{
	if (UDreamSurfaceCausticsSubsystem* Subsystem = UDreamSurfaceCausticsSubsystem::Get(this))
	{
		Subsystem->UnregisterCaster(this);
	}
	DropProxies();
	Super::OnUnregister();
}

void UDreamCausticCasterComponent::MakeProxies()
{
	DropProxies();
	AActor* Owner = GetOwner();
	UMaterialInterface* NormalMaterial = LoadObject<UMaterialInterface>(nullptr, DreamSurface::Caustics::NormalMaterialPath);
	if (!Owner || !NormalMaterial)
	{
		return;
	}
	for (UStaticMeshComponent* Source : GetSources())
	{
		// (The caustics' decal would light the piece itself.)
		Source->SetReceivesDecals(false);
		auto Proxy = [&](bool bNormals)
		{
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
			Mesh->SetStaticMesh(Source->GetStaticMesh());
			Mesh->SetupAttachment(Source);
			Mesh->SetRelativeTransform(FTransform::Identity);
			Mesh->SetMobility(Source->Mobility);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetReceivesDecals(false);
			UMaterialInterface* Material = bNormals ? NormalMaterial : UMaterial::GetDefaultMaterial(MD_Surface);
			for (int32 Slot = 0; Slot < FMath::Max(Mesh->GetNumMaterials(), 1); ++Slot)
			{
				Mesh->SetMaterial(Slot, Material);
			}
			if (bNormals)
			{
				// Only the captures see it.
				Mesh->bVisibleInSceneCaptureOnly = true;
				Mesh->SetCastShadow(false);
			}
			else
			{
				// Unseen, but its shadow falls (where the caustics' light lands).
				Mesh->SetHiddenInGame(true);
				Mesh->bCastHiddenShadow = true;
				Mesh->SetCastShadow(true);
			}
			Mesh->RegisterComponent();
			return Mesh;
		};
		NormalProxies.Add(Proxy(true));
		if (bCastShadow)
		{
			ShadowProxies.Add(Proxy(false));
		}
	}
}

void UDreamCausticCasterComponent::DropProxies()
{
	for (TObjectPtr<UStaticMeshComponent>& Mesh : NormalProxies)
	{
		if (Mesh)
		{
			Mesh->DestroyComponent();
		}
	}
	for (TObjectPtr<UStaticMeshComponent>& Mesh : ShadowProxies)
	{
		if (Mesh)
		{
			Mesh->DestroyComponent();
		}
	}
	NormalProxies.Reset();
	ShadowProxies.Reset();
}

// ---- The subsystem ---------------------------------------------------------------------------------------------------

UDreamSurfaceCausticsSubsystem* UDreamSurfaceCausticsSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDreamSurfaceCausticsSubsystem>() : nullptr;
}

bool UDreamSurfaceCausticsSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void UDreamSurfaceCausticsSubsystem::RegisterCaster(UDreamCausticCasterComponent* Caster)
{
	if (Caster)
	{
		Casters.AddUnique(Caster);
	}
}

void UDreamSurfaceCausticsSubsystem::UnregisterCaster(UDreamCausticCasterComponent* Caster)
{
	Casters.Remove(Caster);
	for (int32 i = Slots.Num() - 1; i >= 0; --i)
	{
		if (Slots[i].Caster.Get() == Caster)
		{
			Release(Slots[i]);
			Slots.RemoveAt(i);
		}
	}
}

TArray<UDreamCausticCasterComponent*> UDreamSurfaceCausticsSubsystem::PickCasters(const TArray<UDreamCausticCasterComponent*>& InCasters,
	const FVector& View, const FVector& ToSun, int32 Max, float MaxDistance)
{
	TArray<TPair<double, UDreamCausticCasterComponent*>> Near;
	// The sun some degrees up at least (low, the light lands far and faint).
	if (ToSun.GetSafeNormal().Z < 0.05 || Max <= 0)
	{
		return {};
	}
	for (UDreamCausticCasterComponent* Caster : InCasters)
	{
		if (!Caster)
		{
			continue;
		}
		const double Distance = FVector::Dist(Caster->GetPieceBounds().Origin, View);
		if (Distance <= double(MaxDistance))
		{
			Near.Emplace(Distance, Caster);
		}
	}
	Near.Sort([](const TPair<double, UDreamCausticCasterComponent*>& A, const TPair<double, UDreamCausticCasterComponent*>& B) { return A.Key < B.Key; });
	TArray<UDreamCausticCasterComponent*> Picked;
	for (int32 i = 0; i < FMath::Min(Near.Num(), Max); ++i)
	{
		Picked.Add(Near[i].Value);
	}
	return Picked;
}

TArray<UDreamCausticCasterComponent*> UDreamSurfaceCausticsSubsystem::GetDrawnCasters() const
{
	TArray<UDreamCausticCasterComponent*> Drawn;
	for (const FDreamCausticSlot& Slot : Slots)
	{
		if (UDreamCausticCasterComponent* Caster = Slot.Caster.Get())
		{
			Drawn.Add(Caster);
		}
	}
	return Drawn;
}

void UDreamSurfaceCausticsSubsystem::Deinitialize()
{
	for (FDreamCausticSlot& Slot : Slots)
	{
		Release(Slot);
	}
	Slots.Reset();
	Super::Deinitialize();
}

TStatId UDreamSurfaceCausticsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDreamSurfaceCausticsSubsystem, STATGROUP_Tickables);
}

void UDreamSurfaceCausticsSubsystem::Tick(float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_DreamSurfaceCaustics);
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	UWorld* World = GetWorld();
	const UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
	TArray<UDreamCausticCasterComponent*> Candidates;
	for (const TWeakObjectPtr<UDreamCausticCasterComponent>& Caster : Casters)
	{
		if (UDreamCausticCasterComponent* Alive = Caster.Get())
		{
			Candidates.Add(Alive);
		}
	}
	TArray<UDreamCausticCasterComponent*> Picked;
	if (S->bGlassCaustics && Clock && Clock->HasViewLocation() && DreamSurface::Caustics::CanDraw(World))
	{
		Picked = PickCasters(Candidates, Clock->GetViewLocation(), Clock->GetCelestial().SunDirection, S->CausticMaxCasters, S->CausticMaxDistance);
	}
	// Let go of those no longer drawn.
	for (int32 i = Slots.Num() - 1; i >= 0; --i)
	{
		if (!Picked.Contains(Slots[i].Caster.Get()))
		{
			Release(Slots[i]);
			Slots.RemoveAt(i);
		}
	}
	if (Picked.Num() == 0)
	{
		return;
	}
	const FVector ToSun = Clock->GetCelestial().SunDirection.GetSafeNormal();
	const double Now = World->GetRealTimeSeconds();
	for (UDreamCausticCasterComponent* Caster : Picked)
	{
		FDreamCausticSlot* Slot = Slots.FindByPredicate([Caster](const FDreamCausticSlot& Each) { return Each.Caster.Get() == Caster; });
		if (!Slot)
		{
			Slot = &Slots.AddDefaulted_GetRef();
			Slot->Caster = Caster;
		}
		// New pictures when the piece moved, the sun turned a quarter of a degree, or the scene under it may have changed.
		const bool bMoved = !Slot->Drawn.Equals(Caster->GetComponentTransform(), 0.1);
		const bool bTurned = FVector::DotProduct(Slot->DrawnSun, ToSun) < FMath::Cos(FMath::DegreesToRadians(0.25));
		const bool bStale = Now - Slot->DrawnSeconds > double(S->CausticRefreshSeconds);
		Draw(*Slot, *Caster, ToSun, Slot->Draws == 0 || bMoved || bTurned || bStale);
		if (Slot->Draws > 0 && (Slot->Draws == 1 || bMoved || bTurned || bStale))
		{
			Slot->Drawn = Caster->GetComponentTransform();
			Slot->DrawnSun = ToSun;
			Slot->DrawnSeconds = Now;
		}
	}
}

void UDreamSurfaceCausticsSubsystem::Draw(FDreamCausticSlot& Slot, UDreamCausticCasterComponent& Caster, const FVector& ToSun, bool bTakePictures)
{
	using namespace DreamSurface::Caustics;
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	UWorld* World = GetWorld();
	UObject* Outer = World->GetWorldSettings() ? static_cast<UObject*>(World->GetWorldSettings()) : static_cast<UObject*>(World);
	const int32 Size = FMath::Clamp(S->CausticResolution, 32, 1024);
	if (!Slot.Normals || Slot.Normals->SizeX != Size)
	{
		Slot.Normals = MakeTarget(this, Size, RTF_RGBA16f, FLinearColor::Black, false);
		Slot.Depth = MakeTarget(this, Size, RTF_R32f, FLinearColor(1.0e7f, 0.0f, 0.0f, 0.0f), false);
		Slot.Caustics = MakeTarget(this, Size, RTF_RGBA16f, FLinearColor::Black, true);
		bTakePictures = true;
	}
	auto MakeCapture = [&](ESceneCaptureSource Source)
	{
		USceneCaptureComponent2D* Capture = NewObject<USceneCaptureComponent2D>(Outer, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
		Capture->bCaptureEveryFrame = false;
		Capture->bCaptureOnMovement = false;
		Capture->bAlwaysPersistRenderingState = false;
		Capture->ProjectionType = ECameraProjectionMode::Orthographic;
		Capture->CaptureSource = Source;
		Capture->ShowFlags.SetAtmosphere(false);
		Capture->ShowFlags.SetFog(false);
		Capture->ShowFlags.SetVolumetricFog(false);
		Capture->ShowFlags.SetParticles(false);
		Capture->ShowFlags.SetDecals(false);
		Capture->RegisterComponentWithWorld(World);
		return Capture;
	};
	if (!Slot.NormalCapture)
	{
		// The G-buffer's normal (10 bits a channel), kept in half floats: the base colour's 8 bits would step the light.
		Slot.NormalCapture = MakeCapture(SCS_Normal);
		Slot.NormalCapture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	}
	if (!Slot.DepthCapture)
	{
		Slot.DepthCapture = MakeCapture(SCS_SceneDepth);
	}
	if (!Slot.Material)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, DecalMaterialPath);
		if (!Base)
		{
			return;
		}
		Slot.Material = UMaterialInstanceDynamic::Create(Base, this);
		Slot.Decal = NewObject<UDecalComponent>(Outer, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
		Slot.Decal->SetUsingAbsoluteLocation(true);
		Slot.Decal->SetUsingAbsoluteRotation(true);
		Slot.Decal->SetUsingAbsoluteScale(true);
		Slot.Decal->SetDecalMaterial(Slot.Material);
		Slot.Decal->SetFadeScreenSize(0.0f);
		Slot.Decal->RegisterComponentWithWorld(World);
	}

	const float Range = FMath::Max(S->CausticDepthRange, 100.0f);
	const FBoxSphereBounds Piece = Caster.GetPieceBounds();
	if (bTakePictures)
	{
		// (The square and the decal change with it only when new pictures are taken, so they always match the map.)
		Slot.ReceiverDistance = FindReceiver(*World, Caster.GetOwner(), Piece, ToSun, double(Range));
	}
	const FCausticFrame Frame = MakeFrame(Piece, ToSun, S->CausticFootprint, Slot.ReceiverDistance, S->CausticReach, S->CausticMaxWidth);
	if (bTakePictures)
	{
		UE_LOG(LogDreamSurface, Verbose, TEXT("Caustics: %s, a square %.0f cm across (%.1f cm a texel), the scene under it %.0f cm along the sun's way"),
			*GetNameSafe(Caster.GetOwner()), Frame.Width, Frame.Width / double(Size), Slot.ReceiverDistance);
	}
	// The decal along the sun's way, from the pictures' plane down past the scene under the piece.
	Slot.Decal->SetWorldLocationAndRotation(Frame.Origin - Frame.ToSun * (0.5 * Range), Frame.Rotation);
	Slot.Decal->DecalSize = FVector(0.5 * Range, 0.5 * Frame.Width, 0.5 * Frame.Width);
	Slot.Decal->MarkRenderStateDirty();
	Slot.Material->SetTextureParameterValue(TEXT("CausticMap"), Slot.Caustics);
	Slot.Material->SetTextureParameterValue(TEXT("ReceiverDepth"), Slot.Depth);
	Slot.Material->SetVectorParameterValue(TEXT("CausticFrame0"), FLinearColor(float(Frame.Origin.X), float(Frame.Origin.Y), float(Frame.Origin.Z), float(Frame.Width)));
	Slot.Material->SetVectorParameterValue(TEXT("CausticFrame1"), FLinearColor(float(Frame.Right.X), float(Frame.Right.Y), float(Frame.Right.Z), 15.0f));
	Slot.Material->SetVectorParameterValue(TEXT("CausticFrame2"), FLinearColor(float(Frame.Up.X), float(Frame.Up.Y), float(Frame.Up.Z), Caster.Strength));
	Slot.Material->SetVectorParameterValue(TEXT("CausticFrame3"), FLinearColor(float(Frame.ToSun.X), float(Frame.ToSun.Y), float(Frame.ToSun.Z),
		FMath::Clamp(S->CausticSurfaceAlbedo, 0.0f, 1.0f)));
	if (!bTakePictures)
	{
		return;
	}

	// The two pictures: the piece's faces alone, then the scene without it.
	for (USceneCaptureComponent2D* Capture : { Slot.NormalCapture.Get(), Slot.DepthCapture.Get() })
	{
		Capture->SetWorldLocationAndRotation(Frame.Origin, Frame.Rotation);
		Capture->OrthoWidth = float(Frame.Width);
	}
	Slot.NormalCapture->ShowOnlyComponents.Reset();
	for (const TObjectPtr<UStaticMeshComponent>& Proxy : Caster.GetNormalProxies())
	{
		Slot.NormalCapture->ShowOnlyComponents.Add(Proxy.Get());
	}
	Slot.DepthCapture->HiddenComponents.Reset();
	for (UStaticMeshComponent* Source : Caster.GetSources())
	{
		Slot.DepthCapture->HiddenComponents.Add(Source);
	}
	for (const TObjectPtr<UStaticMeshComponent>& Proxy : Caster.GetNormalProxies())
	{
		Slot.DepthCapture->HiddenComponents.Add(Proxy.Get());
	}
	Slot.NormalCapture->TextureTarget = Slot.Normals;
	Slot.DepthCapture->TextureTarget = Slot.Depth;
	Slot.NormalCapture->CaptureScene();
	Slot.DepthCapture->CaptureScene();

	// The light through the piece, once a sample of the spectrum, onto the scene under it.
	FPassArgs Args;
	Args.Normals = Slot.Normals->GameThread_GetRenderTargetResource();
	Args.Depth = Slot.Depth->GameThread_GetRenderTargetResource();
	Args.Out = Slot.Caustics->GameThread_GetRenderTargetResource();
	Args.Size = Size;
	Args.Frame = Frame;
	Args.MaxDepth = float(Frame.CasterDistance) + Range;
	Args.Ior = Caster.Ior;
	Args.Spread = Caster.Spread;
	Args.Transmission = Caster.Transmission;
	Args.Samples = Samples();
	ENQUEUE_RENDER_COMMAND(DreamSurfaceCaustics)([Args](FRHICommandListImmediate& RHICmdList)
	{
		FRDGBuilder GraphBuilder(RHICmdList, RDG_EVENT_NAME("DreamSurfaceCaustics"));
		DreamSurface::Caustics::AddPasses(GraphBuilder, Args);
		GraphBuilder.Execute();
	});
	++Slot.Draws;
	++DrawCount;
}

void UDreamSurfaceCausticsSubsystem::Release(FDreamCausticSlot& Slot)
{
	for (USceneComponent* Component : { static_cast<USceneComponent*>(Slot.NormalCapture.Get()), static_cast<USceneComponent*>(Slot.DepthCapture.Get()),
		static_cast<USceneComponent*>(Slot.Decal.Get()) })
	{
		if (Component)
		{
			Component->DestroyComponent();
		}
	}
	Slot = FDreamCausticSlot();
}
