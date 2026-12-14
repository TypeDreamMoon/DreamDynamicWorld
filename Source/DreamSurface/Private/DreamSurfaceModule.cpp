// Copyright DreamMoon. All Rights Reserved.

#include "DreamSurfaceModule.h"
#include "DreamWaterBody.h"
#include "DreamWindPassThroughComponent.h"
#include "DreamWorldParameters.h"
#include "GameFramework/Actor.h"

DEFINE_LOG_CATEGORY(LogDreamSurface);

namespace DreamSurface::Module
{
	const FName Owner(TEXT("DreamSurface"));
}

void FDreamSurfaceModule::StartupModule()
{
	using namespace DreamSurface::Names;
	const FLinearColor Off(0.0f, 0.0f, 0.0f, 0.0f);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_SurfaceNear, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_SurfaceFar, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_SurfaceView, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_SurfaceViewIce, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_SurfaceViewHail, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_SurfaceParams, FLinearColor(30.0f, 30.0f, 50.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_SurfaceTrails, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_PlantMap, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_PlantMotion, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_PlantWakeX, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_PlantWakeY, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_PlantWakeScale, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_PlantWakeWeight, Off);
	FDreamWorldParameters::RegisterVector(DreamSurface::Module::Owner, MPC_SurfaceOptics, FLinearColor(7.0f, 0.0f, 0.0f, 0.0f));
	// The wind's maps see the bed under a water body, not its surface: a flood is the water's level less the ground there,
	// and the surface would be no ground for it at all.
	WaterPassThrough = UDreamWindPassThroughComponent::AddRule([](const AActor& Actor) { return Actor.FindComponentByClass<UDreamWaterBodyComponent>() != nullptr; });
}

void FDreamSurfaceModule::ShutdownModule()
{
	UDreamWindPassThroughComponent::RemoveRule(WaterPassThrough);
	WaterPassThrough.Reset();
	FDreamWorldParameters::UnregisterOwner(DreamSurface::Module::Owner);
}

IMPLEMENT_MODULE(FDreamSurfaceModule, DreamSurface)
