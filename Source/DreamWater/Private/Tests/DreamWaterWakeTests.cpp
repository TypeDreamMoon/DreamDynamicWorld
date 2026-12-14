// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterRipples.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::WakeTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	static FDreamWaterContact Hull(float ThroughSpeed = 420.f)
	{
		FDreamWaterContact Contact;
		Contact.Forward = FVector2f(1, 0);
		Contact.Foot = FVector2f(6, -22);
		Contact.Side = 1.f;
		Contact.Speed = ThroughSpeed;
		Contact.Radius = 23.f;
		Contact.Spacing = 18.f;
		return Contact;
	}

	static float Peak(const TArray<FFloat16Color>& Pixels)
	{
		float Top = 0.f;
		for (const FFloat16Color& P : Pixels) { Top = FMath::Max(Top, P.A.GetFloat()); }
		return Top;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterWakeReleaseTest, "DreamWater.Wake.Release", DreamWater::WakeTests::Flags)
bool FDreamWaterWakeReleaseTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::WakeTests;
	const FVector2D Hit(1000085.25, -700000.5);
	FDreamWaterRipples Still, Moving, Splash;
	Still.Impulse(Hit, 32, 4, Hull(25));
	Moving.Impulse(Hit, 32, 4, Hull());
	Splash.Impulse(Hit, 32, 4);
	TestTrue(TEXT("a slow displacement need not entrain air"), Still.GetCrests().IsEmpty());
	if (!TestEqual(TEXT("one fan at a breaking shoulder"), Moving.GetCrests().Num(), 1)) { return false; }
	const FDreamWaterCrest& Lobe = Moving.GetCrests()[0];
	TestTrue(TEXT("the foot is closer to the hull than the pressure centre"), Lobe.Origin.Y < -15.f);
	const float Launch = Lobe.EjectionSpeed();
	TestTrue(TEXT("bounded ballistic rise"), Launch > 0 && FMath::Square(Launch) / (2.f * Lobe.Gravity) < Lobe.Size);
	TArray<FFloat16Color> Dry, Wake, HitPixels;
	Still.Encode(Dry);
	Moving.Encode(Wake);
	Splash.Encode(HitPixels);
	TestTrue(TEXT("clear steep waves are possible"), Peak(Dry) == 0.f && Still.Sample(Hit).X < -2.f);
	TestTrue(TEXT("a thin side ribbon has air, but less than the isolated impact"), Peak(Wake) > .2f && Peak(Wake) < Peak(HitPixels));
	const FVector2f Start = Lobe.Centre();
	Moving.Advance(8.f * FDreamWaterRipples::Step, FVector2D::ZeroVector);
	Still.Advance(8.f * FDreamWaterRipples::Step, FVector2D::ZeroVector);
	Splash.Advance(8.f * FDreamWaterRipples::Step, FVector2D::ZeroVector);
	TestTrue(TEXT("film moves outward without moving the pressure field"), Moving.GetCrests()[0].Centre().Y > Start.Y + 3.f);
	Still.Encode(Dry);
	Moving.Encode(Wake);
	Splash.Encode(HitPixels);
	bool bSame = Dry.Num() == Wake.Num() && Dry.Num() == HitPixels.Num() && Dry.Num() == FDreamWaterRipples::Side * FDreamWaterRipples::Side;
	for (int32 I = 0; bSame && I < Dry.Num(); ++I)
	{
		const FLinearColor A = Dry[I].GetFloats(), B = Wake[I].GetFloats(), C = HitPixels[I].GetFloats();
		bSame = A.R == B.R && A.G == B.G && A.B == B.B && A.R == C.R && A.G == C.G && A.B == C.B;
	}
	TestTrue(TEXT("directional emission does not change any height or gradient sample"), bSame);
	const float ActivePeak = Peak(Wake);
	for (int32 I = 0; I < 3; ++I) { Moving.Advance(.42f, FVector2D::ZeroVector); }
	Moving.Encode(Wake);
	TestTrue(TEXT("the film dies before the moving water"), Moving.Active() && Moving.GetCrests().IsEmpty()
		&& Peak(Wake) < ActivePeak * .25f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterWakeTransportTest, "DreamWater.Wake.Transport", DreamWater::WakeTests::Flags)
bool FDreamWaterWakeTransportTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::WakeTests;
	const FVector2D P(90000123.25, -4000765.5);
	const FVector2D Drift(87.25, -26.5);
	FDreamWaterRipples A, B;
	FDreamWaterContact Starboard = Hull();
	FDreamWaterContact Port = Hull();
	Port.Foot.Y *= -1;
	Port.Side *= -1;
	A.Impulse(P, 32.f, 4.f, Starboard);
	B.Impulse(P, 32.f, 4.f, Port);
	A.Advance(6.f * FDreamWaterRipples::Step, Drift);
	for (int32 I = 0; I < 6; ++I) { B.Advance(FDreamWaterRipples::Step, Drift); }
	if (!TestTrue(TEXT("both shoulders active"), A.GetCrests().Num() == 1 && B.GetCrests().Num() == 1)) { return false; }
	const FVector2f CA = A.GetCrests()[0].Centre(), CB = B.GetCrests()[0].Centre();
	TestTrue(TEXT("mirrored local motion with identical world drift"), A.Origin.Equals(B.Origin, .00001)
		&& CA.Equals(FVector2f(CB.X, -CB.Y), .00001f));
	const FVector2D Prior = A.Origin + FVector2D(CA);
	A.Impulse(P + FVector2D(450, 225), 24.f, 3.f, Port);
	TestTrue(TEXT("the patch moves by whole cells, not its old spray"), A.GetCrests().Num() == 2
		&& (A.Origin + FVector2D(A.GetCrests()[0].Centre())).Equals(Prior, .001));
	for (int32 I = 0; I < 3 * FDreamWaterRipples::MaxCrests; ++I) { A.Impulse(A.Origin, 22.f, 2.f, Starboard); }
	TestEqual(TEXT("bounded storage under repeated impacts"), A.GetCrests().Num(), FDreamWaterRipples::MaxCrests);
	A.Impulse(P + FVector2D(5000, 0), 18.f, 3.f);
	TestTrue(TEXT("a reused patch forgets every old crest"), A.GetCrests().IsEmpty());

	// With four occupied tiles a boat gets a turn even if another boat
	// overruns the budget. Lend unused capacity to the busy one.
	FDreamWaterAtlas Atlas;
	for (int32 I = 0; I < FDreamWaterAtlas::Count; ++I)
	{
		const FVector2D At = P + FVector2D(2000.0 * I, 0.0);
		for (int32 J = 0; J < (I == 0 ? 80 : 12); ++J) { Atlas.Impulse(At, 24.f, 4.f, Starboard); }
	}
	int32 Counts[FDreamWaterAtlas::Count] = {};
	auto Count = [&](const FDreamWaterRipples& Tile, const FDreamWaterCrest&)
	{
		++Counts[&Tile - Atlas.Tiles];
		return true;
	};
	Atlas.VisitSpray(64, Count);
	TestTrue(TEXT("one shared limit with no starvation"), Counts[0] == 28 && Counts[1] == 12 && Counts[2] == 12 && Counts[3] == 12);
	for (FDreamWaterRipples& Tile : Atlas.Tiles)
	{
		Tile.Advance(.40f, FVector2D::ZeroVector);
		Tile.Advance(.40f, FVector2D::ZeroVector);
	}
	Atlas.VisitSpray(64, Count);
	TestTrue(TEXT("settled droplets leave the budget while foam remains"), Counts[0] == 28 && Counts[1] == 12
		&& Counts[2] == 12 && Counts[3] == 12 && !Atlas.Tiles[0].GetCrests().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterWakeHistoryTest, "DreamWater.Wake.History", DreamWater::WakeTests::Flags)
bool FDreamWaterWakeHistoryTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::WakeTests;
	const FVector2D P(751002361.125, -1055027214.25);
	const double Cell = FDreamWaterRipples::Cell;
	FDreamWaterContact Bow = Hull(555.f);
	FDreamWaterContact Stern = Bow;
	Stern.Stern = 1.f;

	// Simulate a trailing pair still visible when the bow crosses the
	// 48-cell follow threshold. A full recenter cuts through this pair.
	for (int32 Direction : { -1, 1 })
	{
		const FVector2D Axis(Direction, 0);
		Bow.Forward.X = Stern.Forward.X = float(Direction);
		FDreamWaterRipples Field;
		Field.Impulse(P, 32.f, 3.f, Bow);
		Field.Impulse(P - Axis * (40.0 * Cell), 36.f, 4.f, Stern);
		for (int32 I = 0; I < 3; ++I) { Field.Advance(0.34f, FVector2D::ZeroVector); }
		TArray<FFloat16Color> Before, After;
		Field.Encode(Before);
		Field.Impulse(P + Axis * (48.6 * Cell) + FVector2D(0, 9.1 * Cell), 32.f, 4.f, Bow);
		Field.Encode(After);
		const FVector2D Shift = (Field.Origin - P) / Cell;
		if (!TestTrue(TEXT("only the forward overrun scrolls"), Shift.Equals(Axis * 2.0, .00001))) { return false; }
		float Top = 0.f, Loss = 0.f;
		for (int32 Y = 60; Y < 100; ++Y)
		{
			for (int32 D = 29; D < 55; ++D)
			{
				const int32 K = Y * FDreamWaterRipples::Side + 80 - Direction * D;
				const float A = Before[K].A.GetFloat();
				Top = FMath::Max(Top, A);
				Loss = FMath::Max(Loss, FMath::Abs(A - After[K - 2 * Direction].A.GetFloat()));
			}
		}
		TestTrue(TEXT("visible world-space stern foam survives a bow crossing"), Top > .025f && Loss < .001f);
	}
	return true;
}

#endif
