// Copyright DreamMoon. All Rights Reserved.
//
// Render checks of the sky's cloud renderer in the views the game tests cannot reach: a play in
// editor session (its game view, a second local player's split screen, a mirror sphere
// reflecting the sky light), the level editor's own viewport, the two drawing together, and (DreamQA.SkyCrash.SceneCapture)
// a 2D and a cube scene capture. They need a renderer: run them in the editor (not
// -nullrhi), e.g.
//   UnrealEditor.exe <project> -ExecCmds="Automation RunTests DreamQA.SkyRender" -TestExit="Automation Test Queue Empty" -unattended
// (DreamQA.SkyCrash.* on its own: it checks a crash).
// (DreamQA.Captures.*: the captures' views are not taken for the view that watches the world. DreamQA.Edges.*: passes at
// a lower resolution read nothing past what they wrote.)
// They are named DreamQA.* so the -nullrhi test runner (Invoke-DreamDynamicWorldTests.ps1) leaves them out.
//
// Each view is read back and measured on its sky part: how much of it is cloud (white or grey against the blue), how
// noisy it is (the mean difference between a pixel's luminance and its neighbours'), and how alike two pictures of the
// same view are (the correlation of their luminance). A view must show the clouds (cloud cover, contrast); the renderer's
// toon and realistic looks draw the same clouds, so their pictures of one view correlate; a view that does not accumulate
// its history shows as noise.
// Every picture is saved under <project>/Saved/DreamQA/.

#include "CoreMinimal.h"
#include "DreamQATestShared.h"
#include "DreamSkyCloudTrace.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWeatherFXSettings.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSettings.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Editor/EditorPerformanceSettings.h"
#include "Engine/GameViewportClient.h"
#include "Engine/PlanarReflection.h"
#include "Engine/SphereReflectionCapture.h"
#include "Components/ReflectionCaptureComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/SceneCaptureCube.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/TextureRenderTargetCube.h"
#include "Engine/World.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SceneCaptureComponentCube.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "LevelEditorViewport.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RHIGPUReadback.h"
#include "SceneInterface.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "ShaderCompiler.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamQA
{
	static const FRotator CameraLooks(8.0, 220.0, 0.0);

	/** A way of drawing the clouds: DreamSky.CloudRender.Look, and a short name for the pictures. */
	struct FMode
	{
		const TCHAR* Name;
		int32 Look;
	};

	struct FPicture
	{
		TArray<FColor> Pixels;
		FIntPoint Size = FIntPoint::ZeroValue;
		bool IsValid() const { return Size.X > 0 && Size.Y > 0 && Pixels.Num() == Size.X * Size.Y; }
	};

	struct FStats
	{
		float Coverage = 0.0f; // share of the region that is cloud
		float Noise = 0.0f;    // mean |luminance - mean of the 4 neighbours| (8-bit levels)
		float Mean = 0.0f;     // mean luminance
		float Deviation = 0.0f;
	};

	float Luma(const FColor& C)
	{
		return 0.2126f * C.R + 0.7152f * C.G + 0.0722f * C.B;
	}

	FStats Measure(const FPicture& P, const FIntRect& R)
	{
		FStats S;
		double Sum = 0.0;
		double Sum2 = 0.0;
		double NoiseSum = 0.0;
		int32 Count = 0;
		int32 Clouds = 0;
		for (int32 Y = FMath::Max(R.Min.Y, 1); Y < FMath::Min(R.Max.Y, P.Size.Y - 1); ++Y)
		{
			for (int32 X = FMath::Max(R.Min.X, 1); X < FMath::Min(R.Max.X, P.Size.X - 1); ++X)
			{
				const FColor& C = P.Pixels[X + Y * P.Size.X];
				const float L = Luma(C);
				const float Around = 0.25f * (Luma(P.Pixels[X - 1 + Y * P.Size.X]) + Luma(P.Pixels[X + 1 + Y * P.Size.X])
					+ Luma(P.Pixels[X + (Y - 1) * P.Size.X]) + Luma(P.Pixels[X + (Y + 1) * P.Size.X]));
				NoiseSum += FMath::Abs(L - Around);
				Sum += L;
				Sum2 += double(L) * L;
				// Cloud: hardly bluer than red (white, grey, lavender) and not dark; the sky behind is clearly blue by day.
				if (int32(C.B) - int32(C.R) < 30 && L > 45.0f)
				{
					++Clouds;
				}
				++Count;
			}
		}
		if (Count > 0)
		{
			S.Coverage = float(Clouds) / Count;
			S.Noise = float(NoiseSum / Count);
			S.Mean = float(Sum / Count);
			S.Deviation = float(FMath::Sqrt(FMath::Max(Sum2 / Count - S.Mean * S.Mean, 0.0)));
		}
		return S;
	}

	/** The correlation of two pictures' luminance over a region (pictures of one size). */
	float Correlation(const FPicture& A, const FPicture& B, const FIntRect& R)
	{
		if (A.Size != B.Size)
		{
			return 0.0f;
		}
		double Sa = 0.0, Sb = 0.0, Saa = 0.0, Sbb = 0.0, Sab = 0.0;
		int32 N = 0;
		for (int32 Y = R.Min.Y; Y < FMath::Min(R.Max.Y, A.Size.Y); ++Y)
		{
			for (int32 X = R.Min.X; X < FMath::Min(R.Max.X, A.Size.X); ++X)
			{
				const double La = Luma(A.Pixels[X + Y * A.Size.X]);
				const double Lb = Luma(B.Pixels[X + Y * B.Size.X]);
				Sa += La; Sb += Lb; Saa += La * La; Sbb += Lb * Lb; Sab += La * Lb;
				++N;
			}
		}
		if (N == 0)
		{
			return 0.0f;
		}
		const double Cov = Sab / N - (Sa / N) * (Sb / N);
		const double Va = Saa / N - (Sa / N) * (Sa / N);
		const double Vb = Sbb / N - (Sb / N) * (Sb / N);
		return Va > 1.0e-6 && Vb > 1.0e-6 ? float(Cov / FMath::Sqrt(Va * Vb)) : 0.0f;
	}

	/** The mean absolute luminance change between two pictures over a region. */
	float Change(const FPicture& A, const FPicture& B, const FIntRect& R)
	{
		if (A.Size != B.Size)
		{
			return -1.0f;
		}
		double Sum = 0.0;
		int32 N = 0;
		for (int32 Y = R.Min.Y; Y < FMath::Min(R.Max.Y, A.Size.Y); ++Y)
		{
			for (int32 X = R.Min.X; X < FMath::Min(R.Max.X, A.Size.X); ++X)
			{
				Sum += FMath::Abs(Luma(A.Pixels[X + Y * A.Size.X]) - Luma(B.Pixels[X + Y * B.Size.X]));
				++N;
			}
		}
		return N > 0 ? float(Sum / N) : -1.0f;
	}

	/** The share of a region's pixels whose luminance changes by more than so many levels between two pictures. */
	float ChangedShare(const FPicture& A, const FPicture& B, const FIntRect& R, float Levels)
	{
		if (A.Size != B.Size)
		{
			return -1.0f;
		}
		int32 Changed = 0;
		int32 N = 0;
		for (int32 Y = R.Min.Y; Y < FMath::Min(R.Max.Y, A.Size.Y); ++Y)
		{
			for (int32 X = R.Min.X; X < FMath::Min(R.Max.X, A.Size.X); ++X)
			{
				Changed += FMath::Abs(Luma(A.Pixels[X + Y * A.Size.X]) - Luma(B.Pixels[X + Y * B.Size.X])) > Levels ? 1 : 0;
				++N;
			}
		}
		return N > 0 ? float(Changed) / float(N) : -1.0f;
	}

	void Save(const FPicture& P, const FString& Name)
	{
		if (!P.IsValid())
		{
			return;
		}
		TArray<FColor> Opaque = P.Pixels;
		for (FColor& C : Opaque)
		{
			C.A = 255;
		}
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(P.Size.X, P.Size.Y, Opaque, Png);
		FFileHelper::SaveArrayToFile(Png, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("DreamQA"), Name + TEXT(".png")));
	}

	FPicture ReadViewport(FViewport* Viewport)
	{
		FPicture P;
		if (Viewport && Viewport->ReadPixels(P.Pixels))
		{
			P.Size = Viewport->GetSizeXY();
		}
		return P;
	}

	FPicture ReadTarget(UTextureRenderTarget2D* Target)
	{
		FPicture P;
		FTextureRenderTargetResource* Resource = Target ? Target->GameThread_GetRenderTargetResource() : nullptr;
		if (Resource && Resource->ReadPixels(P.Pixels))
		{
			P.Size = FIntPoint(Target->SizeX, Target->SizeY);
		}
		return P;
	}

	FPicture ReadCubeFace(UTextureRenderTargetCube* Target, ECubeFace Face)
	{
		FPicture P;
		FTextureRenderTargetResource* Resource = Target ? Target->GameThread_GetRenderTargetResource() : nullptr;
		if (Resource && Resource->ReadPixels(P.Pixels, FReadSurfaceDataFlags(RCM_UNorm, Face)))
		{
			P.Size = FIntPoint(Target->SizeX, Target->SizeX);
		}
		return P;
	}

	void SetLook(int32 Look)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.CloudRender.Look")))
		{
			V->Set(Look, ECVF_SetByCode);
		}
	}

	void SetVariable(const TCHAR* Name, const TCHAR* Value)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			V->Set(Value, ECVF_SetByCode);
		}
	}

	/** How far (mean 8-bit luminance levels) a capture of the test sky must change when the clouds are taken out of it. */
	constexpr float CloudsChange = 3.0f;

	/** 15:00 under a cloudy sky, the clock stopped; no lightning (a flash brightens whatever frame it lands in). */
	void SetWorld(FRestore& Restore, UWorld* World)
	{
		Restore.Hold(World);
		GetMutableDefault<UDreamWeatherSettings>()->StrikesPerMinute = 0.0f;
		if (UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr)
		{
			Clock->SetPaused(true);
			Clock->SetTimeOfDay(15.0f);
		}
		GEngine->Exec(World, TEXT("DreamWeather.Set WP_Cloudy 0"));
	}

	void RecaptureSkyLights(UWorld* World)
	{
		for (TObjectIterator<USkyLightComponent> It; It; ++It)
		{
			if (It->GetWorld() == World)
			{
				It->SetCaptureIsDirty();
				It->RecaptureSky();
			}
		}
	}

	/** A mirror: metallic, nearly smooth, near white. */
	UMaterial* MakeMirrorMaterial()
	{
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_DreamQAMirror"), RF_Transient);
		UMaterialExpressionConstant* Metal = NewObject<UMaterialExpressionConstant>(M);
		Metal->R = 1.0f;
		UMaterialExpressionConstant* Rough = NewObject<UMaterialExpressionConstant>(M);
		Rough->R = 0.03f;
		UMaterialExpressionConstant3Vector* Base = NewObject<UMaterialExpressionConstant3Vector>(M);
		Base->Constant = FLinearColor(0.95f, 0.95f, 0.95f);
		M->GetExpressionCollection().AddExpression(Metal);
		M->GetExpressionCollection().AddExpression(Rough);
		M->GetExpressionCollection().AddExpression(Base);
		M->GetEditorOnlyData()->Metallic.Expression = Metal;
		M->GetEditorOnlyData()->Roughness.Expression = Rough;
		M->GetEditorOnlyData()->BaseColor.Expression = Base;
		M->PostEditChange();
		return M;
	}

	/** The sky part of a view: its upper 40 % (the cameras look a little up, the horizon is lower). */
	FIntRect SkyOf(const FPicture& P, int32 Top = 0, int32 Height = -1)
	{
		const int32 H = Height < 0 ? P.Size.Y : Height;
		return FIntRect(0, Top, P.Size.X, Top + int32(H * 0.4f));
	}

	FString Describe(const FStats& S)
	{
		return FString::Printf(TEXT("cover %.3f noise %.2f mean %.1f deviation %.1f"), S.Coverage, S.Noise, S.Mean, S.Deviation);
	}
}

// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQASkyRenderPIETest, "DreamQA.SkyRender.PlayInEditor", DreamQA::Flags)
bool FDreamQASkyRenderPIETest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
	// Only the play session draws (DreamQA.SkyRender.EditorAndPIE has the editor viewport draw with it).
	for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
	{
		if (C)
		{
			C->SetRealtime(false);
		}
	}
	// (Held by the steps that use it, so it goes with them however the test ends.)
	TStrongObjectPtr<UMaterial> Mirror(MakeMirrorMaterial());

	struct FState
	{
		TMap<FString, FPicture> Pictures;
		TWeakObjectPtr<ASceneCapture2D> Capture;
		TWeakObjectPtr<ASceneCaptureCube> CaptureCube;
		TWeakObjectPtr<AStaticMeshActor> Sphere;
		TObjectPtr<UTextureRenderTarget2D> Target;
		TObjectPtr<UTextureRenderTargetCube> CubeTarget;
		FIntRect SphereRect;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto PlayWorld = []() { return GEditor ? GEditor->PlayWorld.Get() : nullptr; };
	auto Viewport = [PlayWorld]() -> FViewport* { UWorld* W = PlayWorld(); return W && W->GetGameViewport() ? W->GetGameViewport()->Viewport : nullptr; };

	Restore->PinPlayWindow();
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([PlayWorld]() { return PlayWorld() != nullptr; }));
	WaitFrames(30);
	Then([Restore, PlayWorld]() { SetWorld(*Restore, PlayWorld()); GShaderCompilingManager->FinishAllCompilation(); });

	// 1. The game view, every look.
	const FMode GameLooks[] = { { TEXT("Game_RT"), 0 }, { TEXT("Game_RR"), 1 }, { TEXT("Game_RP"), 2 } };
	for (const FMode& L : GameLooks)
	{
		const FString Name = L.Name;
		const int32 Look = L.Look;
		Then([Look]() { SetLook(Look); });
		WaitFrames(90);
		Then([State, Name, Viewport]() { State->Pictures.Add(Name, ReadViewport(Viewport())); Save(State->Pictures[Name], Name); });
	}
	Then([this, State]()
	{
		const FPicture& RT = State->Pictures[TEXT("Game_RT")];
		const FPicture& RR = State->Pictures[TEXT("Game_RR")];
		if (!TestTrue(TEXT("the play in editor view reads back"), RT.IsValid() && RR.IsValid()))
		{
			return;
		}
		const FIntRect Sky = SkyOf(RT);
		for (const TCHAR* Name : { TEXT("Game_RT"), TEXT("Game_RR"), TEXT("Game_RP") })
		{
			AddInfo(FString::Printf(TEXT("%s %dx%d: %s"), Name, RT.Size.X, RT.Size.Y, *Describe(Measure(State->Pictures[Name], Sky))));
		}
		const FStats A = Measure(RT, Sky);
		const FStats B = Measure(RR, Sky);
		const float Corr = Correlation(RT, RR, Sky);
		AddInfo(FString::Printf(TEXT("PIE: toon vs realistic correlation %.3f"), Corr));
		// (Measured: cover 0.61, correlation 0.75.)
		TestTrue(TEXT("PIE: the toon clouds of a cloudy sky are there, with sky between them"), A.Coverage > 0.2f && A.Coverage < 0.95f);
		TestTrue(TEXT("PIE: the realistic clouds stand where the toon ones do"), Corr > 0.5f);
		TestTrue(TEXT("PIE: the realistic look is not noisier than the toon look by much"), B.Noise < 2.0f * A.Noise + 1.0f);
	});

	// 2. A mirror sphere in front of the camera reflects the sky light (its capture of the dome, which shows the renderer's
	// panorama): the clouds in it, the same clouds in either look.
	Then([State, PlayWorld, Mirror]()
	{
		UWorld* W = PlayWorld();
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FVector At = CameraAt + FRotator(0.0, 220.0, 0.0).Vector() * 450.0 + FVector(0.0, 0.0, 40.0);
		AStaticMeshActor* Sphere = W->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator, Params);
		Sphere->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Sphere->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		Sphere->GetStaticMeshComponent()->SetMaterial(0, Mirror.Get());
		Sphere->SetActorScale3D(FVector(3.0));
		State->Sphere = Sphere;
		// Where it lands on screen.
		if (APlayerController* PC = W->GetFirstPlayerController())
		{
			FVector2D Centre, Top;
			PC->ProjectWorldLocationToScreen(At, Centre);
			PC->ProjectWorldLocationToScreen(At + FVector(0.0, 0.0, 150.0), Top);
			const int32 Radius = FMath::Max(8, int32((Centre - Top).Size() * 0.85));
			// The upper half: the sky reflected (the lower half reflects the ground).
			State->SphereRect = FIntRect(int32(Centre.X) - Radius, int32(Centre.Y) - Radius, int32(Centre.X) + Radius, int32(Centre.Y));
		}
		GShaderCompilingManager->FinishAllCompilation();
	});
	// The mirror's shaders compile for the new primitive first (taken too soon, the sphere shows the default material).
	WaitFrames(240);
	Then([]() { GShaderCompilingManager->FinishAllCompilation(); });
	WaitFrames(30);
	const FMode MirrorLooks[] = { { TEXT("RT"), 0 }, { TEXT("RR"), 1 } };
	for (const FMode& L : MirrorLooks)
	{
		const FString Name = L.Name;
		const int32 Look = L.Look;
		Then([Look]() { SetLook(Look); });
		WaitFrames(30);
		Then([PlayWorld]() { RecaptureSkyLights(PlayWorld()); });
		WaitFrames(60);
		Then([State, Name, Viewport]() { State->Pictures.Add(TEXT("Mirror_") + Name, ReadViewport(Viewport())); Save(State->Pictures[TEXT("Mirror_") + Name], TEXT("Mirror_") + Name); });
	}
	Then([this, State]()
	{
		const FIntRect R = State->SphereRect;
		AddInfo(FString::Printf(TEXT("mirror sphere's upper half on screen: %d,%d .. %d,%d"), R.Min.X, R.Min.Y, R.Max.X, R.Max.Y));
		for (const TCHAR* Name : { TEXT("RT"), TEXT("RR") })
		{
			AddInfo(FString::Printf(TEXT("Mirror %s: %s"), Name, *Describe(Measure(State->Pictures[FString(TEXT("Mirror_")) + Name], R))));
		}
		const FPicture& RT = State->Pictures[TEXT("Mirror_RT")];
		const FPicture& RR = State->Pictures[TEXT("Mirror_RR")];
		const FStats A = Measure(RT, R);
		const FStats B = Measure(RR, R);
		const float Corr = Correlation(RT, RR, R);
		AddInfo(FString::Printf(TEXT("mirror: toon vs realistic correlation %.3f"), Corr));
		// (Measured: deviation 25 and 21, correlation 0.83.)
		TestTrue(TEXT("mirror: the reflection varies (clouds in it, not a flat sky colour)"), A.Deviation > 8.0f && B.Deviation > 8.0f);
		TestTrue(TEXT("mirror: the same clouds in either look"), Corr > 0.5f);
		if (State->Sphere.IsValid())
		{
			State->Sphere->Destroy();
		}
	});

	// 3. Split screen: a second local player; both halves must show the clouds, no noisier than the single view.
	Then([this, PlayWorld]()
	{
		UWorld* W = PlayWorld();
		if (UGameViewportClient* Client = W->GetGameViewport())
		{
			Client->SetForceDisableSplitscreen(false);
		}
		APlayerController* Second = UGameplayStatics::CreatePlayer(W, -1, true);
		TestNotNull(TEXT("a second local player"), Second);
		if (Second)
		{
			// Look the way the first player does, from 20 m to the side, a little higher.
			Second->SetControlRotation(FRotator(12.0, 200.0, 0.0));
			if (APawn* Pawn = Second->GetPawn())
			{
				Pawn->SetActorLocation(CameraAt + FVector(0.0, 2000.0, 300.0));
			}
		}
	});
	Then([]() { SetLook(0); });
	WaitFrames(90);
	Then([State, Viewport]() { State->Pictures.Add(TEXT("Split_RT"), ReadViewport(Viewport())); Save(State->Pictures[TEXT("Split_RT")], TEXT("Split_RT")); });
	Then([this, State, PlayWorld]()
	{
		const FPicture& RT = State->Pictures[TEXT("Split_RT")];
		const FPicture& Single = State->Pictures[TEXT("Game_RT")];
		if (!TestTrue(TEXT("split screen reads back"), RT.IsValid() && Single.IsValid()))
		{
			return;
		}
		const FStats Whole = Measure(Single, SkyOf(Single));
		const int32 Half = RT.Size.Y / 2;
		for (int32 View = 0; View < 2; ++View)
		{
			const FIntRect Sky = SkyOf(RT, View * Half, Half);
			const FStats A = Measure(RT, Sky);
			AddInfo(FString::Printf(TEXT("split view %d: %s | the single view: %s"), View, *Describe(A), *Describe(Whole)));
			// (Measured: cover 0.60 and 0.44.)
			TestTrue(FString::Printf(TEXT("split view %d: the clouds are there"), View), A.Coverage > 0.2f);
			TestTrue(FString::Printf(TEXT("split view %d: not noisier than the single view by much"), View), A.Noise < 2.0f * Whole.Noise + 1.0f);
		}
		if (UWorld* W = PlayWorld())
		{
			if (APlayerController* Second = UGameplayStatics::GetPlayerController(W, 1))
			{
				UGameplayStatics::RemovePlayer(Second, true);
			}
		}
	});

	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	Finish(Restore);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQASkyRenderEditorViewportTest, "DreamQA.SkyRender.EditorViewport", DreamQA::Flags)
bool FDreamQASkyRenderEditorViewportTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);

	struct FState
	{
		TMap<FString, FPicture> Pictures;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto Client = []() -> FLevelEditorViewportClient*
	{
		for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
		{
			if (C && C->IsPerspective() && C->Viewport)
			{
				return C;
			}
		}
		return nullptr;
	};

	Then([this, Restore, Client]()
	{
		FLevelEditorViewportClient* C = Client();
		if (!TestNotNull(TEXT("a perspective level editor viewport"), C))
		{
			return;
		}
		// Realtime, at the test level's camera.
		C->SetRealtime(true);
		C->SetViewLocation(CameraAt);
		C->SetViewRotation(CameraLooks);
		C->Invalidate();
		SetWorld(*Restore, GEditor->GetEditorWorldContext().World());
		GShaderCompilingManager->FinishAllCompilation();
	});
	const FMode EditorLooks[] = { { TEXT("RR"), 1 }, { TEXT("RT"), 0 } };
	for (const FMode& L : EditorLooks)
	{
		const FString Name = L.Name;
		const int32 Look = L.Look;
		Then([Look]() { SetLook(Look); });
		WaitFrames(120);
		// Two pictures a frame apart: a view that accumulates changes little from one to the next and is smooth; one that
		// does not is noisy (the jitter shows) and, if the jitter moves per frame, changes much.
		Then([State, Name, Client]() { FLevelEditorViewportClient* C = Client(); State->Pictures.Add(TEXT("Editor_") + Name + TEXT("_a"), ReadViewport(C ? C->Viewport : nullptr)); });
		WaitFrames(1);
		Then([State, Name, Client]()
		{
			FLevelEditorViewportClient* C = Client();
			State->Pictures.Add(TEXT("Editor_") + Name + TEXT("_b"), ReadViewport(C ? C->Viewport : nullptr));
			Save(State->Pictures[TEXT("Editor_") + Name + TEXT("_a")], TEXT("Editor_") + Name + TEXT("_a"));
			Save(State->Pictures[TEXT("Editor_") + Name + TEXT("_b")], TEXT("Editor_") + Name + TEXT("_b"));
		});
	}
	Then([this, State]()
	{
		const FPicture& RT = State->Pictures[TEXT("Editor_RT_a")];
		if (!TestTrue(TEXT("the editor viewport reads back"), RT.IsValid()))
		{
			return;
		}
		const FIntRect Sky = SkyOf(RT);
		const FStats Toon = Measure(RT, Sky);
		for (const TCHAR* Name : { TEXT("RR"), TEXT("RT") })
		{
			const FPicture& A = State->Pictures[FString::Printf(TEXT("Editor_%s_a"), Name)];
			const FPicture& B = State->Pictures[FString::Printf(TEXT("Editor_%s_b"), Name)];
			AddInfo(FString::Printf(TEXT("editor viewport %s %dx%d: %s, change to the next frame %.2f"), Name, A.Size.X, A.Size.Y, *Describe(Measure(A, Sky)), Change(A, B, Sky)));
		}
		const FStats Realistic = Measure(State->Pictures[TEXT("Editor_RR_a")], Sky);
		// (Measured: cover 0.55.)
		TestTrue(TEXT("editor viewport: the toon clouds are there"), Toon.Coverage > 0.2f);
		TestTrue(TEXT("editor viewport: the realistic look is not noisier than the toon look by much (its history accumulates)"), Realistic.Noise < 2.0f * Toon.Noise + 1.0f);
	});
	Finish(Restore);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------

// Two view families drawing the sky renderer in one frame: the level editor's realtime viewport and a play in editor
// session, for 300 frames (the renderer keeps per-frame state, the sun maps, that only the first view family draws).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQASkyRenderEditorAndPIETest, "DreamQA.SkyRender.EditorAndPIE", DreamQA::Flags)
bool FDreamQASkyRenderEditorAndPIETest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
	for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
	{
		if (C && C->IsPerspective())
		{
			C->SetRealtime(true);
		}
	}
	SetLook(1);
	WaitFrames(60);
	Restore->PinPlayWindow();
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]() { return GEditor->PlayWorld != nullptr; }));
	WaitFrames(300);
	Then([this]() { AddInfo(TEXT("the editor viewport and the play session drew the sky renderer together for 300 frames")); });
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	Finish(Restore);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------

// Scene captures in a play session: a 2D one and a cube one, each a view family of its own drawn in the same frame as
// the game view. Run it on its own (it is not under DreamQA.SkyRender): the renderer's clouds must be in both captures,
// the same clouds in either look; a renderer that keeps per-frame state between view families wrongly stops the editor
// here (RDG validation: "... registered with pass March ... is not part of the graph").
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQASkyCrashSceneCaptureTest, "DreamQA.SkyCrash.SceneCapture", DreamQA::Flags)
bool FDreamQASkyCrashSceneCaptureTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
	for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
	{
		if (C)
		{
			C->SetRealtime(false);
		}
	}
	struct FState
	{
		TMap<FString, FPicture> Pictures;
		TWeakObjectPtr<ASceneCapture2D> Capture;
		TWeakObjectPtr<ASceneCaptureCube> CaptureCube;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		TStrongObjectPtr<UTextureRenderTargetCube> CubeTarget;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto PlayWorld = []() { return GEditor ? GEditor->PlayWorld.Get() : nullptr; };
	Restore->PinPlayWindow();
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([PlayWorld]() { return PlayWorld() != nullptr; }));
	WaitFrames(30);
	// Overcast: the cloudy sky has none of its clouds over the camera, nor higher than some 20 degrees round it, and a
	// capture there has nothing for its upward face to show.
	Then([Restore, PlayWorld]()
	{
		SetWorld(*Restore, PlayWorld());
		GEngine->Exec(PlayWorld(), TEXT("DreamWeather.Set WP_Overcast 0"));
		GShaderCompilingManager->FinishAllCompilation();
	});
	// A 2D scene capture looking up the way the camera looks, a cube one at the camera.
	Then([State, PlayWorld]()
	{
		UWorld* W = PlayWorld();
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASceneCapture2D* Capture = W->SpawnActor<ASceneCapture2D>(CameraAt, FRotator(30.0, 220.0, 0.0), Params);
		State->Target.Reset(NewObject<UTextureRenderTarget2D>());
		// (A linear target with the display gamma: what FinalColorLDR writes, as the game shows it; an sRGB target would
		// take the gamma twice and wash the picture out.)
		State->Target->TargetGamma = 2.2f;
		State->Target->InitCustomFormat(640, 320, PF_B8G8R8A8, true);
		State->Target->UpdateResourceImmediate(true);
		USceneCaptureComponent2D* C = Capture->GetCaptureComponent2D();
		C->TextureTarget = State->Target.Get();
		C->CaptureSource = SCS_FinalColorLDR;
		C->FOVAngle = 90.0f;
		C->bCaptureEveryFrame = true;
		C->bAlwaysPersistRenderingState = true;
		State->Capture = Capture;
		ASceneCaptureCube* Cube = W->SpawnActor<ASceneCaptureCube>(CameraAt, FRotator::ZeroRotator, Params);
		State->CubeTarget.Reset(NewObject<UTextureRenderTargetCube>());
		State->CubeTarget->Init(256, PF_B8G8R8A8);
		State->CubeTarget->UpdateResourceImmediate(true);
		Cube->GetCaptureComponentCube()->TextureTarget = State->CubeTarget.Get();
		Cube->GetCaptureComponentCube()->bCaptureEveryFrame = true;
		State->CaptureCube = Cube;
	});
	// Each look with the renderer drawing, read twice (what changes by itself from frame to frame), and with no clouds at
	// all (the renderer off and no flat clouds in its place): the renderer's clouds are what the capture changes by.
	for (const FMode& L : { FMode{ TEXT("RT"), 0 }, FMode{ TEXT("RR"), 1 } })
	{
		const FString Name = L.Name;
		const int32 Look = L.Look;
		Then([Look]() { SetLook(Look); SetVariable(TEXT("DreamSky.CloudRender.Enable"), TEXT("1")); SetVariable(TEXT("DreamSky.Clouds.Flat"), TEXT("-1")); });
		WaitFrames(90);
		auto Read = [State](const FString& Suffix)
		{
			return [State, Suffix]()
			{
				State->Pictures.Add(TEXT("Capture2D_") + Suffix, ReadTarget(State->Target.Get()));
				State->Pictures.Add(TEXT("CaptureCubeUp_") + Suffix, ReadCubeFace(State->CubeTarget.Get(), CubeFace_PosZ));
				State->Pictures.Add(TEXT("CaptureCubeSide_") + Suffix, ReadCubeFace(State->CubeTarget.Get(), CubeFace_NegX));
				for (const TCHAR* Kind : { TEXT("Capture2D_"), TEXT("CaptureCubeUp_"), TEXT("CaptureCubeSide_") })
				{
					Save(State->Pictures[Kind + Suffix], Kind + Suffix);
				}
			};
		};
		Then(Read(Name));
		WaitFrames(10);
		Then(Read(Name + TEXT("_Again")));
		Then([]() { SetVariable(TEXT("DreamSky.CloudRender.Enable"), TEXT("0")); SetVariable(TEXT("DreamSky.Clouds.Flat"), TEXT("0")); });
		WaitFrames(30);
		Then(Read(Name + TEXT("_NoClouds")));
	}
	Then([]() { SetVariable(TEXT("DreamSky.CloudRender.Enable"), TEXT("1")); SetVariable(TEXT("DreamSky.Clouds.Flat"), TEXT("-1")); });
	Then([this, State]()
	{
		for (const TCHAR* Kind : { TEXT("Capture2D_"), TEXT("CaptureCubeUp_"), TEXT("CaptureCubeSide_") })
		{
			// The 2D capture and the cube's upward face are judged whole. A side face is stored turned on its side, the ground
			// on the left and the sky on the right: only the sky is taken, the ground's cloud shadows going with the clouds too.
			const bool bSide = FString(Kind) == TEXT("CaptureCubeSide_");
			for (const TCHAR* Name : { TEXT("RT"), TEXT("RR") })
			{
				const FPicture& On = State->Pictures[FString(Kind) + Name];
				const FPicture& Again = State->Pictures[FString(Kind) + Name + TEXT("_Again")];
				const FPicture& Off = State->Pictures[FString(Kind) + Name + TEXT("_NoClouds")];
				if (!TestTrue(FString::Printf(TEXT("%s%s reads back"), Kind, Name), On.IsValid() && Again.IsValid() && Off.IsValid()))
				{
					continue;
				}
				const FIntRect R = bSide ? FIntRect(On.Size.X / 2 + 2, 0, On.Size.X, On.Size.Y) : FIntRect(0, 0, On.Size.X, On.Size.Y);
				const float Clouds = Change(On, Off, R);
				const float Itself = Change(On, Again, R);
				AddInfo(FString::Printf(TEXT("%s%s: %s | with the clouds and without them %.2f levels apart, read again %.2f"), Kind, Name,
					*Describe(Measure(On, R)), Clouds, Itself));
				TestTrue(FString::Printf(TEXT("%s%s: the renderer's clouds are in the capture (%.2f levels with and without them, %.2f read again)"),
					Kind, Name, Clouds, Itself), Clouds > CloudsChange && Clouds > 4.0f * Itself);
			}
			const FPicture& A = State->Pictures[FString(Kind) + TEXT("RT")];
			const FPicture& B = State->Pictures[FString(Kind) + TEXT("RR")];
			// (Not overhead: there the overcast is one deck, its gaps a toon look's flat tone and a realistic one's sunlit
			// glow, with no shapes of their own to match.)
			if (A.IsValid() && B.IsValid() && FString(Kind) != TEXT("CaptureCubeUp_"))
			{
				const FIntRect R = bSide ? FIntRect(A.Size.X / 2 + 2, 0, A.Size.X, A.Size.Y) : FIntRect(0, 0, A.Size.X, A.Size.Y);
				const float Corr = Correlation(A, B, R);
				AddInfo(FString::Printf(TEXT("%s: toon and realistic correlate %.3f"), Kind, Corr));
				TestTrue(FString::Printf(TEXT("%s: the same clouds in either look"), Kind), Corr > 0.5f);
			}
		}
		if (State->Capture.IsValid())
		{
			State->Capture->Destroy();
		}
		if (State->CaptureCube.IsValid())
		{
			State->CaptureCube->Destroy();
		}
	});

	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	Finish(Restore);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------

// The shared render targets in a play session, as the user sees them: the editor world at another hour (snow on the
// ground in the evening) and the play session after the afternoon rain (wet ground, no drops), so the two worlds'
// surface and weather maps differ everywhere. Thirty consecutive frames of the play session, then the editor viewport
// after it; once with every world
// writing the targets (DreamWorld.SharedTargets 0, the old way: the ground flips between the two worlds' maps from
// frame to frame) and once with one owner. Pictures in Saved/DreamQA/SharedTargets_*.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQASharedTargetsFramesTest, "DreamQA.SharedTargets.PIEFrames", DreamQA::Flags)
bool FDreamQASharedTargetsFramesTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	Restore->PinPlayWindow();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	static const TCHAR* ShowcaseMap = TEXT("/DreamDynamicWorld/Showcase/Maps/Lvl_DreamWorldShowcase");
	struct FRun
	{
		TArray<FPicture> Frames;
		FPicture EditorBefore;
		/** The editor view read again before play: what reading the same still picture twice changes. */
		FPicture EditorAgain;
		FPicture EditorAfter;
		/** The editor world's weather and surface map draws when play began, and as it ends. */
		uint32 EditorDraws[2][2] = { { 0, 0 }, { 0, 0 } };
	};
	TSharedRef<TMap<int32, FRun>> Runs = MakeShared<TMap<int32, FRun>>();
	auto EditorDraws = [](uint32 Out[2])
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const UDreamWeatherSubsystem* Weather = World ? World->GetSubsystem<UDreamWeatherSubsystem>() : nullptr;
		const UDreamSurfaceSubsystem* Surface = World ? World->GetSubsystem<UDreamSurfaceSubsystem>() : nullptr;
		Out[0] = Weather ? Weather->GetWeatherMapDrawCount() : 0;
		Out[1] = Surface ? Surface->GetMapDrawCount() : 0;
	};
	// The editor's view, away from where play starts, as a user's would be.
	auto PlaceEditorCamera = [](FLevelEditorViewportClient* C)
	{
		if (C)
		{
			C->SetRealtime(true);
			C->SetViewLocation(FVector(3000.0, -900.0, 400.0));
			C->SetViewRotation(FRotator(-10.0, -38.0, 0.0));
			C->Invalidate();
		}
	};
	auto PlayWorld = []() { return GEditor ? GEditor->PlayWorld.Get() : nullptr; };
	auto PlayViewport = [PlayWorld]() -> FViewport* { UWorld* W = PlayWorld(); return W && W->GetGameViewport() ? W->GetGameViewport()->Viewport : nullptr; };
	auto EditorClient = []() -> FLevelEditorViewportClient*
	{
		for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
		{
			if (C && C->IsPerspective() && C->Viewport)
			{
				return C;
			}
		}
		return nullptr;
	};
	// A world at an hour of the showcase's schedule, its clock stopped, no lightning.
	auto Hold = [Restore](UWorld* World, float Hour)
	{
		Restore->Hold(World);
		GetMutableDefault<UDreamWeatherSettings>()->StrikesPerMinute = 0.0f;
		if (UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr)
		{
			Clock->SetPaused(true);
			Clock->SetTimeOfDay(Hour);
		}
	};
	constexpr int32 NumFrames = 30;

	for (int32 Arbitrate = 0; Arbitrate <= 1; ++Arbitrate)
	{
		Then([Arbitrate]()
		{
			if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamWorld.SharedTargets")))
			{
				V->Set(Arbitrate, ECVF_SetByCode);
			}
			FAutomationEditorCommonUtils::LoadMap(ShowcaseMap);
		});
		WaitFrames(10);
		Then([Hold, EditorClient, PlaceEditorCamera]()
		{
			PlaceEditorCamera(EditorClient());
			Hold(GEditor->GetEditorWorldContext().World(), 19.6f);
		});
		WaitFrames(120);
		Then([Runs, Arbitrate, EditorClient]()
		{
			FLevelEditorViewportClient* C = EditorClient();
			(*Runs).FindOrAdd(Arbitrate).EditorBefore = ReadViewport(C ? C->Viewport : nullptr);
			Save((*Runs)[Arbitrate].EditorBefore, FString::Printf(TEXT("SharedTargets_%s_EditorBefore"), Arbitrate ? TEXT("New") : TEXT("Old")));
		});
		WaitFrames(60);
		Then([Runs, Arbitrate, EditorClient]()
		{
			FLevelEditorViewportClient* C = EditorClient();
			(*Runs).FindOrAdd(Arbitrate).EditorAgain = ReadViewport(C ? C->Viewport : nullptr);
		});
		// Play in a window of its own: the editor viewport stays, drawing the editor world beside the play session.
		Then([]()
		{
			FRequestPlaySessionParams Params;
			Params.WorldType = EPlaySessionWorldType::PlayInEditor;
			GEditor->RequestPlaySession(Params);
		});
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([PlayWorld]() { return PlayWorld() != nullptr; }));
		WaitFrames(30);
		Then([PlayWorld, Hold, Runs, Arbitrate, EditorDraws]()
		{
			Hold(PlayWorld(), 16.3f);
			GShaderCompilingManager->FinishAllCompilation();
			EditorDraws((*Runs).FindOrAdd(Arbitrate).EditorDraws[0]);
		});
		WaitFrames(150);
		for (int32 i = 0; i < NumFrames; ++i)
		{
			Then([Runs, Arbitrate, PlayViewport, i]()
			{
				FPicture P = ReadViewport(PlayViewport());
				Save(P, FString::Printf(TEXT("SharedTargets_%s_Play_%02d"), Arbitrate ? TEXT("New") : TEXT("Old"), i));
				(*Runs).FindOrAdd(Arbitrate).Frames.Add(MoveTemp(P));
			});
			WaitFrames(1);
		}
		Then([Runs, Arbitrate, EditorDraws]() { EditorDraws((*Runs).FindOrAdd(Arbitrate).EditorDraws[1]); });
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([PlayWorld]() { return PlayWorld() == nullptr; }));
		WaitFrames(10);
		Then([EditorClient, PlaceEditorCamera]() { PlaceEditorCamera(EditorClient()); });
		WaitFrames(90);
		Then([this, Runs, Arbitrate, EditorClient]()
		{
			FRun& Run = (*Runs).FindOrAdd(Arbitrate);
			AddInfo(FString::Printf(TEXT("%s: while it played the editor world drew %u weather maps and %u surface maps"), Arbitrate ? TEXT("New") : TEXT("Old"),
				Run.EditorDraws[1][0] - Run.EditorDraws[0][0], Run.EditorDraws[1][1] - Run.EditorDraws[0][1]));
			if (Arbitrate)
			{
				TestEqual(TEXT("one owner: the editor world draws no surface map while it plays"), Run.EditorDraws[1][1], Run.EditorDraws[0][1]);
			}
			FLevelEditorViewportClient* C = EditorClient();
			Run.EditorAfter = ReadViewport(C ? C->Viewport : nullptr);
			const TCHAR* Name = Arbitrate ? TEXT("New") : TEXT("Old");
			Save(Run.EditorAfter, FString::Printf(TEXT("SharedTargets_%s_EditorAfter"), Name));
			// Frame to frame over the lower half of the view (the ground). The clock stands still, yet a steady picture at
			// 1280x688 moves by up to some 3 levels on the whole (measured 2.3-3.3 over twelve runs: the lit, wet ground
			// shimmers a little everywhere, with or without the clouds, Lumen's reflections or its diffuse light, or
			// anti-aliasing); hardly any of it by much, some 1% of the ground by over 16 levels (0.5-1.1%). The old way flips
			// the ground between the two worlds' maps, snow and wet: 6-95% of it by over 16 levels in a frame.
			auto Lower = [](const FIntPoint& Size) { return FIntRect(0, Size.Y / 2, Size.X, Size.Y); };
			float Worst = 0.0f;
			float WorstShare = 0.0f;
			double Sum = 0.0;
			int32 Pairs = 0;
			for (int32 i = 1; i < Run.Frames.Num(); ++i)
			{
				const FPicture& A = Run.Frames[i - 1];
				const FPicture& B = Run.Frames[i];
				if (!A.IsValid() || !B.IsValid())
				{
					continue;
				}
				const float D = Change(A, B, Lower(A.Size));
				Worst = FMath::Max(Worst, D);
				WorstShare = FMath::Max(WorstShare, ChangedShare(A, B, Lower(A.Size), 16.0f));
				Sum += D;
				++Pairs;
			}
			const float Mean = Pairs > 0 ? float(Sum / Pairs) : -1.0f;
			// The editor's view before and after play. Should it come back another size (as it did, a few pixels smaller,
			// while play windows opened where the editor's settings had left them), the same view is drawn larger or
			// smaller about its centre, the horizontal field of view held: Before is sampled where After's pixels look.
			auto Aligned = [](const FPicture& From, const FIntPoint& Size)
			{
				FPicture A;
				A.Size = Size;
				A.Pixels.SetNumUninitialized(Size.X * Size.Y);
				const double S = double(From.Size.X) / double(Size.X);
				auto At = [&From](int32 X, int32 Y) { const FColor& P = From.Pixels[Y * From.Size.X + X]; return FLinearColor(P.R, P.G, P.B); };
				for (int32 Y = 0; Y < Size.Y; ++Y)
				{
					for (int32 X = 0; X < Size.X; ++X)
					{
						const double FX = From.Size.X * 0.5 + (X + 0.5 - Size.X * 0.5) * S - 0.5;
						const double FY = From.Size.Y * 0.5 + (Y + 0.5 - Size.Y * 0.5) * S - 0.5;
						const int32 X0 = FMath::Clamp(FMath::FloorToInt32(FX), 0, From.Size.X - 1);
						const int32 Y0 = FMath::Clamp(FMath::FloorToInt32(FY), 0, From.Size.Y - 1);
						const int32 X1 = FMath::Min(X0 + 1, From.Size.X - 1);
						const int32 Y1 = FMath::Min(Y0 + 1, From.Size.Y - 1);
						const float TX = float(FMath::Clamp(FX - X0, 0.0, 1.0));
						const float TY = float(FMath::Clamp(FY - Y0, 0.0, 1.0));
						const FLinearColor M = FMath::Lerp(FMath::Lerp(At(X0, Y0), At(X1, Y0), TX), FMath::Lerp(At(X0, Y1), At(X1, Y1), TX), TY);
						A.Pixels[Y * Size.X + X] = FColor(uint8(FMath::RoundToInt32(M.R)), uint8(FMath::RoundToInt32(M.G)), uint8(FMath::RoundToInt32(M.B)), 255);
					}
				}
				return A;
			};
			auto EditorChange = [&Aligned, &Lower](const FPicture& From, const FPicture& To)
			{
				if (!From.IsValid() || !To.IsValid())
				{
					return -1.0f;
				}
				return Change(From.Size == To.Size ? From : Aligned(From, To.Size), To, Lower(To.Size));
			};
			const float Again = EditorChange(Run.EditorBefore, Run.EditorAgain);
			const float After = EditorChange(Run.EditorBefore, Run.EditorAfter);
			AddInfo(FString::Printf(TEXT("%s: %d frame pairs of %dx%d, ground change frame to frame mean %.2f, worst %.2f levels, at most %.2f%% of it by over 16 levels"),
				Name, Pairs, Run.Frames.Num() ? Run.Frames[0].Size.X : 0, Run.Frames.Num() ? Run.Frames[0].Size.Y : 0, Mean, Worst, 100.0f * WorstShare));
			AddInfo(FString::Printf(TEXT("%s: editor view %dx%d before play and %dx%d after, %.2f levels apart; read twice before play %.2f"),
				Name, Run.EditorBefore.Size.X, Run.EditorBefore.Size.Y, Run.EditorAfter.Size.X, Run.EditorAfter.Size.Y, After, Again));
			if (Arbitrate)
			{
				TestTrue(TEXT("the play session's frames read back"), Pairs == NumFrames - 1);
				TestTrue(FString::Printf(TEXT("one owner: the ground holds still from frame to frame (at most %.2f%% of it by over 16 levels)"), 100.0f * WorstShare),
					WorstShare >= 0.0f && WorstShare < 0.03f);
				// (Measured 0.5-1.1 levels over twenty runs, reading the same view twice 0.5-0.8.)
				TestTrue(FString::Printf(TEXT("back in the editor, its view is as before play (%.2f levels)"), After), After >= 0.0f && After < 2.0f);
			}
		});
	}
	// Leave the editor as the test found it, no showcase open.
	Finish(Restore);
	// (The showcase out of memory: a test that loads it next gets it fresh from disk, not the editor's played copy.)
	WaitFrames(2);
	Then([]() { CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); });
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------

// Who watches a world: the player's view or the editor's, never a capture's. Scene captures (2D and cube), planar
// reflections and the sky light's capture set their views up in the same extensions, after the view that watches; they
// must not be taken for it (DreamWorld::IsWatchingView).
namespace DreamQA
{
	/** What kind of capture draws a view (null: none of them, or an orthographic one). */
	const TCHAR* CaptureKind(const FSceneView& View)
	{
		// (The plugin's own captures are orthographic, and those were never taken for a view.)
		if (!View.IsPerspectiveProjection())
		{
			return nullptr;
		}
		return View.bIsPlanarReflection ? TEXT("planar reflection")
			: View.bIsReflectionCapture ? TEXT("sky or reflection")
			: View.bIsSceneCaptureCube ? TEXT("cube")
			: View.bIsSceneCapture ? TEXT("2D") : nullptr;
	}

	/** What the captures draw to. */
	struct FCaptureTargets
	{
		TStrongObjectPtr<UTextureRenderTarget2D> Flat;
		TStrongObjectPtr<UTextureRenderTargetCube> Cube;

		void Make()
		{
			Flat.Reset(NewObject<UTextureRenderTarget2D>());
			Flat->InitCustomFormat(256, 128, PF_B8G8R8A8, true);
			Flat->UpdateResourceImmediate(true);
			Cube.Reset(NewObject<UTextureRenderTargetCube>());
			Cube->Init(64, PF_FloatRGBA);
			Cube->UpdateResourceImmediate(true);
		}
	};

	/** A capture of a kind (CaptureKind's), drawn every frame: the sky light's, when RecaptureSky says so. */
	AActor* SpawnCapture(UWorld* World, const FString& Kind, const FVector& At, const FCaptureTargets& Targets)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (Kind == TEXT("2D"))
		{
			ASceneCapture2D* Capture = World->SpawnActor<ASceneCapture2D>(At, FRotator(30.0, 220.0, 0.0), Params);
			Capture->GetCaptureComponent2D()->TextureTarget = Targets.Flat.Get();
			Capture->GetCaptureComponent2D()->CaptureSource = SCS_FinalColorLDR;
			Capture->GetCaptureComponent2D()->bCaptureEveryFrame = true;
			return Capture;
		}
		if (Kind == TEXT("cube"))
		{
			ASceneCaptureCube* Capture = World->SpawnActor<ASceneCaptureCube>(At, FRotator::ZeroRotator, Params);
			Capture->GetCaptureComponentCube()->TextureTarget = Targets.Cube.Get();
			Capture->GetCaptureComponentCube()->bCaptureEveryFrame = true;
			return Capture;
		}
		if (Kind == TEXT("planar reflection"))
		{
			return World->SpawnActor<APlanarReflection>(At, FRotator::ZeroRotator, Params);
		}
		ASkyLight* Light = World->SpawnActor<ASkyLight>(At, FRotator::ZeroRotator, Params);
		Light->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		Light->GetLightComponent()->SourceType = SLS_CapturedScene;
		Light->GetLightComponent()->bRealTimeCapture = false;
		Light->GetLightComponent()->MarkRenderStateDirty();
		return Light;
	}

	/** Has a sky light of SpawnCapture's captured again (nothing for the other kinds). */
	void RecaptureSky(AActor* Capture)
	{
		if (const ASkyLight* Light = Cast<ASkyLight>(Capture))
		{
			Light->GetLightComponent()->SetCaptureIsDirty();
			Light->GetLightComponent()->RecaptureSky();
		}
	}

	/** A part of the plugin that keeps where the world is watched from. */
	struct FViewFollower
	{
		/** Where it has the view now. */
		TFunction<FVector(UWorld*)> Where;
		/** Tells it where, as a view of the world does. */
		TFunction<void(UWorld*, const FVector&, bool bGameView)> Tell;
		/** What it keeps round the view, if anything. */
		TFunction<FVector(UWorld*)> Window;
	};

	/**
	 * Whether the captures' views tell a follower where they are. Looking at where it has the view does not show it for
	 * sure: a cube capture's view leaves its location unset, and what is in that memory could be anything, the right place
	 * included. Before a capture's view reaches the plugin the follower is told of a place nothing stands at, and after it
	 * must still have that one; then it is told its own again.
	 */
	class FCaptureWatch
	{
	public:
		struct FCount
		{
			int32 Views = 0;
			int32 Taken = 0;
		};

		explicit FCaptureWatch(const FViewFollower& InFollower) : Follower(InFollower) {}

		void Start(UWorld* InWorld, bool bInGameView)
		{
			World = InWorld;
			bGameView = bInGameView;
			Counts.Reset();
		}

		void Stop()
		{
			World.Reset();
		}

		void SetupView(const FSceneViewFamily& Family, const FSceneView& View, bool bBefore)
		{
			UWorld* Watched = World.Get();
			const TCHAR* Kind = CaptureKind(View);
			if (!Watched || !Kind || !Family.Scene || Family.Scene->GetWorld() != Watched)
			{
				return;
			}
			if (bBefore)
			{
				Marked = &View;
				Own = Follower.Where(Watched);
				Follower.Tell(Watched, Mark(), bGameView);
			}
			else if (Marked == &View)
			{
				FCount& Count = Counts.FindOrAdd(Kind);
				++Count.Views;
				Count.Taken += Follower.Where(Watched) != Mark() ? 1 : 0;
				Follower.Tell(Watched, Own, bGameView);
				Marked = nullptr;
			}
		}

		/** By kind of capture (CaptureKind). */
		TMap<FString, FCount> Counts;

	private:
		static FVector Mark()
		{
			return FVector(7654321.0, -2345678.0, 1234567.0);
		}

		FViewFollower Follower;
		TWeakObjectPtr<UWorld> World;
		bool bGameView = false;
		const FSceneView* Marked = nullptr;
		FVector Own = FVector::ZeroVector;
	};

	/** The watch, first and last of the extensions: before and after the plugin's own. */
	class FCaptureWatchExtension : public FSceneViewExtensionBase
	{
	public:
		FCaptureWatchExtension(const FAutoRegister& AutoRegister, const TSharedRef<FCaptureWatch>& InWatch, bool bInBefore)
			: FSceneViewExtensionBase(AutoRegister), Watch(InWatch), bBefore(bInBefore)
		{
		}

		virtual int32 GetPriority() const override { return bBefore ? 1000 : -1000; }
		virtual void SetupViewFamily(FSceneViewFamily& InViewFamily) override {}
		virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override { Watch->SetupView(InViewFamily, InView, bBefore); }
		virtual void BeginRenderViewFamily(FSceneViewFamily& InViewFamily) override {}

	private:
		TSharedRef<FCaptureWatch> Watch;
		bool bBefore;
	};

	struct FCaptureStage
	{
		const TCHAR* Name;
		/** The kind of its views, as FCaptureWatch counts them (null: no capture). */
		const TCHAR* Kind;
		/** From where the world is watched. */
		FVector Offset;
		/** Whether the picture must stay as bright as without captures (a reflection or another sky light shows in it). */
		bool bSamePicture;
	};

	/**
	 * A world watched from a place that does not move, beside each kind of capture in turn, drawn every frame: the follower
	 * has the view (and its window) where it was in every one of 120 frames, then not one of the captures' views of 30 more
	 * tells it anything.
	 */
	void AddCaptureStages(FAutomationTestBase* Test, const FString& In, const FViewFollower& Follower, TFunction<UWorld*()> GetWorld, TFunction<FVector()> GetEye,
		bool bGameView, TFunction<FPicture()> GetPicture)
	{
		struct FState
		{
			TSharedPtr<FCaptureWatch> Watch;
			TArray<TSharedPtr<FCaptureWatchExtension, ESPMode::ThreadSafe>> Extensions;
			FCaptureTargets Targets;
			TWeakObjectPtr<AActor> Capture;
			TOptional<FVector> Window;
			TOptional<float> Brightness;
			int32 FramesOff = 0;
			int32 WindowOff = 0;
			FString Last;
		};
		TSharedRef<FState> State = MakeShared<FState>();
		Then([State, Follower]()
		{
			State->Watch = MakeShared<FCaptureWatch>(Follower);
			for (const bool bBefore : { true, false })
			{
				State->Extensions.Add(FSceneViewExtensions::NewExtension<FCaptureWatchExtension>(State->Watch.ToSharedRef(), bBefore));
			}
			State->Targets.Make();
		});

		static const FCaptureStage Stages[] = {
			{ TEXT("no capture"), nullptr, FVector::ZeroVector, true },
			{ TEXT("a 2D capture 100 m overhead"), TEXT("2D"), FVector(0.0, 0.0, 10000.0), true },
			{ TEXT("a 2D capture 300 m aside"), TEXT("2D"), FVector(30000.0, 0.0, 10000.0), true },
			{ TEXT("a cube capture 100 m overhead"), TEXT("cube"), FVector(0.0, 0.0, 10000.0), true },
			{ TEXT("no capture again"), nullptr, FVector::ZeroVector, true },
			{ TEXT("a planar reflection"), TEXT("planar reflection"), FVector(0.0, 0.0, -200.0), false },
			{ TEXT("a sky light captured every frame"), TEXT("sky or reflection"), FVector(0.0, 0.0, 10000.0), false },
		};
		for (const FCaptureStage& Stage : Stages)
		{
			const FString Name = In + TEXT(", ") + Stage.Name;
			Then([State, Stage, GetWorld, GetEye]()
			{
				UWorld* World = GetWorld();
				if (State->Capture.IsValid())
				{
					State->Capture->Destroy();
				}
				State->Capture = nullptr;
				State->FramesOff = 0;
				State->WindowOff = 0;
				State->Last.Reset();
				if (!World || !Stage.Kind)
				{
					return;
				}
				State->Capture = SpawnCapture(World, Stage.Kind, GetEye() + Stage.Offset, State->Targets);
			});
			auto CaptureSky = [State]() { RecaptureSky(State->Capture.Get()); };
			EachFrame(40, CaptureSky);
			EachFrame(120, [State, Follower, GetWorld, GetEye, CaptureSky]()
			{
				UWorld* World = GetWorld();
				if (!World)
				{
					++State->FramesOff;
					return;
				}
				const FVector Eye = GetEye();
				const FVector Has = Follower.Where(World);
				if (!Has.Equals(Eye, 1.0))
				{
					++State->FramesOff;
					State->Last = FString::Printf(TEXT("at %s, watched from %s"), *Has.ToString(), *Eye.ToString());
				}
				if (Follower.Window)
				{
					const FVector Window = Follower.Window(World);
					if (!State->Window.IsSet())
					{
						State->Window = Window;
					}
					// (Its height is the ground's, not the view's.)
					if (!FVector2D(Window).Equals(FVector2D(State->Window.GetValue()), 1.0))
					{
						++State->WindowOff;
						State->Last += FString::Printf(TEXT(" window at %s, was at %s"), *Window.ToString(), *State->Window->ToString());
					}
				}
				CaptureSky();
			});
			Then([Test, State, Stage, Name, Follower, GetWorld, GetEye, GetPicture, bGameView]()
			{
				Test->TestEqual(FString::Printf(TEXT("%s: frames of 120 with the view elsewhere (%s)"), *Name, *State->Last), State->FramesOff, 0);
				if (Follower.Window && State->Window.IsSet())
				{
					Test->TestEqual(FString::Printf(TEXT("%s: frames of 120 with the window elsewhere (%s)"), *Name, *State->Last), State->WindowOff, 0);
					if (!Stage.Kind)
					{
						// (Whether it is round the view at all: else it could not show that it left.)
						const double Off = FVector2D::Distance(FVector2D(State->Window.GetValue()), FVector2D(GetEye()));
						Test->TestTrue(FString::Printf(TEXT("%s: the window is round the view (%.0f cm off it)"), *Name, Off), Off < 1000.0);
					}
				}
				if (GetPicture && Stage.bSamePicture)
				{
					const FPicture Picture = GetPicture();
					Save(Picture, FString::Printf(TEXT("Captures_%s"), *FString(Stage.Name).Replace(TEXT(" "), TEXT("_"))));
					if (Test->TestTrue(FString::Printf(TEXT("%s: the picture reads back"), *Name), Picture.IsValid()))
					{
						const float Mean = Measure(Picture, FIntRect(0, 0, Picture.Size.X, Picture.Size.Y)).Mean;
						if (!State->Brightness.IsSet())
						{
							State->Brightness = Mean;
						}
						Test->AddInfo(FString::Printf(TEXT("%s: the picture's mean luminance %.2f, %.2f without captures"), *Name, Mean, State->Brightness.GetValue()));
						// (Measured: none between two without captures, 0.02 to 0.14 with one, 63 with a cube one taken for the view.)
						Test->TestTrue(FString::Printf(TEXT("%s: the picture is as bright as without captures"), *Name), FMath::Abs(Mean - State->Brightness.GetValue()) < 1.0f);
					}
				}
				State->Watch->Start(GetWorld(), bGameView);
			});
			EachFrame(30, CaptureSky);
			Then([Test, State, Stage, Name]()
			{
				State->Watch->Stop();
				const FCaptureWatch::FCount Own = Stage.Kind ? State->Watch->Counts.FindRef(Stage.Kind) : FCaptureWatch::FCount();
				if (Stage.Kind)
				{
					Test->TestTrue(FString::Printf(TEXT("%s: its views were set up"), *Name), Own.Views > 0);
				}
				for (const TPair<FString, FCaptureWatch::FCount>& Count : State->Watch->Counts)
				{
					Test->AddInfo(FString::Printf(TEXT("%s: %d %s views, %d of them taken for the one that watches"), *Name, Count.Value.Views, *Count.Key, Count.Value.Taken));
					Test->TestEqual(FString::Printf(TEXT("%s: %s views taken for the one that watches"), *Name, *Count.Key), Count.Value.Taken, 0);
				}
			});
		}
		Then([State]()
		{
			State->Extensions.Reset();
			if (State->Capture.IsValid())
			{
				State->Capture->Destroy();
			}
		});
	}

	/** The stages in the editor's world, seen from its viewport, then in a play session, seen by its player. */
	void AddCaptureStagesInBothWorlds(FAutomationTestBase* Test, const TSharedRef<FRestore>& Restore, const FViewFollower& Follower, bool bPictures)
	{
		static const FVector EditorAt(3000.0, -900.0, 400.0);
		auto EditorWorld = []() -> UWorld* { return GEditor->GetEditorWorldContext().World(); };
		auto PlayWorld = []() -> UWorld* { return GEditor->PlayWorld; };
		Then([Test, Restore, EditorWorld]()
		{
			FLevelEditorViewportClient* Client = nullptr;
			for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
			{
				Client = !Client && C && C->IsPerspective() && C->Viewport ? C : Client;
			}
			if (Test->TestNotNull(TEXT("a perspective level editor viewport"), Client))
			{
				Client->SetRealtime(true);
				Client->SetViewLocation(EditorAt);
				Client->SetViewRotation(FRotator(-10.0, -38.0, 0.0));
				Client->Invalidate();
			}
			SetWorld(*Restore, EditorWorld());
			GShaderCompilingManager->FinishAllCompilation();
		});
		WaitFrames(60);
		AddCaptureStages(Test, TEXT("editor"), Follower, EditorWorld, []() { return EditorAt; }, false, nullptr);

		Restore->PinPlayWindow();
		ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]() { return GEditor->PlayWorld != nullptr; }));
		WaitFrames(30);
		Then([Restore, PlayWorld]() { SetWorld(*Restore, PlayWorld()); GShaderCompilingManager->FinishAllCompilation(); });
		WaitFrames(120);
		auto Eye = [PlayWorld]()
		{
			const UWorld* World = PlayWorld();
			const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
			return Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
		};
		TFunction<FPicture()> Picture;
		if (bPictures)
		{
			Picture = [PlayWorld]()
			{
				const UWorld* World = PlayWorld();
				return ReadViewport(World && World->GetGameViewport() ? World->GetGameViewport()->Viewport : nullptr);
			};
		}
		AddCaptureStages(Test, TEXT("play"), Follower, PlayWorld, Eye, true, Picture);
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		Finish(Restore);
	}
}

// Where the world is watched from (the weather, the surfaces, the sound and whether the view is indoors stand on it).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQACapturesWorldViewTest, "DreamQA.Captures.WorldView", DreamQA::Flags)
bool FDreamQACapturesWorldViewTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
	FViewFollower Follower;
	Follower.Where = [](UWorld* World)
	{
		const UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
		return Clock ? Clock->GetViewLocation() : FVector::ZeroVector;
	};
	Follower.Tell = [](UWorld* World, const FVector& Location, bool bGameView)
	{
		if (UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>())
		{
			Clock->ReportViewLocation(Location, bGameView);
		}
	};
	AddCaptureStagesInBothWorlds(this, Restore, Follower, true);
	return true;
}

// Where the wind has the view, and the window of its volume (which follows the player's camera where there is one, and
// the reported view where there is none: the editor).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQACapturesWindViewTest, "DreamQA.Captures.WindView", DreamQA::Flags)
bool FDreamQACapturesWindViewTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
	FViewFollower Follower;
	Follower.Where = [](UWorld* World)
	{
		const UDreamWindSubsystem* Wind = World->GetSubsystem<UDreamWindSubsystem>();
		return Wind ? Wind->GetViewOrigin() : FVector::ZeroVector;
	};
	Follower.Tell = [](UWorld* World, const FVector& Location, bool bGameView)
	{
		if (UDreamWindSubsystem* Wind = World->GetSubsystem<UDreamWindSubsystem>())
		{
			Wind->ReportViewOrigin(Location, bGameView);
		}
	};
	Follower.Window = [](UWorld* World)
	{
		const UDreamWindSubsystem* Wind = World->GetSubsystem<UDreamWindSubsystem>();
		return Wind ? Wind->GetVolumeCenter() : FVector::ZeroVector;
	};
	AddCaptureStagesInBothWorlds(this, Restore, Follower, false);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------

// The sky clouds beside captures. What every view's clouds read (the sun maps, the panorama the sky light shows, ...) is
// drawn once a frame round where the world is watched from, by a view that watches it: a capture is drawn before that
// view, and drew them round itself. And every view's own clouds are drawn from where it stands.
namespace DreamQA
{
	/** Where a view's rays start from, by its projection alone: where two of them, unprojected at two depths, meet. */
	FVector RaysMeet(const FSceneView& View)
	{
		const FMatrix ToWorld = View.ViewMatrices.GetWorldToClip().Inverse();
		auto At = [&ToWorld](double X, double Y, double Depth)
		{
			const FVector4 P = ToWorld.TransformFVector4(FVector4(X, Y, Depth, 1.0));
			return FVector(P.X, P.Y, P.Z) / P.W;
		};
		const FVector A = At(-0.7, 0.4, 0.5);
		const FVector B = At(0.7, -0.4, 0.5);
		const FVector U = (At(-0.7, 0.4, 0.02) - A).GetSafeNormal();
		const FVector V = (At(0.7, -0.4, 0.02) - B).GetSafeNormal();
		// (The point of the first ray nearest the second.)
		const FVector W = A - B;
		const double Uv = U | V;
		return A + U * ((Uv * (V | W) - (U | W)) / FMath::Max(1.0 - Uv * Uv, 1.0e-9));
	}

	class FCloudTrace : public IDreamSkyCloudTrace
	{
	public:
		struct FView
		{
			/** What captures (CaptureKind), "watching" for a view that watches the world. */
			FString Kind;
			FVector From = FVector::ZeroVector;
			FVector RaysMeetAt = FVector::ZeroVector;
			bool bOverCloudBase = false;
			/** Whether the view's location and its origin are the same numbers. */
			bool bLocationIsOrigin = false;
			/** The render thread's frame counter, as the renderer counts frames. */
			uint64 Frame = 0;
		};

		struct FShared
		{
			FString What;
			bool bByCapture = false;
			FVector Round = FVector::ZeroVector;
			uint64 Frame = 0;
		};

		explicit FCloudTrace(const FSceneInterface* InScene) : Scene(InScene) {}

		virtual void OnView(const FSceneView& View, const FVector& From, bool bOverCloudBase) override
		{
			if (View.Family && View.Family->Scene == Scene)
			{
				const TCHAR* Kind = CaptureKind(View);
				Views.Add({ Kind ? Kind : TEXT("watching"), From, RaysMeet(View), bOverCloudBase, View.ViewLocation == View.ViewMatrices.GetViewOrigin(), GFrameCounterRenderThread });
			}
		}

		virtual void OnShared(const FSceneView& View, const TCHAR* What, const FVector& Round) override
		{
			if (View.Family && View.Family->Scene == Scene)
			{
				Shared.Add({ What, CaptureKind(View) != nullptr, Round, GFrameCounterRenderThread });
			}
		}

		/** (Read once it is no longer set.) */
		TArray<FView> Views;
		TArray<FShared> Shared;

	private:
		const FSceneInterface* Scene;
	};

	/** The trace of a world's clouds over some frames: Start, frames, Stop. */
	struct FCloudTraceRun
	{
		TSharedPtr<FCloudTrace, ESPMode::ThreadSafe> Trace;

		~FCloudTraceRun()
		{
			Stop();
		}

		void Start(UWorld* World)
		{
			Trace = MakeShared<FCloudTrace, ESPMode::ThreadSafe>(World ? World->Scene : nullptr);
			IDreamSkyCloudTrace::Set(Trace);
			bOn = true;
		}

		void Stop()
		{
			if (bOn)
			{
				bOn = false;
				IDreamSkyCloudTrace::Set(nullptr);
			}
		}

	private:
		bool bOn = false;
	};

	/** The mean change of two pictures over the sky (bGround: over the ground and what stands on it), clear of the horizon. */
	float PartChange(const FPicture& A, const FPicture& B, bool bGround)
	{
		return Change(A, B, bGround ? FIntRect(0, int32(A.Size.Y * 0.64f), A.Size.X, A.Size.Y) : FIntRect(0, 0, A.Size.X, int32(A.Size.Y * 0.60f)));
	}

	/**
	 * How much two pictures of a still view without captures may differ (levels). Set before the test was run on anything:
	 * 1.5 times the largest mean difference between any two of 16 pictures 60 frames apart, over two launches (240 pairs:
	 * 0.268 over the sky, 0.531 over the ground), rounded up to 0.1.
	 */
	constexpr float SkyNoise = 0.5f;
	constexpr float GroundNoise = 0.8f;

	/** Every shared thing drawn: by whom, round where (Place), how often. Returns how often each was. */
	TMap<FString, int32> CheckShared(FAutomationTestBase* Test, const FString& Name, const FCloudTrace& Trace, const FVector& Place, bool bByCaptures)
	{
		TMap<FString, int32> Counts;
		TMap<FString, int32> Wrong;
		int32 ByTheOther = 0;
		FString Last;
		for (const FCloudTrace::FShared& S : Trace.Shared)
		{
			++Counts.FindOrAdd(S.What);
			ByTheOther += S.bByCapture != bByCaptures ? 1 : 0;
			// (A sun map's middle is the nearest of its texels: 500 m ones near, 2812.5 m far.)
			const double Texel = S.What == TEXT("near sun map") ? 50000.0 : (S.What == TEXT("far sun map") ? 281250.0 : 0.0);
			const bool bRound = Texel > 0.0
				? FMath::Abs(S.Round.X - Place.X) <= 0.5 * Texel + 1.0 && FMath::Abs(S.Round.Y - Place.Y) <= 0.5 * Texel + 1.0
				: S.Round.Equals(Place, 1.0);
			if (!bRound)
			{
				++Wrong.FindOrAdd(S.What);
				Last = FString::Printf(TEXT("%s round %s, not %s"), *S.What, *S.Round.ToString(), *Place.ToString());
			}
		}
		for (const TCHAR* What : { TEXT("near sun map"), TEXT("far sun map"), TEXT("storm proximity"), TEXT("panorama"), TEXT("ground shadow") })
		{
			Test->TestTrue(FString::Printf(TEXT("%s: the %s is drawn"), *Name, What), Counts.FindRef(What) > 0);
			Test->TestEqual(FString::Printf(TEXT("%s: the %s drawn round another place (%s)"), *Name, What, *Last), Wrong.FindRef(What), 0);
		}
		Test->TestEqual(FString::Printf(TEXT("%s: drawn by %s"), *Name, bByCaptures ? TEXT("a view that watches") : TEXT("a capture")), ByTheOther, 0);
		return Counts;
	}
}

// A 2D capture 50 and 200 km off, beside a player who stands still: the player's picture stays as it is without one, and
// what the clouds of every view read is drawn as often, round the player, and never by the capture.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQACapturesSharedCloudsTest, "DreamQA.Captures.SharedClouds", DreamQA::Flags)
bool FDreamQACapturesSharedCloudsTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
	struct FState
	{
		FCloudTraceRun Run;
		FPicture Before;
		FPicture Still;
		TMap<FString, int32> Usual;
		TWeakObjectPtr<AActor> Capture;
		FCaptureTargets Targets;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto PlayWorld = []() -> UWorld* { return GEditor->PlayWorld; };
	auto Picture = [PlayWorld]()
	{
		const UWorld* World = PlayWorld();
		return ReadViewport(World && World->GetGameViewport() ? World->GetGameViewport()->Viewport : nullptr);
	};
	auto Eye = [PlayWorld]()
	{
		const UWorld* World = PlayWorld();
		const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		return Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	};
	auto Same = [this, State](const FString& Name, const FPicture& P)
	{
		Save(P, TEXT("SharedClouds_") + Name.Replace(TEXT(" "), TEXT("_")));
		if (TestTrue(FString::Printf(TEXT("%s: the picture reads back"), *Name), P.IsValid() && P.Size == State->Still.Size))
		{
			const float Sky = PartChange(State->Still, P, false);
			const float Ground = PartChange(State->Still, P, true);
			AddInfo(FString::Printf(TEXT("%s: against the picture without a capture, the sky changes by %.3f levels (%.1f at most), the ground by %.3f (%.1f)"),
				*Name, Sky, SkyNoise, Ground, GroundNoise));
			TestTrue(FString::Printf(TEXT("%s: the sky is as without a capture (%.3f)"), *Name, Sky), Sky >= 0.0f && Sky <= SkyNoise);
			TestTrue(FString::Printf(TEXT("%s: the ground is as without a capture (%.3f)"), *Name, Ground), Ground >= 0.0f && Ground <= GroundNoise);
		}
	};

	Restore->PinPlayWindow();
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([PlayWorld]() { return PlayWorld() != nullptr; }));
	WaitFrames(30);
	Then([Restore, State, PlayWorld]()
	{
		SetWorld(*Restore, PlayWorld());
		State->Targets.Make();
		GShaderCompilingManager->FinishAllCompilation();
	});
	WaitFrames(300);
	Then([State, Picture]() { State->Before = Picture(); });
	WaitFrames(60);
	Then([State, Picture, Same]()
	{
		State->Still = Picture();
		Same(TEXT("no capture"), State->Before);
	});
	Then([State, PlayWorld]() { State->Run.Start(PlayWorld()); });
	WaitFrames(96);
	Then([this, State, Eye]()
	{
		State->Run.Stop();
		State->Usual = CheckShared(this, TEXT("no capture"), *State->Run.Trace, Eye(), false);
	});
	for (const double Away : { 5.0e6, 2.0e7 })
	{
		const FString Name = FString::Printf(TEXT("a capture %.0f km off"), Away / 1.0e5);
		Then([State, PlayWorld, Eye, Away]()
		{
			State->Capture = SpawnCapture(PlayWorld(), TEXT("2D"), Eye() + FVector(Away, 0.0, 10000.0), State->Targets);
		});
		WaitFrames(300);
		Then([State, PlayWorld]() { State->Run.Start(PlayWorld()); });
		WaitFrames(96);
		Then([this, State, Name, Eye, Picture, Same]()
		{
			State->Run.Stop();
			const FCloudTrace& Trace = *State->Run.Trace;
			TestTrue(FString::Printf(TEXT("%s: it draws clouds of its own"), *Name), Trace.Views.ContainsByPredicate([](const FCloudTrace::FView& V) { return V.Kind == TEXT("2D"); }));
			for (const TPair<FString, int32>& Count : CheckShared(this, Name, Trace, Eye(), false))
			{
				const int32 Usual = State->Usual.FindRef(Count.Key);
				AddInfo(FString::Printf(TEXT("%s: the %s drawn %d times in 96 frames, %d without a capture"), *Name, *Count.Key, Count.Value, Usual));
				// (The frames it is counted over may begin on another turn of the two cascades, or be one more or less.)
				TestTrue(FString::Printf(TEXT("%s: the %s is drawn as often as without a capture (%d, %d)"), *Name, *Count.Key, Count.Value, Usual), FMath::Abs(Count.Value - Usual) <= 2);
			}
			Same(Name, Picture());
			if (State->Capture.IsValid())
			{
				State->Capture->Destroy();
			}
		});
		WaitFrames(300);
	}
	Then([Picture, Same]() { Same(TEXT("no capture again"), Picture()); });
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	Finish(Restore);
	return true;
}

// A world no view watches, shown through a capture alone, which says where it is watched from (ReportView): what the
// clouds read is drawn by the capture, round that place and not its own.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQACapturesAloneTest, "DreamQA.Captures.CloudsAlone", DreamQA::Flags)
bool FDreamQACapturesAloneTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
	{
		if (C)
		{
			C->SetRealtime(false);
		}
	}
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
	static const FVector Place(12345.0, -6789.0, 321.0);
	struct FState
	{
		FCloudTraceRun Run;
		TWeakObjectPtr<ASceneCapture2D> Capture;
		FCaptureTargets Targets;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto EditorWorld = []() -> UWorld* { return GEditor->GetEditorWorldContext().World(); };
	auto Draw = [State, EditorWorld]()
	{
		if (UDreamWorldSubsystem* Clock = EditorWorld()->GetSubsystem<UDreamWorldSubsystem>())
		{
			Clock->ReportViewLocation(Place, false);
		}
		if (State->Capture.IsValid())
		{
			State->Capture->GetCaptureComponent2D()->CaptureScene();
		}
	};
	WaitFrames(30);
	Then([Restore, State, EditorWorld]()
	{
		SetWorld(*Restore, EditorWorld());
		State->Targets.Make();
		GShaderCompilingManager->FinishAllCompilation();
		State->Capture = Cast<ASceneCapture2D>(SpawnCapture(EditorWorld(), TEXT("2D"), Place + FVector(5.0e6, 0.0, 10000.0), State->Targets));
		State->Capture->GetCaptureComponent2D()->bCaptureEveryFrame = false;
		State->Capture->GetCaptureComponent2D()->bCaptureOnMovement = false;
	});
	EachFrame(120, Draw);
	Then([State, EditorWorld]() { State->Run.Start(EditorWorld()); });
	EachFrame(96, Draw);
	Then([this, State]()
	{
		State->Run.Stop();
		const FCloudTrace& Trace = *State->Run.Trace;
		int32 Watching = 0;
		for (const FCloudTrace::FView& V : Trace.Views)
		{
			Watching += V.Kind == TEXT("watching") ? 1 : 0;
		}
		// (Otherwise it is not the case it is about: an editor viewport drew the world meanwhile.)
		TestEqual(TEXT("captures alone: views that watch the world"), Watching, 0);
		for (const TPair<FString, int32>& Count : CheckShared(this, TEXT("captures alone"), Trace, Place, true))
		{
			AddInfo(FString::Printf(TEXT("captures alone: the %s drawn %d times in 96 frames"), *Count.Key, Count.Value));
		}
		if (State->Capture.IsValid())
		{
			State->Capture->Destroy();
		}
	});
	Finish(Restore);
	return true;
}

// A clock that keeps a game's view far off (one ejected from, say), while an editor viewport watches the world: what the
// clouds read is drawn round that viewport, and beside captures round the very same place. Then only a capture shows the
// world, which says anew where it is watched from (ReportView): it is drawn round that place.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQACapturesCloudsPlaceTest, "DreamQA.Captures.CloudsPlace", DreamQA::Flags)
bool FDreamQACapturesCloudsPlaceTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
	static const FVector EditorAt(3000.0, -900.0, 400.0);
	static const FVector GameAt = EditorAt + FVector(3.0e6, -2.0e6, 700.0);
	static const FVector AloneAt(-1234567.0, 2345678.0, 321.0);
	struct FState
	{
		FCloudTraceRun Run;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AActor> Capture;
		FCaptureTargets Targets;
		/** Without captures: every place each shared thing was drawn round, and how often it was. */
		TMap<FString, TArray<FVector>> Places;
		TMap<FString, int32> Usual;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto EditorWorld = []() -> UWorld* { return GEditor->GetEditorWorldContext().World(); };
	auto Clock = [EditorWorld]() { return EditorWorld()->GetSubsystem<UDreamWorldSubsystem>(); };

	WaitFrames(30);
	Then([this, Restore, State, EditorWorld, Clock]()
	{
		State->World = EditorWorld();
		FLevelEditorViewportClient* Client = nullptr;
		for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
		{
			const bool bThis = !Client && C && C->IsPerspective() && C->Viewport;
			Client = bThis ? C : Client;
			if (C)
			{
				C->SetRealtime(bThis);
			}
		}
		if (TestNotNull(TEXT("a perspective level editor viewport"), Client))
		{
			Client->SetViewLocation(EditorAt);
			Client->SetViewRotation(FRotator(-10.0, -38.0, 0.0));
			Client->Invalidate();
		}
		SetWorld(*Restore, EditorWorld());
		State->Targets.Make();
		GShaderCompilingManager->FinishAllCompilation();
		// (This world's clock has had a game's view from now on: the new map at the end brings another clock.)
		Clock()->ReportView(GameAt, FRotator::ZeroRotator, true);
	});

	struct FStage { const TCHAR* Name; const TCHAR* Kind; };
	static const FStage Stages[] = {
		{ TEXT("no capture"), nullptr },
		{ TEXT("a 2D capture"), TEXT("2D") },
		{ TEXT("a cube capture"), TEXT("cube") },
		{ TEXT("no capture again"), nullptr },
	};
	for (const FStage& Stage : Stages)
	{
		Then([State, Stage, EditorWorld]()
		{
			if (State->Capture.IsValid())
			{
				State->Capture->Destroy();
			}
			State->Capture = Stage.Kind ? SpawnCapture(EditorWorld(), Stage.Kind, EditorAt + FVector(4000.0, -3000.0, 2000.0), State->Targets) : nullptr;
		});
		WaitFrames(60);
		Then([State, EditorWorld]() { State->Run.Start(EditorWorld()); });
		WaitFrames(96);
		Then([this, State, Stage, Clock]()
		{
			State->Run.Stop();
			const FCloudTrace& Trace = *State->Run.Trace;
			const FString Name = Stage.Name;
			// (Otherwise it is not the case it is about.)
			TestTrue(FString::Printf(TEXT("%s: the clock keeps the game's view (%s)"), *Name, *Clock()->GetViewLocation().ToString()), Clock()->GetViewLocation() == GameAt);
			TestTrue(FString::Printf(TEXT("%s: the capture draws clouds, and only then"), *Name),
				Trace.Views.ContainsByPredicate([](const FCloudTrace::FView& V) { return V.Kind != TEXT("watching"); }) == (Stage.Kind != nullptr));
			const TMap<FString, int32> Counts = CheckShared(this, Name, Trace, EditorAt, false);
			TMap<FString, TArray<FVector>> Places;
			for (const FCloudTrace::FShared& S : Trace.Shared)
			{
				Places.FindOrAdd(S.What).AddUnique(S.Round);
			}
			if (State->Usual.IsEmpty())
			{
				State->Usual = Counts;
				State->Places = Places;
			}
			// Every frame a view that watches the world drew in has what it reads drawn in it as well, a capture there or not:
			// the storm proximity and the ground shadow, one of the two sun maps (they take turns), and in every fourth frame
			// the panorama. (Not counted against the stage without a capture: a viewport on a busy machine may draw some frames
			// fewer, and a frame it does not draw in has none of them.)
			TSet<uint64> Watched;
			for (const FCloudTrace::FView& V : Trace.Views)
			{
				if (V.Kind == TEXT("watching"))
				{
					Watched.Add(V.Frame);
				}
			}
			TMap<FString, TSet<uint64>> Drawn;
			for (const FCloudTrace::FShared& S : Trace.Shared)
			{
				Drawn.FindOrAdd(S.What).Add(S.Frame);
			}
			auto Without = [&Watched](TFunctionRef<bool(uint64)> Has)
			{
				int32 Missed = 0;
				for (const uint64 Frame : Watched)
				{
					Missed += Has(Frame) ? 0 : 1;
				}
				return Missed;
			};
			const TSet<uint64> Near = Drawn.FindRef(TEXT("near sun map"));
			const TSet<uint64> Far = Drawn.FindRef(TEXT("far sun map"));
			const TSet<uint64> Panorama = Drawn.FindRef(TEXT("panorama"));
			AddInfo(FString::Printf(TEXT("%s: a view that watches drew in %d of the 96 frames"), *Name, Watched.Num()));
			TestTrue(FString::Printf(TEXT("%s: a view that watches drew in most frames (%d of 96)"), *Name, Watched.Num()), Watched.Num() >= 64);
			for (const TCHAR* What : { TEXT("storm proximity"), TEXT("ground shadow") })
			{
				const TSet<uint64> Frames = Drawn.FindRef(What);
				TestEqual(FString::Printf(TEXT("%s: frames a view that watches drew in without the %s"), *Name, What),
					Without([&Frames](uint64 Frame) { return Frames.Contains(Frame); }), 0);
			}
			TestEqual(FString::Printf(TEXT("%s: frames a view that watches drew in without a sun map"), *Name),
				Without([&Near, &Far](uint64 Frame) { return Near.Contains(Frame) || Far.Contains(Frame); }), 0);
			TestEqual(FString::Printf(TEXT("%s: every fourth frame a view that watches drew in without the panorama"), *Name),
				Without([&Panorama](uint64 Frame) { return (Frame & 3) != 0 || Panorama.Contains(Frame); }), 0);
			for (const TPair<FString, int32>& Count : Counts)
			{
				const int32 Usual = State->Usual.FindRef(Count.Key);
				const TArray<FVector>& Here = Places.FindOrAdd(Count.Key);
				const TArray<FVector>& Before = State->Places.FindOrAdd(Count.Key);
				AddInfo(FString::Printf(TEXT("%s: the %s drawn %d times in 96 frames (%d without a capture), round %d place(s), the first %s"),
					*Name, *Count.Key, Count.Value, Usual, Here.Num(), Here.IsEmpty() ? TEXT("none") : *Here[0].ToString()));
				// (To the last bit.)
				TestTrue(FString::Printf(TEXT("%s: the %s is drawn round the very place it is without a capture"), *Name, *Count.Key),
					Here.Num() == 1 && Before.Num() == 1 && Here[0] == Before[0]);
			}
		});
	}

	// And with a capture alone, once no viewport draws the world any more.
	Then([State, EditorWorld]()
	{
		for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
		{
			if (C)
			{
				C->SetRealtime(false);
			}
		}
		ASceneCapture2D* Capture = Cast<ASceneCapture2D>(SpawnCapture(EditorWorld(), TEXT("2D"), AloneAt + FVector(5.0e6, 0.0, 10000.0), State->Targets));
		Capture->GetCaptureComponent2D()->bCaptureEveryFrame = false;
		Capture->GetCaptureComponent2D()->bCaptureOnMovement = false;
		State->Capture = Capture;
	});
	auto Draw = [State, Clock]()
	{
		Clock()->ReportView(AloneAt, FRotator::ZeroRotator, true);
		if (const ASceneCapture2D* Capture = Cast<ASceneCapture2D>(State->Capture.Get()))
		{
			Capture->GetCaptureComponent2D()->CaptureScene();
		}
	};
	EachFrame(60, Draw);
	Then([State, EditorWorld]() { State->Run.Start(EditorWorld()); });
	EachFrame(96, Draw);
	Then([this, State]()
	{
		State->Run.Stop();
		const FCloudTrace& Trace = *State->Run.Trace;
		TestFalse(TEXT("a capture alone: a view that watches the world"), Trace.Views.ContainsByPredicate([](const FCloudTrace::FView& V) { return V.Kind == TEXT("watching"); }));
		CheckShared(this, TEXT("a capture alone"), Trace, AloneAt, true);
		if (State->Capture.IsValid())
		{
			State->Capture->Destroy();
		}
	});
	Finish(Restore);
	Then([this, State, EditorWorld, Clock]()
	{
		TestTrue(TEXT("the world whose clock had a game's view is gone"), State->World.Get() != EditorWorld());
		TestTrue(TEXT("and the new one's clock has neither place"), !Clock() || (Clock()->GetViewLocation() != GameAt && Clock()->GetViewLocation() != AloneAt));
	});
	return true;
}

// Where each kind of view's clouds are drawn from: where its rays start, which no name says for sure. After the plugin has
// taken what it takes of the views, each is told a ViewLocation nothing stands at (a cube capture's is whatever was in
// its memory, a reflection capture's is the origin, a planar reflection's its parent's): the clouds must not be drawn
// from it. A planar reflection's are drawn from the mirrored place: seen from there, each thing stands where the light
// from it, turned back by the plane as a mirror turns it, meets the eye.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQACapturesCloudViewsTest, "DreamQA.Captures.CloudViews", DreamQA::Flags)
bool FDreamQACapturesCloudViewsTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);

	/** Last of the extensions: gives every view of a world a location it does not stand at. */
	class FWrongLocation : public FSceneViewExtensionBase
	{
	public:
		FWrongLocation(const FAutoRegister& AutoRegister, const FSceneInterface* InScene) : FSceneViewExtensionBase(AutoRegister), Scene(InScene) {}
		virtual int32 GetPriority() const override { return -1000; }
		virtual void SetupViewFamily(FSceneViewFamily& InViewFamily) override {}
		virtual void BeginRenderViewFamily(FSceneViewFamily& InViewFamily) override {}
		virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override
		{
			if (InViewFamily.Scene == Scene)
			{
				// (High over any cloud, too.)
				InView.ViewLocation = FVector(7654321.0, -2345678.0, 6543210.0);
			}
		}

	private:
		const FSceneInterface* Scene;
	};

	struct FState
	{
		FCloudTraceRun Run;
		TSharedPtr<FWrongLocation, ESPMode::ThreadSafe> Wrong;
		TWeakObjectPtr<AActor> Capture;
		FCaptureTargets Targets;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	static const FVector EditorAt(3000.0, -900.0, 400.0);
	auto EditorWorld = []() -> UWorld* { return GEditor->GetEditorWorldContext().World(); };
	auto PlayWorld = []() -> UWorld* { return GEditor->PlayWorld; };
	auto PlayEye = [PlayWorld]()
	{
		const UWorld* World = PlayWorld();
		const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		return Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	};

	auto AddStages = [this, State](const FString& In, TFunction<UWorld*()> GetWorld, TFunction<FVector()> GetEye)
	{
		// What a view that watches has as its location, it has as its origin, to the last bit: what its clouds are drawn
		// from is what it was.
		Then([State, GetWorld]() { State->Run.Start(GetWorld()); });
		WaitFrames(20);
		Then([this, State, In]()
		{
			State->Run.Stop();
			int32 Seen = 0;
			int32 Apart = 0;
			for (const FCloudTrace::FView& V : State->Run.Trace->Views)
			{
				Seen += V.Kind == TEXT("watching") ? 1 : 0;
				Apart += V.Kind == TEXT("watching") && !V.bLocationIsOrigin ? 1 : 0;
			}
			TestTrue(FString::Printf(TEXT("%s: the view that watches draws clouds"), *In), Seen > 0);
			TestEqual(FString::Printf(TEXT("%s: views that watch whose location is not their origin (of %d)"), *In, Seen), Apart, 0);
		});
		Then([State, GetWorld]() { State->Wrong = FSceneViewExtensions::NewExtension<FWrongLocation>(GetWorld()->Scene); });

		struct FStage { const TCHAR* Kind; FVector Offset; };
		static const FStage Stages[] = {
			{ nullptr, FVector::ZeroVector },
			{ TEXT("2D"), FVector(4000.0, -3000.0, 2000.0) },
			{ TEXT("cube"), FVector(-5000.0, 2000.0, 3000.0) },
			{ TEXT("planar reflection"), FVector(0.0, 0.0, -150.0) },
			{ TEXT("sky or reflection"), FVector(2000.0, 6000.0, 1000.0) },
		};
		for (const FStage& Stage : Stages)
		{
			const FString Name = In + TEXT(", ") + (Stage.Kind ? Stage.Kind : TEXT("the view that watches"));
			Then([State, Stage, GetWorld, GetEye]()
			{
				if (State->Capture.IsValid())
				{
					State->Capture->Destroy();
				}
				State->Capture = Stage.Kind ? SpawnCapture(GetWorld(), Stage.Kind, GetEye() + Stage.Offset, State->Targets) : nullptr;
			});
			auto CaptureSky = [State]() { RecaptureSky(State->Capture.Get()); };
			EachFrame(60, CaptureSky);
			Then([State, GetWorld]() { State->Run.Start(GetWorld()); });
			EachFrame(10, CaptureSky);
			Then([this, State, Stage, Name, GetEye]()
			{
				State->Run.Stop();
				const FVector Eye = GetEye();
				const FVector At = Eye + Stage.Offset;
				const FString Kind = Stage.Kind ? Stage.Kind : TEXT("watching");
				// (The plane lies flat at At.)
				const FVector Expected = Kind == TEXT("planar reflection") ? FVector(Eye.X, Eye.Y, 2.0 * At.Z - Eye.Z) : At;
				int32 Seen = 0;
				int32 Elsewhere = 0;
				int32 Over = 0;
				int32 RaysElsewhere = 0;
				FVector From = FVector::ZeroVector;
				FVector Rays = FVector::ZeroVector;
				for (const FCloudTrace::FView& V : State->Run.Trace->Views)
				{
					if (V.Kind != Kind)
					{
						continue;
					}
					++Seen;
					From = V.From;
					Rays = V.RaysMeetAt;
					Elsewhere += V.From.Equals(V.RaysMeetAt, 1.0) ? 0 : 1;
					RaysElsewhere += V.RaysMeetAt.Equals(Expected, 1.0) ? 0 : 1;
					Over += V.bOverCloudBase ? 1 : 0;
				}
				AddInfo(FString::Printf(TEXT("%s: %d views, drawn from %s, their rays meet at %s, expected %s"), *Name, Seen, *From.ToString(), *Rays.ToString(), *Expected.ToString()));
				TestTrue(FString::Printf(TEXT("%s: it draws clouds"), *Name), Seen > 0);
				TestEqual(FString::Printf(TEXT("%s: clouds not drawn from where the rays start (%s, %s)"), *Name, *From.ToString(), *Rays.ToString()), Elsewhere, 0);
				TestEqual(FString::Printf(TEXT("%s: rays not starting where the view stands (%s, %s)"), *Name, *Rays.ToString(), *Expected.ToString()), RaysElsewhere, 0);
				TestEqual(FString::Printf(TEXT("%s: views counted as over the clouds"), *Name), Over, 0);
				if (Kind == TEXT("planar reflection") && Seen > 0)
				{
					// A mirror's law: what is seen of a point up in the air along the ray from the place the clouds are drawn
					// from comes off the plane at the angle the eye looks at it.
					for (const FVector& Point : { Eye + FVector(30000.0, 20000.0, 150000.0), Eye + FVector(-80000.0, 10000.0, 120000.0) })
					{
						const double Rise = Point.Z - From.Z;
						const FVector Mirror = From + (Point - From) * ((At.Z - From.Z) / (FMath::Abs(Rise) > 1.0 ? Rise : 1.0));
						const FVector In = (Mirror - Eye).GetSafeNormal();
						const FVector Out = (Point - Mirror).GetSafeNormal();
						TestTrue(FString::Printf(TEXT("%s: the light of %s leaves the plane as it meets it (in %s, out %s)"), *Name, *Point.ToString(), *In.ToString(), *Out.ToString()),
							Out.Equals(FVector(In.X, In.Y, -In.Z), 1.0e-4));
					}
				}
			});
		}
		Then([State]()
		{
			State->Wrong.Reset();
			if (State->Capture.IsValid())
			{
				State->Capture->Destroy();
			}
		});
	};

	Then([this, Restore, State, EditorWorld]()
	{
		State->Targets.Make();
		FLevelEditorViewportClient* Client = nullptr;
		for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
		{
			Client = !Client && C && C->IsPerspective() && C->Viewport ? C : Client;
		}
		if (TestNotNull(TEXT("a perspective level editor viewport"), Client))
		{
			Client->SetRealtime(true);
			Client->SetViewLocation(EditorAt);
			Client->SetViewRotation(FRotator(-10.0, -38.0, 0.0));
			Client->Invalidate();
		}
		SetWorld(*Restore, EditorWorld());
		GShaderCompilingManager->FinishAllCompilation();
	});
	WaitFrames(60);
	AddStages(TEXT("editor"), EditorWorld, []() { return EditorAt; });
	Restore->PinPlayWindow();
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]() { return GEditor->PlayWorld != nullptr; }));
	WaitFrames(30);
	Then([Restore, PlayWorld]() { SetWorld(*Restore, PlayWorld()); GShaderCompilingManager->FinishAllCompilation(); });
	WaitFrames(60);
	AddStages(TEXT("play"), PlayWorld, PlayEye);
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	Finish(Restore);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------

// The right and bottom sides of a view smaller than the textures it is drawn in. Passes at a lower resolution that read
// back bilinearly reach past what was written there, and what they found depended on whatever used that memory before:
// a line along the side, or across the picture. The engine can fill a graph's textures before they are first written
// (r.RDG.ClobberResources: 1 with 1000, 2 with NaN): a picture that never reads past what is written is the same
// whatever the fill.
namespace DreamQA
{
	/** What a graph's texture no pass wrote anything to reads as: the fill, where the textures are filled. */
	float ReadUnwritten()
	{
		float Value = 0.0f;
		ENQUEUE_RENDER_COMMAND(DreamQAReadUnwritten)([&Value](FRHICommandListImmediate& RHICmdList)
		{
			FRHIGPUTextureReadback Readback(TEXT("DreamQA.Unwritten"));
			FRDGBuilder GraphBuilder(RHICmdList);
			FRDGTextureRef Texture = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(FIntPoint(16, 16), PF_A32B32G32R32F, FClearValueBinding::None,
				TexCreate_RenderTargetable | TexCreate_ShaderResource), TEXT("DreamQA.Unwritten"));
			FRenderTargetParameters* Params = GraphBuilder.AllocParameters<FRenderTargetParameters>();
			Params->RenderTargets[0] = FRenderTargetBinding(Texture, ERenderTargetLoadAction::ENoAction);
			GraphBuilder.AddPass(RDG_EVENT_NAME("DreamQA.WritesNothing"), Params, ERDGPassFlags::Raster, [](FRDGAsyncTask, FRHICommandList&) {});
			AddEnqueueCopyPass(GraphBuilder, &Readback, Texture);
			GraphBuilder.Execute();
			RHICmdList.BlockUntilGPUIdle();
			if (Readback.IsReady())
			{
				int32 Pitch = 0;
				const FLinearColor* Pixels = static_cast<const FLinearColor*>(Readback.Lock(Pitch));
				Value = Pixels ? Pixels[3 * Pitch + 5].G : 0.0f;
				Readback.Unlock();
			}
		});
		FlushRenderingCommands();
		return Value;
	}

	/** Fills a graph's textures before they are first written from now on (0: not), and checks that it does. */
	void FillUnwritten(FAutomationTestBase* Test, FVariableOverrides& Variables, int32 Fill)
	{
		const bool bSet = Variables.Set(TEXT("r.RDG.ClobberResources"), Fill);
		const float Read = Fill ? ReadUnwritten() : 0.0f;
		if (!bSet || (Fill == 1 && Read != 1000.0f) || (Fill == 2 && !FMath::IsNaN(Read)))
		{
			// (Nothing to compare without it.)
			Test->AddError(FString::Printf(TEXT("the graphs' textures are not filled (r.RDG.ClobberResources %d, r.RDG.Validation 1 needed): one never written reads %f"), Fill, Read));
		}
	}

	/** How much cloud a part of a picture shows, by its rays. */
	struct FCloudiness
	{
		int32 Rays = 0;
		/** At least half opaque. */
		int32 Covered = 0;
		/** At most a tenth opaque. */
		int32 Clear = 0;
		/** Clearly unlike the ray to the right or the one below: by 0.3 of the opacity and more. */
		int32 Edges = 0;

		double Share(int32 Count) const { return Rays > 0 ? double(Count) / Rays : 0.0; }
		FString ToString() const
		{
			return FString::Printf(TEXT("%.1f%% covered, %.1f%% clear, %.1f%% cloud edges"), 100.0 * Share(Covered), 100.0 * Share(Clear), 100.0 * Share(Edges));
		}
	};

	/**
	 * The pixels a picture's rays are read by, one axis after the other (X the nearer to the ray's middle, Y the further).
	 *
	 * The middle of a ray's block is a pixel's (an odd Downsample) or lies between two. Between two rays' middles the
	 * composite's picture is linear, so the two pixels nearest a ray's middle on one side of it give the ray's own value
	 * back: 1.5 times the nearer less half the further. They are taken on the side that faces the picture's middle. There
	 * they lie between the ray and the next one in, never past the last ray's middle ((pixel + 0.5) / Downsample <= rays
	 * - 0.5), so the composite's bilinear read gives them nothing from beyond the last ray. What stands there is what the
	 * test is about (the guard texels, or what nothing wrote), and the look for clouds must find the same with either:
	 * read on the right and below throughout, it found less cloud without the guard texels.
	 *
	 * An odd Downsample's middle pixel still reads the texel past its ray, at no weight. On the one card this was tried on
	 * a fill of NaN did not show by it; another may differ. The look for clouds fails on what is no number: then find out
	 * why, do not read other pixels instead.
	 */
	struct FRayReads
	{
		FIntPoint Size = FIntPoint::ZeroValue;
		FIntPoint Rays = FIntPoint::ZeroValue;
		TArray<FIntPoint> Columns;
		TArray<FIntPoint> Rows;
		/** The nearer pixel's weight; the further one's is what it lacks to 1. */
		float Nearer = 1.0f;
		/** Why they are of no use: a pixel outside the picture, or one past the last ray's middle (empty: none is). */
		FString Wrong;

		FRayReads() = default;
		FRayReads(const FIntPoint& InSize, int32 Downsample)
			: Size(InSize), Rays(FIntPoint::DivideAndRoundUp(InSize, Downsample)), Nearer(Downsample % 2 ? 1.0f : 1.5f)
		{
			Columns = Along(Size.X, Rays.X, Downsample);
			Rows = Along(Size.Y, Rays.Y, Downsample);
		}

		/** Calls Read(pixel's index, weight) for each pixel a ray is read by. */
		template <typename FRead>
		void ForEach(int32 X, int32 Y, FRead Read) const
		{
			// (An odd Downsample's two are one pixel.)
			const int32 Count = Nearer == 1.0f ? 1 : 2;
			for (int32 Row = 0; Row < Count; ++Row)
			{
				for (int32 Column = 0; Column < Count; ++Column)
				{
					Read(Rows[Y][Row] * Size.X + Columns[X][Column], (Row ? 1.0f - Nearer : Nearer) * (Column ? 1.0f - Nearer : Nearer));
				}
			}
		}

	private:
		TArray<FIntPoint> Along(int32 Pixels, int32 Count, int32 Downsample)
		{
			TArray<FIntPoint> Out;
			for (int32 Ray = 0; Ray < Count; ++Ray)
			{
				const int32 Middle = Ray * Downsample + Downsample / 2;
				const FIntPoint By = Downsample % 2 ? FIntPoint(Middle, Middle) : (Ray < Count / 2 ? FIntPoint(Middle, Middle + 1) : FIntPoint(Middle - 1, Middle - 2));
				for (const int32 Pixel : { By.X, By.Y })
				{
					// ((Pixel + 0.5) / Downsample <= Count - 0.5, in whole numbers. Not moved to the side instead: it would be
					// another ray's value.)
					if (Wrong.IsEmpty() && (Pixel < 0 || Pixel >= Pixels || 2 * Pixel + 1 > (2 * Count - 1) * Downsample))
					{
						Wrong = FString::Printf(TEXT("ray %d of %d is read by pixel %d of %d at a downsample of %d"), Ray, Count, Pixel, Pixels, Downsample);
					}
				}
				Out.Add(By);
			}
			return Out;
		}
	};

	/** How many rays are read by a colour that is no number or infinite, in one picture (before any are added up: a NaN
	 *  compares as neither covered nor clear, and a maximum may drop it). */
	int32 CountRaysNotFinite(const FHdrPicture& Picture, const FRayReads& Reads)
	{
		int32 Count = 0;
		for (int32 Y = 0; Y < Reads.Rays.Y; ++Y)
		{
			for (int32 X = 0; X < Reads.Rays.X; ++X)
			{
				bool bFinite = true;
				Reads.ForEach(X, Y, [&Picture, &bFinite](int32 Pixel, float)
				{
					const FLinearColor& C = Picture.Pixels[Pixel];
					bFinite &= FMath::IsFinite(C.R) && FMath::IsFinite(C.G) && FMath::IsFinite(C.B);
				});
				Count += bFinite ? 0 : 1;
			}
		}
		return Count;
	}

	/** The clouds' opacity, ray by ray, from the mean of pictures drawn with DreamSky.CloudRender.Debug 3: the largest of the
	 *  three colours of each of its tints is 1, times 0.3 without clouds to 1 under opaque ones. (Not the alpha: it is no
	 *  part of the tint.) */
	TArray<float> RayOpacities(const FHdrPicture& Debug, const FRayReads& Reads)
	{
		TArray<float> Opacities;
		for (int32 Y = 0; Y < Reads.Rays.Y; ++Y)
		{
			for (int32 X = 0; X < Reads.Rays.X; ++X)
			{
				float Sum = 0.0f;
				Reads.ForEach(X, Y, [&Debug, &Sum](int32 Pixel, float Weight)
				{
					const FLinearColor& C = Debug.Pixels[Pixel];
					Sum += Weight * FMath::Max3(C.R, C.G, C.B);
				});
				Opacities.Add((Sum - 0.3f) / 0.7f);
			}
		}
		return Opacities;
	}

	/** The rays whose middle stands at Min to Max (pixels; Max not). A Max past where the last ray's block begins takes in
	 *  that ray too, wherever its middle stands: where the Downsample does not divide the size, that can be on the
	 *  picture's side or past it (239 px at 1/2: at 239), and the side's own last rays were left out. */
	FCloudiness MeasureClouds(const TArray<float>& Opacities, const FIntPoint& Rays, int32 Downsample, const FIntPoint& Min, const FIntPoint& Max)
	{
		FCloudiness Out;
		for (int32 Y = 0; Y < Rays.Y; ++Y)
		{
			for (int32 X = 0; X < Rays.X; ++X)
			{
				const FVector2f At = (FVector2f(X, Y) + 0.5f) * float(Downsample);
				const bool bBeforeMaxX = At.X < Max.X || (X == Rays.X - 1 && X * Downsample < Max.X);
				const bool bBeforeMaxY = At.Y < Max.Y || (Y == Rays.Y - 1 && Y * Downsample < Max.Y);
				if (At.X < Min.X || At.Y < Min.Y || !bBeforeMaxX || !bBeforeMaxY)
				{
					continue;
				}
				const float Here = Opacities[Y * Rays.X + X];
				const float Right = X + 1 < Rays.X ? Opacities[Y * Rays.X + X + 1] : Here;
				const float Below = Y + 1 < Rays.Y ? Opacities[(Y + 1) * Rays.X + X] : Here;
				++Out.Rays;
				Out.Covered += Here >= 0.5f ? 1 : 0;
				Out.Clear += Here <= 0.1f ? 1 : 0;
				Out.Edges += FMath::Abs(Right - Here) >= 0.3f || FMath::Abs(Below - Here) >= 0.3f ? 1 : 0;
			}
		}
		return Out;
	}

	/** What clouds a picture's sides show, by its rays' opacities: the look for clouds' own, and what its test tries. */
	struct FCloudSides
	{
		/** How far in from a side (pixels). (What nothing wrote was seen to reach 68 px in; this is where it enters.) */
		static constexpr int32 Band = 33;

		FCloudiness Right;
		FCloudiness Bottom;
		/** Between the two. */
		FCloudiness Corner;
		FCloudiness Left;
		FCloudiness Top;

		FCloudSides(const TArray<float>& Opacities, const FRayReads& Reads, int32 Downsample)
		{
			const FIntPoint Size = Reads.Size;
			const FIntPoint None = FIntPoint::ZeroValue;
			Right = MeasureClouds(Opacities, Reads.Rays, Downsample, FIntPoint(Size.X - Band, 0), Size);
			Bottom = MeasureClouds(Opacities, Reads.Rays, Downsample, FIntPoint(0, Size.Y - Band), Size);
			Corner = MeasureClouds(Opacities, Reads.Rays, Downsample, Size - FIntPoint(Band, Band), Size);
			Left = MeasureClouds(Opacities, Reads.Rays, Downsample, None, FIntPoint(Band, Size.Y));
			Top = MeasureClouds(Opacities, Reads.Rays, Downsample, None, FIntPoint(Size.X, Band));
		}
	};
}

// The sky clouds at every Downsample, in captures smaller than the editor's viewport (so than the scene's textures) whose
// sides stand at different places on the rays' blocks: with no history, with one (still, turning either way, and drawn at
// another size before), the picture is the same to the bit whatever the fill. Nothing in it but the sky, whose pictures
// repeat to the bit (the last checks that). Clouds stand along its right and bottom sides, where what was never written
// would show: under an empty sky the clamp to the neighbourhood hides whatever the history reads, so first, at each size,
// Downsample and end of a turn, the test looks for them in the clouds' own opacity, by pixels that what it fills never
// reaches (FRayReads).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQAEdgesCloudsTest, "DreamQA.Edges.Clouds", DreamQA::Flags)
bool FDreamQAEdgesCloudsTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);

	enum class EHistory { None, Still, Turning, TurningBack, Resized };
	static const TCHAR* HistoryNames[] = { TEXT("no history"), TEXT("a history, still"), TEXT("a history, turning"), TEXT("a history, turning back"), TEXT("a history drawn larger") };
	// (The last is as the first.)
	static const int32 Fills[] = { 0, 1, 2, 0 };
	constexpr int32 HistoryFrames = 14;
	constexpr float Fov = 90.0f;
	// How far the view has turned by a frame of a history.
	auto Looks = [](double Turned) { return FRotator(40.0 + 0.11 * Turned, 0.23 * Turned, 0.0); };
	struct FState
	{
		FVariableOverrides Variables;
		/** Those of the look for clouds. */
		FVariableOverrides Opacity;
		FRayReads Reads;
		FHdrPicture Sum;
		/** Rays read by what is no number, over its pictures. */
		int32 RaysNotFinite = 0;
		FCloudTraceRun Run;
		TWeakObjectPtr<ASceneCapture2D> Capture;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		int32 Frame = 0;
		TArray<FHdrPicture> Pictures;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto EditorWorld = []() -> UWorld* { return GEditor->GetEditorWorldContext().World(); };
	WaitFrames(30);
	Then([Restore, EditorWorld]()
	{
		SetWorld(*Restore, EditorWorld());
		GShaderCompilingManager->FinishAllCompilation();
	});
	WaitFrames(120);
	for (const FIntPoint& Size : { FIntPoint(240, 144), FIntPoint(239, 143) })
	{
		for (int32 Downsample = 1; Downsample <= 4; ++Downsample)
		{
			for (const double Turned : { 0.0, double(HistoryFrames), -double(HistoryFrames) })
			{
				const FString Name = FString::Printf(TEXT("%dx%d, downsample %d, turned %.0f frames"), Size.X, Size.Y, Downsample, Turned);
				constexpr int32 OpacityFrames = 8;
				Then([this, State, EditorWorld, Looks, Name, Size, Downsample, Turned]()
				{
					// (Without a history: each frame's clouds alone, and their mean.)
					TestTrue(FString::Printf(TEXT("%s: look for clouds, variables: the clouds' opacity is drawn"), *Name), State->Variables.Set(TEXT("DreamSky.CloudRender.Downsample"), Downsample)
						&& State->Opacity.Set(TEXT("DreamSky.CloudRender.History"), 0) && State->Opacity.Set(TEXT("DreamSky.CloudRender.Debug"), 3));
					State->Target.Reset(MakeHdrTarget(Size));
					State->Capture = SpawnSkyCapture(EditorWorld(), State->Target.Get(), SCS_SceneColorHDR, Looks(Turned), Fov);
					State->Capture->GetCaptureComponent2D()->bAlwaysPersistRenderingState = true;
					State->Reads = FRayReads(Size, Downsample);
					State->Sum = FHdrPicture();
					State->RaysNotFinite = 0;
					State->Frame = 0;
				});
				EachFrame(OpacityFrames, [State, Size]()
				{
					if (!State->Capture.IsValid())
					{
						return;
					}
					State->Capture->GetCaptureComponent2D()->CaptureScene();
					const FHdrPicture One = ReadHdr(State->Target.Get());
					if (!One.IsValid() || One.Size != Size || !State->Reads.Wrong.IsEmpty())
					{
						return;
					}
					State->RaysNotFinite += CountRaysNotFinite(One, State->Reads);
					if (State->Frame++ == 0)
					{
						State->Sum = One;
					}
					else
					{
						for (int32 i = 0; i < One.Pixels.Num(); ++i)
						{
							State->Sum.Pixels[i] += One.Pixels[i];
						}
					}
				});
				Then([this, State, Name, Size, Downsample]()
				{
					if (State->Capture.IsValid())
					{
						State->Capture->Destroy();
					}
					State->Opacity.Restore();
					TestEqual(FString::Printf(TEXT("%s: look for clouds, variables: not as they were found after it"), *Name), State->Opacity.NotRestored(), FString());
					// (Each kind of failure by a name of its own: variables, pixels, pictures, numbers; and the one about the view, enough.)
					if (!TestTrue(FString::Printf(TEXT("%s: look for clouds, pixels: each is in the picture and not past the last ray (%s)"), *Name, *State->Reads.Wrong), State->Reads.Wrong.IsEmpty())
						|| !TestTrue(FString::Printf(TEXT("%s: look for clouds, pictures: %d of %d read back"), *Name, State->Frame, OpacityFrames), State->Frame == OpacityFrames && State->Sum.IsValid() && State->Sum.Size == Size)
						|| !TestEqual(FString::Printf(TEXT("%s: look for clouds, numbers: rays read by what is no number or infinite, over all pictures"), *Name), State->RaysNotFinite, 0))
					{
						// (What it shows of the clouds then says nothing.)
						return;
					}
					for (FLinearColor& C : State->Sum.Pixels)
					{
						C *= 1.0f / OpacityFrames;
					}
					const FCloudSides Sides(RayOpacities(State->Sum, State->Reads), State->Reads, Downsample);
					const FCloudiness& Right = Sides.Right;
					const FCloudiness& Bottom = Sides.Bottom;
					const FCloudiness& Corner = Sides.Corner;
					AddInfo(FString::Printf(TEXT("%s: the %d px on the right %s; at the bottom %s; in the corner between %s; on the left %s; at the top %s"), *Name, int32(FCloudSides::Band),
						*Right.ToString(), *Bottom.ToString(), *Corner.ToString(), *Sides.Left.ToString(), *Sides.Top.ToString()));
					auto Enough = [](const FCloudiness& C) { return C.Share(C.Covered) >= 0.25 && C.Share(C.Clear) >= 0.1 && C.Share(C.Edges) >= 0.05; };
					TestTrue(FString::Printf(TEXT("%s: look for clouds, enough: clouds, clear sky and cloud edges on the right (%s)"), *Name, *Right.ToString()), Enough(Right));
					TestTrue(FString::Printf(TEXT("%s: look for clouds, enough: clouds, clear sky and cloud edges at the bottom (%s)"), *Name, *Bottom.ToString()), Enough(Bottom));
					TestTrue(FString::Printf(TEXT("%s: look for clouds, enough: cloud edges in the corner between (%s)"), *Name, *Corner.ToString()), Corner.Share(Corner.Edges) >= 0.05);
				});
				WaitFrames(2);
			}
			for (const EHistory History : { EHistory::None, EHistory::Still, EHistory::Turning, EHistory::TurningBack, EHistory::Resized })
			{
				const FString Name = FString::Printf(TEXT("%dx%d, downsample %d, %s"), Size.X, Size.Y, Downsample, HistoryNames[int32(History)]);
				for (int32 Shot = 0; Shot < UE_ARRAY_COUNT(Fills); ++Shot)
				{
					Then([this, State, EditorWorld, Looks, Name, Size, Downsample, History, Shot]()
					{
						TestTrue(FString::Printf(TEXT("%s: the downsample is set"), *Name), State->Variables.Set(TEXT("DreamSky.CloudRender.Downsample"), Downsample));
						FillUnwritten(this, State->Variables, Fills[Shot]);
						State->Target.Reset(MakeHdrTarget(History == EHistory::Resized ? Size + FIntPoint(46, 34) : Size));
						State->Capture = SpawnSkyCapture(EditorWorld(), State->Target.Get(), SCS_SceneColorHDR, Looks(0.0), Fov);
						State->Capture->GetCaptureComponent2D()->bAlwaysPersistRenderingState = History != EHistory::None;
						State->Frame = 0;
						if (Shot == 0)
						{
							State->Run.Start(EditorWorld());
						}
					});
					EachFrame(History == EHistory::None ? 4 : HistoryFrames, [State, Looks, Size, History]()
					{
						if (!State->Capture.IsValid())
						{
							return;
						}
						++State->Frame;
						if (History == EHistory::Turning || History == EHistory::TurningBack)
						{
							const double Turned = (History == EHistory::Turning ? 1.0 : -1.0) * State->Frame;
							State->Capture->SetActorRotation(Looks(Turned));
						}
						if (History == EHistory::Resized && State->Frame == HistoryFrames - 3)
						{
							State->Target->ResizeTarget(Size.X, Size.Y);
						}
						State->Capture->GetCaptureComponent2D()->CaptureScene();
					});
					Then([State, Shot]()
					{
						State->Pictures.Add(ReadHdr(State->Target.Get()));
						if (Shot == 0)
						{
							State->Run.Stop();
						}
						if (State->Capture.IsValid())
						{
							State->Capture->Destroy();
						}
						State->Variables.Set(TEXT("r.RDG.ClobberResources"), 0);
					});
					WaitFrames(2);
				}
				Then([this, State, Name, Size]()
				{
					const TArray<FHdrPicture>& P = State->Pictures;
					TestTrue(FString::Printf(TEXT("%s: the pictures read back"), *Name), P.Num() == UE_ARRAY_COUNT(Fills)
						&& Algo::AllOf(P, [&Size](const FHdrPicture& One) { return One.IsValid() && One.Size == Size; }));
					TestTrue(FString::Printf(TEXT("%s: the clouds are drawn"), *Name), State->Run.Trace->Views.ContainsByPredicate([](const FCloudTrace::FView& V) { return V.Kind == TEXT("2D"); }));
					if (P.Num() == UE_ARRAY_COUNT(Fills))
					{
						const int32 At1000 = CountChanged(P[0], P[1]);
						const int32 AtNaN = CountChanged(P[0], P[2]);
						TestTrue(FString::Printf(TEXT("%s: what was never written does not show (pixels changed by a fill of 1000: %d, of NaN: %d)"), *Name, At1000, AtNaN), At1000 == 0 && AtNaN == 0);
						TestEqual(FString::Printf(TEXT("%s: pixels changed between two pictures without a fill"), *Name), CountChanged(P[0], P[3]), 0);
						TestEqual(FString::Printf(TEXT("%s: pixels that are no numbers"), *Name), P[0].NotFinite() + P[1].NotFinite() + P[2].NotFinite() + P[3].NotFinite(), 0);
					}
					State->Pictures.Reset();
				});
			}
		}
	}
	Then([this, State]()
	{
		State->Variables.Restore();
		TestEqual(TEXT("console variables not as they were found"), State->Variables.NotRestored(), FString());
	});
	Finish(Restore);
	return true;
}

// The look for clouds' own measure (FRayReads, CountRaysNotFinite, RayOpacities, MeasureClouds), on made-up pictures:
// nothing is drawn, no renderer is needed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQAEdgesLookTest, "DreamQA.Edges.LookForClouds", DreamQA::Flags)
bool FDreamQAEdgesLookTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
	constexpr float Infinity = std::numeric_limits<float>::infinity();

	// Which settings can be read at all: the last ray's pixels must be in the picture.
	for (const FIntPoint& Size : { FIntPoint(240, 144), FIntPoint(239, 143), FIntPoint(238, 142), FIntPoint(237, 141) })
	{
		for (int32 Downsample = 1; Downsample <= 4; ++Downsample)
		{
			const FRayReads Reads(Size, Downsample);
			const bool bOutside = (Size.X == 238 && Downsample == 3) || (Size.X == 237 && Downsample == 4);
			TestTrue(FString::Printf(TEXT("%dx%d, downsample %d: %s (%s)"), Size.X, Size.Y, Downsample, bOutside ? TEXT("a ray's pixel is refused") : TEXT("no ray's pixel is refused"), *Reads.Wrong),
				Reads.Wrong.IsEmpty() != bOutside);
		}
	}

	for (const FIntPoint& Size : { FIntPoint(240, 144), FIntPoint(239, 143) })
	{
		for (int32 Downsample = 1; Downsample <= 4; ++Downsample)
		{
			const FString Name = FString::Printf(TEXT("%dx%d, downsample %d"), Size.X, Size.Y, Downsample);
			const FRayReads Reads(Size, Downsample);
			const FIntPoint Rays = Reads.Rays;
			if (!TestTrue(FString::Printf(TEXT("%s: its rays can be read"), *Name), Reads.Wrong.IsEmpty()))
			{
				continue;
			}

			// Which rays each part counts. A part is the rays of some columns and some rows, so those tell them all: with one
			// column covered it counts as many as its rows, or none where the column is not its own; the rows the same way.
			// (The middles by whole numbers: twice the pixel, (2 ray + 1) * Downsample. Right and below, every ray to the last,
			// wherever its middle stands.)
			struct FPart
			{
				const TCHAR* What;
				TFunction<bool(int32)> Column;
				TFunction<bool(int32)> Row;
				TFunction<FCloudiness(const TArray<float>&)> Measure;
			};
			const int32 Band = 33;
			auto All = [](int32) { return true; };
			auto Last = [Downsample, Band](int32 Pixels) { return [=](int32 Ray) { return (2 * Ray + 1) * Downsample >= 2 * (Pixels - Band); }; };
			auto First = [Downsample, Band](int32 Ray) { return (2 * Ray + 1) * Downsample < 2 * Band; };
			const FPart Parts[] = {
				{ TEXT("the whole picture"), All, All, [&](const TArray<float>& O) { return MeasureClouds(O, Rays, Downsample, FIntPoint::ZeroValue, Size); } },
				{ TEXT("the right"), Last(Size.X), All, [&](const TArray<float>& O) { return FCloudSides(O, Reads, Downsample).Right; } },
				{ TEXT("the bottom"), All, Last(Size.Y), [&](const TArray<float>& O) { return FCloudSides(O, Reads, Downsample).Bottom; } },
				{ TEXT("the corner"), Last(Size.X), Last(Size.Y), [&](const TArray<float>& O) { return FCloudSides(O, Reads, Downsample).Corner; } },
				{ TEXT("the left"), First, All, [&](const TArray<float>& O) { return FCloudSides(O, Reads, Downsample).Left; } },
				{ TEXT("the top"), All, First, [&](const TArray<float>& O) { return FCloudSides(O, Reads, Downsample).Top; } },
			};
			for (const FPart& Part : Parts)
			{
				int32 Columns = 0;
				int32 Rows = 0;
				for (int32 X = 0; X < Rays.X; ++X)
				{
					Columns += Part.Column(X) ? 1 : 0;
				}
				for (int32 Y = 0; Y < Rays.Y; ++Y)
				{
					Rows += Part.Row(Y) ? 1 : 0;
				}
				TArray<float> Opacities;
				Opacities.Init(0.0f, Rays.X * Rays.Y);
				TestEqual(FString::Printf(TEXT("%s: how many rays are counted in %s"), *Name, Part.What), Part.Measure(Opacities).Rays, Columns * Rows);
				int32 WrongColumns = 0;
				for (int32 X = 0; X < Rays.X; ++X)
				{
					for (int32 Y = 0; Y < Rays.Y; ++Y)
					{
						Opacities[Y * Rays.X + X] = 1.0f;
					}
					WrongColumns += Part.Measure(Opacities).Covered != (Part.Column(X) ? Rows : 0) ? 1 : 0;
					for (int32 Y = 0; Y < Rays.Y; ++Y)
					{
						Opacities[Y * Rays.X + X] = 0.0f;
					}
				}
				int32 WrongRows = 0;
				for (int32 Y = 0; Y < Rays.Y; ++Y)
				{
					for (int32 X = 0; X < Rays.X; ++X)
					{
						Opacities[Y * Rays.X + X] = 1.0f;
					}
					WrongRows += Part.Measure(Opacities).Covered != (Part.Row(Y) ? Columns : 0) ? 1 : 0;
					for (int32 X = 0; X < Rays.X; ++X)
					{
						Opacities[Y * Rays.X + X] = 0.0f;
					}
				}
				TestEqual(FString::Printf(TEXT("%s: columns of rays counted in %s more or less than once each"), *Name, Part.What), WrongColumns, 0);
				TestEqual(FString::Printf(TEXT("%s: rows of rays counted in %s more or less than once each"), *Name, Part.What), WrongRows, 0);
			}

			// A picture as the composite makes it of some rays: linear between two rays' middles, the first ray's value before
			// the first, and not a number from past the last (but at no weight). Tinted as DreamSky.CloudRender.Debug 3
			// tints it, with an alpha that is none of it.
			FRandomStream Random(1234);
			TArray<float> Values;
			for (int32 i = 0; i < Rays.X * Rays.Y; ++i)
			{
				Values.Add(Random.FRand());
			}
			auto Between = [Downsample](int32 Pixel, int32 Count, int32& OutFirst, float& OutSecond)
			{
				// ((Pixel + 0.5) / Downsample - 0.5, in whole numbers over 2 Downsample.)
				const int32 At = FMath::Max(2 * Pixel + 1 - Downsample, 0);
				OutFirst = At / (2 * Downsample);
				OutSecond = float(At % (2 * Downsample)) / float(2 * Downsample);
				return OutSecond == 0.0f || OutFirst + 1 < Count;
			};
			FHdrPicture Picture;
			Picture.Size = Size;
			int32 Outside = 0;
			for (int32 Y = 0; Y < Size.Y; ++Y)
			{
				for (int32 X = 0; X < Size.X; ++X)
				{
					int32 RX = 0;
					int32 RY = 0;
					float FX = 0.0f;
					float FY = 0.0f;
					const bool bInX = Between(X, Rays.X, RX, FX);
					const bool bInY = Between(Y, Rays.Y, RY, FY);
					float Value = NaN;
					if (bInX && bInY)
					{
						auto Ray = [&Values, &Rays](int32 AtX, int32 AtY) { return Values[AtY * Rays.X + AtX]; };
						const float Upper = FX == 0.0f ? Ray(RX, RY) : FMath::Lerp(Ray(RX, RY), Ray(RX + 1, RY), FX);
						const float Lower = FY == 0.0f ? Upper : (FX == 0.0f ? Ray(RX, RY + 1) : FMath::Lerp(Ray(RX, RY + 1), Ray(RX + 1, RY + 1), FX));
						Value = 0.3f + 0.7f * FMath::Lerp(Upper, Lower, FY);
					}
					else
					{
						++Outside;
					}
					Picture.Pixels.Add(FLinearColor(0.1f * Value, 0.3f * Value, Value, 5.0f));
				}
			}
			// (Set before it was first run: the weights take the rounding of single precision, some 1e-7, up to four times.)
			constexpr float Tolerance = 1.0e-5f;
			TestEqual(FString::Printf(TEXT("%s: rays read by what stands past the last ray (%d pixels do)"), *Name, Outside), CountRaysNotFinite(Picture, Reads), 0);
			const TArray<float> Back = RayOpacities(Picture, Reads);
			if (TestEqual(FString::Printf(TEXT("%s: rays read back"), *Name), Back.Num(), Values.Num()))
			{
				float Worst = 0.0f;
				int32 NotFinite = 0;
				for (int32 i = 0; i < Back.Num(); ++i)
				{
					if (FMath::IsFinite(Back[i]))
					{
						Worst = FMath::Max(Worst, FMath::Abs(Back[i] - Values[i]));
					}
					else
					{
						++NotFinite;
					}
				}
				AddInfo(FString::Printf(TEXT("%s: the rays read back to %.2g; %d of the picture's pixels read past the last ray"), *Name, Worst, Outside));
				TestEqual(FString::Printf(TEXT("%s: rays read back as no number"), *Name), NotFinite, 0);
				TestTrue(FString::Printf(TEXT("%s: the rays are read back (to %g)"), *Name, Worst), Worst <= Tolerance);
			}

			// What is no number, or infinite, in a pixel a ray is read by: that ray is counted, the first and the last (theirs
			// are read by no other), each colour; not in the alpha, nor in a pixel no ray is read by.
			const int32 ReadOnce[] = { Reads.Rows[0].X * Size.X + Reads.Columns[0].X, Reads.Rows.Last().Y * Size.X + Reads.Columns.Last().Y };
			for (const int32 Pixel : ReadOnce)
			{
				for (const float Bad : { NaN, Infinity, -Infinity })
				{
					for (int32 Channel = 0; Channel < 4; ++Channel)
					{
						const FLinearColor Was = Picture.Pixels[Pixel];
						Picture.Pixels[Pixel].Component(Channel) = Bad;
						TestEqual(FString::Printf(TEXT("%s: rays read by %g in channel %d of pixel %d"), *Name, Bad, Channel, Pixel), CountRaysNotFinite(Picture, Reads), Channel < 3 ? 1 : 0);
						Picture.Pixels[Pixel] = Was;
					}
				}
			}
			if (Downsample == 4)
			{
				const FLinearColor Was = Picture.Pixels[0];
				Picture.Pixels[0] = FLinearColor(NaN, NaN, NaN, NaN);
				TestEqual(FString::Printf(TEXT("%s: rays read by a pixel that none is read by"), *Name), CountRaysNotFinite(Picture, Reads), 0);
				Picture.Pixels[0] = Was;
			}
		}
	}
	return true;
}

// The lens glare, from a quarter of the resolution, with the depth of field on: nothing ever writes its output past the
// view, and where the view's size is no multiple of four, the glare's first pass read there. It spread what it found
// across the whole picture. A lamp against the sky, whose pictures repeat to the bit (the limit for them was to be 1.5
// times the largest change between any two of 8 of each size, in each of two launches; there was none).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQAEdgesGlareTest, "DreamQA.Edges.Glare", DreamQA::Flags)
bool FDreamQAEdgesGlareTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);

	enum EShot { Plain, Again, At1000, AtNaN, NoGlare, NoGlareAtNaN, NoDepthOfField, NumShots };
	struct FShot { const TCHAR* Name; int32 Glare; bool bDepthOfField; int32 Fill; };
	static const FShot Shots[NumShots] = {
		{ TEXT("plain"), 1, true, 0 },
		{ TEXT("again"), 1, true, 0 },
		{ TEXT("filled with 1000"), 1, true, 1 },
		{ TEXT("filled with NaN"), 1, true, 2 },
		{ TEXT("no glare"), 0, true, 0 },
		{ TEXT("no glare, filled with NaN"), 0, true, 2 },
		{ TEXT("no depth of field"), 1, false, 0 },
	};
	struct FState
	{
		FVariableOverrides Variables;
		TWeakObjectPtr<AActor> Lamp;
		TWeakObjectPtr<ASceneCapture2D> Capture;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		TArray<FHdrPicture> Pictures;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto EditorWorld = []() -> UWorld* { return GEditor->GetEditorWorldContext().World(); };
	WaitFrames(30);
	Then([this, Restore, State, EditorWorld]()
	{
		SetWorld(*Restore, EditorWorld());
		State->Lamp = SpawnLamp(EditorWorld());
		TestTrue(TEXT("the flare is off"), State->Variables.Set(TEXT("DreamSky.LensFlare"), 0));
		GShaderCompilingManager->FinishAllCompilation();
	});
	WaitFrames(120);
	// (The first is a multiple of four both ways: nothing reads past it.)
	for (const FIntPoint& Size : { FIntPoint(240, 144), FIntPoint(239, 143), FIntPoint(238, 142), FIntPoint(237, 141) })
	{
		for (const FShot& Shot : Shots)
		{
			Then([this, State, EditorWorld, Size, Shot]()
			{
				TestTrue(FString::Printf(TEXT("%dx%d, %s: the glare is set"), Size.X, Size.Y, Shot.Name), State->Variables.Set(TEXT("DreamSky.LensGlare"), Shot.Glare));
				FillUnwritten(this, State->Variables, Shot.Fill);
				StartLampCapture(State->Capture, State->Target, EditorWorld(), Size, Shot.bDepthOfField);
			});
			EachFrame(6, [State]()
			{
				if (State->Capture.IsValid())
				{
					State->Capture->GetCaptureComponent2D()->CaptureScene();
				}
			});
			Then([State, Size, Shot]()
			{
				State->Pictures.Add(ReadHdr(State->Target.Get()));
				if (State->Capture.IsValid())
				{
					State->Capture->Destroy();
				}
				State->Variables.Set(TEXT("r.RDG.ClobberResources"), 0);
			});
			WaitFrames(2);
		}
		Then([this, State, Size]()
		{
			const TArray<FHdrPicture>& P = State->Pictures;
			const FString Name = FString::Printf(TEXT("%dx%d"), Size.X, Size.Y);
			if (TestTrue(FString::Printf(TEXT("%s: the pictures read back"), *Name), P.Num() == NumShots
				&& Algo::AllOf(P, [&Size](const FHdrPicture& One) { return One.IsValid() && One.Size == Size; })))
			{
				const int32 Glare = CountChanged(P[Plain], P[NoGlare]);
				const int32 DepthOfField = CountChanged(P[Plain], P[NoDepthOfField]);
				const int32 Filled = CountChanged(P[Plain], P[At1000]);
				const int32 FilledNaN = CountChanged(P[Plain], P[AtNaN]);
				const int32 NoGlareNaN = CountChanged(P[NoGlare], P[NoGlareAtNaN]);
				AddInfo(FString::Printf(TEXT("%s: of %d pixels, %d change with the glare off, %d with the depth of field off, %d between two pictures, %d with what was never written at 1000, %d at NaN (%d at NaN without the glare)"),
					*Name, P[Plain].Pixels.Num(), Glare, DepthOfField, CountChanged(P[Plain], P[Again]), Filled, FilledNaN, NoGlareNaN));
				// (Otherwise it is not the case it is about.)
				TestTrue(FString::Printf(TEXT("%s: the glare shows (%d pixels)"), *Name, Glare), Glare * 100 >= P[Plain].Pixels.Num());
				TestTrue(FString::Printf(TEXT("%s: the depth of field shows (%d pixels)"), *Name, DepthOfField), DepthOfField * 100 >= P[Plain].Pixels.Num());
				TestEqual(FString::Printf(TEXT("%s: pixels changed between two pictures"), *Name), CountChanged(P[Plain], P[Again]), 0);
				TestEqual(FString::Printf(TEXT("%s: pixels changed by what was never written, at 1000"), *Name), Filled, 0);
				TestEqual(FString::Printf(TEXT("%s: pixels changed by what was never written, at NaN, without the glare (another pass's)"), *Name), NoGlareNaN, 0);
				TestEqual(FString::Printf(TEXT("%s: pixels changed by what was never written, at NaN"), *Name), FilledNaN, 0);
				TestEqual(FString::Printf(TEXT("%s: pixels that are no numbers"), *Name), P[Plain].NotFinite() + P[At1000].NotFinite() + P[AtNaN].NotFinite(), 0);
			}
			State->Pictures.Reset();
		});
	}
	Then([this, State]()
	{
		if (State->Lamp.IsValid())
		{
			State->Lamp->Destroy();
		}
		State->Variables.Restore();
		TestEqual(TEXT("console variables not as they were found"), State->Variables.NotRestored(), FString());
	});
	Finish(Restore);
	return true;
}

// The views the edge tests do not draw (DreamQA.Edges.Clouds, DreamQA.Edges.Glare): a play session split between two
// players (the second's view starts half way down the window), a mirror floor under a planar reflection (its own view, at
// its own share of the screen), a mirror sphere in a reflection capture (no view of the capture was seen to draw the
// clouds, so this is not asked of it), and the sky light capturing in real time; the glare on a lamp in the second view.
// Each session draws the same frames from the start (a fixed step, the clock held, the shaders compiled in a session
// before). The picture must hold when unwritten resources are filled with 0, 1000 or NaN. The engine alone must repeat
// to the bit without the clouds and the glare. Anti-aliasing, eye adaptation and motion blur stay off as they read
// past a view of their own.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQAEdgesPathsTest, "DreamQA.Edges.Paths", DreamQA::Flags)
bool FDreamQAEdgesPathsTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
	FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
	for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
	{
		if (C)
		{
			C->SetRealtime(false);
		}
	}
	TStrongObjectPtr<UMaterial> Mirror(MakeMirrorMaterial());

	/** The fixed step, put back when the last step holding it goes. */
	struct FFixedStep
	{
		// The map normally waits a real-time interval before drawing a change. The wind can turn a camera as its
		// GPU samples arrive. Even a difference in the first few frames stays in the clouds' history at readback.
		TGuardValue<float> MapInterval{ GetMutableDefault<UDreamWeatherSettings>()->WeatherMapInterval, 0.0f };
		TGuardValue<bool> WindShake{ GetMutableDefault<UDreamWeatherFXSettings>()->bWindCameraShake, false };
		bool bWas = FApp::UseFixedTimeStep();
		double WasDelta = FApp::GetFixedDeltaTime();
		FFixedStep() { FApp::SetUseFixedTimeStep(true); FApp::SetFixedDeltaTime(1.0 / 30.0); }
		~FFixedStep() { FApp::SetUseFixedTimeStep(bWas); FApp::SetFixedDeltaTime(WasDelta); }
	};
	struct FSession
	{
		const TCHAR* Name;
		int32 Fill;
		bool bPlugin;
		bool bCompared;
	};
	enum ESession { Warm, Plain, At1000, AtNaN, Again, Engine, EngineAtNaN, NumSessions };
	static const FSession Sessions[NumSessions] = {
		{ TEXT("warm-up"), 0, true, false },
		{ TEXT("plain"), 0, true, true },
		{ TEXT("filled with 1000"), 1, true, true },
		{ TEXT("filled with NaN"), 2, true, true },
		{ TEXT("again"), 0, true, true },
		{ TEXT("engine alone"), 0, false, true },
		{ TEXT("engine alone, filled with NaN"), 2, false, true },
	};
	constexpr int32 Frames = 150;
	struct FState
	{
		FVariableOverrides Variables;
		FCloudTraceRun Run;
		TMap<FString, int32> Kinds;
		TArray<FPicture> Pictures;
		TSharedPtr<FFixedStep> Step;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto PlayWorld = []() { return GEditor ? GEditor->PlayWorld.Get() : nullptr; };
	auto Viewport = [PlayWorld]() -> FViewport* { UWorld* W = PlayWorld(); return W && W->GetGameViewport() ? W->GetGameViewport()->Viewport : nullptr; };
	Restore->PinPlayWindow();
	Then([State]() { State->Step = MakeShared<FFixedStep>(); });
	for (int32 Index = 0; Index < NumSessions; ++Index)
	{
		const FSession Session = Sessions[Index];
		Then([this, State, Session]()
		{
			FillUnwritten(this, State->Variables, Session.Fill);
			const int32 On = Session.bPlugin ? 1 : 0;
			TestTrue(FString::Printf(TEXT("%s: the clouds and the glare are set"), Session.Name), State->Variables.Set(TEXT("DreamSky.CloudRender.Enable"), On)
				&& State->Variables.Set(TEXT("DreamSky.LensGlare"), On) && State->Variables.Set(TEXT("DreamSky.LensFlare"), 0));
			// (The engine's own lighting gathered over frames, which a session does not repeat to the bit: the mirror sphere shows the
			// reflection capture and the sky light then.)
			TestTrue(FString::Printf(TEXT("%s: the engine's gathered lighting is off"), Session.Name), State->Variables.Set(TEXT("r.DynamicGlobalIlluminationMethod"), 0)
				&& State->Variables.Set(TEXT("r.ReflectionMethod"), 0) && State->Variables.Set(TEXT("r.Shadow.Virtual.Enable"), 0) && State->Variables.Set(TEXT("r.DistanceFieldAO"), 0));
		});
		ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([PlayWorld]() { return PlayWorld() != nullptr; }));
		Then([this, Restore, State, PlayWorld, Mirror, Session, Index]()
		{
			UWorld* W = PlayWorld();
			SetWorld(*Restore, W);
			// A wind-blown leaf can cross a different pixel in two otherwise identical play sessions.
			// Keep it out of this world's pictures, including the controls without clouds and glare.
			if (UDreamWeatherSubsystem* Weather = W->GetSubsystem<UDreamWeatherSubsystem>())
			{
				Weather->SuppressWindDebris(TEXT("DreamQA.Edges.Paths"), true);
			}
			if (Index == Plain)
			{
				State->Run.Start(W);
			}
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto Mesh = [W, &Params](const TCHAR* Path, const FVector& At, const FVector& Scale, UMaterialInterface* Material)
			{
				AStaticMeshActor* A = W->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator, Params);
				A->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
				A->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Path));
				A->GetStaticMeshComponent()->SetMaterial(0, Material);
				A->SetActorScale3D(Scale);
				return A;
			};
			// The first player's view: the mirror floor, the horizon and the sphere; the second's: the lamp against the sky.
			const FRotator Floor(-6.0, 220.0, 0.0);
			const FRotator Lamp(42.0, 220.0, 0.0);
			const FVector SphereAt = CameraAt + FRotator(0.0, 220.0, 0.0).Vector() * 450.0 + FVector(0.0, 0.0, 40.0);
			Mesh(TEXT("/Engine/BasicShapes/Plane.Plane"), FVector(CameraAt.X, CameraAt.Y, 5.0), FVector(200.0), Mirror.Get());
			Mesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"), SphereAt, FVector(3.0), Mirror.Get());
			SpawnLamp(W);
			W->SpawnActor<APlanarReflection>(FVector(CameraAt.X, CameraAt.Y, 5.0), FRotator::ZeroRotator, Params);
			ASphereReflectionCapture* Capture = W->SpawnActor<ASphereReflectionCapture>(SphereAt, FRotator::ZeroRotator, Params);
			Capture->GetCaptureComponent()->SetMobility(EComponentMobility::Movable);
			Capture->GetCaptureComponent()->MarkDirtyForRecapture();
			UReflectionCaptureComponent::UpdateReflectionCaptureContents(W);
			int32 Lights = 0;
			for (TObjectIterator<USkyLightComponent> It; It; ++It)
			{
				if (It->GetWorld() == W)
				{
					It->SetMobility(EComponentMobility::Movable);
					It->bRealTimeCapture = true;
					It->MarkRenderStateDirty();
					++Lights;
				}
			}
			if (Lights == 0)
			{
				ASkyLight* Light = W->SpawnActor<ASkyLight>(CameraAt, FRotator::ZeroRotator, Params);
				Light->GetLightComponent()->SetMobility(EComponentMobility::Movable);
				Light->GetLightComponent()->bRealTimeCapture = true;
				Light->GetLightComponent()->MarkRenderStateDirty();
			}
			// The second player, then each player's camera.
			UGameViewportClient* Client = W->GetGameViewport();
			FString Error;
			ULocalPlayer* Second = W->GetGameInstance() ? W->GetGameInstance()->CreateLocalPlayer(-1, Error, true) : nullptr;
			TestTrue(FString::Printf(TEXT("%s: a second player (%s)"), Session.Name, *Error), Second != nullptr);
			int32 Player = 0;
			for (FConstPlayerControllerIterator It = W->GetPlayerControllerIterator(); It; ++It)
			{
				APlayerController* PC = It->Get();
				if (PC && PC->IsLocalController())
				{
					ACameraActor* Camera = W->SpawnActor<ACameraActor>(CameraAt, Player == 0 ? Floor : Lamp, Params);
					Camera->GetCameraComponent()->SetFieldOfView(90.0f);
					Camera->GetCameraComponent()->bConstrainAspectRatio = false;
					PC->SetViewTarget(Camera);
					++Player;
				}
			}
			if (Client)
			{
				Client->SetForceDisableSplitscreen(false);
				Client->EngineShowFlags.SetAntiAliasing(false);
				Client->EngineShowFlags.SetEyeAdaptation(false);
				Client->EngineShowFlags.SetMotionBlur(false);
			}
			GShaderCompilingManager->FinishAllCompilation();
		});
		WaitFrames(30);
		Then([]() { GShaderCompilingManager->FinishAllCompilation(); });
		WaitFrames(Frames);
		Then([this, State, Viewport, PlayWorld, Session, Index]()
		{
			FPicture P = ReadViewport(Viewport());
			Save(P, FString::Printf(TEXT("EdgesPaths_%d"), Index));
			if (Index == Plain)
			{
				State->Run.Stop();
				for (const FCloudTrace::FView& V : State->Run.Trace->Views)
				{
					State->Kinds.FindOrAdd(V.Kind)++;
				}
			}
			int32 Views = 0;
			if (UWorld* W = PlayWorld())
			{
				Views = W->GetGameInstance() ? W->GetGameInstance()->GetNumLocalPlayers() : 0;
				if (UDreamWeatherSubsystem* Weather = W->GetSubsystem<UDreamWeatherSubsystem>())
				{
					TestFalse(FString::Printf(TEXT("%s: no wind-blown leaves in the picture"), Session.Name), Weather->IsDrawingWindDebris());
					Weather->SuppressWindDebris(TEXT("DreamQA.Edges.Paths"), false);
				}
			}
			TestEqual(FString::Printf(TEXT("%s: players in the window"), Session.Name), Views, 2);
			State->Pictures.Add(MoveTemp(P));
		});
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([PlayWorld]() { return PlayWorld() == nullptr; }));
		Then([State]() { State->Variables.Set(TEXT("r.RDG.ClobberResources"), 0); });
		WaitFrames(10);
	}
	Then([this, State]()
	{
		const float MapInterval = State->Step->MapInterval.GetOriginalValue();
		const bool bWindShake = State->Step->WindShake.GetOriginalValue();
		State->Step.Reset();
		TestEqual(TEXT("the weather map interval is restored"), UDreamWeatherSettings::Get()->WeatherMapInterval, MapInterval);
		TestEqual(TEXT("wind camera shake is restored"), UDreamWeatherFXSettings::Get()->bWindCameraShake, bWindShake);
		const TArray<FPicture>& P = State->Pictures;
		if (!TestTrue(TEXT("the pictures read back"), P.Num() == NumSessions && Algo::AllOf(P, [&P](const FPicture& One) { return One.IsValid() && One.Size == P[0].Size; })))
		{
			return;
		}
		// How many pixels of two sessions differ, and by how many levels at most (any colour).
		auto Changed = [&P](int32 A, int32 B, int32* OutMost = nullptr)
		{
			int32 Count = 0;
			int32 Most = 0;
			for (int32 i = 0; i < P[A].Pixels.Num(); ++i)
			{
				const FColor X = P[A].Pixels[i];
				const FColor Y = P[B].Pixels[i];
				const int32 By = FMath::Max3(FMath::Abs(X.R - Y.R), FMath::Abs(X.G - Y.G), FMath::Abs(X.B - Y.B));
				Count += By > 0 ? 1 : 0;
				Most = FMath::Max(Most, By);
			}
			if (OutMost)
			{
				*OutMost = Most;
			}
			return Count;
		};
		FString Kinds;
		for (const TPair<FString, int32>& K : State->Kinds)
		{
			Kinds += FString::Printf(TEXT("%s%s %d"), Kinds.IsEmpty() ? TEXT("") : TEXT(", "), *K.Key, K.Value);
		}
		AddInfo(FString::Printf(TEXT("%dx%d: views that drew the clouds over the %d frames after the setup and the setup's own: %s"), P[0].Size.X, P[0].Size.Y, 30 + Frames, *Kinds));
		int32 MostAgain = 0, Most1000 = 0, MostNaN = 0, MostEngine = 0;
		const int32 NumAgain = Changed(Plain, Again, &MostAgain);
		const int32 Num1000 = Changed(Plain, At1000, &Most1000);
		const int32 NumNaN = Changed(Plain, AtNaN, &MostNaN);
		const int32 NumEngine = Changed(Engine, EngineAtNaN, &MostEngine);
		AddInfo(FString::Printf(TEXT("of %d pixels (changed, by at most): between two sessions %d, %d levels; with what was never written at 1000 %d, %d; at NaN %d, %d; the engine alone at NaN %d, %d; %d change with the clouds and the glare off"),
			P[Plain].Pixels.Num(), NumAgain, MostAgain, Num1000, Most1000, NumNaN, MostNaN, NumEngine, MostEngine, Changed(Plain, Engine)));
		// (Otherwise it is not the case it is about. The sky light capturing in real time draws no view of its own for the
		// clouds: it sees them on the dome.)
		TestTrue(TEXT("both players watch the world, each its view drawn with the clouds"), State->Kinds.FindRef(TEXT("watching")) >= 2 * Frames);
		TestTrue(TEXT("the planar reflection draws the clouds"), State->Kinds.FindRef(TEXT("planar reflection")) > 0);
		TestTrue(TEXT("the clouds and the glare show"), Changed(Plain, Engine) * 10 >= P[Plain].Pixels.Num());
		// Keep the existing limit for the renderer and the exact comparison for the engine alone.
		constexpr int32 Noise = 2;
		TestTrue(FString::Printf(TEXT("pixels changed between two sessions: by at most %d levels (%d)"), Noise, MostAgain), MostAgain <= Noise);
		TestTrue(FString::Printf(TEXT("pixels changed by what was never written, at 1000: by at most %d levels (%d)"), Noise, Most1000), Most1000 <= Noise);
		TestTrue(FString::Printf(TEXT("pixels changed by what was never written, at NaN: by at most %d levels (%d)"), Noise, MostNaN), MostNaN <= Noise);
		TestEqual(TEXT("pixels changed by what was never written, at NaN, the engine alone"), NumEngine, 0);
	});
	Then([this, State]()
	{
		State->Variables.Restore();
		TestEqual(TEXT("console variables not as they were found"), State->Variables.NotRestored(), FString());
	});
	Finish(Restore);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
