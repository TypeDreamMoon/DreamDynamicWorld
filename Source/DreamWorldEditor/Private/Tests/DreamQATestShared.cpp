// Copyright DreamMoon. All Rights Reserved.

#include "DreamQATestShared.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "TextureResource.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamQA
{
	void WaitFrames(int32 Frames)
	{
		TSharedRef<uint64> Start = MakeShared<uint64>(0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Start, Frames]()
		{
			if (*Start == 0)
			{
				*Start = GFrameCounter;
			}
			return GFrameCounter - *Start >= uint64(Frames);
		}));
	}

	void Then(TFunction<void()> Step)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Step]() { Step(); return true; }));
	}

	void Finish(const TSharedRef<FRestore>& Restore)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]() { return !GEditor || GEditor->PlayWorld == nullptr; }));
		Then([Restore]()
		{
			FAutomationEditorCommonUtils::CreateNewMap();
			Restore->Restore();
		});
	}

	void EachFrame(int32 Frames, TFunction<void()> Step)
	{
		TSharedRef<int32> Done = MakeShared<int32>(0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Done, Frames, Step]()
		{
			Step();
			return ++(*Done) >= Frames;
		}));
	}

	FHdrPicture ReadHdr(UTextureRenderTarget2D* Target)
	{
		FHdrPicture P;
		FTextureRenderTargetResource* Resource = Target ? Target->GameThread_GetRenderTargetResource() : nullptr;
		if (Resource && Resource->ReadLinearColorPixels(P.Pixels))
		{
			P.Size = FIntPoint(Target->SizeX, Target->SizeY);
		}
		return P;
	}

	int32 CountChanged(const FHdrPicture& A, const FHdrPicture& B)
	{
		if (!A.IsValid() || !B.IsValid() || A.Size != B.Size)
		{
			return -1;
		}
		int32 Count = 0;
		for (int32 i = 0; i < A.Pixels.Num(); ++i)
		{
			Count += FMemory::Memcmp(&A.Pixels[i], &B.Pixels[i], 3 * sizeof(float)) != 0 ? 1 : 0;
		}
		return Count;
	}

	ASceneCapture2D* SpawnSkyCapture(UWorld* World, UTextureRenderTarget2D* Target, ESceneCaptureSource Source,
		const FRotator& Looks, float Fov)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASceneCapture2D* Capture = World->SpawnActor<ASceneCapture2D>(CameraAt, Looks, Params);
		USceneCaptureComponent2D* Component = Capture->GetCaptureComponent2D();
		Component->TextureTarget = Target;
		Component->CaptureSource = Source;
		Component->FOVAngle = Fov;
		Component->bCaptureEveryFrame = false;
		Component->bCaptureOnMovement = false;
		return Capture;
	}

	UTextureRenderTarget2D* MakeHdrTarget(FIntPoint Size)
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>();
		Target->InitCustomFormat(Size.X, Size.Y, PF_A32B32G32R32F, true);
		Target->UpdateResourceImmediate(true);
		return Target;
	}

	AActor* SpawnLamp(UWorld* World)
	{
		UMaterial* Material = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		Material->SetShadingModel(MSM_Unlit);
		UMaterialExpressionConstant3Vector* Light = NewObject<UMaterialExpressionConstant3Vector>(Material);
		Light->Constant = FLinearColor(2000.0f, 1900.0f, 1700.0f);
		Material->GetExpressionCollection().AddExpression(Light);
		Material->GetEditorOnlyData()->EmissiveColor.Expression = Light;
		Material->PostEditChange();
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		AStaticMeshActor* Lamp = World->SpawnActor<AStaticMeshActor>(CameraAt + FRotator(42.0, 220.0, 0.0).Vector() * 300.0, FRotator::ZeroRotator, Params);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		Lamp->GetStaticMeshComponent()->SetMaterial(0, Material);
		Lamp->SetActorScale3D(FVector(0.15));
		return Lamp;
	}

	void StartLampCapture(TWeakObjectPtr<ASceneCapture2D>& OutCapture, TStrongObjectPtr<UTextureRenderTarget2D>& OutTarget, UWorld* World, FIntPoint Size, bool bDepthOfField)
	{
		OutTarget.Reset(MakeHdrTarget(Size));
		OutCapture = SpawnSkyCapture(World, OutTarget.Get(), SCS_FinalColorHDR);
		USceneCaptureComponent2D* Component = OutCapture->GetCaptureComponent2D();
		Component->ShowFlags.SetEyeAdaptation(false);
		Component->ShowFlags.SetBloom(false);
		Component->ShowFlags.SetMotionBlur(false);
		Component->ShowFlags.SetAntiAliasing(false);
		Component->ShowFlags.SetDepthOfField(bDepthOfField);
		Component->PostProcessSettings.bOverride_DepthOfFieldFstop = true;
		Component->PostProcessSettings.DepthOfFieldFstop = 1.4f;
		Component->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = true;
		Component->PostProcessSettings.DepthOfFieldFocalDistance = 300.0f;
		Component->PostProcessBlendWeight = 1.0f;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
