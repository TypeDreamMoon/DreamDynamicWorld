// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterLens.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::LensTests
{
	using namespace DreamWater::Lens;

	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	static FObservation At(double Now, float Head)
	{
		FObservation Data;
		Data.Camera = 101;
		Data.Now = Now;
		Data.Position.Z = -Head;
		Data.Head = Head;
		return Data;
	}

	static FHistory Soaked()
	{
		FHistory State;
		State.Advance(At(0., 18.f));
		State.Advance(At(.2, 18.f));
		return State;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterLensContactTest, "DreamWater.Optics.ExitLens.Contact", DreamWater::LensTests::Flags)
bool FDreamWaterLensContactTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::LensTests;
	FHistory State;
	State.Advance(At(0., -6.f));
	State.Advance(At(.1, 1.9f));
	State.Advance(At(.3, 1.9f));
	TestFalse(TEXT("Touching the line does not soak"), State.Advance(At(.36, -2.f)));
	State.Advance(At(.38, 2.6f));
	TestFalse(TEXT("One short wave crest is not a dive"), State.Advance(At(.41, -3.f)));
	TestEqual(TEXT("Neither crossing deposited water"), State.Exits, 0);

	for (int32 Case = 0; Case < 3; ++Case)
	{
		State = Soaked();
		FObservation Out = At(.24, -3.f);
		Out.bDry = Case == 0;
		Out.bHasColumn = Case != 1;
		Out.bChangedColumn = Case == 2;
		TestFalse(TEXT("Dry compartment, lateral exit and owner change cannot emit"), State.Advance(Out));
		TestFalse(TEXT("No delayed discharge after a discontinuity"), State.Advance(At(.31, -17.f)));
		TestEqual(TEXT("No false exit"), State.Exits, 0);
	}

	State = Soaked();
	FObservation Other = At(.26, 4.f);
	Other.bChangedColumn = true;
	TestFalse(TEXT("Underwater confluence remains wet"), State.Advance(Other));
	TestTrue(TEXT("Ascent across the entire PP margin still deposits water"), State.Advance(At(.32, -85.f)));
	const float Seed = State.Film.W;
	TestTrue(TEXT("Only one active film in air"), State.Advance(At(.44, -7.f)));
	TestFalse(TEXT("Re-entry clears immediately"), State.Advance(At(.49, 17.f)));
	TestTrue(TEXT("New exit after soaking again"), State.Advance(At(.72, -5.f)));
	TestTrue(TEXT("Fresh stream layout"), State.Film.W != Seed);
	TestEqual(TEXT("Two real exits"), State.Exits, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterLensTimeTest, "DreamWater.Optics.ExitLens.Clock", DreamWater::LensTests::Flags)
bool FDreamWaterLensTimeTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::LensTests;
	auto Ascent = [](double T) { return At(T, float(36. - 80. * T)); };
	for (int32 Rate : { 15, 30, 120, 0 })
	{
		FHistory Eye;
		if (Rate > 0)
		{
			for (int32 I = 0; I <= Rate; ++I) { Eye.Advance(Ascent(double(I) / Rate)); }
		}
		else
		{
			for (double T : { 0., .01, .13, .41, .62, .64, 1. }) { Eye.Advance(Ascent(T)); }
		}
		TestEqual(TEXT("One crossing at any frame rate"), Eye.Exits, 1);
		TestTrue(TEXT("Sub-frame time of crossing"), FMath::IsNearlyEqual(Eye.Film.X, .53125f, .0001f));
		const FVector4f Before = Eye.Film;
		for (int32 N = 0; N < 5; ++N) { Eye.Advance(Ascent(1.)); }
		TestTrue(TEXT("Pause cannot age the film"), Eye.Film == Before);
		for (double T = 1.25; T <= 4.25; T += .25)
		{
			FObservation Air = Ascent(T);
			Air.bHasColumn = false;
			TestTrue(TEXT("Dries outside post-process volume"), Eye.Advance(Air));
		}
		TestFalse(TEXT("No pass after four seconds"), Eye.Advance(Ascent(4.47)));
		TestTrue(TEXT("All film channels clear"), Eye.Film == FVector4f(0.f, 0.f, 0.f, 0.f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterLensIsolationTest, "DreamWater.Optics.ExitLens.Isolation", DreamWater::LensTests::Flags)
bool FDreamWaterLensIsolationTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::LensTests;
	FHistory Left = Soaked(), Right;
	FObservation Fast = At(.25, -16.f);
	Fast.Roll = .9f;
	TestTrue(TEXT("First eye leaves"), Left.Advance(Fast));
	TestFalse(TEXT("Second eye was always dry"), Right.Advance(Fast));
	TestTrue(TEXT("Gravity stays predominantly downward"), Left.Film.Z <= .65f);
	FObservation Rebirth = At(.35, -19.f);
	Rebirth.Camera = 333;
	TestFalse(TEXT("New view target receives no residue"), Left.Advance(Rebirth));

	for (int32 Case = 0; Case < 3; ++Case)
	{
		FHistory State = Soaked();
		State.Advance(Fast);
		FObservation Next = At(.28, -21.f);
		if (Case == 0) { Next.bCut = true; }
		if (Case == 1) { Next.Position.X += 1000.; }
		if (Case == 2) { Next.Strength = 0.f; }
		TestFalse(TEXT("Cut, teleport and disable each clear a live film"), State.Advance(Next));
		TestFalse(TEXT("Re-enable in air does not re-arm"), State.Advance(At(.32, -25.f)));
	}
	FHistory Short = Soaked();
	FObservation Weak = At(.25, -2.f);
	Weak.Duration = .25f;
	Weak.Strength = .15f;
	TestTrue(TEXT("Short weak exit"), Short.Advance(Weak));
	TestTrue(TEXT("Strength scales optical weight"), Short.Film.Y > 0.f && Short.Film.Y <= .15f);
	TestFalse(TEXT("Short lifetime respected"), Short.Advance(At(.51, -9.f)));
	return true;
}

#endif
