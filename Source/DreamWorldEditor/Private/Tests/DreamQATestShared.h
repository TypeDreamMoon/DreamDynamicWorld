// Copyright DreamMoon. All Rights Reserved.
//
// What the render checks (DreamQA.*) share: the test map and where its captures stand, putting back what a test changed,
// latent steps, console variables held at a test's values, and pictures read back in floating point from 2D captures.

#pragma once

#include "CoreMinimal.h"
#include "Algo/Count.h"
#include "CoreGlobals.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSettings.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWorldSubsystem.h"
#include "Editor.h"
#include "Editor/EditorPerformanceSettings.h"
#include "Engine/EngineTypes.h"
#include "HAL/IConsoleManager.h"
#include "LevelEditorViewport.h"
#include "Misc/AutomationTest.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Templates/UniquePtr.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class AActor;
class ASceneCapture2D;
class UTextureRenderTarget2D;
class UWorld;

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamQA
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	static const TCHAR* SkyTestMap = TEXT("/DreamDynamicWorld/Sky/Maps/Lvl_DreamSkyTest");
	static const FVector CameraAt(600.0, 600.0, 260.0);

	/**
	 * A play session's window at one size, centred, whatever the editor's settings held. Not centred, the engine writes the
	 * size its window had back to them as a session ends and the next opens at that, so what a test read of play depended
	 * on the sessions run before it (a host's had come down to a strip 136 pixels high in a corner, and with it the level
	 * editor's own view came back from play a few pixels smaller). Centred, the size is left as it is; the settings are
	 * put back, and saved, as they were found.
	 */
	class FPinnedPlayWindow
	{
	public:
		static constexpr int32 Width = 1280;
		static constexpr int32 Height = 720;

		FPinnedPlayWindow()
		{
			ULevelEditorPlaySettings* Settings = GetMutableDefault<ULevelEditorPlaySettings>();
			Found = { Settings->NewWindowWidth, Settings->NewWindowHeight, Settings->NewWindowPosition, Settings->CenterNewWindow != 0,
				Settings->LastSize, Settings->MultipleInstancePositions };
			Settings->NewWindowWidth = Width;
			Settings->NewWindowHeight = Height;
			Settings->CenterNewWindow = true;
		}

		~FPinnedPlayWindow()
		{
			Restore();
		}

		FPinnedPlayWindow(const FPinnedPlayWindow&) = delete;
		FPinnedPlayWindow& operator=(const FPinnedPlayWindow&) = delete;

		/** (Once the session is over: it saves the settings as it ends.) */
		void Restore()
		{
			if (bRestored)
			{
				return;
			}
			bRestored = true;
			if (!UObjectInitialized() || IsEngineExitRequested())
			{
				return;
			}
			ULevelEditorPlaySettings* Settings = GetMutableDefault<ULevelEditorPlaySettings>();
			Settings->NewWindowWidth = Found.Width;
			Settings->NewWindowHeight = Found.Height;
			Settings->NewWindowPosition = Found.Position;
			Settings->CenterNewWindow = Found.bCenter;
			Settings->LastSize = Found.LastSize;
			Settings->MultipleInstancePositions = Found.Positions;
			Settings->SaveConfig();
		}

	private:
		struct FFound
		{
			int32 Width = 0;
			int32 Height = 0;
			FIntPoint Position = FIntPoint::ZeroValue;
			bool bCenter = false;
			FIntPoint LastSize = FIntPoint::ZeroValue;
			TArray<FIntPoint> Positions;
		};

		FFound Found;
		bool bRestored = false;
	};

	/**
	 * The global state the tests here change, as a test found it, put back when the test is over. A test makes one before it
	 * changes anything and hands it to its steps (Finish is the last). Finish puts everything back; a test that returns
	 * early, or whose steps are dropped unrun (a stopped run), puts it back as the last step holding this goes.
	 */
	class FRestore
	{
	public:
		FRestore()
		{
			StrikesPerMinute = GetDefault<UDreamWeatherSettings>()->StrikesPerMinute;
			bThrottle = GetDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground;
			for (const TCHAR* Name : { TEXT("DreamSky.CloudRender.Look"), TEXT("DreamWorld.SharedTargets"), TEXT("DreamSky.CloudRender.Enable"),
				TEXT("DreamSky.Clouds.Flat") })
			{
				if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name))
				{
					Variables.Emplace(V, V->GetString());
				}
			}
			if (GEditor)
			{
				for (FLevelEditorViewportClient* C : GEditor->GetLevelViewportClients())
				{
					if (C)
					{
						Viewports.Add({ C, IsOwnRealtime(*C), C->GetViewLocation(), C->GetViewRotation() });
					}
				}
			}
		}

		~FRestore()
		{
			Restore();
		}

		FRestore(const FRestore&) = delete;
		FRestore& operator=(const FRestore&) = delete;

		/** Before a play session: its window at the one size (FPinnedPlayWindow), put back with the rest. */
		void PinPlayWindow()
		{
			if (!PlayWindow)
			{
				PlayWindow = MakeUnique<FPinnedPlayWindow>();
			}
		}

		/** A world whose clock and weather are about to change. */
		void Hold(UWorld* World)
		{
			const UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
			const UDreamWeatherSubsystem* Weather = World ? World->GetSubsystem<UDreamWeatherSubsystem>() : nullptr;
			if (!Clock || Worlds.ContainsByPredicate([World](const FWorld& W) { return W.World == World; }))
			{
				return;
			}
			Worlds.Add({ World, Clock->IsPaused(), Clock->GetWorldSeconds(), TStrongObjectPtr<UDreamWeatherPreset>(Weather ? Weather->GetForcedWeather() : nullptr) });
		}

		void Restore()
		{
			if (bRestored)
			{
				return;
			}
			bRestored = true;
			PlayWindow.Reset();
			if (!UObjectInitialized() || IsEngineExitRequested())
			{
				return;
			}
			GetMutableDefault<UDreamWeatherSettings>()->StrikesPerMinute = StrikesPerMinute;
			GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = bThrottle;
			for (const TPair<IConsoleVariable*, FString>& V : Variables)
			{
				if (V.Key->GetString() != V.Value)
				{
					V.Key->Set(*V.Value, ECVF_SetByCode);
				}
			}
			// (A world gone with its session or its map took its clock and weather with it.)
			for (const FWorld& W : Worlds)
			{
				UWorld* World = W.World.Get();
				if (UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr)
				{
					Clock->SetPaused(W.bPaused);
					Clock->SetWorldSeconds(W.Seconds);
				}
				UDreamWeatherSubsystem* Weather = World ? World->GetSubsystem<UDreamWeatherSubsystem>() : nullptr;
				if (Weather && Weather->GetForcedWeather() != W.Forced.Get())
				{
					if (W.Forced)
					{
						Weather->ForceWeather(W.Forced.Get(), 0.0f);
					}
					else
					{
						Weather->ClearForcedWeather(0.0f);
					}
				}
			}
			for (const FViewport& V : Viewports)
			{
				if (GEditor && GEditor->GetLevelViewportClients().Contains(V.Client))
				{
					V.Client->SetRealtime(V.bRealtime);
					V.Client->SetViewLocation(V.Location);
					V.Client->SetViewRotation(V.Rotation);
					V.Client->Invalidate();
				}
			}
		}

	private:
		struct FWorld
		{
			TWeakObjectPtr<UWorld> World;
			bool bPaused = false;
			double Seconds = 0.0;
			TStrongObjectPtr<UDreamWeatherPreset> Forced;
		};

		struct FViewport
		{
			FLevelEditorViewportClient* Client = nullptr;
			bool bRealtime = false;
			FVector Location = FVector::ZeroVector;
			FRotator Rotation = FRotator::ZeroRotator;
		};

		/** Its own realtime setting, the one SetRealtime changes: IsRealtime says what a temporary override makes of it. */
		static bool IsOwnRealtime(const FLevelEditorViewportClient& C)
		{
			if (C.DoRealtimeAndOverridesMatch(true))
			{
				return true;
			}
			if (!C.IsRealtimeOverrideSet() || C.DoRealtimeAndOverridesMatch(false))
			{
				return false;
			}
			// An override that says the other thing.
			return !C.IsRealtime();
		}

		float StrikesPerMinute = 0.0f;
		bool bThrottle = false;
		TArray<TPair<IConsoleVariable*, FString>> Variables;
		TArray<FWorld> Worlds;
		TArray<FViewport> Viewports;
		TUniquePtr<FPinnedPlayWindow> PlayWindow;
		bool bRestored = false;
	};

	/** Waits Frames engine frames. */
	void WaitFrames(int32 Frames);

	void Then(TFunction<void()> Step);

	/** The last step: the play session over and the test's map closed, then everything as the test found it. */
	void Finish(const TSharedRef<FRestore>& Restore);

	/** Runs Step once a frame for Frames frames. */
	void EachFrame(int32 Frames, TFunction<void()> Step);

	/**
	 * Console variables held at a test's values over whatever else set them. As it goes (or Restore is called) each is as
	 * it was found, its value and who had set it: left set by code, the quality levels would no longer change it.
	 */
	class FVariableOverrides
	{
	public:
		FVariableOverrides() = default;
		~FVariableOverrides() { Restore(); }
		FVariableOverrides(const FVariableOverrides&) = delete;
		FVariableOverrides& operator=(const FVariableOverrides&) = delete;

		/** False when there is none, or it does not take the value. */
		bool Set(const TCHAR* Name, int32 Value)
		{
			IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name);
			if (!V)
			{
				return false;
			}
			if (!Held.ContainsByPredicate([V](const FHeld& H) { return H.Variable == V; }))
			{
				Held.Add({ V, V->GetString(), SetBy(V) });
			}
			V->Set(Value, ECVF_SetByConsole);
			return V->GetInt() == Value;
		}

		void Restore()
		{
			if (!IsEngineExitRequested())
			{
				for (const FHeld& H : Held)
				{
					if (H.SetBy != ECVF_SetByConsole)
					{
						H.Variable->Unset(ECVF_SetByConsole);
					}
					if (H.Variable->GetString() != H.Value)
					{
						H.Variable->Set(*H.Value, ECVF_SetByConsole);
					}
				}
			}
			Restored = MoveTemp(Held);
			Held.Reset();
		}

		/** After Restore: the names of those that are not as they were found (none, then empty). */
		FString NotRestored() const
		{
			TArray<FString> Names;
			for (const FHeld& H : Restored)
			{
				if (H.Variable->GetString() != H.Value || SetBy(H.Variable) != H.SetBy)
				{
					Names.Add(IConsoleManager::Get().FindConsoleObjectName(H.Variable));
				}
			}
			return FString::Join(Names, TEXT(", "));
		}

	private:
		struct FHeld
		{
			IConsoleVariable* Variable = nullptr;
			FString Value;
			EConsoleVariableFlags SetBy = ECVF_SetByConstructor;
		};

		static EConsoleVariableFlags SetBy(const IConsoleVariable* V)
		{
			return EConsoleVariableFlags(V->GetFlags() & ECVF_SetByMask);
		}

		TArray<FHeld> Held;
		TArray<FHeld> Restored;
	};

	/** A picture read back in floating point. */
	struct FHdrPicture
	{
		FIntPoint Size = FIntPoint::ZeroValue;
		TArray<FLinearColor> Pixels;

		bool IsValid() const { return Size.X > 0 && Pixels.Num() == Size.X * Size.Y; }
		int32 NotFinite() const
		{
			return int32(Algo::CountIf(Pixels, [](const FLinearColor& C) { return !FMath::IsFinite(C.R) || !FMath::IsFinite(C.G) || !FMath::IsFinite(C.B); }));
		}
	};

	FHdrPicture ReadHdr(UTextureRenderTarget2D* Target);

	/** How many pixels of two pictures differ, if only in a bit (-1: not of one size, or not read). */
	int32 CountChanged(const FHdrPicture& A, const FHdrPicture& B);

	/** A 2D capture that looks up at the sky, clear of everything on the ground, drawn when told to. */
	ASceneCapture2D* SpawnSkyCapture(UWorld* World, UTextureRenderTarget2D* Target, ESceneCaptureSource Source,
		const FRotator& Looks = FRotator(42.0, 220.0, 0.0), float Fov = 60.0f);

	UTextureRenderTarget2D* MakeHdrTarget(FIntPoint Size);

	/** A small bright lamp three metres in front of SpawnSkyCapture's captures. */
	AActor* SpawnLamp(UWorld* World);

	/**
	 * A capture of the lamp against the sky with its post processing, but for what changes from frame to frame and the
	 * anti-aliasing (the engine's reads past the view as well: pixels of the last row and column change with the fill, if
	 * with none of the plugin's passes).
	 */
	void StartLampCapture(TWeakObjectPtr<ASceneCapture2D>& OutCapture, TStrongObjectPtr<UTextureRenderTarget2D>& OutTarget, UWorld* World, FIntPoint Size, bool bDepthOfField);
}

#endif // WITH_DEV_AUTOMATION_TESTS
