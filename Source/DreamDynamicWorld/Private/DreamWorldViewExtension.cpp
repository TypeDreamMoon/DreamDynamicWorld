// Copyright DreamMoon. All Rights Reserved.

#include "DreamWorldViewExtension.h"
#include "DreamWorldSubsystem.h"
#include "DreamWorldViews.h"
#include "SceneView.h"

bool DreamWorld::IsWatchingView(const FSceneView& View)
{
	// (A planar reflection's view and a cube capture's are scene captures' too; each is named all the same.)
	return View.IsPerspectiveProjection()
		&& !View.bIsSceneCapture && !View.bIsSceneCaptureCube && !View.bIsReflectionCapture && !View.bIsPlanarReflection;
}

FDreamWorldViewExtension::FDreamWorldViewExtension(const FAutoRegister& AutoRegister, UWorld* InWorld, UDreamWorldSubsystem* InSubsystem)
	: FWorldSceneViewExtension(AutoRegister, InWorld)
	, Subsystem(InSubsystem)
{
}

void FDreamWorldViewExtension::SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView)
{
	// Game thread.
	if (!DreamWorld::IsWatchingView(InView))
	{
		return;
	}
	if (UDreamWorldSubsystem* Clock = Subsystem.Get())
	{
		Clock->ReportView(InView.ViewLocation, InView.ViewRotation, InView.bIsGameView);
	}
}
