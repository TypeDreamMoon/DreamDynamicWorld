// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterReflection.h"

#include "DreamWaterLens.h"
#include "DreamWaterSurface.h"
#include "DreamWorldQuality.h"
#include "DreamWorldViews.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "ConvexVolume.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "PixelFormat.h"
#include "RenderUtils.h"
#include "RHI.h"
#include "SceneInterface.h"
#include "SceneView.h"
#include "ShaderCompiler.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogDreamWaterReflection, Log, All);

namespace DreamWater::Reflection
{
	static TAutoConsoleVariable<int32> CVarLocal(TEXT("DreamWater.LocalReflections"), -1,
		TEXT("Off-screen water reflection cameras on opted-in surfaces. -1 follows effects quality, 0 off, 1 regular, 2 high, 3 per-frame for filming (up to two captures)."));

	static const FName Probe(TEXT("ReflProbe"));
	static const FName Center(TEXT("ReflCenter"));
	static const FName ProbeForward(TEXT("ReflForward"));

	static int32 Quality()
	{
		const int32 Value = CVarLocal.GetValueOnGameThread();
		if (Value >= 0) { return FMath::Min(Value, 3); }
		const int32 Effects = UDreamWorldQuality::GetLevel(EDreamWorldQualityGroup::Sky);
		return Effects >= 3 ? 2 : Effects >= 1 ? 1 : 0;
	}

	static bool Available(const UWorld* World)
	{
		return FApp::CanEverRender() && !GUsingNullRHI && IsValid(World) && World->Scene
			&& !World->bIsTearingDown && !World->IsBeingCleanedUp() && !World->IsCleanedUp()
			&& !World->IsNetMode(NM_DedicatedServer) && World->GetFeatureLevel() >= ERHIFeatureLevel::SM5
			&& World->Scene->GetShadingPath() == EShadingPath::Deferred && !IsForwardShadingEnabled(World->Scene->GetShaderPlatform())
			&& UE::PixelFormat::HasCapabilities(PF_FloatRGBA, EPixelFormatCapabilities::RenderTarget | EPixelFormatCapabilities::TextureSample);
	}

	static bool Visible(const ADreamWaterSurface& Water)
	{
		return Water.bLocalReflections && Water.bSceneReflections && !Water.IsHidden() && Water.HasWater()
			&& IsValid(Water.SurfaceMesh.Get()) && Water.SurfaceMesh->IsRegistered() && Water.SurfaceMesh->IsVisible()
			&& !Water.SurfaceMesh->bHiddenInGame && Water.GetRestGeometry();
	}

	static FLinearColor Vector(const FVector& V, float W)
	{
		return FLinearColor(float(V.X), float(V.Y), float(V.Z), W);
	}
}

void FDreamWaterReflectionViews::Observe(UWorld& World, const FSceneView& View)
{
	using namespace DreamWater::Reflection;
	if (!DreamWorld::IsWatchingView(View) || !Quality() || !Available(&World)) { return; }
	const FVector Eye = View.ViewMatrices.GetViewOrigin();
	const FVector Direction = View.GetViewDirection();
	if (Eye.ContainsNaN() || Direction.ContainsNaN()) { return; }
	for (IInterface_PostProcessVolume& Volume : World.GetPostProcessVolumeIterator())
	{
		const auto* Water = Cast<ADreamWaterSurface>(&Volume);
		if (!IsValid(Water) || !Visible(*Water)) { continue; }
		const FBoxSphereBounds& Bounds = Water->SurfaceMesh->Bounds;
		const FVector Extent = Bounds.BoxExtent + FVector(0., 0., 150. + Water->WaveHeight);
		if (!View.ViewFrustum.IntersectBox(Bounds.Origin, Extent)) { continue; }
		const double Distance = FBox(Bounds.Origin - Extent, Bounds.Origin + Extent).ComputeSquaredDistanceToPoint(Eye);
		if (Distance > FMath::Square(14000.)) { continue; }

		FDreamWaterReflectionView Request;
		Request.Surface = FObjectKey(Water);
		Request.Eye = Eye;
		Request.Direction = Direction;
		Request.Level = Bounds.Origin.Z;
		Request.Player = View.PlayerIndex;
		FDreamWaterHydroSample Column;
		if (Water->QueryHydro(Eye, Column))
		{
			Request.Level = Column.RestHeight;
			// A calm deep pool can use the true reflected eye. Do not place the
			// virtual camera inside a shallow bed or the back of a steep bank.
			Request.MirrorLimit = FMath::Max(0., FMath::Min(Request.Level - Column.BottomHeight - 18.,
				double(Column.DistanceToBank) * 1.4 - 12.));
		}
		const double Above = Eye.Z - Request.Level;
		if (!FMath::IsFinite(Above) || Above < -35. || Above > 9500.) { continue; }
		Request.Score = Distance + FMath::Square(Above * .4) + .0001 * FVector::DistSquared2D(Bounds.Origin, Eye);
		Offer(GFrameCounter, Request);
	}
}

void FDreamWaterReflectionViews::Offer(uint64 Frame, const FDreamWaterReflectionView& Request)
{
	if (Frame != LastFrame)
	{
		Views.Reset();
		LastFrame = Frame;
	}
	// Prefer one stable eye for the same sheet. Other views still sample its image
	// by world position and hit depth. Never oscillate between split-screen cameras.
	const int32 Index = Views.IndexOfByPredicate([&](const auto& V) { return V.Surface == Request.Surface; });
	if (Index != INDEX_NONE)
	{
		const auto& Existing = Views[Index];
		if (Existing.Player != INDEX_NONE && (Request.Player == INDEX_NONE || Existing.Player <= Request.Player)) { return; }
		if (Existing.Player == Request.Player) { return; }
		Views.RemoveAt(Index);
	}
	const int32 Before = Views.IndexOfByPredicate([&](const auto& V) { return Request.Score < V.Score; });
	Views.Insert(Request, Before == INDEX_NONE ? Views.Num() : Before);
	if (Views.Num() > Limit) { Views.Pop(EAllowShrinking::No); }
}

const FDreamWaterReflectionView* FDreamWaterReflectionViews::Find(uint64 Frame, const FObjectKey& Surface) const
{
	return Frame - LastFrame <= 1 ? Views.FindByPredicate([&](const auto& V) { return V.Surface == Surface; }) : nullptr;
}

bool FDreamWaterReflectionViews::Spend(uint64 Frame, double Seconds, int32 Quality)
{
	// A moving camera can cross many projected texels between captures. Only the
	// explicit filming tier updates both shortlisted water bodies on every frame.
	const bool bFilm = Quality == 3;
	const double Interval = Quality > 1 ? .125 : 1. / 3.;
	if (Quality <= 0 || (!bFilm && Seconds >= LastTime && Seconds - LastTime + 1.e-6 < Interval)) { return false; }
	if (LastSpend != Frame) { FrameCaptures = 0; }
	if (FrameCaptures >= (bFilm ? Limit : 1)) { return false; }
	++FrameCaptures;
	LastTime = Seconds;
	LastSpend = Frame;
	return true;
}

FDreamWaterReflection::FCamera FDreamWaterReflection::FCamera::FromView(const FDreamWaterReflectionView& Request, double Now, int32 InQuality)
{
	FCamera Camera;
	Camera.Time = Now;
	Camera.Quality = InQuality;
	Camera.Level = Request.Level;
	const double Above = FMath::Max(0., Request.Eye.Z - Request.Level);
	const double Depth = FMath::Min(Above, FMath::Min(Request.MirrorLimit, InQuality > 1 ? 850. : 210.));
	Camera.Eye = FVector(Request.Eye.X, Request.Eye.Y, Request.Level - Depth);
	const double Pitch = FMath::Clamp(-Request.Direction.Rotation().Pitch, 13., 38.);
	Camera.Aim = FRotator(Pitch, Request.Direction.Rotation().Yaw, 0.).Vector();
	return Camera;
}

bool FDreamWaterReflection::FCamera::CanReuse(const FCamera& Next) const
{
	return Quality > 0 && Quality == Next.Quality && Next.Time >= Time && Next.Time - Time < 2.5
		&& FVector::DistSquared(Eye, Next.Eye) < FMath::Square(920.) && FMath::Abs(Level - Next.Level) < 86.
		&& (Aim | Next.Aim) > .60;
}

bool FDreamWaterReflection::FCamera::NeedsUpdate(const FCamera& Next) const
{
	if (Quality == 3 || !CanReuse(Next)) { return true; }
	const bool bHigh = Quality > 1;
	if (Next.Time - Time < (bHigh ? .17 : .48)) { return false; }
	return FVector::DistSquared(Eye, Next.Eye) > FMath::Square(bHigh ? 66. : 155.) || FMath::Abs(Level - Next.Level) > 9.
		|| (Aim | Next.Aim) < .978 || Next.Time - Time >= (bHigh ? .52 : 1.25);
}

void FDreamWaterReflection::Publish(UMaterialInstanceDynamic& Material, bool bVisible)
{
	using namespace DreamWater::Reflection;
	if (!bVisible)
	{
		if (bPublished) { Material.SetVectorParameterValue(Center, FLinearColor::Transparent); }
		bPublished = false;
		return;
	}
	const float Scale = .5f / FMath::Tan(FMath::DegreesToRadians(Fov * .5f));
	Material.SetVectorParameterValue(ProbeForward, Vector(ImageView.Aim, float(ImageView.Quality)));
	Material.SetVectorParameterValue(Center, Vector(ImageView.Eye, Scale));
	bPublished = true;
}

void FDreamWaterReflection::Stop(UMaterialInstanceDynamic* Material)
{
	if (IsValid(Material))
	{
		Publish(*Material, false);
		if (DefaultTexture.IsValid()) { Material->SetTextureParameterValue(DreamWater::Reflection::Probe, DefaultTexture.Get()); }
	}
	if (UTextureRenderTarget2D* Image = Target.Get()) { Image->ReleaseResource(); }
	DefaultTexture.Reset();
	Target.Reset();
	ImageView = FCamera();
	LastVisible = -1.;
	bPublished = false;
}

bool FDreamWaterReflection::Capture(ADreamWaterSurface& Water, UMaterialInstanceDynamic& Material, const FCamera& Next)
{
	using namespace DreamWater::Reflection;
	UWorld* World = Water.GetWorld();
	UTextureRenderTarget2D* Image = Target.Get();
	if (!Image)
	{
		DefaultTexture = Material.K2_GetTextureParameterValue(Probe);
		if (!DefaultTexture.IsValid()) { return false; }
		Image = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), NAME_None, RF_Transient);
		Image->RenderTargetFormat = RTF_RGBA16f;
		Image->bForceLinearGamma = true;
		Image->ClearColor = FLinearColor::Transparent;
		Image->AddressX = TA_Clamp;
		Image->AddressY = TA_Clamp;
		const int32 Height = Next.Quality > 1 ? 384 : 224;
		Image->InitAutoFormat(int32(Height * Aspect), Height);
		Image->UpdateResourceImmediate(true);
		Target = Image;
	}

	// One manual, stateless capture. Native scene colour + linear view-space depth,
	// without water, spray, rain, lens effects, temporal history or recursive reflections.
	auto* Camera = NewObject<USceneCaptureComponent2D>(World, NAME_None, RF_Transient | RF_DuplicateTransient);
	Camera->PrimaryComponentTick.bCanEverTick = false;
	Camera->bCaptureEveryFrame = false;
	Camera->bCaptureOnMovement = false;
	Camera->bAlwaysPersistRenderingState = false;
	Camera->bRenderInMainRenderer = false;
	Camera->ProjectionType = ECameraProjectionMode::Perspective;
	Camera->FOVAngle = Fov;
	Camera->MaxViewDistanceOverride = Range;
	Camera->CaptureSource = ESceneCaptureSource::SCS_SceneColorSceneDepth;
	Camera->TextureTarget = Image;
	Camera->HiddenActors.Add(&Water);
	static const IConsoleVariable* Clip = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AllowGlobalClipPlane"));
	if (Clip && Clip->GetInt() != 0 && !Water.IsA<ADreamWaterRiver>())
	{
		Camera->bEnableClipPlane = true;
		Camera->ClipPlaneBase = FVector(Next.Eye.X, Next.Eye.Y, Next.Level - 2.);
		Camera->ClipPlaneNormal = FVector::UpVector;
	}
	TArray<FEngineShowFlagsSetting> Flags;
	for (const TCHAR* Name : { TEXT("Translucency"), TEXT("Particles"), TEXT("Atmosphere"), TEXT("Cloud"),
		TEXT("Fog"), TEXT("VolumetricFog"), TEXT("PostProcessing"), TEXT("ScreenSpaceReflections"),
		TEXT("LumenReflections"), TEXT("LumenGlobalIllumination"), TEXT("TemporalAA"), TEXT("DynamicShadows") })
	{
		FEngineShowFlagsSetting& Flag = Flags.AddDefaulted_GetRef();
		Flag.ShowFlagName = Name;
		Flag.Enabled = false;
	}
	Camera->SetShowFlagSettings(Flags);
	Camera->SetWorldLocationAndRotation(Next.Eye, Next.Aim.Rotation());
	Camera->RegisterComponentWithWorld(World);
	const bool bReady = Camera->IsRegistered() && Camera->IsVisible();
	if (bReady) { Camera->CaptureScene(); }
	Camera->TextureTarget = nullptr;
	Camera->DestroyComponent();
	if (!bReady) { return false; }
	if (Material.K2_GetTextureParameterValue(Probe) != Image)
	{
		Material.SetTextureParameterValue(Probe, Image);
		if (Material.K2_GetTextureParameterValue(Probe) != Image) { return false; }
	}
	ImageView = Next;
	Publish(Material, true);
	UE_LOG(LogDreamWaterReflection, Verbose, TEXT("%s local %dx%d world=%.3f eye=%s"), *Water.GetName(),
		Image->SizeX, Image->SizeY, Next.Time, *Next.Eye.ToString());
	return true;
}

void FDreamWaterReflection::Tick(ADreamWaterSurface& Water, UMaterialInstanceDynamic* Material)
{
	using namespace DreamWater::Reflection;
	if (!Water.bLocalReflections && !Target.IsValid() && !bPublished) { return; }
	UWorld* World = Water.GetWorld();
	const int32 Tier = Quality();
	if (Tier == 0 || !Visible(Water) || !IsValid(Material) || !Available(World))
	{
		Stop(Material);
		return;
	}
	auto* Manager = World->GetSubsystem<UDreamWaterLensSubsystem>();
	if (!Manager) { Stop(Material); return; }
	const double Now = World->GetTimeSeconds();
	const auto* Request = Manager->Reflections.Find(GFrameCounter, FObjectKey(&Water));
	if (!Request)
	{
		Publish(*Material, false);
		if (Now - LastVisible > .35 || Now < LastVisible) { Stop(Material); }
		return;
	}
	if (Tier != ImageView.Quality && Target.IsValid()) { Stop(Material); }
	LastVisible = Now;
	const FCamera Next = FCamera::FromView(*Request, Now, Tier);
	if ((!Target.IsValid() || ImageView.NeedsUpdate(Next)) && (!GShaderCompilingManager || !GShaderCompilingManager->IsCompiling())
		&& Manager->Reflections.Spend(GFrameCounter, Now, Tier))
	{
		if (!Capture(Water, *Material, Next)) { Stop(Material); }
		return;
	}
	const bool bReuse = Target.IsValid() && ImageView.CanReuse(Next);
	if (bPublished != bReuse) { Publish(*Material, bReuse); }
}
