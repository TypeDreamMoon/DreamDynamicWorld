// Copyright DreamMoon. All Rights Reserved.

#include "DreamSurfaceSettings.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWeatherSettings.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSnowPrintQueueTest, "DreamSurface.SnowPrints.Queue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamSnowPrintQueueTest::RunTest(const FString& Parameters)
{
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	TGuardValue<bool> RunWeather(GetMutableDefault<UDreamWeatherSettings>()->bRunWithoutWeatherActor, true);
	TGuardValue<bool> Enabled(S->bEnabled, true);
	TGuardValue<bool> UseMaps(S->bSurfaceMaps, true);
	TGuardValue<int32> Budget(S->SnowPrintBudget, 1024);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("test world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamWeatherSubsystem* Weather = World->GetSubsystem<UDreamWeatherSubsystem>();
	UDreamSurfaceSubsystem* Surface = World->GetSubsystem<UDreamSurfaceSubsystem>();
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("weather"), Weather)
		|| !TestNotNull(TEXT("surface"), Surface) || !TestTrue(TEXT("active surface"), Surface->IsActive()))
	{
		return false;
	}
	// Exercise the weather callback without letting a renderer consume the pending queue.
	auto Frame = [&]()
	{
		TGuardValue<bool> NoDraw(S->bSurfaceMaps, false);
		Surface->TickForTest(*Clock, *Weather);
	};
	FDreamSurfaceContact Foot;
	Foot.State.Snow = 1.0f;
	auto Step = [&](float Strength = 0.75f)
	{
		Surface->ReportContact(Foot, FVector::ZeroVector, FVector::RightVector, 11.0f, Strength, true, true);
	};

	const double Start = Clock->GetWorldSeconds();
	Frame();
	Clock->SetWorldSeconds(Start + 2.0);
	Step();
	for (int32 I = 1; I < 256; ++I)
	{
		Surface->Stamp(FVector(I, 0, 0), 10.0f, 1.0f, false, true);
	}
	const TArray<FVector4f> Live = Surface->GetPendingStamps();
	TestEqual(TEXT("256 live slots, two words per stamp"), Live.Num(), 512);
	TestEqual(TEXT("only the first step was on snow"), Surface->GetSnowPrintCount(), 1);

	Foot.Location.X = 500.0;
	Step();
	Foot.Location.X = 600.0;
	Step();
	TestEqual(TEXT("both excess snow contacts were archived"), Surface->GetSnowPrintCount(), 3);
	Foot.Normal = FVector::ForwardVector;
	Step();
	Foot.Normal = FVector::UpVector;
	Foot.State.Snow = 0.0f;
	Step();
	Foot.State.Snow = 1.0f;
	Step(0.0f);
	{
		TGuardValue<int32> NoHistory(S->SnowPrintBudget, 0);
		Step();
	}
	TestEqual(TEXT("steep, bare, zero-pressure and disabled contacts skipped"), Surface->GetSnowPrintCount(), 3);
	TestTrue(TEXT("overflow neither adds a ripple nor changes the last live slot"), Surface->GetPendingStamps() == Live);

	// Rewind within one weather step, still ahead of the last frame. A new foot arrives before the next frame.
	Clock->SetWorldSeconds(Start + 1.5);
	const FVector2D Center(1.0e9, -1.0e9);
	Foot.Location = FVector(Center + FVector2D(7.125, -3.25), 0.0);
	Step();
	Frame();
	TestEqual(TEXT("only the new timeline is archived"), Surface->GetSnowPrintCount(), 1);
	const TArray<FVector4f> Fresh = Surface->TakePendingStamps(&Center);
	if (!TestEqual(TEXT("only the new stamp is queued"), Fresh.Num(), 2))
	{
		return false;
	}
	TestTrue(TEXT("the new double-precision position and contact survived"),
		Fresh[0] == FVector4f(7.125f, -3.25f, 11.0f, 0.75f) && Fresh[1] == FVector4f(2.0f, 1.0f, 0.0f, 1.0f));

	// A frame with no pending stamps advances the timeline too. A water-only contact must notice the rewind.
	Clock->SetWorldSeconds(Start + 5.0);
	Frame();
	TestEqual(TEXT("draining the live queue leaves history intact"), Surface->GetSnowPrintCount(), 1);
	Clock->SetWorldSeconds(Start + 4.0);
	Surface->Stamp(FVector::ZeroVector, 10.0f, 1.0f, false, true);
	TestEqual(TEXT("rewind detected before a non-snow contact"), Surface->GetSnowPrintCount(), 0);
	Step();
	TestEqual(TEXT("same-time ripple and step remain together"), Surface->GetPendingStamps().Num(), 4);
	TestEqual(TEXT("same-time snow remembered"), Surface->GetSnowPrintCount(), 1);

	Clock->SetWorldSeconds(Start + 3.5);
	Frame();
	TestTrue(TEXT("rewind without a new contact discards the old queue"), Surface->TakePendingStamps().IsEmpty());
	TestEqual(TEXT("rewind without a new contact discards the old history"), Surface->GetSnowPrintCount(), 0);

	// During a full replay the archive owns only accepted snow, including when the frame
	// waited long enough for it to melt. Keep the sole, the splash and every live-only stamp.
	Step();
	Step(0.001f);
	Foot.State.Snow = 0.0f;
	Step();
	Foot.State.Snow = 1.0f;
	{
		TGuardValue<int32> NoHistory(S->SnowPrintBudget, 0);
		Step();
	}
	const TArray<FVector4f> Mixed = Surface->TakePendingStamps(&Center, true);
	if (!TestEqual(TEXT("all four live slots remain available"), Mixed.Num(), 8))
	{
		return false;
	}
	TestTrue(TEXT("only stored snow lets history own its pressure"),
		Mixed[1] == FVector4f(0.0f, 1.0f, 0.0f, 1.0f) && Mixed[3].X == 2.0f && Mixed[5].X == 1.0f && Mixed[7].X == 2.0f);
	TestTrue(TEXT("the mixed queue is drained exactly once"), Surface->TakePendingStamps(&Center, true).IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
