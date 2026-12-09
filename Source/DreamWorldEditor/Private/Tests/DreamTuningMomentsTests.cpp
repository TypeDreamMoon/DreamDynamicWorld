// Copyright DreamMoon. All Rights Reserved.

#include "DreamTuningMoments.h"

#include "DreamSkyModifier.h"
#include "DreamSkyMomentVolume.h"

#include "Engine/World.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWorld::Tuning::MomentsTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningLookLineTest, "DreamWorld.Tuning.Moments.LookLine", Flags)
	bool FDreamTuningLookLineTest::RunTest(const FString& Parameters)
	{
		using namespace DreamWorld::Tuning::Moments;
		const FString Language = FInternationalization::Get().GetCurrentLanguage()->GetName();
		ON_SCOPE_EXIT
		{
			FInternationalization::Get().SetCurrentLanguage(Language);
		};
		FInternationalization::Get().SetCurrentLanguage(TEXT("en"));
		auto Says = [](FName Moment, EDreamSkyLayerLook Now, TOptional<EDreamSkyCloudLook> From, TOptional<EDreamSkyCloudLook> To, float Mix)
		{
			FLookLine Line;
			Line.Moment = Moment;
			Line.Now = Now;
			Line.From = From;
			Line.To = To;
			Line.Mix = Mix;
			return DescribeLookLine(Line).ToString();
		};
		const FName Valley(TEXT("DM_Valley"));
		const TOptional<EDreamSkyCloudLook> Style;

		TestEqual(TEXT("nothing: no moment, no dissolve"), Says(NAME_None, EDreamSkyLayerLook::AsStyle, Style, Style, 1.0f), FString());
		TestEqual(TEXT("a moment's look, dissolved through"), Says(Valley, EDreamSkyLayerLook::Painted, Style, EDreamSkyCloudLook::Painted, 1.0f),
			FString(TEXT("Now Painted, from the moment DM_Valley")));
		TestEqual(TEXT("a moment's look dissolving in from the style's own"), Says(Valley, EDreamSkyLayerLook::Painted, Style, EDreamSkyCloudLook::Painted, 0.25f),
			FString(TEXT("Now Painted, from the moment DM_Valley. Dissolving from the style's look to Painted, 25%")));
		TestEqual(TEXT("from one look to another"), Says(Valley, EDreamSkyLayerLook::Toon, EDreamSkyCloudLook::Realistic, EDreamSkyCloudLook::Toon, 0.5f),
			FString(TEXT("Now Toon, from the moment DM_Valley. Dissolving from Realistic to Toon, 50%")));
		TestEqual(TEXT("the moment gone, the style's coming back"), Says(NAME_None, EDreamSkyLayerLook::AsStyle, EDreamSkyCloudLook::Painted, Style, 0.6f),
			FString(TEXT("Dissolving from Painted to the style's look, 60%")));
		TestEqual(TEXT("no dissolve where the looks drawn are one (another layer's dissolving)"),
			Says(Valley, EDreamSkyLayerLook::FollowSky, EDreamSkyCloudLook::Toon, EDreamSkyCloudLook::Toon, 0.4f),
			FString(TEXT("Now Follow Sky, from the moment DM_Valley")));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningRegionVolumesTest, "DreamWorld.Tuning.Moments.RegionVolumes", Flags)
	bool FDreamTuningRegionVolumesTest::RunTest(const FString& Parameters)
	{
		using namespace DreamWorld::Tuning::Moments;
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
		if (!TestNotNull(TEXT("a world"), World))
		{
			return false;
		}
		ON_SCOPE_EXIT
		{
			World->DestroyWorld(false);
		};
		UDreamSkyModifier* Valley = NewObject<UDreamSkyModifier>(GetTransientPackage(), TEXT("DM_TestValley"));
		UDreamSkyModifier* Peak = NewObject<UDreamSkyModifier>(GetTransientPackage(), TEXT("DM_TestPeak"));
		ADreamSkyMomentVolume* InValley = World->SpawnActor<ADreamSkyMomentVolume>(FVector::ZeroVector, FRotator::ZeroRotator);
		ADreamSkyMomentVolume* OnPeak = World->SpawnActor<ADreamSkyMomentVolume>(FVector(10000.0, 0.0, 0.0), FRotator::ZeroRotator);
		if (!TestNotNull(TEXT("the valley's volume"), InValley) || !TestNotNull(TEXT("the peak's volume"), OnPeak))
		{
			return false;
		}
		InValley->Modifier = Valley;
		OnPeak->Modifier = Peak;

		const TArray<ADreamSkyMomentVolume*> Found = VolumesOf(World, Valley);
		TestEqual(TEXT("the one volume that brings it"), Found.Num(), 1);
		TestTrue(TEXT("the valley's"), Found.Num() == 1 && Found[0] == InValley);
		TestEqual(TEXT("none for a modifier no volume brings"), VolumesOf(World, NewObject<UDreamSkyModifier>()).Num(), 0);
		TestEqual(TEXT("none without a modifier"), VolumesOf(World, nullptr).Num(), 0);
		return true;
	}
}

#endif
