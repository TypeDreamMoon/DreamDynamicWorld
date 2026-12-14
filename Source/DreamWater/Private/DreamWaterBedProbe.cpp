// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterBedProbe.h"

#include "DreamWaterBody.h"
#include "DreamWaterSurface.h"
#include "DreamWorldSubsystem.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/App.h"
#include "PixelFormat.h"
#include "RenderUtils.h"
#include "RHI.h"
#include "SceneInterface.h"
#include "ShaderCompiler.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogDreamWaterBed, Log, All);

void FDreamWaterBedSchedule::Request(const FVector& Eye, double Level, float WaterAboveEye, int32 Player, uint64 Frame)
{
	if (Eye.ContainsNaN() || !FMath::IsFinite(Level) || !FMath::IsFinite(WaterAboveEye) || WaterAboveEye < -16.f) { return; }
	const FVector At(Eye.X, Eye.Y, Level + 4.);
	if (bPending && PendingFrame == Frame)
	{
		// Prefer a nearby eye once anchored. On ties and on entry, prefer the first local player.
		const double D = bAnchored ? FVector::DistSquared2D(At, Center) - FVector::DistSquared2D(Pending, Center) : 0.;
		if (D > 0. || (D == 0. && (Player == INDEX_NONE || (PendingPlayer != INDEX_NONE && Player >= PendingPlayer)))) { return; }
	}
	bPending = true;
	PendingFrame = Frame;
	PendingPlayer = Player;
	Pending = At;
}

FDreamWaterBedSchedule::EAction FDreamWaterBedSchedule::Advance(uint64 Frame, double Now, bool bReflections, bool bUnderwater, bool bAvailable, bool bCinematic)
{
	const bool bSeen = bPending && Frame - PendingFrame <= 1;
	bPending = false;
	if (!bReflections || !bUnderwater || !bAvailable || (!bSeen && (!bAnchored || Now - LastSeen >= .75)))
	{
		bAnchored = false;
		return EAction::Release;
	}
	if (!bSeen) { return EAction::Hide; }
	LastSeen = Now;
	const double Distance2 = FVector::DistSquared2D(Pending, Center);
	const double Rise = FMath::Abs(Pending.Z - Center.Z);
	// A view being filmed can see the shadow of the same moving boat both
	// above and below the surface. Refresh both projections at the current
	// simulation instant and track the camera in whole texels. Reusing either
	// projection for two seconds would release the shadow all at once.
	const bool bTrack = bCinematic || Now < LastCapture;
	const bool bMove = bTrack || Distance2 >= 360. * 360. || Rise >= 12.;
	if (!bTrack && bAnchored && Now - LastCapture < .2)
	{
		// A cut or major drawdown must not expose a stale bed while capture is throttled.
		return Distance2 > 800. * 800. || Rise > 40. ? EAction::Hide : EAction::Reuse;
	}
	if (bAnchored && !bMove && Now - LastCapture < 2.) { return EAction::Reuse; }
	if (!bAnchored || bMove)
	{
		constexpr double Texel = double(Width) / Size;
		Center = FVector(FMath::GridSnap(Pending.X, Texel), FMath::GridSnap(Pending.Y, Texel), Pending.Z);
	}
	LastCapture = Now;
	bAnchored = true;
	return EAction::Capture;
}

bool FDreamWaterBedProbe::SunFrame(const FLinearColor& Light, const FLinearColor& Color, FQuat& OutRotation)
{
	// DDW_MainLight points towards the light (lux in A). DDW_MainLightColor.A selects the moon.
	if (!FMath::IsFinite(Color.A) || Color.A >= .5f || !FMath::IsFinite(Light.A) || !FMath::IsFinite(Light.R)
		|| !FMath::IsFinite(Light.G) || !FMath::IsFinite(Light.B)) { return false; }
	const float Day = FMath::SmoothStep(.045f, .56f, Light.B) * FMath::Clamp(Light.A * .4f, 0.f, 1.f);
	if (Day <= .001f) { return false; }

	// Swing the top-down basis towards the sun, avoiding an azimuth flip at the zenith.
	const FVector Aim = FVector(Light.R, Light.G, Light.B).GetSafeNormal();
	OutRotation = FQuat::FindBetweenNormals(FVector::UpVector, Aim) * FRotator(-90., 0., 0.).Quaternion();
	return true;
}

namespace DreamWater::Bed
{
	static TAutoConsoleVariable<int32> CVarProbe(TEXT("DreamWater.BedProbe"), 1,
		TEXT("Capture the local river or lake bed for off-screen underwater reflections (0 disables)."));

	static TAutoConsoleVariable<int32> CVarSunProbe(TEXT("DreamWater.SunProbe"), 1,
		TEXT("Occlude underwater sunlight with a local orthographic depth map (requires DreamWater.BedProbe)."));

	static bool SunRotation(UWorld& World, FQuat& Rotation)
	{
		// Resolve the current world's collection on each scheduled capture, including after an MPC switch.
		const UDreamWorldSubsystem* Clock = World.GetSubsystem<UDreamWorldSubsystem>();
		const auto* Collection = IsValid(Clock) ? Clock->GetParameterCollection() : nullptr;
		const auto* Instance = IsValid(Collection) ? World.GetParameterCollectionInstance(Collection) : nullptr;
		static const FName Main(TEXT("DDW_MainLight")), Color(TEXT("DDW_MainLightColor"));
		FLinearColor Light, Tint;
		return IsValid(Instance) && Instance->GetVectorParameterValue(Main, Light)
			&& Instance->GetVectorParameterValue(Color, Tint) && FDreamWaterBedProbe::SunFrame(Light, Tint, Rotation);
	}

	static bool Available(const UWorld* World)
	{
		return CVarProbe.GetValueOnGameThread() != 0 && FApp::CanEverRender() && !GUsingNullRHI
			&& IsValid(World) && World->Scene && !World->bIsTearingDown && !World->IsBeingCleanedUp() && !World->IsCleanedUp()
			&& !World->IsNetMode(NM_DedicatedServer) && World->GetFeatureLevel() >= ERHIFeatureLevel::SM5
			&& World->Scene->GetShadingPath() == EShadingPath::Deferred && !IsForwardShadingEnabled(World->Scene->GetShaderPlatform())
			&& (!GShaderCompilingManager || !GShaderCompilingManager->IsCompiling());
	}

	static bool Capture(UWorld& World, ADreamWaterSurface& Water, UTextureRenderTarget2D* Image,
		const FVector& Center, const FQuat& Rotation, bool bDepth)
	{
		// Ownerless, manual and short-lived. No editor camera mesh, persistent view state or deferred capture.
		auto* Camera = NewObject<USceneCaptureComponent2D>(&World, NAME_None, RF_Transient | RF_DuplicateTransient);
		Camera->PrimaryComponentTick.bCanEverTick = false;
		Camera->bCaptureEveryFrame = false;
		Camera->bCaptureOnMovement = false;
		Camera->bAlwaysPersistRenderingState = false;
		Camera->bRenderInMainRenderer = false;
		Camera->ProjectionType = ECameraProjectionMode::Orthographic;
		Camera->OrthoWidth = FDreamWaterBedSchedule::Width;
		Camera->bAutoCalculateOrthoPlanes = false;
		Camera->bUpdateOrthoPlanes = false;
		Camera->bOverride_CustomNearClippingPlane = true;
		Camera->CustomNearClippingPlane = 0.f;
		Camera->MaxViewDistanceOverride = 8192.f;
		Camera->CaptureSource = bDepth ? ESceneCaptureSource::SCS_SceneDepth : ESceneCaptureSource::SCS_SceneColorSceneDepth;
		Camera->TextureTarget = Image;
		Camera->HiddenActors.Add(&Water);
		TArray<FEngineShowFlagsSetting> Flags;
		auto Disable = [&Flags](const TCHAR* Name)
		{
			FEngineShowFlagsSetting& Flag = Flags.AddDefaulted_GetRef();
			Flag.ShowFlagName = Name;
			Flag.Enabled = false;
		};
		for (const TCHAR* Name : { TEXT("Translucency"), TEXT("Particles"), TEXT("Atmosphere"), TEXT("Cloud"),
			TEXT("Fog"), TEXT("VolumetricFog"), TEXT("PostProcessing"), TEXT("ScreenSpaceReflections"),
			TEXT("LumenReflections"), TEXT("LumenGlobalIllumination"), TEXT("TemporalAA") })
		{
			Disable(Name);
		}
		if (bDepth)
		{
			Disable(TEXT("Lighting"));
			Disable(TEXT("DynamicShadows"));
			Disable(TEXT("Decals"));
		}
		Camera->SetShowFlagSettings(Flags);
		// The near plane starts towards the light. Image X and Y follow camera right and negative up.
		const FVector At = bDepth ? Center - Rotation.GetAxisX() * FDreamWaterBedProbe::SunDistance : Center;
		Camera->SetWorldLocationAndRotation(At, Rotation);
		Camera->RegisterComponentWithWorld(&World);
		const bool bReady = Camera->IsRegistered() && Camera->IsVisible();
		if (bReady)
		{
			Camera->CaptureScene();
			UE_LOG(LogDreamWaterBed, Verbose, TEXT("%s captured %dx%d %s at %s"), *Water.GetName(), Image->SizeX, Image->SizeY,
				bDepth ? TEXT("sun depth") : TEXT("bed"), *At.ToString());
		}
		Camera->TextureTarget = nullptr;
		Camera->DestroyComponent();
		return bReady;
	}
}

UTextureRenderTarget2D* FDreamWaterProbeImage::Acquire(UMaterialInstanceDynamic& Material, bool bDepth)
{
	if (Target.IsValid()) { return Target.Get(); }
	DefaultTexture = Material.K2_GetTextureParameterValue(TextureName);
	if (!DefaultTexture.IsValid()) { return nullptr; }
	const int32 Size = bDepth ? FDreamWaterBedProbe::SunSize : FDreamWaterBedSchedule::Size;
	auto* Image = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), NAME_None, RF_Transient);
	Image->RenderTargetFormat = bDepth ? RTF_R32f : RTF_RGBA16f;
	Image->bForceLinearGamma = true;
	Image->ClearColor = bDepth ? FLinearColor(8192.f, 0.f, 0.f, 0.f) : FLinearColor::Transparent;
	if (bDepth) { Image->Filter = TF_Nearest; }
	Image->AddressX = TA_Clamp;
	Image->AddressY = TA_Clamp;
	Image->InitAutoFormat(Size, Size);
	Image->UpdateResourceImmediate(true);
	Target = Image;
	return Image;
}

bool FDreamWaterProbeImage::Publish(UMaterialInstanceDynamic& Material, UTextureRenderTarget2D& Image, const FVector& Center)
{
	if (Target.Get() != &Image) { return false; }
	if (Material.K2_GetTextureParameterValue(TextureName) != &Image)
	{
		Material.SetTextureParameterValue(TextureName, &Image);
		if (Material.K2_GetTextureParameterValue(TextureName) != &Image) { return false; }
	}
	Material.SetVectorParameterValue(MapName, FLinearColor(float(Center.X), float(Center.Y), float(Center.Z), 1.f / FDreamWaterBedSchedule::Width));
	bPublished = true;
	return true;
}

void FDreamWaterProbeImage::SetVisible(UMaterialInstanceDynamic& Material, const FVector& Center, bool bShow)
{
	if (bShow && !bPublished && Target.IsValid())
	{
		if (!Publish(Material, *Target.Get(), Center)) { Stop(&Material); }
	}
	else if (!bShow && bPublished)
	{
		Material.SetVectorParameterValue(MapName, FLinearColor::Transparent);
		bPublished = false;
	}
}

void FDreamWaterProbeImage::Stop(UMaterialInstanceDynamic* Material)
{
	if (IsValid(Material))
	{
		if (bPublished) { Material->SetVectorParameterValue(MapName, FLinearColor::Transparent); }
		if (DefaultTexture.IsValid()) { Material->SetTextureParameterValue(TextureName, DefaultTexture.Get()); }
	}
	bPublished = false;
	if (UTextureRenderTarget2D* Image = Target.Get()) { Image->ReleaseResource(); }
	Target.Reset();
	DefaultTexture.Reset();
}

bool FDreamWaterBedProbe::PublishSun(UMaterialInstanceDynamic& Immersion, UTextureRenderTarget2D& Image, const FQuat& Rotation)
{
	auto Axis = [](const FVector& V, float W) { return FLinearColor(float(V.X), float(V.Y), float(V.Z), W); };
	Immersion.SetVectorParameterValue(TEXT("SunRight"), Axis(Rotation.GetAxisY(), 0.f));
	Immersion.SetVectorParameterValue(TEXT("SunUp"), Axis(Rotation.GetAxisZ(), 0.f));
	Immersion.SetVectorParameterValue(TEXT("SunAim"), Axis(-Rotation.GetAxisX(), SunDistance));
	return Sun.Publish(Immersion, Image, Schedule.Center);
}

void FDreamWaterBedProbe::Stop(UMaterialInstanceDynamic* Material, UMaterialInstanceDynamic* Immersion)
{
	Schedule = FDreamWaterBedSchedule();
	Bed.Stop(Material);
	Sun.Stop(Immersion);
}

void FDreamWaterBedProbe::Tick(ADreamWaterSurface& Water, UMaterialInstanceDynamic* Material, UMaterialInstanceDynamic* Immersion)
{
	if (!Schedule.HasWork()) { return; }
	if (!IsValid(&Water) || !IsValid(Water.WaterBody.Get()) || !IsValid(Water.SurfaceMesh.Get())
		|| !IsValid(Material) || !IsValid(Immersion))
	{
		Stop(Material, Immersion);
		return;
	}
	UWorld* World = Water.GetWorld();
	using EAction = FDreamWaterBedSchedule::EAction;
	const auto* Clock = IsValid(World) ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
	const bool bCinematic = IsValid(Clock) && Clock->IsCinematicMode();
	const double Now = IsValid(World) ? World->GetTimeSeconds() : 0.;
	const EAction Action = Schedule.Advance(GFrameCounter, Now, Water.bSceneReflections, Water.bUnderwater,
		Water.GetProperties().bIsEnabled && Water.HasWater() && DreamWater::Bed::Available(World), bCinematic);
	if (Action == EAction::Release) { Stop(Material, Immersion); return; }

	const bool bSun = DreamWater::Bed::CVarSunProbe.GetValueOnGameThread() != 0
		&& FMath::IsFinite(Water.Caustics) && Water.Caustics > .001f;
	if (!bSun) { Sun.Stop(Immersion); }
	if (Action != EAction::Capture)
	{
		Bed.SetVisible(*Material, Schedule.Center, Action == EAction::Reuse);
		if (bSun) { Sun.SetVisible(*Immersion, Schedule.Center, Action == EAction::Reuse); }
		return;
	}

	UTextureRenderTarget2D* Image = Bed.Acquire(*Material, false);
	if (!Image || !DreamWater::Bed::Capture(*World, Water, Image, Schedule.Center, FRotator(-90., 0., 0.).Quaternion(), false)
		|| !Bed.Publish(*Material, *Image, Schedule.Center))
	{
		Stop(Material, Immersion);
		return;
	}

	// Tie the cheaper depth pass to the same visible footprint and cadence. Never publish stale
	// reprojection axes after a cut, an MPC replacement, a switch to moonlight or a failed capture.
	if (!bSun) { return; }
	FQuat Rotation;
	if (!UE::PixelFormat::HasCapabilities(PF_R32_FLOAT, EPixelFormatCapabilities::RenderTarget | EPixelFormatCapabilities::TextureGather)
		|| !IsValid(Immersion->K2_GetTextureParameterValue(TEXT("SunDepth"))) || !DreamWater::Bed::SunRotation(*World, Rotation))
	{
		Sun.Stop(Immersion);
		return;
	}
	UTextureRenderTarget2D* Depth = Sun.Acquire(*Immersion, true);
	if (!Depth || !DreamWater::Bed::Capture(*World, Water, Depth, Schedule.Center, Rotation, true)
		|| !PublishSun(*Immersion, *Depth, Rotation))
	{
		Sun.Stop(Immersion);
	}
}
