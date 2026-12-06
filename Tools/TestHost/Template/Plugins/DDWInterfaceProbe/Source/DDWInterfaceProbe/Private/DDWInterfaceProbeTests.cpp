// Copyright DreamMoon. All Rights Reserved.

// Only the interface's main header: what an outsider includes.
#include "DreamDynamicWorldInterface.h"
#include "DDWInterfaceProbeListener.h"

#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DDWInterfaceProbeListener)

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDDWInterfaceProbeTest, "DDW.Interface.Probe.Outsider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDDWInterfaceProbeTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("the version"), UDDWInterfaceLibrary::GetInterfaceVersion(), DREAMDYNAMICWORLD_INTERFACE_VERSION);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("a world"), World))
	{
		return false;
	}
	UDDWInterfaceSubsystem* DDW = UDDWInterfaceSubsystem::Get(World);
	if (TestNotNull(TEXT("the interface"), DDW))
	{
		// Read.
		const FDDWWorldState& State = DDW->GetWorldState();
		TestTrue(TEXT("a state"), State.bValid);
		TestTrue(TEXT("a season"), DDW->GetSeason() >= 0.0f && DDW->GetSeason() < 4.0f);
		const FDDWWindSnapshot Snapshot = DDW->CaptureWindSnapshot();
		TestTrue(TEXT("a wind snapshot"), Snapshot.IsValid());
		TestEqual(TEXT("the snapshot answers as SampleWind"), Snapshot.Sample(FVector(100, 0, 100)).Velocity, DDW->SampleWind(FVector(100, 0, 100)).Velocity);

		// Listen.
		UDDWInterfaceProbeListener* Listener = NewObject<UDDWInterfaceProbeListener>();
		DDW->OnLightningStrike.AddDynamic(Listener, &UDDWInterfaceProbeListener::HandleLightning);
		DDW->OnThunder.AddDynamic(Listener, &UDDWInterfaceProbeListener::HandleThunder);
		DDW->StrikeLightning(FVector::ZeroVector, 1.0f);
		TestEqual(TEXT("heard the strike"), Listener->Strikes, 1);
		TestEqual(TEXT("and its thunder"), Listener->Thunders, 1);

		// Register.
		FDDWShelterBox Roof;
		Roof.Transform = FTransform(FVector(0, 0, 100));
		Roof.Extent = FVector(300, 300, 200);
		TSet<FDDWHandle> Handles;
		Handles.Add(DDW->RegisterShelters({ Roof }));
		TestNearlyEqual(TEXT("under the roof"), DDW->GetExposureAt(FVector(0, 0, 100)), 0.0f, 1e-6f);
		Handles.Add(DDW->RegisterMoverProvider(FDDWMoverProvider::CreateLambda([](const FVector&, float, int32, TArray<FDDWMover>&) {})));
		FDDWDisturbance Step;
		DDW->PushDisturbances(MakeArrayView(&Step, 1));
		DDW->SetSkyGlow(0.4f);
		for (const FDDWHandle& Handle : Handles)
		{
			DDW->Unregister(Handle);
		}
		DDW->ClearSkyGlow();
		TestNearlyEqual(TEXT("the roof gone"), DDW->GetExposureAt(FVector(0, 0, 100)), 1.0f, 1e-6f);
	}
	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
