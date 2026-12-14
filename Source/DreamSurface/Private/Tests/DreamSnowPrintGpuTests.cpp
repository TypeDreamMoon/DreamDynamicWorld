// Copyright DreamMoon. All Rights Reserved.

#include "DreamSurfaceInteraction.h"
#include "DreamSurfaceMaps.h"
#include "DreamSurfaceSettings.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWeather.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWeatherShelter.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "UnrealClient.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceGpuSnowPrintReturnTest, "DreamSurface.Gpu.SnowPrintReturn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamSurfaceGpuSnowPrintReturnTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeather::Tags;
	if (!FApp::CanEverRender() || GUsingNullRHI)
	{
		AddInfo(TEXT("No RHI: skipped (requires a rendering editor)."));
		return true;
	}

	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	TGuardValue<bool> KeepPrints(S->bKeepSnowPrintsUntilThaw, true);
	TGuardValue<float> AlwaysDraw(S->MapInterval, 0.0f);
	const float OldExtent = S->TrailExtent;
	const float OldRipple = S->RippleSeconds;
	const int32 OldBudget = S->SnowPrintBudget;
	S->TrailExtent = 5120.0f;
	S->RippleSeconds = 600.0f;
	S->SnowPrintBudget = 128;
	ON_SCOPE_EXIT
	{
		S->TrailExtent = OldExtent;
		S->RippleSeconds = OldRipple;
		S->SnowPrintBudget = OldBudget;
	};

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("test world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	UDreamSurfaceSubsystem* Surface = World->GetSubsystem<UDreamSurfaceSubsystem>();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamWeather* Weather = World->SpawnActor<ADreamWeather>(Spawn);
	if (!TestNotNull(TEXT("clock"), Clock) || !TestNotNull(TEXT("surface"), Surface) || !TestNotNull(TEXT("weather"), Weather))
	{
		return false;
	}
	UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>(Weather);
	UDreamWeatherPreset* Snow = NewObject<UDreamWeatherPreset>(Fixed);
	Snow->Channels.Add(Channel_CloudCoverage, 1.0f);
	Snow->Channels.Add(Channel_Precipitation, 0.9f);
	Snow->Channels.Add(Channel_SnowRatio, 1.0f);
	Snow->Channels.Add(Channel_Temperature, -25.0f);
	Fixed->Preset = Snow;
	Weather->Selector = Fixed;
	FDreamWorldClockConfig Config;
	Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
	Config.bAnimate = false;
	Config.Seed = 5;
	Clock->ApplyClockConfig(Config, true);
	const FVector Home(0.0, 0.0, 100.0);
	const FVector Away(12800000.0, -6400000.0, 100.0);
	auto Draw = [Clock](const FVector& View)
	{
		Clock->ReportView(View, FRotator::ZeroRotator, true);
		Clock->Tick(0.0f);
		FlushRenderingCommands();
	};
	Draw(Home);
	FDreamSurfaceMaps* Maps = Surface->GetMaps();
	UTextureRenderTarget2D* Trails = Maps ? Maps->GetTrailMap() : nullptr;
	if (!TestNotNull(TEXT("trail target (run the Setup)"), Trails))
	{
		return false;
	}
	// Read a small patch local to each snapped map. This observes the actual on-GPU pressure and wave channels.
	auto Patch = [Trails, S](FVector2D Local, TArray<FLinearColor>& Out)
	{
		const FVector2D UV = Local / S->TrailExtent + 0.5;
		const int32 X = int32(UV.X * Trails->SizeX);
		const int32 Y = int32(UV.Y * Trails->SizeY);
		const FIntRect Rect(X - 16, Y - 16, X + 16, Y + 16);
		FTextureRenderTargetResource* Resource = Trails->GameThread_GetRenderTargetResource();
		return Resource && Resource->ReadLinearColorPixels(Out, FReadSurfaceDataFlags(RCM_MinMax), Rect) && Out.Num() == 32 * 32;
	};

	const FVector2D At(300.0, -200.0);
	const FVector2D Other(-600.0, 400.0);
	AActor* Walker = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(FVector(At, 0.0)), Spawn);
	if (!TestNotNull(TEXT("walker"), Walker))
	{
		return false;
	}
	UDreamSurfaceInteractionComponent* Foot = NewObject<UDreamSurfaceInteractionComponent>(Walker);
	Walker->SetRootComponent(Foot);
	Foot->bTraceGround = false;
	Foot->bShoePrint = true;
	Foot->Radius = 22.0f;
	Foot->Strength = 1.0f;
	Foot->RegisterComponent();
	Foot->SetWorldLocation(FVector(At, 0.0));
	TestTrue(TEXT("the step landed in deep snow"), Foot->PrintNow().SnowDepth > 10.0f);
	Draw(Home);
	TestEqual(TEXT("one accepted snow print"), Surface->GetSnowPrintCount(), 1);
	TArray<FLinearColor> Fresh, Distant, Returned;
	if (!TestTrue(TEXT("fresh patch read"), Patch(At, Fresh)))
	{
		return false;
	}
	Draw(Away);
	TestTrue(TEXT("the old patch left the trail map"), Maps->GetTrailCenter().Equals(FVector2D(Away), 0.01));
	if (!TestTrue(TEXT("distant patch read"), Patch(At, Distant)))
	{
		return false;
	}
	Draw(Home);
	if (!TestTrue(TEXT("return patch read"), Patch(At, Returned)))
	{
		return false;
	}
	float Peak = 0.0f, FreshWater = 0.0f, FarPeak = 0.0f, Error = 0.0f, Water = 0.0f;
	for (int32 I = 0; I < Fresh.Num(); ++I)
	{
		Peak = FMath::Max(Peak, Fresh[I].R);
		FreshWater = FMath::Max(FreshWater, Fresh[I].G);
		FarPeak = FMath::Max(FarPeak, Distant[I].R);
		Error = FMath::Max(Error, FMath::Abs(Fresh[I].R - Returned[I].R));
		Water = FMath::Max(Water, FMath::Max3(Returned[I].G, FMath::Abs(Returned[I].B), FMath::Abs(Returned[I].A)));
	}
	AddInfo(FString::Printf(TEXT("fresh %.4f, distant %.4f, max return error %.5f, water on return %.5f"), Peak, FarPeak, Error, Water));
	TestTrue(TEXT("the fresh footprint carries pressure"), Peak > 0.7f);
	TestTrue(TEXT("there was a live disturbance before leaving"), FreshWater > 0.8f);
	TestTrue(TEXT("the stamp did not follow the camera"), FarPeak < 0.001f);
	TestTrue(TEXT("every returning texel agrees on a paused clock"), Error < 0.002f);
	TestTrue(TEXT("no splash, water displacement or wave velocity is replayed"), Water < 0.001f);

	// Losing the drawing lease must not lose the world's history.
	Maps->ForgetDrawn();
	Draw(Home);
	TArray<FLinearColor> Rebuilt;
	if (!TestTrue(TEXT("rebuilt patch read"), Patch(At, Rebuilt)))
	{
		return false;
	}
	for (int32 I = 0; I < Fresh.Num(); ++I)
	{
		Error = FMath::Max(Error, FMath::Abs(Fresh[I].R - Rebuilt[I].R));
	}
	TestTrue(TEXT("the map can rebuild from CPU history"), Error < 0.002f);

	// A moving game clock is independent of distance. Force an hour of fresh snowfall in the same world,
	// use both the live map and a rebuild, then rebase by an offset that is not a multiple of a texel.
	auto ComparePrint = [&](const TCHAR* Label)
	{
		TArray<FLinearColor> Observed;
		if (!TestTrue(TEXT("pressure readback"), Patch(At, Observed)))
		{
			return;
		}
		float MaxDifference = 0.0f;
		for (int32 I = 0; I < Fresh.Num(); ++I)
		{
			MaxDifference = FMath::Max(MaxDifference, FMath::Abs(Fresh[I].R - Observed[I].R));
		}
		TestTrue(FString::Printf(TEXT("%s: max error %.5f"), Label, MaxDifference), MaxDifference < 0.002f);
	};
	Clock->SetWorldSeconds(Clock->GetWorldSeconds() + 3600.0);
	for (int32 I = 0; I < 2 * S->IntegrateSlices + 2; ++I)
	{
		Draw(Home);
	}
	ComparePrint(TEXT("the live sole stays pressed while snow is falling"));
	Draw(Away);
	Draw(Home);
	ComparePrint(TEXT("the same sole returns after an hour of snow"));

	if (TestNotNull(TEXT("world scene for rebasing"), World->Scene))
	{
		const FIntVector Origin(2500013, -8000027, 0);
		const FVector Delta = -FVector(Origin);
		const int32 FootCount = Foot->GetPrintCount();
		Surface->Stamp(FVector(Other, 0.0), 10.0f, 0.75f, true, false);
		if (!TestTrue(TEXT("shift world origin"), World->SetNewWorldOrigin(Origin)))
		{
			return false;
		}
		Foot->TickComponent(0.01f, LEVELTICK_All, nullptr);
		TestEqual(TEXT("a stationary foot does not create a new step on a rebase"), Foot->GetPrintCount(), FootCount);
		TestTrue(TEXT("the pending location shifts before it is sent to the renderer"),
			Surface->GetPendingStamps().Num() == 2 && FVector2D(Surface->GetPendingStamps()[0].X, Surface->GetPendingStamps()[0].Y).Equals(Other + FVector2D(Delta), 0.01));
		Draw(Home + Delta);
		TestTrue(TEXT("grid origin keeps a sub-texel offset"), Maps->GetTrailCenter().Equals(FVector2D(Delta), 0.01));
		ComparePrint(TEXT("the live pressure survives a world offset"));
		Draw(Away + Delta);
		Draw(Home + Delta);
		ComparePrint(TEXT("the pressure is archived at the shifted site"));
		if (!TestTrue(TEXT("restore origin"), World->SetNewWorldOrigin(FIntVector::ZeroValue)))
		{
			return false;
		}
		Draw(Home);
	}

	// Clear while water is moving. A step after the clear in this very frame must survive.
	Surface->Stamp(FVector(At, 0.0), 20.0f, 0.0f, false, true);
	Draw(Home);
	Surface->ClearSurfacePrints();
	Foot->SetWorldLocation(FVector(Other, 0.0));
	Foot->PrintNow();
	Draw(Home);
	TArray<FLinearColor> Cleared, Replacement;
	if (!TestTrue(TEXT("cleared and replacement patches read"), Patch(At, Cleared) && Patch(Other, Replacement)))
	{
		return false;
	}
	float OldPress = 0.0f, StillWet = 0.0f, NewPress = 0.0f;
	for (int32 I = 0; I < Cleared.Num(); ++I)
	{
		OldPress = FMath::Max(OldPress, Cleared[I].R);
		StillWet = FMath::Max(StillWet, Cleared[I].G);
		NewPress = FMath::Max(NewPress, Replacement[I].R);
	}
	TestTrue(TEXT("clearing pressure leaves water untouched"), OldPress < 0.001f && StillWet > 0.8f);
	TestTrue(TEXT("new steps survive a same-frame clear"), NewPress > 0.7f && Surface->GetSnowPrintCount() == 1);

	// The schedule always snows. A forced warm spell while away is observable only through history.
	// Let it leave the ground map's memory, then check both an entering strip and a fresh rebuild.
	UDreamWeatherSubsystem* Climate = World->GetSubsystem<UDreamWeatherSubsystem>();
	if (!TestNotNull(TEXT("climate"), Climate))
	{
		return false;
	}
	Draw(Away);
	const double Step = UDreamSurfaceSubsystem::StepSeconds();
	const double BeyondMemory = double(UDreamSurfaceSubsystem::MemorySteps() + 2) * Step;
	Clock->SetWorldSeconds(Clock->GetWorldSeconds() + BeyondMemory);
	Draw(Away);
	Draw(Home);
	TestEqual(TEXT("distant cold snow retains the mark beyond the rolling map"), Surface->GetSnowPrintCount(), 1);
	TArray<FLinearColor> LongCold;
	if (!TestTrue(TEXT("cold return readback"), Patch(Other, LongCold)))
	{
		return false;
	}
	float ColdError = 0.0f;
	for (int32 I = 0; I < LongCold.Num(); ++I)
	{
		ColdError = FMath::Max(ColdError, FMath::Abs(LongCold[I].R - Replacement[I].R));
	}
	TestTrue(TEXT("the protected print keeps its actual pressure after two days"), ColdError < 0.002f);

	// More than one background batch. The remainder must be settled on entering this patch.
	for (int32 I = 0; I < 96; ++I)
	{
		Surface->Stamp(FVector(Other, 0.0), 10.0f, 0.75f, true, false);
	}
	Draw(Home);
	TestEqual(TEXT("the burst is remembered"), Surface->GetSnowPrintCount(), 97);
	Draw(Away);
	UDreamWeatherPreset* Warm = NewObject<UDreamWeatherPreset>(Climate);
	Warm->Channels.Add(Channel_Temperature, 45.0f);
	Warm->Channels.Add(Channel_Precipitation, 0.0f);
	Warm->Channels.Add(Channel_CloudCoverage, 0.0f);
	Warm->Channels.Add(Channel_SnowRatio, 0.0f);
	Climate->ForceWeather(Warm, 0.0f);
	Clock->Tick(1.0f);
	for (int32 I = 0; I < 24; ++I)
	{
		// Each frame crosses one boundary but is slightly longer than a step.
		Clock->SetWorldSeconds(Clock->GetWorldSeconds() + 1.03 * Step);
		Draw(Away);
	}
	TestTrue(TEXT("a real thaw at the original footprint"), Surface->GetSnowDepthAt(FVector(Other, 0.0)) < 0.001f);
	Climate->ClearForcedWeather(0.0f);
	Clock->Tick(1.0f);
	Clock->SetWorldSeconds(Clock->GetWorldSeconds() + BeyondMemory);
	Draw(Away);
	TestTrue(TEXT("new snow has accumulated"), Surface->GetSnowDepthAt(FVector(Other, 0.0)) > 1.0f);
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		Draw(Home);
		TArray<FLinearColor> Again;
		if (!TestTrue(TEXT("return after thaw readback"), Patch(Other, Again)))
		{
			return false;
		}
		float ReturnedPeak = 0.0f;
		for (const FLinearColor& Pixel : Again)
		{
			ReturnedPeak = FMath::Max(ReturnedPeak, Pixel.R);
		}
		TestTrue(TEXT("the previous winter's pressure stays erased"), ReturnedPeak < 0.001f);
		TestEqual(TEXT("no old contact remains in memory"), Surface->GetSnowPrintCount(), 0);
		Maps->ForgetDrawn();
	}
	Foot->PrintNow();
	Draw(Home);
	TestEqual(TEXT("new steps in the same patch still register"), Surface->GetSnowPrintCount(), 1);

	// A storm of water contacts saturates the immediate path. A later step still reaches the visible
	// pressure map in the same frame through the spatial index, with no second splash.
	Surface->ClearSurfacePrints();
	Draw(Away);
	Draw(Home);
	for (int32 I = 0; I < 256; ++I)
	{
		Surface->Stamp(FVector(At, 0.0), 15.0f, 0.8f, false, true);
	}
	Surface->ClearSurfacePrints();
	Surface->Stamp(FVector(Other, 0.0), 18.0f, 0.9f, true, true);
	TestEqual(TEXT("the live buffer remains bounded"), Surface->GetPendingStamps().Num(), 512);
	TestEqual(TEXT("a full ripple queue cannot consume a snow contact"), Surface->GetSnowPrintCount(), 1);
	Draw(Home);
	auto ReadPeak = [&](const FVector2D& Local)
	{
		TArray<FLinearColor> Pixels;
		FVector2f RG(0.0f, 0.0f);
		if (TestTrue(TEXT("read the compacted snow and water"), Patch(Local, Pixels)))
		{
			for (const FLinearColor& C : Pixels)
			{
				RG.X = FMath::Max(RG.X, C.R);
				RG.Y = FMath::Max(RG.Y, C.G);
			}
		}
		return RG;
	};
	const FVector2f Deferred = ReadPeak(Other);
	TestTrue(TEXT("only the missed snow layer is applied locally"), Deferred.X > 0.7f && Deferred.Y < 0.001f);
	TestTrue(TEXT("the active ripple is preserved"), ReadPeak(At).Y > 0.8f);
	Draw(Away);
	Draw(Home);
	TestNearlyEqual(TEXT("the deferred print also survives a return trip"), ReadPeak(Other).X, Deferred.X, 0.002f);

	// Rewind between contacts and before the next render. The second timestamp still lies
	// ahead of the most recent draw, so solely comparing against the last drawn time is insufficient.
	const double PreviousDraw = Clock->GetWorldSeconds();
	Clock->SetWorldSeconds(PreviousDraw + 2.0 * Step);
	Surface->Stamp(FVector(At, 0.0), 18.0f, 1.0f, true, false);
	Clock->SetWorldSeconds(PreviousDraw + Step);
	Surface->Stamp(FVector(Other, 0.0), 18.0f, 0.55f, true, false);
	Draw(Home);
	TestTrue(TEXT("the pending contact from a discarded future was never drawn"), ReadPeak(At).X < 0.001f);
	const float NewTimeline = ReadPeak(Other).X;
	TestTrue(TEXT("only the new contact at this time remains"), Surface->GetSnowPrintCount() == 1 && NewTimeline > 0.4f && NewTimeline < 0.6f);

	// A sheltered observer looking at an outdoor footprint must see it fill at its own local rate.
	TGuardValue<bool> Natural(S->bKeepSnowPrintsUntilThaw, false);
	TGuardValue<float> OneHourFill(S->PrintFillHours, 1.0f);
	ADreamWeatherShelter* Hut = World->SpawnActor<ADreamWeatherShelter>(Home, FRotator::ZeroRotator, Spawn);
	if (!TestNotNull(TEXT("shelter for the camera"), Hut))
	{
		return false;
	}
	Hut->Shelter->Extent = FVector(80.0, 80.0, 200.0);
	Hut->Shelter->FadeDistance = 0.0f;
	Draw(Home);
	TestTrue(TEXT("observer sheltered while the footprint is exposed"),
		Climate->GetViewSample().SnowHere < 0.001f && Climate->GetExposureAt(FVector(At, 0.0)) > 0.99f);
	Surface->ClearSurfacePrints();
	Surface->Stamp(FVector(At, 0.0), 18.0f, 1.0f, true, false);
	Draw(Home);
	const float Initial = ReadPeak(At).X;
	Clock->SetWorldSeconds(Clock->GetWorldSeconds() + 3600.0);
	Draw(Home);
	const float Local = ReadPeak(At).X;
	Draw(Away);
	Draw(Home);
	const float Restored = ReadPeak(At).X;
	AddInfo(FString::Printf(TEXT("overflow %.4f, timeline %.4f, outdoors from shelter %.4f -> %.4f, return %.4f"),
		Deferred.X, NewTimeline, Initial, Local, Restored));
	TestTrue(TEXT("outdoor snow fills even when the observer receives no flakes"),
		Initial > 0.9f && Local > 0.15f * Initial && Local < 0.6f * Initial);
	TestNearlyEqual(TEXT("no age jump at a fixed time when the outdoor print is restored"), Restored, Local, 0.002f);

	// Queue a contact and advance time BEFORE the first draw. The immediate channel must not paint
	// the unaged footprint over the replay result, even if the whole archive has just expired.
	Surface->ClearSurfacePrints();
	const double Boundary = (FMath::FloorToDouble(Clock->GetWorldSeconds() / Step) + 1.0) * Step;
	Clock->SetWorldSeconds(Boundary);
	Draw(Away);
	Draw(Home);
	TGuardValue<float> ShortLife(S->PrintFadeHours, 0.01f);
	Surface->Stamp(FVector(At, 0.0), 18.0f, 1.0f, true, true);
	TestEqual(TEXT("waiting for the first draw"), Surface->GetSnowPrintCount(), 1);
	Clock->SetWorldSeconds(Boundary + 300.0);
	Draw(Home);
	const FVector2f Aged = ReadPeak(At);
	AddInfo(FString::Printf(TEXT("first draw after 300 s: snow %.6f ripple %.6f records %d"),
		Aged.X, Aged.Y, Surface->GetSnowPrintCount()));
	TestTrue(TEXT("a queued print already expired before its first draw"), Aged.X < 0.001f && Surface->GetSnowPrintCount() == 0);
	TestTrue(TEXT("only snow uses the aged pressure, the live splash still arrives"), Aged.Y > 0.8f);
	Draw(Home);
	TestTrue(TEXT("no stale first draw while the clock is paused"), ReadPeak(At).X < 0.001f);

	// Mix a delayed print and a new one in the same upload. Compare both to a cold reload.
	Surface->Stamp(FVector(At, 0.0), 18.0f, 1.0f, true, false);
	Clock->SetWorldSeconds(Boundary + 336.0);
	Surface->Stamp(FVector(Other, 0.0), 18.0f, 1.0f, true, false);
	Draw(Home);
	const float AgedOne = ReadPeak(At).X;
	const float NewOne = ReadPeak(Other).X;
	Draw(Away);
	Draw(Home);
	TestTrue(TEXT("age belongs to each stamp, not its render batch"),
		AgedOne > 0.20f && AgedOne < 0.45f && NewOne > 0.9f);
	TestNearlyEqual(TEXT("a delayed snow contact keeps the same age on return"), ReadPeak(At).X, AgedOne, 0.002f);
	TestNearlyEqual(TEXT("an immediate contact in the same batch survives"), ReadPeak(Other).X, NewOne, 0.002f);

	Surface->ClearSurfacePrints();
	Surface->Stamp(FVector(At, 0.0), 18.0f, 0.001f, true, false);
	Surface->Stamp(FVector(Other, 0.0), 18.0f, 0.8f, true, false);
	Draw(Home);
	TestTrue(TEXT("a sub-threshold print still reaches the live map during full replay"),
		ReadPeak(At).X > 0.0005f && Surface->GetSnowPrintCount() == 1);
	Surface->ClearSurfacePrints();
	S->SnowPrintBudget = 0;
	Surface->Stamp(FVector(At, 0.0), 18.0f, 0.9f, true, false);
	Draw(Home);
	TestTrue(TEXT("disabling history keeps immediate snow contacts"), ReadPeak(At).X > 0.7f && Surface->GetSnowPrintCount() == 0);

	// A fresh archive first observed two-thirds through a step must settle the whole period
	// since contact. Crossing the first boundary must not restore pressure under steady snowfall.
	S->SnowPrintBudget = 128;
	S->PrintFadeHours = 48.0f;
	S->PrintFillHours = float(Step / 3600.0);
	Surface->ClearSurfacePrints();
	const double StartOfStep = Boundary + 2.0 * Step;
	Clock->SetWorldSeconds(StartOfStep);
	Surface->Stamp(FVector(At, 0.0), 18.0f, 1.0f, true, false);
	Clock->SetWorldSeconds(StartOfStep + 2.0 * Step / 3.0);
	Draw(Home);
	const float PartialAge = ReadPeak(At).X;
	Clock->SetWorldSeconds(StartOfStep + Step);
	Draw(Home);
	const float FullAge = ReadPeak(At).X;
	Draw(Away);
	Draw(Home);
	const float BackAge = ReadPeak(At).X;
	AddInfo(FString::Printf(TEXT("delayed first weather step: partial %.6f full %.6f returned %.6f"),
		PartialAge, FullAge, BackAge));
	TestTrue(TEXT("continuous snowfall only fills a delayed contact across its first boundary"),
		PartialAge > 0.1f && PartialAge < 0.8f && FullAge > 0.05f && FullAge < PartialAge * 0.9f);
	TestNearlyEqual(TEXT("the settled contact does not change on return"), BackAge, FullAge, 0.002f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
