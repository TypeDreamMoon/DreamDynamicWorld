// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterSpindrift.h"
#include "DreamWaterBody.h"
#include "DreamWaterSurface.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterAirDragTest, "DreamWater.Spindrift.AirDrag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamWaterAirDragTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::Spindrift;
	const FVector2f Air(1500.f, 0.f);
	const FVector3f Launch(0.f, 0.f, 380.f);
	const auto Mist = Flight(Air, Launch, .27f, .1f);
	const auto Bead = Flight(Air, Launch, .27f, .32f);
	TestTrue(TEXT("fine mist blows ahead of the heavier drops"),
		Mist.Offset.X > Bead.Offset.X && Bead.Offset.X > 0.f && Mist.Offset.Y == 0.f && Mist.Velocity.X < Air.X);
	TestTrue(TEXT("opposing winds reverse drift without altering the vertical arc"),
		Flight(-Air, Launch, .27f, .1f).Offset.Equals(FVector3f(-Mist.Offset.X, 0.f, Mist.Offset.Z), .001f));
	const auto First = Flight(Air, Launch, .13f, .32f);
	const auto Last = Flight(Air, First.Velocity, .14f, .32f);
	TestTrue(TEXT("flight is independent of substeps"),
		(First.Offset + Last.Offset).Equals(Bead.Offset, .001f) && Last.Velocity.Equals(Bead.Velocity, .001f));
	TestTrue(TEXT("gravity returns a bead to the water"),
		Bead.Offset.Z > 0.f && Flight(Air, Launch, Lifetime, .32f).Offset.Z < 0.f);
	TestTrue(TEXT("continuous soft birth and retirement"),
		Envelope(0.f) == 0.f && Envelope(.01f) < Envelope(.03f) && Envelope(.12f) == 1.f
		&& Envelope(.64f) > Envelope(.8f) && Envelope(.8f) > 0.f && Envelope(Lifetime) == 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterSpindriftTest, "DreamWater.Spindrift.CrestRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamWaterSpindriftTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	const FVector Anchor(7300., -9200., 475.);
	const FTransform Pose(Anchor);
	ADreamWaterSurface* Water = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), Pose,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("lake"), Water) || !TestNotNull(TEXT("body"), Water->WaterBody.Get())) { return false; }
	Water->WaterBody->bHold = true;
	Water->WaterBody->Depth = 460.f;
	Water->Extent = FVector2D(2500., 2500.);
	Water->GridSpacing = 45.f;
	Water->WeatherInfluence = 0.f;
	Water->WaveHeight = 29.f;
	Water->WaveHeading = 0.f;
	Water->WavelengthScale = 1.7f;
	Water->FinishSpawning(Pose);
	Water->SetWaveTime(3.6f, true);

	FDreamWaterSpindrift Field;
	const FVector2f Wind(1750.f, 0.f);
	Field.Advance(0.);
	FVector First = FVector::ZeroVector;
	for (int32 X = -25; X <= 25; ++X)
	{
		for (int32 Y = -25; Y <= 25; ++Y)
		{
			const FVector P = Anchor + FVector(X * 83., Y * 83., 0.);
			if (Field.Launch(*Water, P, Wind, .37f) && Field.Num() == 1) { First = P; }
		}
	}
	if (!TestTrue(TEXT("a gust strips real, raised crests away from hulls"), Field.Num() > 0)) { return false; }
	TestTrue(TEXT("the independent flight budget is enforced"), Field.Num() == FDreamWaterSpindrift::Limit &&
		Field.Emitted() == uint32(Field.Num()));
	bool bRaised = true;
	for (const FDreamWaterSheet& Jet : Field.Jets)
	{
		bRaised &= Jet.Foot.Z > 1.f && Jet.Air.Equals(Wind, .001f) && Jet.DistanceToBank >= 190.f;
	}
	TestTrue(TEXT("all jets leave above the local waterline, in open water and downwind"), bRaised);
	TestFalse(TEXT("a frozen wave clock cannot age or duplicate the group"), Field.Advance(0.));
	TestTrue(TEXT("frozen age"), Field.Jets[0].Crest.Age == 0.f);
	Field.Advance(.25);
	TestNearlyEqual(TEXT("age follows the water clock"), Field.Jets[0].Crest.Age, .25f);
	Field.Advance(.91);
	TestEqual(TEXT("old flights die without fresh wind"), Field.Num(), 0);
	TestFalse(TEXT("no spray in the lee of an otherwise equivalent crest"), Field.Launch(*Water, First, Wind * .36f, .37f));
	TestTrue(TEXT("same site accepts the returning gust"), Field.Launch(*Water, First, Wind, .37f));
	TestFalse(TEXT("nearby views do not duplicate a launch"), Field.Launch(*Water, First, Wind, .37f));
	Field.Advance(.1);
	TestTrue(TEXT("a backward seek removes the old flight history"), Field.Num() == 0 && Field.Emitted() == 0u);
	Water->WaterBody->Depth = 3.f;
	TestFalse(TEXT("a shallow film does not generate open-water spray"), Field.Launch(*Water, First, Wind, .37f));
	Water->WaterBody->Depth = 460.f;
	Water->WaveHeight = 0.f;
	Water->SetWaveTime(3.6f, true);
	TestFalse(TEXT("wind cannot release spray with no waves"), Field.Launch(*Water, First, Wind, .37f));
	return true;
}

#endif
