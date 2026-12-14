// Copyright DreamMoon. All Rights Reserved.

// A view focus that follows a player, in a play session split between two: the focus stands where that player looks
// from and goes along as the player's camera moves; a player who is not there gives way to the next focus down.
// (Pushing, priorities and popping without players: DreamWorld.View.Focus.)

#include "CoreMinimal.h"
#include "DreamQATestShared.h"
#include "DreamWorldSubsystem.h"

#include "Camera/CameraActor.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWorldViewFocusPIETests
{
	UWorld* PlayWorld()
	{
		return GEditor ? GEditor->PlayWorld.Get() : nullptr;
	}

	// Slate can advance the editor's frame counter without ticking PIE or updating
	// the players' cameras. Count world updates, independent of the focus being tested.
	void WaitPlayFrames(FAutomationTestBase& Test, int32 Frames)
	{
		struct FProgress
		{
			double Start = -1.;
			double Previous = -1.;
			int32 Seen = 0;
		};
		const TSharedRef<FProgress> Wait = MakeShared<FProgress>();
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, Wait, Frames]()
		{
			const double Now = FPlatformTime::Seconds();
			if (Wait->Start < 0.)
			{
				Wait->Start = Now;
			}
			if (const UWorld* World = PlayWorld())
			{
				const double Time = World->GetRealTimeSeconds();
				if (Wait->Previous >= 0. && Time > Wait->Previous)
				{
					++Wait->Seen;
				}
				Wait->Previous = Time;
			}
			if (Wait->Seen >= Frames)
			{
				return true;
			}
			if (Now - Wait->Start >= 10.)
			{
				Test.AddError(FString::Printf(TEXT("PIE advanced %d of %d frames in ten seconds"), Wait->Seen, Frames));
				return true;
			}
			return false;
		}));
	}

	void Then(TFunction<void()> Step)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Step]() { Step(); return true; }));
	}

	/** Where each player's camera stands (within ViewFocusWarnDistance of each other: no warning). */
	const FVector FirstAt(0.0, 0.0, 500.0);
	const FVector SecondAt(6000.0, 0.0, 500.0);
	const FVector SecondMovedTo(6000.0, 3000.0, 500.0);

	struct FState
	{
		TWeakObjectPtr<ACameraActor> SecondCamera;
		int32 Second = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWorldViewFocusPlayerTest, "DreamWorld.View.FocusPlayer", DreamQA::Flags)
bool FDreamWorldViewFocusPlayerTest::RunTest(const FString& Parameters)
{
	using namespace DreamWorldViewFocusPIETests;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	FAutomationEditorCommonUtils::LoadMap(DreamQA::SkyTestMap);
	// (The play window at one size whatever the editor's settings held, put back once the session is over.)
	const TSharedRef<DreamQA::FPinnedPlayWindow> PlayWindow = MakeShared<DreamQA::FPinnedPlayWindow>();
	const TSharedRef<FState> State = MakeShared<FState>();
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	WaitPlayFrames(*this, 2);

	// A second player, and each player's camera.
	Then([this, State]()
	{
		UWorld* W = PlayWorld();
		UGameInstance* Game = W ? W->GetGameInstance() : nullptr;
		FString Error;
		const ULocalPlayer* Added = Game ? Game->CreateLocalPlayer(-1, Error, true) : nullptr;
		if (!TestTrue(FString::Printf(TEXT("a second player (%s)"), *Error), Added != nullptr))
		{
			return;
		}
		const TArray<ULocalPlayer*>& Players = Game->GetLocalPlayers();
		for (int32 i = 0; i < 2 && i < Players.Num(); ++i)
		{
			APlayerController* Controller = Players[i]->GetPlayerController(W);
			if (!TestNotNull(FString::Printf(TEXT("player %d has a controller"), i), Controller))
			{
				continue;
			}
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ACameraActor* Camera = W->SpawnActor<ACameraActor>(i == 0 ? FirstAt : SecondAt, FRotator(-10.0, 0.0, 0.0), Params);
			Controller->SetViewTarget(Camera);
			if (i == 1)
			{
				State->SecondCamera = Camera;
			}
		}
	});
	WaitPlayFrames(*this, 10);

	Then([this, State]()
	{
		UDreamWorldSubsystem* Clock = PlayWorld() ? PlayWorld()->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
		if (!TestNotNull(TEXT("the play world's clock"), Clock))
		{
			return;
		}
		TestEqual(TEXT("nothing pushed: the focus is the camera's"), Clock->GetFocusLocation(), Clock->GetViewLocation());
		State->Second = Clock->PushViewFocusPlayer(1, 0, TEXT("Second"));
		TestEqual(TEXT("following the second player"), Clock->GetViewFocusId(), State->Second);
		TestTrue(FString::Printf(TEXT("stands at the second player's camera (%s)"), *Clock->GetFocusLocation().ToString()),
			Clock->GetFocusLocation().Equals(SecondAt, 1.0));

		// A third player is not there: it gives way, whatever its priority.
		const int32 Third = Clock->PushViewFocusPlayer(2, 10, TEXT("Third"));
		TestEqual(TEXT("a player not there gives way"), Clock->GetViewFocusId(), State->Second);
		Clock->PopViewFocus(Third);

		// The first player, pushed later at the same priority, holds over the second until popped.
		const int32 First = Clock->PushViewFocusPlayer(0, 0, TEXT("First"));
		TestEqual(TEXT("the first player, pushed later"), Clock->GetViewFocusId(), First);
		TestTrue(FString::Printf(TEXT("stands at the first player's camera (%s)"), *Clock->GetFocusLocation().ToString()),
			Clock->GetFocusLocation().Equals(FirstAt, 1.0));
		Clock->PopViewFocus(First);

		if (ACameraActor* Camera = State->SecondCamera.Get())
		{
			Camera->SetActorLocation(SecondMovedTo);
		}
	});
	WaitPlayFrames(*this, 5);

	Then([this, State]()
	{
		UDreamWorldSubsystem* Clock = PlayWorld() ? PlayWorld()->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
		if (!TestNotNull(TEXT("the clock after moving the camera"), Clock))
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("goes along with the second player's camera (%s)"), *Clock->GetFocusLocation().ToString()),
			Clock->GetFocusLocation().Equals(SecondMovedTo, 1.0));
		TestTrue(TEXT("popped"), Clock->PopViewFocus(State->Second));
		TestEqual(TEXT("then the camera's again"), Clock->GetFocusLocation(), Clock->GetViewLocation());
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]() { return PlayWorld() == nullptr; }));
	Then([PlayWindow]() { PlayWindow->Restore(); });
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
