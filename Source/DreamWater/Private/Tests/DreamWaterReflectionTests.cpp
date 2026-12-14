// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterReflection.h"
#include "DreamWaterSurface.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWater::ReflectionTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterReflectionBudgetTest, "DreamWater.Optics.LocalReflections.Budget", DreamWater::ReflectionTests::Flags)
bool FDreamWaterReflectionBudgetTest::RunTest(const FString& Parameters)
{
	const auto* Defaults = GetDefault<ADreamWaterSurface>();
	TestFalse(TEXT("V2 surfaces allocate no local capture by default"), Defaults->bLocalReflections);
	TestFalse(TEXT("V2 surfaces have no exit film by default"), Defaults->bExitLens);
	for (int32 Tier : { 0, 1, 2 })
	{
		FDreamWaterReflectionViews Views;
		int32 Count = 0;
		for (uint64 Frame = 0; Frame < 60; ++Frame)
		{
			const double Time = Frame / 60.;
			if (Views.Spend(Frame, Time, Tier)) { ++Count; }
			TestFalse(TEXT("Two surfaces cannot capture on the same frame"), Views.Spend(Frame, Time, Tier));
		}
		TestEqual(TEXT("Global budget for all cameras"), Count, Tier == 2 ? 8 : Tier == 1 ? 3 : 0);
	}

	FDreamWaterReflectionViews Film;
	for (uint64 Frame = 0; Frame < 60; ++Frame)
	{
		const double Time = Frame / 60.;
		TestTrue(TEXT("A filmed sheet can update every frame"), Film.Spend(Frame, Time, 3));
		TestTrue(TEXT("A second sheet can update at a junction"), Film.Spend(Frame, Time, 3));
		TestFalse(TEXT("Filming also has a fixed cap"), Film.Spend(Frame, Time, 3));
		TestFalse(TEXT("Returning to high does not grant another capture"), Film.Spend(Frame, Time, 2));
	}

	FDreamWaterReflectionViews Views;
	FDreamWaterReflectionView A, B, C;
	A.Surface = FObjectKey(ADreamWaterSurface::StaticClass());
	B.Surface = FObjectKey(ADreamWaterRiver::StaticClass());
	C.Surface = FObjectKey(AActor::StaticClass());
	A.Score = 10.;
	A.Player = 1;
	B.Score = 40.;
	C.Score = 20.;
	Views.Offer(100, B);
	Views.Offer(100, A);
	Views.Offer(100, C);
	A.Player = 0;
	A.Eye.Y = 30.;
	Views.Offer(100, A);
	A.Player = 1;
	A.Eye.Y = 500.;
	Views.Offer(100, A);
	TestNull(TEXT("Distant sheet pushed out of the frame budget"), Views.Find(101, B.Surface));
	TestNotNull(TEXT("Second near sheet retained"), Views.Find(101, C.Surface));
	const auto* Selected = Views.Find(101, A.Surface);
	if (!TestNotNull(TEXT("Nearest sheet retained"), Selected)) { return false; }
	TestEqual(TEXT("Split-screen cameras do not fight over one capture"), Selected->Eye.Y, 30.);
	TestNull(TEXT("Requests expire when not visible"), Views.Find(102, A.Surface));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterReflectionGeometryTest, "DreamWater.Optics.LocalReflections.Projection", DreamWater::ReflectionTests::Flags)
bool FDreamWaterReflectionGeometryTest::RunTest(const FString& Parameters)
{
	using FCamera = FDreamWaterReflection::FCamera;
	FDreamWaterReflectionView View;
	View.Eye = FVector(250., -100., 340.);
	View.Direction = FVector(1., .3, -.65).GetSafeNormal();
	View.Level = 40.;
	View.MirrorLimit = 540.;
	const FCamera First = FCamera::FromView(View, 2., 2);
	TestEqual(TEXT("Deep pool virtual camera is mirrored"), First.Eye.Z, -260.);
	const FVector Point(940., 65., 40.);
	const FVector Ray = (Point - View.Eye).GetSafeNormal().MirrorByVector(FVector::UpVector);
	TestTrue(TEXT("An undisturbed reflection projects onto one capture texel"),
		(Point - First.Eye).GetSafeNormal().Equals(Ray, 1.e-6));

	View.MirrorLimit = 35.;
	const FCamera Shallow = FCamera::FromView(View, 2.1, 2);
	TestEqual(TEXT("Throttled image can be reprojected from above the bed"), Shallow.Eye.Z, 5.);
	View.MirrorLimit = 540.;
	View.Eye.Y += 90.;
	TestFalse(TEXT("Short movement respects capture cadence"), First.NeedsUpdate(FCamera::FromView(View, 2.1, 2)));
	TestTrue(TEXT("Re-anchor after the interval"), First.NeedsUpdate(FCamera::FromView(View, 2.23, 2)));
	View.Eye.Y -= 90.;
	TestFalse(TEXT("A static scene reuses its image"), First.NeedsUpdate(FCamera::FromView(View, 2.24, 2)));
	TestTrue(TEXT("Dynamic objects eventually refresh even at rest"), First.NeedsUpdate(FCamera::FromView(View, 2.61, 2)));
	TestFalse(TEXT("No stale geometry after a quality change"), First.CanReuse(FCamera::FromView(View, 2.4, 1)));
	const FCamera Film = FCamera::FromView(View, 2., 3);
	TestTrue(TEXT("Even a locked filming camera sees moving subjects"), Film.NeedsUpdate(FCamera::FromView(View, 2.016, 3)));
	TestFalse(TEXT("High and per-frame cannot share a stale image"), First.CanReuse(Film));
	View.Direction *= -1.;
	TestFalse(TEXT("No back-facing image on reversal"), First.CanReuse(FCamera::FromView(View, 2.1, 2)));
	View.Eye.X += 2300.;
	TestFalse(TEXT("A cut cannot display the old capture"), First.CanReuse(FCamera::FromView(View, 2.2, 2)));
	return true;
}

#endif
