// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterSurface.h"
#include "DreamWaterStats.h"

#include "DreamWaterBedProbe.h"
#include "DreamWaterBody.h"
#include "DreamWaterCoast.h"
#include "DreamWaterShoreRelief.h"
#include "DreamWaterFlow.h"
#include "DreamWaterHydroTextures.h"
#include "DreamWaterLens.h"
#include "DreamWaterMesh.h"
#include "DreamWaterOcean.h"
#include "DreamWaterReflection.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSprayComponent.h"
#include "DreamWaterSpindrift.h"
#include "DreamWindSubsystem.h"
#include "DreamWindSourceComponent.h"
#include "HAL/IConsoleManager.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWindHlslShim.h"
#include "DreamWorldViews.h"
#include "BlendableManager.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/Float16Color.h"
#include "Misc/App.h"
#include "PixelFormat.h"
#include "RHI.h"
#include "SceneView.h"
#include "TextureResource.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/Package.h"

namespace DreamWind::Hlsl
{
#define DWW_FN inline
#include "DreamWaterWaves.h"
#undef DWW_FN
}

struct FDreamWaterSurfaceRuntime
{
	DreamWaterMesh::FGeometry Geometry;
#if WITH_EDITOR
	DreamWaterMesh::FPreviewCache Preview;
#endif
	FDreamWaterAtlas Field;
	FDreamWaterAtlas LongWaves;
	TArray<FFloat16Color> LongPixels;
	FDreamWaterChannel Channel;
	DreamWater::Hydro::FDryMap DryMap;
	FVector2D Heading = FVector2D(1.0, 0.0);
	double Seconds = 0.0;

	static float MaterialTime(double Time)
	{
		const double Period = DreamWind::Hlsl::DWW_Period();
		const double R = FMath::Fmod(Time, Period);
		return float(R >= Period * 0.5 ? R - Period : R < -Period * 0.5 ? R + Period : R);
	}
	float Amplitude = 0.f;
	float Scale = 1.f;
	float Wind = 0.f;
	bool bLocalWaveHistory = false;
	float Rain = 0.f;
	bool bFreeze = false;
	bool bHiddenByDryBed = false;
	DreamWater::Strand::FContacts Swash;
	FDreamWaterBedProbe BedProbe;
	FDreamWaterSpindrift Spindrift;
	struct FGust
	{
		TWeakObjectPtr<UDreamWindSourceComponent> Source;
		FVector2D From, To;
		float Radius = 0.f;
		float Duration = 0.f;
		float Age = 0.f;
	};
	TArray<FGust> Gusts;

	void AdvanceGusts(FVector Origin, float Dt, bool bEnabled)
	{
		for (int32 I = Gusts.Num() - 1; I >= 0; --I)
		{
			FGust& Front = Gusts[I];
			auto* Source = Front.Source.Get();
			Front.Age += Dt;
			if (!Source || !bEnabled || Front.Age >= Front.Duration)
			{
				if (Source) { Source->DestroyComponent(); }
				Gusts.RemoveAtSwap(I);
				continue;
			}
			const float T = Front.Age / Front.Duration;
			// Fade the footprint, preserving the surrounding wind at the edge of the source.
			const float Fade = FMath::SmoothStep(0.f, .15f, FMath::Min(T, 1.f - T));
			Source->Radius = FMath::Max(1.f, Front.Radius * Fade);
			Source->SetWorldLocation(Origin + FVector(FMath::Lerp(Front.From, Front.To, double(T)), 85.));
		}
	}
	FDreamWaterReflection Reflection;
	double BedLevel = 0.;
	DreamWorld::FWaterLens Lens{ FVector4f(0.f, 0.f, 0.f, 0.f) };
};

namespace DreamWater::Surface
{
	static TAutoConsoleVariable<int32> DrawSpray(TEXT("DreamWater.Spray"), 1,
		TEXT("Render airborne sheets and droplets at breaking hull contacts. Surface foam and hydrodynamics are unchanged."));

	static float Finite(float Value, float Low, float High)
	{
		return FMath::IsFinite(Value) ? FMath::Clamp(Value, Low, High) : Low;
	}

	static FLinearColor Optical(const FLinearColor& Coeff)
	{
		return FLinearColor(Finite(Coeff.R, 0.f, 20.f), Finite(Coeff.G, 0.f, 20.f), Finite(Coeff.B, 0.f, 20.f), 1.f);
	}

	// A fresh MID owns this texture for the lifetime of the rebuilt mesh. No upload belongs in Tick.
	static void BindObstacles(UMaterialInstanceDynamic& Surface, const ADreamWaterRiver* River, const FBox& Bounds)
	{
		Surface.SetVectorParameterValue(TEXT("FlowGrid"), FLinearColor::Transparent);
		if (!River || River->FlowObstacles.IsEmpty() || !FApp::CanEverRender() || GUsingNullRHI
			|| River->GetWorld()->GetFeatureLevel() < ERHIFeatureLevel::SM5
			|| !UE::PixelFormat::HasCapabilities(PF_A32B32G32R32F, EPixelFormatCapabilities::Texture2D | EPixelFormatCapabilities::TextureLoad))
		{
			return;
		}
		FDreamWaterFlowGrid Grid;
		if (!Grid.Build(River->FlowObstacles, Bounds)) { return; }
		UTexture2D* Rocks = UTexture2D::CreateTransient(Grid.Cells.X * Grid.Slots, Grid.Cells.Y, PF_A32B32G32R32F,
			MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), TEXT("DreamFlowRocks")));
		if (!Rocks) { return; }
		Rocks->SRGB = false;
		Rocks->NeverStream = true;
		Rocks->Filter = TF_Nearest;
		Rocks->AddressX = TA_Clamp;
		Rocks->AddressY = TA_Clamp;
		FTexture2DMipMap& Mip = Rocks->GetPlatformData()->Mips[0];
		void* Dest = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Dest, Grid.Pixels.GetData(), Grid.Pixels.Num() * sizeof(FLinearColor));
		Mip.BulkData.Unlock();
		Rocks->UpdateResource();
		Surface.SetTextureParameterValue(TEXT("FlowRocks"), Rocks);
		// Never interpret a missing parameter or the white fallback as a grid of rocks.
		if (Surface.K2_GetTextureParameterValue(TEXT("FlowRocks")) == Rocks)
		{
			Surface.SetVectorParameterValue(TEXT("FlowGrid"), Grid.Mapping);
		}
	}

	// Short one-sided differences also work on the banks of open splines.
	static FVector2D RestSlope(const ADreamWaterSurface& Surface, FVector At, double H)
	{
		if (!Surface.IsA<ADreamWaterRiver>() && Surface.GetActorUpVector().Equals(FVector::UpVector, 1.e-6))
		{
			return FVector2D::ZeroVector;
		}
		auto Slope = [&](FVector Along)
		{
			double Other, Edge;
			FVector2D Flow;
			if (Surface.QueryRestSurface(At + Along, Other, Flow, Edge)) { return (Other - H) / 5.0; }
			if (Surface.QueryRestSurface(At - Along, Other, Flow, Edge)) { return (H - Other) / 5.0; }
			return 0.0;
		};
		return FVector2D(Slope(FVector(5, 0, 0)), Slope(FVector(0, 5, 0)));
	}
}

ADreamWaterSurface::ADreamWaterSurface()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	WaterBody = CreateDefaultSubobject<UDreamWaterBodyComponent>(TEXT("WaterBody"));
	Coast = CreateDefaultSubobject<UDreamWaterCoastComponent>(TEXT("Coast"));
	SetRootComponent(WaterBody);
	WaterBody->bCaustics = false; // This material focuses light at the refracted hit, including on sloping rivers.
	WaterBody->bMoveOwner = false;
	WaterBody->Depth = 600.f;
	SurfaceMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Surface"));
	SurfaceMesh->SetupAttachment(WaterBody);
	SurfaceMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SurfaceMesh->SetGenerateOverlapEvents(false);
	SurfaceMesh->SetCanEverAffectNavigation(false);
	SurfaceMesh->SetCastShadow(false);
	SurfaceMesh->SetReceivesDecals(false);
	SurfaceMesh->SetMobility(EComponentMobility::Movable);
	SurfaceMesh->SetTranslucentSortPriority(-2);
	// Hard references on the class default object keep all three materials in cooked levels.
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Top(TEXT("/DreamDynamicWorld/Water/M_DreamWaterSurface.M_DreamWaterSurface"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Below(TEXT("/DreamDynamicWorld/Water/M_DreamImmersion.M_DreamImmersion"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Spray(TEXT("/DreamDynamicWorld/Water/M_DreamWaterSpray.M_DreamWaterSpray"));
	SprayMaterial = Spray.Get();
	SurfaceMaterial = Top.Get();
	UnderwaterMaterial = Below.Get();
}

ADreamWaterRiver::ADreamWaterRiver()
{
	Path = CreateDefaultSubobject<USplineComponent>(TEXT("Path"));
	Path->SetupAttachment(WaterBody);
	Path->SetClosedLoop(false);
	Path->SetSplinePoints({ FVector(-2800, 0, 55), FVector(-900, 660, 28),
		FVector(900, -460, -12), FVector(2800, 0, -50) }, ESplineCoordinateSpace::Local, true);
	FlowSpeed = 95.f;
	WaveHeight = 1.9f;
	GridSpacing = 32.f;
	WaterBody->Depth = 240.f;
	// A little more sediment than open water. Leave a shallow bar nearly
	// colourless while the longer path through the main channel picks up green.
	Absorption = FLinearColor(0.76f, 0.195f, 0.184f);
	Scattering = FLinearColor(0.028f, 0.174f, 0.147f);
	Foam = 1.1f;
}

bool ADreamWaterSurface::BuildShape(DreamWaterMesh::FGeometry& Out) const
{
	if (Coast && Coast->bOcean)
	{
		return DreamWaterOcean::BuildOcean(Extent, GridSpacing, Coast->OceanNearRadius, Coast->RegionCenter, Out);
	}
	return DreamWaterMesh::BuildSheet(Extent, GridSpacing, Out);
}

void ADreamWaterSurface::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildSurface();
}

void ADreamWaterSurface::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	UWorld* World = GetWorld();
	if (World && !IsTemplate() && !World->IsNetMode(NM_DedicatedServer) && !RegisteredVolumeWorld.IsValid())
	{
		World->AddPostProcessVolume(this);
		RegisteredVolumeWorld = World;
	}
}

void ADreamWaterSurface::PostUnregisterAllComponents()
{
	if (Runtime)
	{
		Runtime->BedProbe.Stop(SurfaceInstance, SubmergedInstance);
		Runtime->Reflection.Stop(SurfaceInstance);
	}
	if (UWorld* World = RegisteredVolumeWorld.Get())
	{
		World->RemovePostProcessVolume(this);
	}
	RegisteredVolumeWorld.Reset();
	Super::PostUnregisterAllComponents();
}

void ADreamWaterSurface::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	// A preplaced actor has no serialized runtime mesh. Gameplay queries must work in BeginPlay.
	if (!GetRestGeometry())
	{
		RebuildSurface();
	}
}

bool ADreamWaterSurface::ShouldTickIfViewportsOnly() const
{
	return true;
}

void ADreamWaterSurface::RebuildSurface()
{
	if (!WaterBody || !SurfaceMesh || IsTemplate())
	{
		return;
	}
	WaterBody->InvalidateFloodFootprint();
	if (!Runtime)
	{
		Runtime = MakeShared<FDreamWaterSurfaceRuntime>();
	}
	FDreamWaterSurfaceRuntime& R = *Runtime;
	R.BedProbe.Stop(SurfaceInstance, SubmergedInstance);
	R.Reflection.Stop(SurfaceInstance);
	R.Geometry = DreamWaterMesh::FGeometry();
	R.Channel.Invalidate();
	R.bHiddenByDryBed = false;
	ImmersionSettings.WeightedBlendables.Array.Reset();
	SurfaceInstance = nullptr;
	SubmergedInstance = nullptr;
	ClearRipples();
	if (!BuildShape(R.Geometry) || !R.Geometry.IsValid())
	{
#if WITH_EDITOR
		R.Preview.Reset();
#endif
		SurfaceMesh->SetMaterial(0, nullptr);
		SurfaceMesh->SetStaticMesh(nullptr);
		SurfaceMesh->SetVisibility(false);
		return;
	}
	if (!R.Geometry.bRiver)
	{
		WaterBody->Extent = Extent;
	}
	if (int64(BedGrid.Size.X) * BedGrid.Size.Y == BedGrid.Depths.Num())
	{
		for (const float Depth : BedGrid.Depths)
		{
			if (FMath::IsFinite(Depth)) { R.Geometry.MaxDepth = FMath::Max(R.Geometry.MaxDepth, Depth); }
		}
	}
	R.Channel.Prepare(*this);
	if (GetWorld() && !GetWorld()->IsNetMode(NM_DedicatedServer))
	{
		if (SurfaceMaterial)
		{
			SurfaceInstance = UMaterialInstanceDynamic::Create(SurfaceMaterial, this);
		}
		if (UnderwaterMaterial)
		{
			SubmergedInstance = UMaterialInstanceDynamic::Create(UnderwaterMaterial, this);
			if (IsValid(SubmergedInstance.Get())) { SubmergedInstance->SetVectorParameterValue(TEXT("SunCenter"), FLinearColor::Transparent); }
			ImmersionSettings.WeightedBlendables.Array.Emplace(1.f, SubmergedInstance.Get());
			ImmersionSettings.WeightedBlendables.Array.Emplace(1.f, this);
		}
#if WITH_EDITOR
		UStaticMesh* Mesh = R.Preview.Update(*this, R.Geometry, SurfaceInstance);
#else
		UStaticMesh* Mesh = DreamWaterMesh::MakeMesh(this, R.Geometry);
#endif
		if (Mesh && SurfaceInstance)
		{
			SurfaceInstance->SetVectorParameterValue(TEXT("BedMap"), FLinearColor::Transparent);
			DreamWater::Surface::BindObstacles(*SurfaceInstance, Cast<ADreamWaterRiver>(this), R.Geometry.Bounds);
		}
		SurfaceMesh->SetStaticMesh(Mesh);
		SurfaceMesh->SetMaterial(0, SurfaceInstance);
		SurfaceMesh->SetVisibility(Mesh != nullptr && SurfaceInstance != nullptr);
	}
	UpdateWater(0.f);
}

const DreamWaterMesh::FGeometry* ADreamWaterSurface::GetRestGeometry() const
{
	return Runtime && Runtime->Geometry.IsValid() ? &Runtime->Geometry : nullptr;
}

bool ADreamWaterSurface::QueryRestSurface(FVector Position, double& OutHeight, FVector2D& OutDirection, double& OutEdge,
	DreamWaterMesh::FCrossing* Crossing) const
{
	const DreamWaterMesh::FGeometry* Mesh = GetRestGeometry();
	if (!Mesh || Position.ContainsNaN())
	{
		return false;
	}
	const FTransform& T = GetActorTransform();
	const FVector Scale = T.GetScale3D();
	if (Scale.X <= UE_SMALL_NUMBER || Scale.Y <= UE_SMALL_NUMBER || Scale.Z <= UE_SMALL_NUMBER)
	{
		return false;
	}
	// Project along world Z. An affine 2D inverse keeps the result independent of the query's own height.
	const FVector U = T.TransformVector(FVector::ForwardVector);
	const FVector V = T.TransformVector(FVector::RightVector);
	const FVector W = T.TransformVector(FVector::UpVector);
	const double D = U.X * V.Y - U.Y * V.X;
	if (FMath::Abs(D) <= UE_SMALL_NUMBER)
	{
		return false;
	}
	const FVector Delta = Position - T.GetTranslation();
	double Z = 0.0, Edge = 0.0;
	FVector2D Direction, Local;
	for (int32 I = 0; I < 3; ++I)
	{
		const FVector P = Delta - W * Z;
		Local = FVector2D((P.X * V.Y - P.Y * V.X) / D, (P.Y * U.X - P.X * U.Y) / D);
		double Height;
		if (!DreamWaterMesh::Sample(*Mesh, Local, Height, Direction, Edge, nullptr, Crossing))
		{
			return false;
		}
		const bool bDone = FMath::IsNearlyEqual(Z, Height, 0.001) || FMath::Abs(W.X) + FMath::Abs(W.Y) < 1.e-6;
		Z = Height;
		if (bDone) { break; }
	}
	OutHeight = T.TransformPosition(FVector(Local, Z)).Z;
	OutDirection = FVector2D(U * Direction.X + V * Direction.Y).GetSafeNormal();
	OutEdge = Mesh->bRiver ? Edge * (V * Direction.X - U * Direction.Y).Size()
		: FMath::Min((Extent.X - FMath::Abs(Local.X)) * Scale.X, (Extent.Y - FMath::Abs(Local.Y)) * Scale.Y);
	if (WaterBody->bMoveOwner)
	{
		OutHeight -= WaterBody->GetLevelOffset();
	}
	return true;
}

void ADreamWaterSurface::ApplyOpenWaterWaves()
{
	if (IsTemplate() || IsA<ADreamWaterRiver>()) { return; }
	const bool bOffshore = Coast && Coast->bOcean;
#if WITH_EDITOR
	if (GetWorld() && !GetWorld()->IsGameWorld() && !HasAnyFlags(RF_Transient))
	{
		Modify();
		if (bOffshore) { Coast->Modify(); }
	}
#endif
	// Lengthen the group as well as lifting it. At the study lake's 85 cm
	// spacing even the shortest displaced train spans more than four cells.
	WaveHeight = bOffshore ? 23.f : 16.f;
	WavelengthScale = bOffshore ? 2.85f : 2.15f;
	if (bOffshore) { Coast->SwellHeight = 74.f; }
	// Refresh the same gravity field used by WPO, waterline and pontoons.
	// Rebuilding geometry here would discard the contact and long wake fields.
	if (GetRestGeometry()) { UpdateWater(0.f); }
}

bool ADreamWaterSurface::SweepWind(FVector2D Start, FVector2D End, float PeakSpeed, float Radius, float Duration)
{
	if (IsTemplate() || !GetWorld() || !GetWorld()->IsGameWorld() || !Runtime || !Coast || !Coast->bLocalWind ||
		Runtime->Gusts.Num() >= 4 || Start.ContainsNaN() || End.ContainsNaN() || (End - Start).IsNearlyZero() ||
		!FMath::IsFinite(PeakSpeed) || PeakSpeed <= 0.f || !FMath::IsFinite(Radius) || Radius < 1.f ||
		!FMath::IsFinite(Duration) || Duration < .1f) { return false; }
	const auto* Wind = UDreamWindSubsystem::Get(GetWorld());
	if (!Wind || !Wind->IsWindEnabled()) { return false; }
	auto* Source = NewObject<UDreamWindSourceComponent>(this, NAME_None, RF_Transient);
	Source->SetAbsolute(true, true, true);
	Source->SetupAttachment(GetRootComponent());
	Source->SetWorldLocationAndRotation(FVector(Start, GetActorLocation().Z + 85.), FVector(End - Start, 0.).Rotation());
	Source->Radius = 1.f;
	Source->InnerRadiusFraction = .28f;
	Source->Strength = FMath::Min(PeakSpeed, 3500.f);
	Source->RegisterComponent();
	// A registered actor may still be waiting for world initialization. A brief
	// explicit gust must be active before its first wind sample in that case too.
	if (!Source->IsActive()) { Source->Activate(); }
	const FVector2D Origin(GetActorLocation());
	Runtime->Gusts.Add({ Source, Start - Origin, End - Origin, FMath::Min(Radius, 100000.f), FMath::Min(Duration, 600.f) });
	return true;
}

FVector ADreamWaterSurface::SampleSurfaceWind(const FVector& Position) const
{
	if (Position.ContainsNaN()) { return FVector::ZeroVector; }
	float Weight = 0.f;
	const FVector2D Near = Coast ? Coast->SurfaceAir(Position, Weight) : FVector2D::ZeroVector;
	if (Weight >= 1.f) { return FVector(Near, 0.); }
	FVector2D Far = FVector2D::ZeroVector;
	if (const auto* Wind = UDreamWindSubsystem::Get(GetWorld()); Wind && Wind->IsWindEnabled())
	{
		Far = FVector2D(Wind->SampleWindVelocity(Position + FVector(0., 0., 85.)));
	}
	else if (const auto* Weather = UDreamWeatherSubsystem::Get(GetWorld()); Weather && Weather->IsActive())
	{
		const FVector2D Axis = Runtime ? Runtime->Heading : FVector2D(1., 0.);
		Far = Axis * (1300. * DreamWater::Surface::Finite(Weather->SampleWeather(Position).Wind, 0.f, 1.f));
	}
	if (Far.ContainsNaN()) { Far = FVector2D::ZeroVector; }
	return FVector(FMath::Lerp(Far.GetClampedToMaxSize(3500.), Near, double(Weight)), 0.);
}

int32 ADreamWaterSurface::GetSpindriftCount() const
{
	return Runtime ? Runtime->Spindrift.Num() : 0;
}

float ADreamWaterSurface::GetWaveTime() const
{
	return Runtime ? float(Runtime->Seconds) : 0.f;
}

void ADreamWaterSurface::SetWaveTime(float Seconds, bool bFreeze)
{
	if (IsTemplate() || !FMath::IsFinite(Seconds)) { return; }
	// A construction script can set the phase before the native OnConstruction call.
	if (!Runtime) { Runtime = MakeShared<FDreamWaterSurfaceRuntime>(); }
	Runtime->Seconds = Seconds;
	Runtime->bFreeze = bFreeze;
	if (GetRestGeometry()) { UpdateWater(0.f); }
}

void FDreamWaterChannel::CaptureWaves(const ADreamWaterSurface& Water, FVector4f& Phase, FVector2f& Heading)
{
	// Receiver() requires a ready rest geometry and therefore a live runtime.
	const FDreamWaterSurfaceRuntime& R = *Water.Runtime;
	Phase = FVector4f(R.Amplitude, R.Scale, R.MaterialTime(R.Seconds), R.Wind);
	Heading = FVector2f(R.Heading);
}

FVector3f ADreamWaterSurface::EvaluateWaves(FVector2D XY, double Time) const
{
	using namespace DreamWind::Hlsl;
	const FDreamWaterSurfaceRuntime& R = *Runtime;
	const FVector2D P = XY - FVector2D(GetActorLocation());
	const float3 S = DWW_Swell(float2(float(P.X), float(P.Y)), float4(R.Amplitude, R.Scale, R.MaterialTime(Time), R.Wind),
		float2(float(R.Heading.X), float(R.Heading.Y)));
	return FVector3f(S.x, S.y, S.z);
}

bool ADreamWaterSurface::HasWater() const
{
	if (!IsValid(WaterBody.Get())) { return false; }
	const float MaxDepth = Runtime ? FMath::Max(Runtime->Geometry.MaxDepth, WaterBody->Depth) : WaterBody->Depth;
	return MaxDepth + WaterBody->GetLevelOffset() + (Coast && Coast->bOcean ? Coast->TideRange : 0.f) > 0.f;
}

void ADreamWaterSurface::ApplyWorldOffset(const FVector& InOffset, bool bWorldShift)
{
	Super::ApplyWorldOffset(InOffset, bWorldShift);
	if (Runtime && WaterBody)
	{
		Runtime->BedProbe.Stop(SurfaceInstance, SubmergedInstance);
		Runtime->Reflection.Stop(SurfaceInstance);
		Runtime->Channel.Invalidate();
		Runtime->Channel.Prepare(*this);
		UpdateHydro();
		for (FDreamWaterRipples& Tile : Runtime->Field.Tiles) { Tile.Origin += FVector2D(InOffset); }
		for (FDreamWaterRipples& Tile : Runtime->LongWaves.Tiles) { Tile.Origin += FVector2D(InOffset); }
		PushParameters(SurfaceInstance);
		PushParameters(SubmergedInstance);
	}
}

bool ADreamWaterSurface::SampleWater(FVector Position, FDreamWaterSample& OutSample) const
{
	return SampleColumn(Position, OutSample, true);
}

const FDreamWaterChannel* ADreamWaterSurface::GetWaveChannel() const
{
	return GetRestGeometry() ? &Runtime->Channel : nullptr;
}

bool ADreamWaterSurface::QueryHydro(FVector Position, FDreamWaterHydroSample& OutSample, bool bIgnoreCoast, const AActor* Hull) const
{
	OutSample = FDreamWaterHydroSample();
	if (!Runtime || !GetRestGeometry() || Position.ContainsNaN()) { return false; }
	const bool bWet = Runtime->Channel.Evaluate(*this, Position, OutSample, bIgnoreCoast);
	if (const UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(this); Water && Water->IsDryAt(Position, Hull))
	{
		OutSample.bDry = true;
		return false;
	}
	return bWet;
}

FVector3f ADreamWaterSurface::BackgroundWave(FVector Position, float SecondsAhead) const
{
	if (!Runtime) { return FVector3f::ZeroVector; }
	const double Time = Runtime->Seconds + (Runtime->bFreeze ? 0.f : SecondsAhead);
	const FVector3f S = EvaluateWaves(FVector2D(Position), Time);
	if (!Coast) { return S; }
	const FDreamWaterCoastSample C = Coast->SampleAt(Position, Runtime->MaterialTime(Time));
	return C.Swell + S * C.WaveFactor;
}

bool ADreamWaterSurface::SampleHullWater(FVector Position, const AActor* Hull, FDreamWaterSample& OutSample) const
{
	return SampleColumn(Position, OutSample, false, Hull);
}

bool ADreamWaterSurface::QueryWetColumn(FVector Position, FDreamWaterHydroSample& H, const AActor* Hull) const
{
	const bool bWet = QueryHydro(Position, H, false, Hull);
	if (H.bDry || !H.bOwnsColumn) { return false; }
	if (H.Mix == 0.f && BedGrid.Depths.IsEmpty() && (!Coast || (Coast->Shore.IsEmpty() && Coast->Pools.IsEmpty()))) { return bWet; }
	// Only the narrow run-up strip needs an oscillatory wet/dry test. Retain mean levels in open
	// water, including when a separate lens transition or buoyancy pass samples the actual wave.
	const float Margin = Runtime->Amplitude * 1.5f + 48.f + (Coast && Coast->bLocalWind ? 54.f : 0.f) + (Coast && Coast->bOcean ? 2.f * Coast->SwellHeight : 0.f);
	// A receiving sea can carry a much taller swell than this river's own wave bound.
	if (H.Mix == 0.f && FMath::Abs(H.RestHeight - H.BottomHeight) > Margin) { return bWet; }
	FDreamWaterSample Crest;
	if (!SampleHullWater(Position, Hull, Crest)) { return false; }
	if (!bWet) { H.RestHeight = Crest.Height; }
	return true;
}

bool ADreamWaterSurface::SampleColumn(FVector Position, FDreamWaterSample& OutSample, bool bIncludeRipples, const AActor* Hull) const
{
	OutSample = FDreamWaterSample();
	FDreamWaterHydroSample H;
	const bool bWet = QueryHydro(Position, H, false, Hull);
	const bool bVariableBed = H.Mix != 0.f || !BedGrid.Depths.IsEmpty() || (Coast && (!Coast->Shore.IsEmpty() || !Coast->Pools.IsEmpty()));
	if (!bWet && (H.bDry || !H.bOwnsColumn || !bVariableBed)) { return false; }
	const FDreamWaterSurfaceRuntime& R = *Runtime;
	const FVector2D XY(Position);
	const FDreamWaterCoastSample C = Coast ? Coast->SampleAt(Position, R.MaterialTime(R.Seconds)) : FDreamWaterCoastSample();
	const ADreamWaterSurface* Target = H.Mix != 0.f ? FDreamWaterChannel::Receiver(*this, H.Mix < 0.f) : nullptr;
	const float Mix = FMath::Abs(H.Mix);
	const FVector3f Swell = EvaluateWaves(XY, R.Seconds) * (H.WaveFactor * C.WaveFactor) + C.Swell * (1.f - Mix)
		+ (Target ? Target->BackgroundWave(Position) * Mix : FVector3f::ZeroVector);
	const FVector3f Offset = bIncludeRipples ? Swell + (R.Field.Sample(XY) + R.LongWaves.Sample(XY)) * C.WaveFactor : Swell;
	if ((bVariableBed || bHydrodynamics) && H.RestHeight + Offset.X <= H.BottomHeight) { return false; }
	FVector2D Slope;
	if (bHydrodynamics || Target)
	{
		auto Gradient = [&](FVector Step)
		{
			FDreamWaterHydroSample A, B;
			const bool bA = R.Channel.Evaluate(*this, Position - Step, A, false);
			const bool bB = R.Channel.Evaluate(*this, Position + Step, B, false);
			const float Rise = (bB ? B.RestHeight : H.RestHeight) - (bA ? A.RestHeight : H.RestHeight);
			return Rise / (bA && bB ? 10.f : 5.f);
		};
		Slope = FVector2D(Gradient(FVector(5, 0, 0)), Gradient(FVector(0, 5, 0)));
	}
	else
	{
		Slope = DreamWater::Surface::RestSlope(*this, Position, double(H.RestHeight) - WaterBody->GetLevelOffset() - C.LevelOffset);
	}
	OutSample.Height = H.RestHeight + Offset.X;
	OutSample.Normal = FVector(-Slope.X - Offset.Y, -Slope.Y - Offset.Z, 1.0).GetSafeNormal();
	OutSample.Submersion = OutSample.Height - float(Position.Z);
	OutSample.DistanceToBank = H.DistanceToBank;
	OutSample.Turbidity = FMath::Clamp(H.Turbidity + .4f * C.SuspendedSand, 0.f, 1.f);
	OutSample.BottomHeight = H.BottomHeight;
	OutSample.Whitewater = H.Whitewater;
	OutSample.WaveSpeed = H.WaveSpeed;
	OutSample.IceThickness = C.IceThickness;
	OutSample.bLoadBearing = C.bLoadBearing;
	float Vertical = 0.f;
	if (!R.bFreeze)
	{
		constexpr float Ahead = 1.f / 60.f;
		const double NextTime = R.Seconds + Ahead;
		const FDreamWaterCoastSample Next = Coast ? Coast->SampleAt(Position, R.MaterialTime(NextTime)) : FDreamWaterCoastSample();
		const float Future = EvaluateWaves(XY, NextTime).X * H.WaveFactor * Next.WaveFactor
			+ Next.Swell.X * (1.f - Mix) + (Target ? Target->BackgroundWave(Position, Ahead).X * Mix : 0.f);
		Vertical = 60.f * (Future - Swell.X);
	}
	OutSample.Velocity = FVector(H.Velocity, Vertical + FVector2D::DotProduct(Slope, H.Velocity));
	return true;
}

namespace DreamWater::Surface
{
	// The velocity field superposes several cylinders and a varying channel width. Right
	// on a stone, a neighbour's velocity can point slightly into the solid. Give a floating
	// object a sliding contact there, without erasing the recirculating water downstream.
	static bool DriftAtRock(const ADreamWaterSurface& Water, const FDreamWaterFlowGrid& Bins,
		FVector At, const FDreamWaterHydroSample& H, FVector2D& Velocity)
	{
		if (!Water.bHydrodynamics || Bins.Pixels.IsEmpty() || !FMath::IsFinite(Water.FlowSpeed)) { return false; }
		const FTransform& Frame = Water.GetActorTransform();
		const FVector Scale = Frame.GetScale3D();
		double Base, Edge;
		FVector2D Along;
		DreamWaterMesh::FCrossing Cross;
		if (!Water.QueryRestSurface(At, Base, Along, Edge, &Cross)) { return false; }
		const double Rate = Finite(Water.FlowSpeed * Cross.SpeedScale, -2000.f, 2000.f) * (1. - FMath::Abs(H.Mix));
		if (FMath::Abs(Rate) < .01) { return false; }
		if (Rate < 0.) { Along *= -1.; }
		// Use the same four candidates, local coordinates and radii as Flow::Deflect.
		const FVector2D Local(Frame.InverseTransformPosition(FVector(At.X, At.Y, Base)));
		const FVector2D P = (Local * .01 - FVector2D(Bins.Mapping.R, Bins.Mapping.G)) * Bins.Mapping.B;
		if (P.X < 0. || P.Y < 0. || P.X >= Bins.Cells.X || P.Y >= Bins.Cells.Y) { return false; }
		const int32 X = int32(P.X), Y = int32(P.Y);
		const FLinearColor* Cell = &Bins.Pixels[(Y * Bins.Cells.X + X) * FDreamWaterFlowGrid::Slots];
		const FVector2D Offset = (P - FVector2D(X + .5, Y + .5)) / Bins.Mapping.B;
		const FVector2D LocalAlong = FVector2D(Frame.InverseTransformVector(FVector(Along, 0.))).GetSafeNormal();
		FVector2D Normal = FVector2D::ZeroVector;
		double Nearest = 8., Lee = 0., AcrossWake = 0.;
		for (int32 I = 0; I < FMath::Min(int32(Cell[0].A), FDreamWaterFlowGrid::Slots); ++I)
		{
			const FVector2D Delta = Offset - FVector2D(Cell[I].R, Cell[I].G);
			const double D = Delta.Size();
			if (D <= Cell[I].B || D >= 6. * Cell[I].B) { continue; }
			// Measure the lee in stone radii, following the signed current. In a crowded
			// reach use just the strongest wake so adjacent rocks cannot stack the drift.
			const double Axial = (LocalAlong | Delta) / Cell[I].B;
			const double Lateral = (LocalAlong ^ Delta) / Cell[I].B;
			const double Weight = FMath::SmoothStep(.62, .94, Axial) * (1. - FMath::SmoothStep(3., 4.2, Axial))
				* (1. - FMath::SmoothStep(.68, 1.35, FMath::Abs(Lateral)));
			if (Weight > Lee) { Lee = Weight; AcrossWake = Lateral; }
			// Inverse transpose of the sheet's XY transform, including non-uniform scale.
			const FVector2D N(Frame.TransformVectorNoScale(FVector(Delta.X / Scale.X, Delta.Y / Scale.Y, 0.) / D));
			const double Gap = 100. * (D - Cell[I].B) / FMath::Max(UE_DOUBLE_SMALL_NUMBER, N.Size());
			if (Gap < Nearest) { Nearest = Gap; Normal = N.GetSafeNormal(); }
		}
		bool bDrifting = false;
		if (Lee > 0.)
		{
			// A finite floating body samples the faster surface water on the outer side
			// of the eddy. Allow brief reverse drift in its centre, but spread the body
			// towards the shear layer before it can settle at the downstream stagnation
			// point. Leave the actual water velocity and buoyancy queries unchanged.
			const double Side = FMath::Abs(AcrossWake);
			const FVector2D Across = FVector2D(-Along.Y, Along.X) * (AcrossWake < 0. ? -1. : 1.);
			const double Carry = FMath::Abs(Rate) * (-.18 + .61 * FMath::SmoothStep(.08, .58, Side));
			const double Spread = FMath::Abs(Rate) * .24 * (1. - FMath::SmoothStep(.44, .88, Side));
			const double AddCarry = FMath::Max(0., Carry - (Velocity | Along));
			const double AddSpread = FMath::Max(0., Spread - (Velocity | Across));
			bDrifting = AddCarry > 0. || AddSpread > 0.;
			Velocity += Lee * (Along * AddCarry + Across * AddSpread);
		}
		if (Normal.IsNearlyZero()) { return bDrifting; }
		const double Out = Velocity | Normal;
		if (Out > 0. && (Lee > 0. || Velocity.Size() > .25 * FMath::Abs(Rate))) { return bDrifting; }
		FVector2D Tangent(-Normal.Y, Normal.X);
		const double Side = Velocity | Tangent;
		// A point exactly facing the oncoming stream has no preferred side. Choose a
		// deterministic shoulder there and let the measured tangential current take over.
		if ((FMath::Abs(Side) > .03 * FMath::Abs(Rate) ? Side : (Along | Tangent)) < 0.) { Tangent *= -1.; }
		Velocity = Tangent * FMath::Max(FMath::Abs(Side), .25 * FMath::Abs(Rate)) + Normal * FMath::Max(0., Out);
		return true;
	}
}

bool ADreamWaterSurface::DriftWithWater(FVector& Position, float Seconds) const
{
	if (!FMath::IsFinite(Seconds) || Seconds < 0.f || Seconds > 2.f || Position.ContainsNaN()) { return false; }
	const ADreamWaterSurface* Sheet = this;
	const UDreamWaterSubsystem* System = UDreamWaterSubsystem::Get(this);
	auto Sample = [&](FVector At, FDreamWaterHydroSample& H)
	{
		if (Sheet->QueryHydro(At, H)) { return true; }
		if (H.bDry || !System) { return false; }
		const UDreamWaterBodyComponent* Body = System->FindWaterAt(At);
		const ADreamWaterSurface* Other = Body ? Cast<ADreamWaterSurface>(Body->GetOwner()) : nullptr;
		if (!Other || !Other->QueryHydro(At, H)) { return false; }
		Sheet = Other;
		return true;
	};
	FDreamWaterHydroSample Start;
	if (!Sample(Position, Start)) { return false; }
	for (float Left = Seconds; Left > UE_SMALL_NUMBER; )
	{
		FVector2D Velocity = Start.Velocity;
		const bool bSteered = DreamWater::Surface::DriftAtRock(*Sheet, Sheet->Runtime->Channel.Bins, Position, Start, Velocity);
		const float Step = FMath::Min3(Left, 1.f / 45.f, 4.f / FMath::Max(1.f, float(Velocity.Size())));
		FDreamWaterHydroSample Mid, End;
		if (!Sample(Position + FVector(Velocity, 0.) * (.5f * Step), Mid)) { return false; }
		// A tangent at the start stays in the exterior half-plane for the whole step.
		// Re-evaluating it at the midpoint would cut a chord through a close rock.
		const FVector Next = Position + (FVector(bSteered ? Velocity : Mid.Velocity, 0.) * Step).GetClampedToMaxSize(4.);
		if (!Sample(Next, End)) { return false; }
		float Top = End.RestHeight + Sheet->BackgroundWave(Next).X * End.WaveFactor;
		if (End.Mix != 0.f)
		{
			if (const ADreamWaterSurface* Target = FDreamWaterChannel::Receiver(*Sheet, End.Mix < 0.f))
			{
				Top += FMath::Abs(End.Mix) * Target->BackgroundWave(Next).X;
			}
		}
		if (Top <= End.BottomHeight) { return false; }
		const FVector Afloat(Next.X, Next.Y, Top);
		if (System)
		{
			// A thin watertight partition can fit between two valid midpoint samples.
			for (const auto& Entry : System->GetDryVolumes())
			{
				const UDreamWaterDryVolumeComponent* Volume = Entry.Get();
				if (!Volume || !Volume->IsUsable()) { continue; }
				const FTransform& Frame = Volume->GetComponentTransform();
				const FVector A = Frame.InverseTransformPosition(Position);
				const FVector B = Frame.InverseTransformPosition(Afloat);
				if (FMath::LineBoxIntersection(FBox(-Volume->Extent, Volume->Extent), A, B, B - A)) { return false; }
			}
		}
		Position = Afloat;
		Start = End;
		Left -= Step;
	}
	return true;
}

bool ADreamWaterSurface::SplashAt(FVector Position, float Radius, float Strength)
{
	return Inject(Position, Radius, Strength, {});
}

bool ADreamWaterSurface::AcceptsImpulse(FVector Position, float Radius, float Strength) const
{
	FDreamWaterSample Sample;
	if (!bInteractive || !FMath::IsFinite(Radius) || Radius <= 0.f || !FMath::IsFinite(Strength)
		|| Strength == 0.f || !SampleWater(Position, Sample) || Sample.bLoadBearing)
	{
		return false;
	}
	if (const UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(this);
		Water && Water->IsDryAt(FVector(Position.X, Position.Y, Sample.Height))) { return false; }
	return true;
}

bool ADreamWaterSurface::Inject(FVector Position, float Radius, float Strength, const FDreamWaterContact& Contact)
{
	if (!AcceptsImpulse(Position, Radius, Strength)) { return false; }
	if (bHydrodynamics)
	{
		const FDreamWaterLongImpulse Low = FDreamWaterLongImpulse::Split(Radius);
		Runtime->LongWaves.bLongWave = true;
		Runtime->LongWaves.Impulse(FVector2D(Position), Low.Radius, FMath::Clamp(Strength, -16.f, 16.f) * Low.Share, {}, {}, this);
		Runtime->Field.Impulse(FVector2D(Position), Radius, Strength, Contact, Low, this);
	}
	else { Runtime->Field.Impulse(FVector2D(Position), Radius, Strength, Contact); }
	if (Coast) { Coast->Disturb(Position, Radius, Strength); }
	return true;
}

namespace DreamWater::Surface
{
	static const FName WakeNames[] = { TEXT("Wake"), TEXT("WakeB"), TEXT("WakeC"), TEXT("WakeD") };
	static const FName LongNames[] = { TEXT("LongWake"), TEXT("LongWakeB"), TEXT("LongWakeC"), TEXT("LongWakeD") };
	static_assert(UE_ARRAY_COUNT(WakeNames) == FDreamWaterAtlas::Count);
	static_assert(UE_ARRAY_COUNT(LongNames) == FDreamWaterAtlas::Count);
	static_assert(FDreamWaterRipples::Side == 160); // also DWW_LongTile
}

void ADreamWaterSurface::ClearRipples()
{
	if (Coast) { Coast->ClearDisturbances(); }
	if (Runtime)
	{
		Runtime->Swash = {};
		Runtime->Spindrift.Reset();
		Runtime->Field = FDreamWaterAtlas();
		Runtime->LongWaves = FDreamWaterAtlas();
		Runtime->LongPixels.Reset();
	}
	if (IsValid(SprayComponent)) { SprayComponent->Publish({}); }
	for (const FName& Name : DreamWater::Surface::WakeNames)
	{
		if (SurfaceInstance) { SurfaceInstance->SetVectorParameterValue(Name, FLinearColor::Transparent); }
		if (SubmergedInstance) { SubmergedInstance->SetVectorParameterValue(Name, FLinearColor::Transparent); }
	}
	for (const FName& Name : DreamWater::Surface::LongNames)
	{
		if (SurfaceInstance) { SurfaceInstance->SetVectorParameterValue(Name, FLinearColor::Transparent); }
		if (SubmergedInstance) { SubmergedInstance->SetVectorParameterValue(Name, FLinearColor::Transparent); }
	}
}

float ADreamWaterSurface::RenderedOffset(FVector At) const
{
	// Interpolate the same three vertex displacements as the surface.
	// The wake texture can be much finer than the actual water mesh.
	auto Displacement = [&](FVector P)
	{
		const FVector2D XY(P);
		const FDreamWaterCoastSample C = Coast ? Coast->SampleAt(P, Runtime->MaterialTime(Runtime->Seconds)) : FDreamWaterCoastSample();
		FDreamWaterHydroSample H;
		double Base = 0.;
		Runtime->Channel.Evaluate(*this, P, H, true, &Base);
		const ADreamWaterSurface* Target = H.Mix != 0.f ? FDreamWaterChannel::Receiver(*this, H.Mix < 0.f) : nullptr;
		const float Lift = Target ? FMath::Abs(H.Mix) * (Target->BackgroundWave(P).X
			+ (Target->Coast ? Target->Coast->WaterLevelOffset(P) : 0.f)) : 0.f;
		return float(H.RestHeight - Base) + Lift + C.LevelOffset + C.Swell.X
			+ (EvaluateWaves(XY, Runtime->Seconds).X * H.WaveFactor + Runtime->Field.Sample(XY).X + Runtime->LongWaves.Sample(XY).X) * C.WaveFactor;
	};
	const FTransform& Transform = GetActorTransform();
	const FVector2D Local(Transform.InverseTransformPosition(At));
	DreamWaterMesh::FTriangle Face;
	if (!DreamWaterMesh::TriangleAt(Runtime->Geometry, Local, Face))
	{
		return Displacement(At);
	}
	float H = 0.f;
	for (int32 I = 0; I < 3; ++I)
	{
		H += float(Face.Barycentric[I]) * Displacement(Transform.TransformPosition(Face.Corners[I]));
	}
	return H;
}

void ADreamWaterSurface::UpdateSpray()
{
	CSV_SCOPED_TIMING_STAT(DreamWater, UpdateSpray);
	TArray<FDreamWaterSheet> Sheets;
	const float Gain = DreamWater::Surface::Finite(Foam, 0.f, 3.f);
	UWorld* World = GetWorld();
	if (Gain > 0.f && IsValid(SprayMaterial) && (Runtime->Field.Active() || (Coast && (Coast->bLocalWind || Coast->HasSpray()))) && HasWater() && !IsHidden()
		&& IsValid(SurfaceInstance.Get()) && IsValid(SurfaceMesh.Get()) && SurfaceMesh->IsRegistered()
		&& SurfaceMesh->IsVisible() && !SurfaceMesh->bHiddenInGame && FApp::CanEverRender() && !GUsingNullRHI
		&& World && World->Scene && World->GetFeatureLevel() >= ERHIFeatureLevel::SM5
		&& DreamWater::Surface::DrawSpray.GetValueOnGameThread() != 0)
	{
		constexpr int32 Limit = UDreamWaterSprayComponent::Limit;
		const FVector Anchor = GetActorLocation();
		Runtime->Field.VisitSpray(Limit, [&](const FDreamWaterRipples& Tile, const FDreamWaterCrest& Crest)
		{
			const FVector2D At = Tile.Origin + FVector2D(Crest.Origin);
			FVector2D Flow;
			double Base, Edge;
			if (!QueryRestSurface(FVector(At, Anchor.Z), Base, Flow, Edge) || Edge < 2.f) { return false; }
			const double Level = Base + WaterBody->GetLevelOffset();
			const FVector Reference(At, WaterBody->bMoveOwner ? Level : Base);
			const double Z = Level + RenderedOffset(Reference);
			FDreamWaterHydroSample Column;
			if (!QueryHydro(FVector(At, Z), Column)) { return false; }
			// Dissolve older droplets near capacity instead of cutting them off mid-flight.
			const float Tail = 1.f - FMath::SmoothStep(0.78f, 1.f, float(Sheets.Num()) / Limit);
			FDreamWaterSheet& Sheet = Sheets.AddDefaulted_GetRef();
			Sheet.Crest = Crest;
			Sheet.Foot = FVector3f(FVector(At, Z) - Anchor);
			Sheet.Intensity = FMath::Min(1.2f, Gain * FMath::Sqrt(Crest.Weight)) * Tail;
			Sheet.DistanceToBank = float(FMath::Min(Edge, 2000.0));
			Sheet.WaterDepth = float(FMath::Max(0., Z - Column.BottomHeight));
			return true;
		});
		if (Coast) { Coast->AppendSpray(Sheets, Gain, Limit); }
		if (Coast && Coast->bLocalWind) { Runtime->Spindrift.Append(*this, Sheets, Gain); }
		else { Runtime->Spindrift.Reset(); }
	}
	else { Runtime->Spindrift.Reset(); }
	if (Sheets.IsEmpty())
	{
		if (IsValid(SprayComponent)) { SprayComponent->Publish({}); }
		return;
	}
	if (!IsValid(SprayComponent))
	{
		SprayComponent = NewObject<UDreamWaterSprayComponent>(this, NAME_None, RF_Transient);
		SprayComponent->SetAbsolute(true, true, true);
		SprayComponent->SetupAttachment(SurfaceMesh);
		SprayComponent->SetMaterial(0, SprayMaterial);
	}
	SprayComponent->SetWorldLocation(GetActorLocation());
	SprayComponent->Publish(MoveTemp(Sheets));
	if (!SprayComponent->IsRegistered()) { SprayComponent->RegisterComponent(); }
}

void ADreamWaterSurface::UpdateRipples(float DeltaSeconds)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, UpdateRipples);
	FDreamWaterAtlas& Atlas = Runtime->Field;
	FDreamWaterAtlas& Long = Runtime->LongWaves;
	if (!bInteractive && (Atlas.Active() || Long.Active()))
	{
		ClearRipples();
		return;
	}
	if (!bHydrodynamics && Long.Active()) { Long = FDreamWaterAtlas(); }
	if (Long.Active())
	{
		constexpr int32 Side = FDreamWaterRipples::Side;
		constexpr int32 Width = FDreamWaterAtlas::Size;
		const bool bRender = SurfaceInstance && FApp::CanEverRender() && !GUsingNullRHI;
		TArray<FFloat16Color> Data;
		FIntRect Dirty(Width, Width, 0, 0);
		for (int32 I = 0; I < Long.Count; ++I)
		{
			FDreamWaterRipples& Tile = Long.Tiles[I];
			if (!Tile.Active()) { continue; }
			if (Tile.Advance(DeltaSeconds, FVector2D::ZeroVector, this)) { Long.DirtyMask |= 1 << I; }
			if (!bRender || !Tile.Active() || !(Long.DirtyMask & (1 << I))) { continue; }
			if (Runtime->LongPixels.IsEmpty()) { Runtime->LongPixels.SetNumZeroed(Width * Width); }
			Tile.Encode(Data);
			const int32 X = (I % 2) * Side, Y = (I / 2) * Side;
			for (int32 Row = 0; Row < Side; ++Row)
			{
				FMemory::Memcpy(&Runtime->LongPixels[(Y + Row) * Width + X], &Data[Row * Side], Side * sizeof(FFloat16Color));
			}
			Dirty.Min.X = FMath::Min(Dirty.Min.X, X);
			Dirty.Min.Y = FMath::Min(Dirty.Min.Y, Y);
			Dirty.Max.X = FMath::Max(Dirty.Max.X, X + Side);
			Dirty.Max.Y = FMath::Max(Dirty.Max.Y, Y + Side);
		}
		if (Dirty.Width() > 0 && DreamWater::Hydro::Upload(LongField, FIntPoint(Width, Width), Runtime->LongPixels, &Dirty))
		{
			Long.DirtyMask = 0;
		}
	}
	if (!Atlas.Active())
	{
		if (IsValid(SprayComponent) || Runtime->Spindrift.Num() || (Coast && (Coast->bLocalWind || Coast->HasSpray()))) { UpdateSpray(); }
		return;
	}
	for (int32 I = 0; I < Atlas.Count; ++I)
	{
		FDreamWaterRipples& Tile = Atlas.Tiles[I];
		if (!Tile.Active()) { continue; }
		FVector2D Current = FVector2D::ZeroVector;
		if (!bHydrodynamics)
		{
			double Base, Edge;
			FVector2D Flow;
			if (QueryRestSurface(FVector(Tile.Origin, GetActorLocation().Z), Base, Flow, Edge))
			{
				Current = Flow * DreamWater::Surface::Finite(FlowSpeed, -2000.f, 2000.f);
			}
		}
		if (Tile.Advance(DeltaSeconds, Current, bHydrodynamics ? this : nullptr))
		{
			Atlas.DirtyMask |= 1 << I;
		}
	}
	UpdateSpray();
	if (!Atlas.Active() || !Atlas.DirtyMask || !SurfaceInstance || !FApp::CanEverRender()) { return; }
	constexpr int32 Size = FDreamWaterRipples::Side;
	constexpr int32 Stride = FDreamWaterAtlas::Size;
	if (!Ripples)
	{
		Ripples = UTexture2D::CreateTransient(Stride, Stride, PF_FloatRGBA,
			MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), TEXT("DreamWake")));
		if (!Ripples) { return; }
		Ripples->SRGB = false;
		Ripples->NeverStream = true;
		Ripples->Filter = TF_Bilinear;
		Ripples->AddressX = TA_Clamp;
		Ripples->AddressY = TA_Clamp;
		FTexture2DMipMap& Mip = Ripples->GetPlatformData()->Mips[0];
		FFloat16Color* Dest = static_cast<FFloat16Color*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		FMemory::Memzero(Dest, Stride * Stride * sizeof(FFloat16Color));
		TArray<FFloat16Color> Texels;
		for (int32 I = 0; I < Atlas.Count; ++I)
		{
			if (!Atlas.Tiles[I].Active()) { continue; }
			Atlas.Tiles[I].Encode(Texels);
			for (int32 Row = 0; Row < Size; ++Row)
			{
				const int32 Start = (Row + (I / 2) * Size) * Stride + (I % 2) * Size;
				FMemory::Memcpy(Dest + Start, Texels.GetData() + Row * Size, Size * sizeof(FFloat16Color));
			}
		}
		Mip.BulkData.Unlock();
		Ripples->UpdateResource();
	}
	else if (Ripples->GetResource())
	{
		// Upload only the active quadrants. Keep each buffer alive until the render thread is finished.
		struct FUpload
		{
			TArray<FFloat16Color> Pixels;
			FUpdateTextureRegion2D Region;
			explicit FUpload(int32 I) : Region((I % 2) * Size, (I / 2) * Size, 0, 0, Size, Size) {}
		};
		for (int32 I = 0; I < Atlas.Count; ++I)
		{
			if (!(Atlas.DirtyMask & (1 << I)) || !Atlas.Tiles[I].Active()) { continue; }
			FUpload* Upload = new FUpload(I);
			Atlas.Tiles[I].Encode(Upload->Pixels);
			Ripples->UpdateTextureRegions(0, 1, &Upload->Region, Size * sizeof(FFloat16Color), sizeof(FFloat16Color),
				reinterpret_cast<uint8*>(Upload->Pixels.GetData()), [Upload](uint8*, const FUpdateTextureRegion2D*) { delete Upload; });
		}
	}
	else { return; }
	Atlas.DirtyMask = 0;
}

void ADreamWaterSurface::UpdateHydro()
{
	CSV_SCOPED_TIMING_STAT(DreamWater, UpdateHydro);
	if (!GetRestGeometry()) { return; }
	if (SurfaceInstance && FApp::CanEverRender() && !GUsingNullRHI)
	{
		Runtime->Channel.Rasterize(*this, HydroField);
		Runtime->DryMap.Update(*this, DryBoxes);
	}
#if WITH_EDITOR && ENABLE_DRAW_DEBUG
	const ADreamWaterRiver* River = Cast<ADreamWaterRiver>(this);
	if (River && River->bPreviewSections && GetWorld() && GetWorld()->WorldType == EWorldType::Editor)
	{
		const FTransform& Frame = GetActorTransform();
		const TArray<DreamWaterMesh::FRow>& Rows = Runtime->Geometry.Rows;
		const int32 Interval = FMath::Max(1, Rows.Num() / 48);
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const DreamWaterMesh::FRow& Row = Rows[I];
			if (I % Interval && I + 1 < Rows.Num() && Rows[I - 1].Key == Row.Key) { continue; }
			const FVector A = Frame.TransformPosition(Row.Point(-1)), B = Frame.TransformPosition(Row.Point(1));
			DrawDebugLine(GetWorld(), A, B, FColor::Cyan);
			FVector Previous = A;
			for (int32 J = -4; J <= 4; ++J)
			{
				const FVector P = Frame.TransformPosition(Row.Point(.245 * J));
				FDreamWaterHydroSample H;
				if (!QueryHydro(P, H)) { continue; }
				const FVector Bed(P.X, P.Y, H.BottomHeight);
				DrawDebugLine(GetWorld(), Previous, Bed, FColor::Orange);
				Previous = Bed;
				if (J % 2 == 0)
				{
					const FVector Top(P.X, P.Y, H.RestHeight + 12.);
					const FColor Tint = FMath::Lerp(FLinearColor::Yellow, FLinearColor::Green,
						FMath::Clamp(H.DistanceToBank / 250.f, 0.f, 1.f)).ToFColor(true);
					DrawDebugDirectionalArrow(GetWorld(), Top, Top + FVector(H.Velocity, 0.) * .42, 15.f, Tint, false, 0.f, 0, 1.7f);
				}
			}
			DrawDebugLine(GetWorld(), Previous, B, FColor::Orange);
		}
	}
#endif
}

void ADreamWaterSurface::PushParameters(UMaterialInstanceDynamic* Material) const
{
	CSV_SCOPED_TIMING_STAT(DreamWater, PushParameters);
	if (!Material) { return; }
	using DreamWater::Surface::Finite;
	const FDreamWaterSurfaceRuntime& R = *Runtime;
	const FVector At = GetActorLocation();
	const FVector Forward = GetActorForwardVector();
	Material->SetVectorParameterValue(TEXT("WaterOrigin"), FLinearColor(float(At.X), float(At.Y),
		float(At.Z) + (WaterBody->bMoveOwner ? 0.f : WaterBody->GetLevelOffset()), WaterBody->Depth));
	Material->SetVectorParameterValue(TEXT("Wave"), FLinearColor(R.Amplitude, R.Scale, R.MaterialTime(R.Seconds), R.Wind));
	Material->SetVectorParameterValue(TEXT("Axis"), FLinearColor(float(R.Heading.X), float(R.Heading.Y), 0.f, 0.f));
	Material->SetVectorParameterValue(TEXT("Stream"), FLinearColor(float(Forward.X), float(Forward.Y), Finite(FlowSpeed, -2000.f, 2000.f), R.Geometry.bRiver ? 1.f : 0.f));
	Material->SetVectorParameterValue(TEXT("WaterLook"), FLinearColor(Finite(Detail, 0.f, 3.f), Finite(Foam, 0.f, 3.f),
		Finite(Caustics, 0.f, 4.f), WaterBody->GetTurbidity()));
	Material->SetVectorParameterValue(TEXT("Optics"), FLinearColor(Finite(Refraction, 0.f, 1.5f),
		bSceneReflections ? 1.f : 0.f, bTraceRefraction ? 1.f : 0.f, R.Rain));
	Material->SetVectorParameterValue(TEXT("Absorption"), DreamWater::Surface::Optical(Absorption));
	Material->SetVectorParameterValue(TEXT("Scattering"), DreamWater::Surface::Optical(Scattering));
	for (int32 I = 0; I < R.Field.Count; ++I)
	{
		const FDreamWaterRipples& Tile = R.Field.Tiles[I];
		const FLinearColor Info = Ripples && Tile.Active()
			? FLinearColor(float(Tile.Origin.X), float(Tile.Origin.Y), 1.f / Tile.Span, 1.f) : FLinearColor::Transparent;
		Material->SetVectorParameterValue(DreamWater::Surface::WakeNames[I], Info);
		const FDreamWaterRipples& Long = R.LongWaves.Tiles[I];
		const FLinearColor LongInfo = LongField && Long.Active()
			? FLinearColor(float(Long.Origin.X), float(Long.Origin.Y), 1.f / Long.PatchSpan(), 1.f) : FLinearColor::Transparent;
		Material->SetVectorParameterValue(DreamWater::Surface::LongNames[I], LongInfo);
	}
	if (Ripples && R.Field.Active()) { Material->SetTextureParameterValue(TEXT("WaveField"), Ripples); }
	if (LongField && R.LongWaves.Active()) { Material->SetTextureParameterValue(TEXT("LongField"), LongField); }
	R.Channel.Bind(*this, *Material, HydroField);
	Material->SetVectorParameterValue(TEXT("DryInfo"), R.DryMap.Info);
	if (DryBoxes && R.DryMap.Info.A > 0.f) { Material->SetTextureParameterValue(TEXT("DryBoxes"), DryBoxes); }
	if (Coast) { Coast->Bind(Material); }
}

void ADreamWaterSurface::UpdateWater(float DeltaSeconds)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, UpdateWater);
	using DreamWater::Surface::Finite;
	FDreamWaterSurfaceRuntime& R = *Runtime;
	if (R.bFreeze) { DeltaSeconds = 0.f; }
	R.Seconds += DeltaSeconds;
	float Wind = 0.f, Rain = 0.f;
	if (const UDreamWeatherSubsystem* Weather = UDreamWeatherSubsystem::Get(GetWorld()); Weather && Weather->IsActive() && WeatherInfluence > 0.f)
	{
		const FDreamWeatherSample Conditions = Weather->SampleWeather(GetActorLocation());
		Wind = Finite(Conditions.Wind * WeatherInfluence, 0.f, 1.f);
		Rain = Finite(Conditions.Rain * WeatherInfluence, 0.f, 1.f);
	}
	R.Rain = Rain;
	// A weather preset can switch instantly. Local gusts should not be
	// accompanied by an instantaneous change of the whole gravity field.
	const bool bLocal = Coast && Coast->bLocalWind;
	if (bLocal && R.bLocalWaveHistory)
	{
		const float Seconds = Finite(Wind > R.Wind ? Coast->WindResponse : Coast->WindDecay, .05f, 120.f);
		const float Step = R.bFreeze ? 0.f : Finite(DeltaSeconds, 0.f, .5f);
		Wind = FMath::Lerp(R.Wind, Wind, 1.f - FMath::Exp(-Step / Seconds));
	}
	R.bLocalWaveHistory = bLocal;
	R.Wind = Wind;
	const double Angle = FMath::DegreesToRadians(GetActorRotation().Yaw + Finite(WaveHeading, -36000.f, 36000.f));
	R.Heading = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
	R.Amplitude = Finite(WaveHeight, 0.f, 250.f) * (1.f + 0.65f * Wind);
	R.Scale = Finite(WavelengthScale, 0.15f, 20.f);
	if (Coast) { Coast->Advance(DeltaSeconds, R.MaterialTime(R.Seconds), R.Amplitude, R.Heading, R.bFreeze); }
	const bool bWet = HasWater();
	if ((!bWet || !bSceneReflections || !bUnderwater) && R.BedProbe.Schedule.HasWork())
	{
		R.BedProbe.Stop(SurfaceInstance, SubmergedInstance);
	}
	else if (R.BedProbe.Schedule.HasWork() && (!FMath::IsFinite(Caustics) || Caustics <= .001f))
	{
		R.BedProbe.Sun.Stop(SubmergedInstance);
	}
	if (!bWet)
	{
		if (R.Field.Active() || R.LongWaves.Active() || R.Spindrift.Num()) { ClearRipples(); }
		if (SurfaceMesh && SurfaceMesh->IsVisible())
		{
			R.bHiddenByDryBed = true;
			SurfaceMesh->SetVisibility(false, true);
		}
		return;
	}
	UpdateHydro();
	if (Coast && !Coast->Shore.IsEmpty() && !Coast->ShoreDetails.IsEmpty() && bHydrodynamics && bInteractive
		&& GetWorld() && !GetWorld()->IsNetMode(NM_DedicatedServer))
	{
		if (!R.bFreeze) { R.Swash.Advance(*this, DeltaSeconds); }
	}
	else if (!R.Swash.Traces.IsEmpty()) { R.Swash = {}; }
	UpdateRipples(DeltaSeconds);
	if (SurfaceMesh && R.bHiddenByDryBed)
	{
		SurfaceMesh->SetVisibility(SurfaceInstance && SurfaceMesh->GetStaticMesh(), true);
		R.bHiddenByDryBed = false;
	}
	if (SurfaceMesh)
	{
		const float Height = WaterBody->bMoveOwner ? 0.f : WaterBody->GetLevelOffset();
		const FVector Offset = GetActorTransform().InverseTransformVector(FVector(0, 0, Height));
		if (!SurfaceMesh->GetRelativeLocation().Equals(Offset, 0.005))
		{
			SurfaceMesh->SetRelativeLocation(Offset);
		}
	}
	PushParameters(SurfaceInstance);
	PushParameters(SubmergedInstance);
}

void ADreamWaterSurface::Tick(float DeltaSeconds)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, SurfaceTick);
	Super::Tick(DeltaSeconds);
	if (!Runtime && !IsTemplate() && WaterBody && WaterBody->IsRegistered())
	{
		RebuildSurface();
	}
	if (GetRestGeometry())
	{
		Runtime->AdvanceGusts(GetActorLocation(), Runtime->bFreeze ? 0.f : DeltaSeconds, Coast && Coast->bLocalWind);
		UpdateWater(DeltaSeconds);
		// Scene rendering must stay outside the per-eye post-process callback.
		if (RegisteredVolumeWorld.IsValid())
		{
			Runtime->BedProbe.Tick(*this, SurfaceInstance, SubmergedInstance);
			Runtime->Reflection.Tick(*this, SurfaceInstance);
		}
	}
}

namespace DreamWater::Surface
{
	// Bound the view ray by a sheet's exact sides, or by the local bank segments and the remaining
	// length along a river. Use eye-relative plane distances to preserve precision far from the origin.
	static void PushBounds(UMaterialInstanceDynamic& Material, const DreamWaterMesh::FGeometry& Mesh,
		const FTransform& Transform, FVector At, double AboveBed)
	{
		const FVector2D Local(Transform.InverseTransformPosition(At));
		FIntPoint Cell;
		double Height, Edge;
		FVector2D Flow;
		const bool bFound = DreamWaterMesh::Sample(Mesh, Local, Height, Flow, Edge, &Cell);
		const int32 First = Mesh.bRiver && bFound ? Cell.X : 0;
		const int32 Last = Mesh.bRiver && bFound ? Cell.X + 1 : Mesh.Rows.Num() - 1;
		const DreamWaterMesh::FRow& A = Mesh.Rows[First];
		const DreamWaterMesh::FRow& B = Mesh.Rows[Last];
		auto XY = [&](const FVector& P) { return FVector2D(Transform.TransformPosition(P)) - FVector2D(At); };
		auto Plane = [&](FVector2D P, FVector2D Q)
		{
			const FVector2D Normal = FVector2D(Q.Y - P.Y, P.X - Q.X).GetSafeNormal();
			return FLinearColor(float(Normal.X), float(Normal.Y), float(FMath::Max(0.0, Normal | P)), float(AboveBed));
		};
		const FVector2D AL = XY(A.Point(-1.0)), AR = XY(A.Point(1.0));
		const FVector2D BL = XY(B.Point(-1.0)), BR = XY(B.Point(1.0));
		const FLinearColor Left = Plane(AL, BL), Right = Plane(BR, AR);
		FLinearColor Start = Plane(AR, AL), End = Plane(BL, BR);
		if (Mesh.bRiver)
		{
			// Extrapolate from the sampled cross section to the mouths along the centreline.
			// A straight chord to a far mouth could clip the near pool on a hairpin.
			const double Span = FMath::Max(0.001, B.Distance - A.Distance);
			const float WorldScale = float((XY(B.Center) - XY(A.Center)).Size() / Span);
			Start.B += float(A.Distance) * WorldScale;
			End.B += float(Mesh.Rows.Last().Distance - B.Distance) * WorldScale;
		}
		Material.SetVectorParameterValue(TEXT("ClipLeft"), Left);
		Material.SetVectorParameterValue(TEXT("ClipRight"), Right);
		Material.SetVectorParameterValue(TEXT("ClipStart"), Start);
		Material.SetVectorParameterValue(TEXT("ClipEnd"), End);
	}
}

FPostProcessVolumeProperties ADreamWaterSurface::GetProperties() const
{
	FPostProcessVolumeProperties Properties{};
	Properties.Priority = 35.f;
	Properties.BlendRadius = 0.f;
	Properties.BlendWeight = 1.f;
	Properties.bIsEnabled = bUnderwater && !IsHidden() && IsValid(SubmergedInstance.Get()) && GetRestGeometry()
		&& IsValid(SurfaceMesh.Get()) && SurfaceMesh->IsRegistered() && SurfaceMesh->IsVisible();
	Properties.bIsUnbound = false;
	Properties.Settings = &ImmersionSettings;
	return Properties;
}

void ADreamWaterSurface::OverrideBlendableSettings(FSceneView& View, float Weight) const
{
	// EncompassesPoint and this callback run consecutively on the game thread for each eye.
	// Carry only numeric data to the render thread, never a reference to this actor or its MID.
	if (Runtime && Weight > 0.f && Runtime->Lens.Plane.W > 0.f)
	{
		View.FinalPostProcessSettings.BlendableManager.PushBlendableData(Weight, Runtime->Lens);
		DreamWater::Lens::Mark(View, *this);
		if (bSceneReflections && bUnderwater && IsInGameThread() && DreamWorld::IsWatchingView(View))
		{
			Runtime->BedProbe.Schedule.Request(View.ViewMatrices.GetViewOrigin(), Runtime->BedLevel,
				Runtime->Lens.Plane.Z, View.PlayerIndex, GFrameCounter);
		}
	}
}

bool ADreamWaterSurface::EncompassesPoint(FVector Point, float SphereRadius, float* OutDistanceToPoint)
{
	// The engine queries the volume for each eye, then copies the material parameters into that view's own MID.
	// The local tangent plane supplies the slope of a river rather than the single height at its origin.
	if (OutDistanceToPoint) { *OutDistanceToPoint = FLT_MAX; }
	// Only running immersion volumes can compete. The gameplay query also counts invisible
	// bodies, and intentionally returns the nearest surface even below its bed.
	auto Column = [Point, SphereRadius](const ADreamWaterSurface& Sheet, FDreamWaterHydroSample& H, float& Margin)
	{
		if (!Sheet.GetProperties().bIsEnabled || !Sheet.QueryWetColumn(Point, H))
		{
			return false;
		}
		Margin = Sheet.Runtime->Amplitude * 1.5f + 48.f + (Sheet.Coast && Sheet.Coast->bLocalWind ? 54.f : 0.f);
		if (Sheet.Coast && Sheet.Coast->bOcean) { Margin += Sheet.Coast->SwellHeight * 2.f; }
		return Point.Z >= H.BottomHeight - SphereRadius && Point.Z <= H.RestHeight + Margin + SphereRadius;
	};
	FDreamWaterHydroSample H;
	float Margin;
	if (!Column(*this, H, Margin)) { return false; }
	double Base, Edge;
	FVector2D Flow;
	if (!QueryRestSurface(Point, Base, Flow, Edge)) { return false; }
	const double Level = Base + WaterBody->GetLevelOffset();
	if (const UWorld* World = RegisteredVolumeWorld.Get())
	{
		// A wet eye takes precedence over the margin above another sheet. Within either
		// group use the nearest surface, then the first volume in the same world order.
		const bool bInside = Point.Z >= H.BottomHeight && Point.Z <= H.RestHeight;
		const double Distance = FMath::Abs(Point.Z - H.RestHeight);
		bool bEarlier = true;
		for (IInterface_PostProcessVolume& Volume : World->GetPostProcessVolumeIterator())
		{
			const ADreamWaterSurface* Other = Cast<ADreamWaterSurface>(&Volume);
			if (Other == this) { bEarlier = false; continue; }
			FDreamWaterHydroSample OtherColumn;
			float OtherMargin;
			if (!Other || !Column(*Other, OtherColumn, OtherMargin)) { continue; }
			const bool bOtherInside = Point.Z >= OtherColumn.BottomHeight && Point.Z <= OtherColumn.RestHeight;
			if (bInside != bOtherInside)
			{
				if (bOtherInside) { return false; }
				continue;
			}
			const double OtherDistance = FMath::Abs(Point.Z - OtherColumn.RestHeight);
			if (OtherDistance < Distance || (OtherDistance == Distance && bEarlier)) { return false; }
		}
	}
	const FVector2D Slope = DreamWater::Surface::RestSlope(*this, Point, Base);
	SubmergedInstance->SetVectorParameterValue(TEXT("EyePlane"), FLinearColor(float(Level), float(Slope.X), float(Slope.Y), float(Edge)));

	// At the near clip plane a millimetre of height error can shift the waterline by ten pixels.
	// Cache the actual interpolated vertex offsets around each eye only during a crossing.
	const float Reach = 16.f;
	const bool bNear = FMath::Abs(Point.Z - H.RestHeight) <= Margin + 2.f;
	const FTransform& Transform = GetActorTransform();
	const FVector Reference(Point.X, Point.Y, WaterBody->bMoveOwner ? Level : Base);
	DreamWater::Surface::PushBounds(*SubmergedInstance, Runtime->Geometry, Transform, Reference, Point.Z - H.BottomHeight);
	auto Offset = [&](float X, float Y)
	{
		const FVector At(Point.X + X, Point.Y + Y, Level + X * Slope.X + Y * Slope.Y);
		return RenderedOffset(At);
	};
	auto Row = [&](float Y)
	{
		return bNear ? FLinearColor(Offset(-Reach, Y), Offset(0, Y), Offset(Reach, Y), 1.f / Reach) : FLinearColor::Transparent;
	};
	const FLinearColor Low = Row(-Reach), Middle = Row(0), High = Row(Reach);
	SubmergedInstance->SetVectorParameterValue(TEXT("LensLow"), Low);
	SubmergedInstance->SetVectorParameterValue(TEXT("LensMiddle"), Middle);
	SubmergedInstance->SetVectorParameterValue(TEXT("LensHigh"), High);
	Runtime->BedLevel = H.RestHeight;
	Runtime->Lens.Plane = FVector4f(float(Slope.X) + (Middle.B - Middle.R) / (2.f * Reach),
		float(Slope.Y) + (High.G - Low.G) / (2.f * Reach), bNear ? float(Level - Point.Z) + Middle.G : float(H.RestHeight - Point.Z), 1.f);
	if (OutDistanceToPoint) { *OutDistanceToPoint = 0.f; }
	return true;
}
