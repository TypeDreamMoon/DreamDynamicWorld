// Copyright DreamMoon. All Rights Reserved.

#include "DreamPlantField.h"
#include "DreamPlantHlsl.h"
#include "DreamPlantPatch.h"
#include "DreamSurfaceModule.h"
#include "DreamSurfaceInteraction.h"
#include "DreamSurfaceSettings.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWeather.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWindPassThroughComponent.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldSubsystem.h"
#include "DreamWorldTestVariables.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"
#include "StaticMeshResources.h"
#include "TextureResource.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSurface::PlantTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	constexpr float Dt = 1.0f / 30.0f;
	const FVector Root(6.25, 6.25, 0.);
	const FVector Travel(200., 0., 0.);

	struct FWorld
	{
		DreamWorld::Tests::FScopedVariables Variables;
		UWorld* World = nullptr;
		UDreamSurfaceSubsystem* Surface = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamWindSubsystem* Wind = nullptr;

		FWorld()
		{
			Variables.Set(TEXT("r.DreamSurface.Plants"), 1);
			Variables.Set(TEXT("r.DreamSurface.Quality"), 3);
			Variables.Set(TEXT("DreamWind.Enable"), 0);
			Variables.Set(TEXT("DreamWind.Volume"), 0);
			Variables.Set(TEXT("DreamWind.RuntimeTerrain"), 0);
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (World)
			{
				Surface = World->GetSubsystem<UDreamSurfaceSubsystem>();
				Clock = World->GetSubsystem<UDreamWorldSubsystem>();
				Wind = World->GetSubsystem<UDreamWindSubsystem>();
				if (Clock)
				{
					Clock->ReportView(FVector::ZeroVector, FRotator::ZeroRotator, true);
				}
				if (Wind)
				{
					Wind->Tick(Dt);
				}
			}
		}

		~FWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}

		void Step()
		{
			Surface->ReportStep(Root, Travel, 24.0f, 1.0f, true, true);
		}

		FLinearColor At(const FSoftObjectPath& Target, FVector Position = Root, bool bPrevious = false)
		{
			UTextureRenderTarget2D* RT = Cast<UTextureRenderTarget2D>(Target.TryLoad());
			if (RT && RT->GameThread_GetRenderTargetResource())
			{
				using namespace DreamSurface::Plants;
				const FVector Focus = Clock->GetFocusLocation();
				const int32 X = FMath::FloorToInt(Position.X / Texel) - FMath::FloorToInt(Focus.X / Texel) + Size / 2;
				const int32 Y = FMath::FloorToInt(Position.Y / Texel) - FMath::FloorToInt(Focus.Y / Texel) + Size / 2 + (bPrevious ? Size : 0);
				TArray<FLinearColor> Pixels;
				if (X >= 0 && X < Size && Y >= 0 && Y < 2 * Size
					&& RT->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels, FReadSurfaceDataFlags(RCM_MinMax), FIntRect(X, Y, X+1, Y+1))
					&& !Pixels.IsEmpty())
				{
					return Pixels[0];
				}
			}
			return FLinearColor(100.0f, 100.0f, 100.0f, 100.0f);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamPlantSpringTest, "DreamSurface.Plants.Spring", DreamSurface::PlantTests::Flags)
bool FDreamPlantSpringTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	using namespace DreamSurface::Plants;
	auto Run = [](int32 Hz)
	{
		float4 Motion(0.0f);
		const float4 C = ToHlsl(Spring(8.6f, 0.224f, 1.0f / Hz));
		for (int32 I = 0; I < Hz / 2; ++I)
		{
			Motion = DPL_Step(Motion, float2(0.56f, -0.4f), C);
		}
		return Motion;
	};
	const float4 A = Run(30), B = Run(144);
	TestNearlyEqual(TEXT("same pose at 30 and 144 Hz"), A.x, B.x, 0.00002f);
	TestNearlyEqual(TEXT("same angular velocity at 30 and 144 Hz"), A.w, B.w, 0.0001f);
	TestTrue(TEXT("the tall spring overshoots"), A.x > 0.56f && A.y < -0.4f);
	float4 Release(1.11f, 0.0f, 0.0f, 0.0f);
	const float4 C = ToHlsl(Spring(8.6f, 0.224f, 1.0f / 30.0f));
	for (int32 I = 0; I < 12; ++I)
	{
		Release = DPL_Step(Release, float2(0.0f), C);
	}
	TestTrue(TEXT("a visible reversal after parting"), Release.x < -0.3f);
	for (int32 I = 0; I < 120; ++I)
	{
		Release = DPL_Step(Release, float2(0.0f), C);
	}
	TestTrue(TEXT("motion settles"), FMath::Abs(Release.x) < 0.001f && FMath::Abs(Release.z) < 0.005f);
	const float4 Stop = DPL_Step(float4(1.5f, 0.0f, 5.0f, 0.0f), float2(1.52f, 0.0f), C);
	TestTrue(TEXT("no energy into the stop"), Stop.x <= 1.521f && Stop.z <= 0.001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamPlantLayTest, "DreamSurface.Plants.Lay", DreamSurface::PlantTests::Flags)
bool FDreamPlantLayTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	const float2 Down(1.0f, 0.0f);
	float2 Lay = DPL_Press(Down, float3(-1.0f, 0.0f, 0.98f), 0.99f);
	TestTrue(TEXT("retracing the path does not raise pressed grass"), Lay.x > 0.98f);
	Lay = DPL_Press(Lay, float3(0.0f, 1.0f, 0.12f), 0.99f);
	TestTrue(TEXT("a weaker press keeps the depth but turns the tip"), length(Lay) > 0.97f && Lay.y > 0.0f);
	TestTrue(TEXT("recovered grass can change direction"), DPL_Press(Down * 0.2f, float3(-1.0f, 0.0f, 1.0f), 0.99f).x < -0.9f);
	Lay = Down;
	const float Keep = FMath::Exp(-1.0f / (120.0f * 600.0f));
	for (int32 I = 0; I < 120 * 60; ++I)
	{
		Lay = DPL_Press(Lay, float3(0.0f), Keep);
	}
	TestNearlyEqual(TEXT("even a ten-minute recovery makes progress at 120 Hz"), Lay.x, FMath::Exp(-0.1f), 0.001f);
	const float2 Cross(0.0f, 0.65f);
	TestTrue(TEXT("little wind across flattened blades"), DPL_Target(Cross, Down, 1.0f).y < 0.05f);
	const float3 P(0.0f, 0.0f, 10.0f);
	const float4 Start(-70.0f, 0.0f, 10.0f, 12.0f), End(70.0f, 0.0f, 10.0f, 0.8f);
	TestNearlyEqual(TEXT("a prone torso presses the middle too"), DPL_Hit(P, Start, End, Cross, 14.0f, 1.0f).z, 0.8f, 0.001f);
	TestEqual(TEXT("no influence under a bridge"), DPL_Hit(P, Start + float4(0.0f, 0.0f, 400.0f, 0.0f),
		End + float4(0.0f, 0.0f, 400.0f, 0.0f), Cross, 14.0f, 1.0f).z, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamPlantReportsTest, "DreamSurface.Plants.Reporting", DreamSurface::PlantTests::Flags)
bool FDreamPlantReportsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::PlantTests;
	FWorld W;
	if (!W.Clock || !TestNotNull(TEXT("surface"), W.Surface))
	{
		return false;
	}
	const FVector Bridge = Root + FVector(0., 0., 600.);
	W.Surface->ReportStep(Bridge, Travel, 24.f, 1.f, true, true);
	TestEqual(TEXT("the ground still gets the step"), W.Surface->TakePendingStamps().Num(), 2);
	TestEqual(TEXT("the lower layer does not"), W.Surface->GetPendingPlantCount(), 0);
	const FVector Lower = Root - FVector(0., 0., UDreamSurfaceSettings::Get()->PlantHeightRange + 8.);
	W.Surface->ReportStep(Lower, Travel, 24.f, 1.f, true, true);
	TestEqual(TEXT("only the sole decides which storey receives the footfall"), W.Surface->GetPendingPlantCount(), 0);
	W.Surface->TakePendingStamps();
	AActor* Walker = W.World->SpawnActor<AActor>();
	UDreamSurfaceInteractionComponent* Foot = NewObject<UDreamSurfaceInteractionComponent>(Walker);
	Walker->SetRootComponent(Foot);
	Foot->RegisterComponent();
	Foot->bTraceGround = false;
	Foot->SetWorldLocation(Root);
	Foot->PrintNow();
	TestEqual(TEXT("one component call, one print"), W.Surface->GetPendingStamps().Num(), 2);
	TestEqual(TEXT("one component call, one pressure"), W.Surface->GetPendingPlantCount(), 1);
	W.Clock->Tick(Dt);
	TestEqual(TEXT("only this tick's contacts"), W.Surface->GetPendingPlantCount(), 0);
	Foot->TickComponent(Dt, LEVELTICK_All, &Foot->PrimaryComponentTick);
	TestEqual(TEXT("at rest keeps vegetation apart"), W.Surface->GetPendingPlantCount(), 1);
	TestEqual(TEXT("at rest no new footstep"), Foot->GetPrintCount(), 1);
	W.Variables.Set(TEXT("r.DreamSurface.Quality"), 0);
	W.Clock->Tick(Dt);
	W.Step();
	TestFalse(TEXT("low quality uses only the wind"), W.Surface->WantsPlantMotion());
	TestEqual(TEXT("no stale contacts"), W.Surface->GetPendingPlantCount(), 0);
	W.Variables.Set(TEXT("r.DreamSurface.Quality"), 3);
	W.Variables.Set(TEXT("r.DreamSurface.Plants"), 0);
	TestFalse(TEXT("independent off switch"), W.Surface->WantsPlantMotion());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamPlantGpuTest, "DreamSurface.Plants.GpuField", DreamSurface::PlantTests::Flags)
bool FDreamPlantGpuTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::PlantTests;
	using namespace DreamSurface::Plants;
	using namespace DreamWind::Hlsl;
	if (!FApp::CanEverRender() || GUsingNullRHI)
	{
		AddInfo(TEXT("No RHI: skipped (run it in an editor that renders)."));
		return true;
	}
	FWorld W;
	if (!W.Clock || !W.Wind || !TestNotNull(TEXT("surface"), W.Surface))
	{
		return false;
	}
	UDreamSurfaceSettings* Settings = GetMutableDefault<UDreamSurfaceSettings>();
	TGuardValue<bool> GroundMode(Settings->bFollowPlantGround, false);
	TGuardValue<float> Ground(Settings->PlantGroundZ, 0.0f);
	TGuardValue<float> Recovery(Settings->PlantRecovery, 600.0f);
	const FSoftObjectPath Low = Settings->PlantLowTexture;
	const FSoftObjectPath Tall = Settings->PlantTallTexture;
	W.Step();
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	if (!TestTrue(TEXT("both fields drawn even with no weather actor"), W.Surface->GetPlantDrawCount() > 0))
	{
		return false;
	}
	const FLinearColor A = W.At(Low);
	const FLinearColor B = W.At(Tall);
	const float4 Rest(0.0f);
	const float4 Fast = ToHlsl(Spring(Settings->PlantLowFrequency, Settings->PlantLowDamping, Dt));
	const float4 Slow = ToHlsl(Spring(Settings->PlantTallFrequency, Settings->PlantTallDamping, Dt));
	const float4 ExpectedA = DPL_Step(Rest, float2(1.38f, 0.0f), Fast);
	const float4 ExpectedB = DPL_Step(Rest, float2(1.11f, 0.0f), Slow);
	AddInfo(FString::Printf(TEXT("GPU low %.5f / %.5f tall %.5f / %.5f, CPU %.5f / %.5f and %.5f / %.5f"),
		A.R, A.B, B.R, B.B, ExpectedA.x, ExpectedA.z, ExpectedB.x, ExpectedB.z));
	TestNearlyEqual(TEXT("low pose matches CPU"), A.R, ExpectedA.x, 0.001f);
	TestNearlyEqual(TEXT("low velocity matches CPU"), A.B, ExpectedA.z, 0.02f);
	TestNearlyEqual(TEXT("tall pose matches CPU"), B.R, ExpectedB.x, 0.001f);
	TestNearlyEqual(TEXT("tall velocity matches CPU"), B.B, ExpectedB.z, 0.02f);
	TestTrue(TEXT("new cells have no false motion"), W.At(Low, Root, true).Equals(A, 0.001f));
	W.Surface->PushPlantCapsule(Root, Root + FVector(0., 0., 60.), Travel, 24.0f, 1.0f);
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	const FLinearColor Next = W.At(Tall);
	TestTrue(TEXT("previous frame survives"), W.At(Tall, Root, true).Equals(B, 0.003f));
	TestTrue(TEXT("still moving toward the held target"), Next.R > B.R + 0.06f);

	// Cross both ring seams in a single move, then reverse. The old address for a
	// pressure close to the departing edge becomes a fresh cell on the opposite side.
	const FVector Edge = Root + FVector(-3187.5, 0., 0.);
	W.Surface->ReportStep(Edge, Travel, 24.f, 1.f, true, false);
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	TestTrue(TEXT("mark at departing edge"), W.At(Low, Edge).R > 0.1f);
	const FLinearColor Before = W.At(Low);
	const int32 Focus = W.Clock->PushViewFocus(FVector(75., -87.5, 0.), 50);
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	TestTrue(TEXT("old pose stays at its world position"), W.At(Low, Root, true).Equals(Before, 0.01f));
	TestTrue(TEXT("newly exposed strip is clear"), FMath::Abs(W.At(Low, Edge + FVector(Extent, 0., 0.)).R) < 0.001f);
	W.Clock->PopViewFocus(Focus);
	for (int32 I = 0; I < 10; ++I)
	{
		W.Clock->Tick(Dt);
	}
	FlushRenderingCommands();
	TestTrue(TEXT("no ghost at the original edge"), FMath::Abs(W.At(Low, Edge).R) < 0.001f);
	TestTrue(TEXT("released reeds swing past rest"), W.At(Tall).R < -0.01f);
	TestTrue(TEXT("grass remains flattened"), W.At(Low).R > 1.1f);

	// Releasing after a sustained contact gives a second independent check of state history.
	for (int32 I = 0; I < 48; ++I)
	{
		W.Surface->PushPlantCapsule(Root, Root + FVector(0., 0., 60.), Travel, 24.0f, 1.0f);
		W.Clock->Tick(Dt);
	}
	FlushRenderingCommands();
	const FLinearColor Held = W.At(Tall);
	TestTrue(TEXT("a stationary body keeps an opening without shaking"), Held.R > 0.99f && FMath::Abs(Held.B) < 0.5f);
	Settings->PlantGroundZ = 500.0f;
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	TestTrue(TEXT("a change of storey clears the previous lay"), FMath::Abs(W.At(Low).R) < 0.001f);
	Settings->PlantGroundZ = 0.0f;
	W.Step();
	W.Clock->Tick(Dt);
	const int32 Far = W.Clock->PushViewFocus(FVector(3. * Extent, 3. * Extent, 0.), 50);
	W.Clock->Tick(Dt);
	W.Clock->PopViewFocus(Far);
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	TestTrue(TEXT("teleport clears both axes"), FMath::Abs(W.At(Low).R) < 0.001f);

	// Stop with a real print in the field. Restart without scrolling or changing floors.
	W.Step();
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	const uint32 BeforeStop = W.Surface->GetPlantDrawCount();
	TestTrue(TEXT("the press was drawn before stopping"), W.At(Low).R > 0.1f);
	W.Variables.Set(TEXT("r.DreamSurface.Plants"), 0);
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	TestEqual(TEXT("the disabled field did not draw"), W.Surface->GetPlantDrawCount(), BeforeStop);
	W.Variables.Set(TEXT("r.DreamSurface.Plants"), 1);
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	TestEqual(TEXT("one dispatch after resuming"), W.Surface->GetPlantDrawCount(), BeforeStop + 1u);
	for (const FSoftObjectPath& Field : { Low, Tall })
	{
		TestTrue(TEXT("no stale displacement or angular velocity after resuming"), W.At(Field).Equals(FLinearColor::Transparent, 0.001f));
		TestTrue(TEXT("no velocity history from before the stop"), W.At(Field, Root, true).Equals(FLinearColor::Transparent, 0.001f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamPlantPatchTest, "DreamSurface.Plants.Patch", DreamSurface::PlantTests::Flags)
bool FDreamPlantPatchTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::PlantTests;
	FWorld W;
	if (!W.Clock || !TestNotNull(TEXT("surface"), W.Surface))
	{
		return false;
	}
	W.Variables.Set(TEXT("r.DreamSurface.Plants"), -1);
	UDreamSurfaceSettings* Settings = GetMutableDefault<UDreamSurfaceSettings>();
	TGuardValue<bool> Enable(Settings->bPlantInteraction, false);
	TGuardValue<bool> GroundMode(Settings->bFollowPlantGround, false);
	TGuardValue<float> Ground(Settings->PlantGroundZ, 0.0f);
	TestFalse(TEXT("no field until requested"), W.Surface->WantsPlantMotion());
	ADreamPlantPatch* Patch = W.World->SpawnActor<ADreamPlantPatch>();
	if (!Patch || !TestEqual(TEXT("five beds"), Patch->Beds.Num(), 5))
	{
		return false;
	}
	Patch->Rebuild();
	TestTrue(TEXT("a patch opts in"), W.Surface->WantsPlantMotion());
	TestTrue(TEXT("canopy is transparent to the terrain capture"), UDreamWindPassThroughComponent::IsPassThrough(Patch));
	const int32 Counts[] = { 2508, 24, 84, 7, 160 };
	FTransform First[5];
	for (int32 I = 0; I < Patch->Beds.Num(); ++I)
	{
		const auto* Part = Patch->Beds[I].Get();
		TestEqual(TEXT("instance count"), Part->GetInstanceCount(), Counts[I]);
		TestTrue(TEXT("all meshes and the plant material are present"), Part->GetStaticMesh() && Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0)));
		Part->GetInstanceTransform(0, First[I]);
	}
	if (FApp::CanEverRender() && !GUsingNullRHI)
	{
		UInstancedStaticMeshComponent* Grass = Patch->Beds[0];
		const FStaticMeshRenderData* Mesh = Grass->GetStaticMesh() ? Grass->GetStaticMesh()->GetRenderData() : nullptr;
		if (TestTrue(TEXT("reference grass is built"), Mesh && Mesh->LODResources.Num() > 0))
		{
			const FStaticMeshVertexBuffer& V = Mesh->LODResources[0].VertexBuffers.StaticMeshVertexBuffer;
			if (TestTrue(TEXT("the cluster stores each blade's root"), V.GetNumTexCoords() >= 2))
			{
				TArray<FVector2f> Roots;
				for (uint32 I = 0; I < V.GetNumVertices(); ++I)
				{
					Roots.AddUnique(V.GetVertexUV(I, 1));
				}
				TestEqual(TEXT("nine distinct blade pivots survive the mesh build"), Roots.Num(), 9);
			}
		}
		TestTrue(TEXT("short plants use the tighter shadow bounds"), Grass->GetMaterial(0)
			&& Grass->GetMaterial(0)->GetMaxWorldPositionOffsetDisplacement() == 108.f);
		const auto* ReedMaterial = Patch->Beds[2]->GetMaterial(0);
		TestTrue(TEXT("bounds cover the fully bent tallest reed"), ReedMaterial && ReedMaterial->GetMaxWorldPositionOffsetDisplacement() >= 240.f);
	}
	Patch->bToon = true;
	Patch->Rebuild();
	for (int32 I = 0; I < Patch->Beds.Num(); ++I)
	{
		FTransform T;
		TestTrue(TEXT("switching the palette preserves the geometry"), Patch->Beds[I]->GetInstanceTransform(0, T) && T.Equals(First[I]));
	}
	const FVector Leaf = First[4].GetLocation();
	const FVector Sole(Leaf.X, Leaf.Y, 0.);
	const FVector Shin = Sole + FVector(0., 0., 40.);
	W.Surface->PushPlantCapsule(Sole, Shin, FVector::ZeroVector, 20.f, 1.f, true);
	TestEqual(TEXT("a hold does not kick a leaf"), Patch->GetAirborneCount(), 0);
	W.Surface->ReportStep(Sole, Travel, 24.f, 1.f, true, true);
	const int32 Kicked = Patch->GetAirborneCount();
	TestTrue(TEXT("only nearby leaves leave the ground"), Kicked > 0 && Kicked <= 8);
	Patch->Tick(Dt);
	FTransform Flying;
	Patch->Beds[4]->GetInstanceTransform(0, Flying);
	TestTrue(TEXT("the leaf rises with a spin"), Flying.GetLocation().Z > 4. && !Flying.GetRotation().Equals(First[4].GetRotation()));
	for (int32 I = 0; I < 60; ++I)
	{
		W.Surface->PushPlantCapsule(Sole, Shin, FVector::ZeroVector, 20.f, 1.f, true);
		Patch->Tick(Dt);
	}
	FTransform Landed;
	Patch->Beds[4]->GetInstanceTransform(0, Landed);
	AddInfo(FString::Printf(TEXT("Kicked %d leaves. Sample altitude %.2f to %.2f to %.2f cm"),
		Kicked, Leaf.Z, Flying.GetLocation().Z, Landed.GetLocation().Z));
	TestTrue(TEXT("rest and no second launch"), Patch->GetAirborneCount() == 0
		&& !Patch->IsActorTickEnabled() && FMath::IsNearlyEqual(Landed.GetLocation().Z, Leaf.Z, 0.01));
	TestEqual(TEXT("just one trail"), W.Surface->GetPendingStamps().Num(), 2);
	Patch->UnregisterAllComponents();
	TestFalse(TEXT("last patch releases the field"), W.Surface->WantsPlantMotion());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamPlantAirTest, "DreamSurface.Plants.GpuAirAndMist", DreamSurface::PlantTests::Flags)
bool FDreamPlantAirTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::PlantTests;
	using namespace DreamSurface::Names;
	if (!FApp::CanEverRender() || GUsingNullRHI)
	{
		AddInfo(TEXT("No RHI: skipped (run it in an editor that renders)."));
		return true;
	}
	FWorld W;
	if (!W.Clock || !W.Wind || !TestNotNull(TEXT("surface"), W.Surface))
	{
		return false;
	}
	UDreamSurfaceSettings* Settings = GetMutableDefault<UDreamSurfaceSettings>();
	TGuardValue<bool> GroundMode(Settings->bFollowPlantGround, false);
	TGuardValue<float> Ground(Settings->PlantGroundZ, 0.0f);
	TGuardValue<float> Mist(Settings->PlantMistResponse, 1.0f);
	TGuardValue<float> Blast(Settings->PlantBlastResponse, 1.0f);
	W.Variables.Set(TEXT("DreamWind.Enable"), 1);
	FDreamWindGlobalWind Calm;
	Calm.Speed = Calm.GustStrength = Calm.TurbulenceStrength = 0.f;
	W.Wind->SetGlobalWind(Calm);
	W.Wind->AddExplosion(Root, 240.f, 2700.f, 0.28f);
	W.Wind->Tick(Dt);
	W.Clock->Tick(Dt);
	FlushRenderingCommands();
	const float Left = W.At(Settings->PlantLowTexture, Root - FVector(75., 0., 0.)).R;
	const float Right = W.At(Settings->PlantLowTexture, Root + FVector(75., 0., 0.)).R;
	const float Beyond = W.At(Settings->PlantLowTexture, Root + FVector(375., 0., 0.)).R;
	AddInfo(FString::Printf(TEXT("Radial wind opposite sides %.5f / %.5f, outside %.5f rad"), Left, Right, Beyond));
	TestTrue(TEXT("a radial wind source flattens grass away from the centre"), Left < -0.1f && Right > 0.1f && FMath::Abs(Beyond) < 0.002f);

	auto* Collection = W.Clock->GetParameterCollection();
	const UMaterialParameterCollectionInstance* MPC = Collection ? W.World->GetParameterCollectionInstance(Collection) : nullptr;
	if (!TestNotNull(TEXT("shared parameter collection"), MPC))
	{
		return false;
	}
	const auto Read = [MPC](FName Name)
	{
		FLinearColor V = FLinearColor::Transparent;
		MPC->GetVectorParameterValue(Name, V);
		return V;
	};
	TestEqual(TEXT("air alone makes no foot wake"), Read(MPC_PlantMotion).A, 0.f);
	W.Step();
	W.Clock->Tick(Dt);
	const float First = Read(MPC_PlantWakeX).R;
	TestTrue(TEXT("single step clears the local mist"), Read(MPC_PlantMotion).A == 1.f && Read(MPC_PlantWakeWeight).R > 0.9f
		&& FMath::Abs(First - Root.X) < 0.1);
	for (int32 I = 0; I < 12; ++I)
	{
		W.Surface->PushPlantCapsule(Root, Root + FVector(0., 0., 40.), FVector::ZeroVector, 20.f, 1.f, true);
		W.Clock->Tick(Dt);
	}
	const float Weight = Read(MPC_PlantWakeWeight).R;
	TestTrue(TEXT("wake drifts and thins"), Read(MPC_PlantWakeX).R > First && Weight > 0.f && Weight < 0.9f);
	for (int32 I = 0; I < 24; ++I)
	{
		W.Clock->Tick(Dt);
	}
	TestEqual(TEXT("mist returns while standing"), Read(MPC_PlantMotion).A, 0.f);
	for (int32 I = 0; I < 9; ++I)
	{
		W.Surface->Stamp(Root + FVector(I * 50., 0., 0.));
	}
	W.Clock->Tick(Dt);
	TestEqual(TEXT("bounded to four wakes"), Read(MPC_PlantMotion).A, 4.f);
	Settings->PlantGroundZ = 300.f;
	W.Step();
	W.Clock->Tick(Dt);
	TestEqual(TEXT("changing floors removes the wake"), Read(MPC_PlantMotion).A, 0.f);
	Settings->PlantGroundZ = 0.f;
	Settings->PlantMistResponse = 0.f;
	W.Step();
	W.Clock->Tick(Dt);
	TestEqual(TEXT("mist response separately disabled"), Read(MPC_PlantMotion).A, 0.f);
	W.Variables.Set(TEXT("r.DreamSurface.Plants"), 0);
	W.Clock->Tick(Dt);
	TestTrue(TEXT("wind fallback without a residual wake"), Read(MPC_PlantMotion) == FLinearColor::Transparent && Read(MPC_PlantMap).B == 0.f);
	W.Surface->RequestPlantMotion(W.World);
	W.Wind->SetWindTime(35.0f);
	W.Clock->Tick(Dt);
	const FLinearColor Start = Read(MPC_PlantMap);
	W.Wind->SetWindTime(35.2f);
	W.Clock->Tick(Dt);
	const FLinearColor Moved = Read(MPC_PlantMap);
	TestTrue(TEXT("wind-only velocity uses actual previous wind time"), Start.R == 35.f && Start.G == Start.R
		&& Moved.R == 35.2f && Moved.G == 35.f && Moved.B == 0.f && Moved.A == 1.f);
	W.Clock->Tick(Dt);
	TestTrue(TEXT("a stopped wind clock has no residual velocity"), Read(MPC_PlantMap).G == Moved.R && Read(MPC_PlantMotion).A == 0.f);
	W.Wind->SetWindTime(3.0f);
	W.Clock->Tick(Dt);
	TestTrue(TEXT("a wind time rewind starts with no velocity"), Read(MPC_PlantMap).G == 3.f && !W.Surface->WantsPlantMotion());
	W.Surface->RequestPlantMotion(W.World, false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamPlantWaterTest, "DreamSurface.Plants.GpuRipple", DreamSurface::PlantTests::Flags)
bool FDreamPlantWaterTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::PlantTests;
	using namespace DreamWeather::Tags;
	if (!FApp::CanEverRender() || GUsingNullRHI)
	{
		AddInfo(TEXT("No RHI: skipped (run it in an editor that renders)."));
		return true;
	}
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	TGuardValue<bool> GroundMode(S->bFollowPlantGround, false);
	TGuardValue<float> Ground(S->PlantGroundZ, 0.0f);
	TGuardValue<float> Wave(S->PlantWaveResponse, 1.0f);
	// Zero strength still excites a ripple in the existing trail system, but never
	// presses a blade. This isolates the wave response from the footprint.
	const auto Trial = [this, S](float Rain, float Temperature, float Floor)
	{
		FWorld W;
		if (!W.Clock || !W.Wind || !TestNotNull(TEXT("surface"), W.Surface))
		{
			return 100.f;
		}
		ADreamWeather* Actor = W.World->SpawnActor<ADreamWeather>();
		UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>(Actor);
		UDreamWeatherPreset* Preset = NewObject<UDreamWeatherPreset>(Fixed);
		Preset->Channels.Add(Channel_CloudCoverage, 1.f);
		Preset->Channels.Add(Channel_Precipitation, Rain);
		Preset->Channels.Add(Channel_Temperature, Temperature);
		Fixed->Preset = Preset;
		Actor->Selector = Fixed;
		FDreamWorldClockConfig Config;
		Config.StartTime = FDateTime(2026, 6, 21, 0, 0, 0);
		Config.bAnimate = false;
		W.Clock->ApplyClockConfig(Config, true);
		W.Clock->SetDateTime(FDateTime(2026, 6, 21, 12, 0, 0));
		for (int32 I = 0; I < 2 * FMath::Max(1, S->IntegrateSlices) + 2; ++I)
		{
			W.Clock->Tick(0.f);
		}
		FlushRenderingCommands();
		W.Surface->Stamp(Root + FVector(0., 0., Floor), 18.f, 0.f, false, true);
		TestEqual(TEXT("water excitation has no direct pressure"), W.Surface->GetPendingPlantCount(), 0);
		for (int32 I = 0; I < 4; ++I)
		{
			W.Clock->Tick(Dt);
		}
		FlushRenderingCommands();
		const FLinearColor A = W.At(S->PlantTallTexture, Root + FVector(12.5, 0., 0.));
		const FLinearColor B = W.At(S->PlantTallTexture, Root - FVector(12.5, 0., 0.));
		const FLinearColor C = W.At(S->PlantTallTexture, Root + FVector(600., 0., 0.));
		const FDreamSurfaceState& View = W.Surface->GetViewState();
		AddInfo(FString::Printf(TEXT("Water %.3f, frozen %.3f, height %.0f: opposite banks %.5f / %.5f, away %.5f rad"),
			View.Water, View.FrozenWater, Floor, A.R, B.R, C.R));
		TestTrue(TEXT("calm at a distance"), FMath::Abs(C.R) < 0.002f);
		if (Rain > 0.5f && Floor == 0.f && Temperature > 0.f && S->PlantWaveResponse > 0.f)
		{
			TestTrue(TEXT("opposite directions on opposite slopes"), A.R * B.R < -0.00001f);
		}
		return FMath::Max(FMath::Abs(A.R), FMath::Abs(B.R));
	};
	TestTrue(TEXT("water movement reaches reeds"), Trial(0.9f, 15.f, 0.f) > 0.005f);
	TestTrue(TEXT("dry ground leaves reeds alone"), Trial(0.f, 15.f, 0.f) < 0.002f);
	TestTrue(TEXT("frozen ground leaves reeds alone"), Trial(0.9f, -25.f, 0.f) < 0.002f);
	TestTrue(TEXT("water upstairs does not reach reeds below"), Trial(0.9f, 15.f, 500.f) < 0.002f);
	S->PlantWaveResponse = 0.f;
	TestTrue(TEXT("wave coupling can be turned off independently"), Trial(0.9f, 15.f, 0.f) < 0.002f);
	return true;
}

#endif
