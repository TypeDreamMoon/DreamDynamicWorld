// Copyright DreamMoon. All Rights Reserved.

#include "DreamAtmosphereHlslShim.h"
#include "DreamAtmosphereSettings.h"
#include "DreamAtmosphereTypes.h"

#include "Async/ParallelFor.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamAtmosphere::ModelTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	DreamWind::Hlsl::FDSA_Atmosphere Earth()
	{
		FVector4f P[5];
		FDreamAtmosphereParameters().Pack(P);
		using DreamWind::Hlsl::ToHlsl;
		return DreamWind::Hlsl::DSA_Unpack(ToHlsl(P[0]), ToHlsl(P[1]), ToHlsl(P[2]), ToHlsl(P[3]), ToHlsl(P[4]));
	}

	float Luma(const DreamWind::Hlsl::float3& C)
	{
		return 0.2126f * C.x + 0.7152f * C.y + 0.0722f * C.z;
	}

	/** A direction ElevationDeg over the horizon, AzimuthDeg round from +x. */
	DreamWind::Hlsl::float3 Toward(float ElevationDeg, float AzimuthDeg)
	{
		const float E = FMath::DegreesToRadians(ElevationDeg), Az = FMath::DegreesToRadians(AzimuthDeg);
		return DreamWind::Hlsl::float3(FMath::Cos(E) * FMath::Cos(Az), FMath::Cos(E) * FMath::Sin(Az), FMath::Sin(E));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamAtmosphereTransmittanceTest, "DreamAtmosphere.Model.Transmittance", DreamAtmosphere::ModelTests::Flags)
bool FDreamAtmosphereTransmittanceTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	using namespace DreamAtmosphere::ModelTests;
	const FDSA_Atmosphere A = Earth();
	const float Ground = A.BottomRadius;

	// Straight up: the optical depths in closed form (Rayleigh and haze exponentials over 100 km, the ozone's tent of
	// 30 km at its peak value): 0.0615, 0.1420, 0.2714.
	const float3 Up = DSA_TransmittanceToTopDirect(A, Ground, 1.0f);
	const float3 Expected(FMath::Exp(-0.061494f), FMath::Exp(-0.142007f), FMath::Exp(-0.271403f));
	TestTrue(FString::Printf(TEXT("the sun overhead comes through (%.4f, %.4f, %.4f), as in closed form (%.4f, %.4f, %.4f)"), Up.x, Up.y, Up.z, Expected.x, Expected.y, Expected.z),
		FMath::IsNearlyEqual(Up.x, Expected.x, 0.005f) && FMath::IsNearlyEqual(Up.y, Expected.y, 0.005f) && FMath::IsNearlyEqual(Up.z, Expected.z, 0.005f));

	// At the horizon the long path through the air leaves the red: the setting sun.
	const float3 Horizon = DSA_TransmittanceToTopDirect(A, Ground, 0.0f);
	TestTrue(FString::Printf(TEXT("the sun on the horizon is red (%.4f, %.4f, %.5f)"), Horizon.x, Horizon.y, Horizon.z), Horizon.x > Horizon.y && Horizon.y > Horizon.z);
	TestTrue(TEXT("and much dimmer than overhead"), Horizon.x < 0.5f * Up.x && Horizon.z < 0.05f * Up.z);

	// Higher up there is less air to cross.
	TestTrue(TEXT("less air over a mountain"), DSA_TransmittanceToTopDirect(A, Ground + 4.0f, 0.2f).z > DSA_TransmittanceToTopDirect(A, Ground, 0.2f).z);

	// The earth's shadow: a light under the horizon reaches nothing on the ground; one over it does.
	const float3 Under = DSA_LightTransmittance(A, Ground, -0.05f);
	TestTrue(TEXT("no light from under the horizon"), Under.x == 0.0f && Under.y == 0.0f && Under.z == 0.0f);
	TestTrue(TEXT("light from over it"), DSA_LightTransmittance(A, Ground, 0.05f).x > 0.0f);
	TestTrue(TEXT("a light just under the horizon still lights the air 10 km up"), DSA_LightTransmittance(A, Ground + 10.0f, -0.05f).x > 0.0f);

	// The settings' sun outside the air comes down to the sky style's noon sun: about 10 in the scene's units at 60 degrees.
	const float3 At60 = DSA_TransmittanceToTopDirect(A, Ground, FMath::Sin(FMath::DegreesToRadians(60.0f)));
	const float Ground60 = UDreamAtmosphereSettings::Get()->SunIlluminance * Luma(At60);
	TestTrue(FString::Printf(TEXT("the default sun is about 10 at 60 degrees on the ground (%.2f)"), Ground60), FMath::IsNearlyEqual(Ground60, 10.0f, 0.5f));

	// The table's coordinates round trip over its range.
	int32 Off = 0;
	for (int32 j = 0; j <= 8; ++j)
	{
		for (int32 i = 0; i <= 8; ++i)
		{
			const float2 Uv(float(i) / 8.0f, float(j) / 8.0f);
			const float2 RMu = DSA_TransmittanceRMu(A, Uv);
			const float2 Back = DSA_TransmittanceUv(A, RMu.x, RMu.y);
			Off += FMath::Abs(Back.x - Uv.x) < 1.0e-3f && FMath::Abs(Back.y - Uv.y) < 1.0e-3f ? 0 : 1;
		}
	}
	TestEqual(TEXT("the transmittance table's coordinates round trip"), Off, 0);

	// From on the ground a ray down meets it at once (not across the planet), one up runs to the top.
	// (A metre or so is the rounding of a radius of thousands of km in single precision.)
	TestTrue(TEXT("from the ground, down, no air"), DSA_RayLength(A, Ground, -0.3f) < 0.01f);
	TestTrue(TEXT("from 2 km up, down, the slant to the ground"), FMath::IsNearlyEqual(DSA_RayLength(A, Ground + 2.0f, -1.0f), 2.0f, 1.0e-2f));
	TestTrue(TEXT("from the ground, up, the air's height"), FMath::IsNearlyEqual(DSA_RayLength(A, Ground, 1.0f), 100.0f, 1.0e-2f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamAtmosphereSkyTableMappingTest, "DreamAtmosphere.Model.SkyTableMapping", DreamAtmosphere::ModelTests::Flags)
bool FDreamAtmosphereSkyTableMappingTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	int32 Off = 0, Vectors = 0, Range = 0;
	for (int32 k = 0; k <= 6; ++k)
	{
		for (int32 j = 0; j <= 6; ++j)
		{
			for (int32 i = 0; i <= 6; ++i)
			{
				const float3 Uvw(float(i) / 6.0f, float(j) / 6.0f, float(k) / 6.0f);
				const float3 D = DSA_SkyDirections(Uvw);
				const float3 Back = DSA_SkyUvw(D.x, D.y, D.z);
				Off += FMath::Abs(Back.x - Uvw.x) < 1.0e-4f && FMath::Abs(Back.y - Uvw.y) < 1.0e-4f && FMath::Abs(Back.z - Uvw.z) < 1.0e-4f ? 0 : 1;
				// The vectors stand for those: unit, at their elevations, the right angle apart round the horizon.
				const float3 V = DSA_SkyViewVector(D), L = DSA_SkyLightVector(D);
				const float HV = FMath::Sqrt(V.x * V.x + V.y * V.y), HL = FMath::Sqrt(L.x * L.x + L.y * L.y);
				const bool bAround = HV < 1.0e-3f || HL < 1.0e-3f || FMath::IsNearlyEqual((V.x * L.x + V.y * L.y) / (HV * HL), D.y, 1.0e-3f);
				Vectors += FMath::IsNearlyEqual(length(V), 1.0f, 1.0e-4f) && FMath::IsNearlyEqual(length(L), 1.0f, 1.0e-4f)
					&& FMath::IsNearlyEqual(V.z, D.x, 1.0e-4f) && FMath::IsNearlyEqual(L.z, D.z, 1.0e-4f) && bAround ? 0 : 1;
				Range += D.x >= -1.0f && D.x <= 1.0f && D.z >= DSA_SKY_LOWEST_LIGHT - 1.0e-5f && D.z <= 1.0f ? 0 : 1;
			}
		}
	}
	TestEqual(TEXT("the sky table's coordinates round trip"), Off, 0);
	TestEqual(TEXT("its view and light vectors are the directions"), Vectors, 0);
	TestEqual(TEXT("within the table's range (the light from 20 degrees under the horizon)"), Range, 0);
	// Dense at the horizon: the first tenth of the view's elevation above it takes some 30% of the table's half.
	TestTrue(TEXT("the table is dense at the horizon"), DSA_SkyUvw(0.1f, 1.0f, 0.5f).x - 0.5f > 0.15f);
	TestTrue(TEXT("a light deeper under the horizon is held at the table's edge"), FMath::IsNearlyEqual(DSA_SkyUvw(0.0f, 1.0f, -0.9f).z, 0.0f, 1.0e-6f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamAtmosphereSkyTableLayoutTest, "DreamAtmosphere.Model.SkyTableLayout", DreamAtmosphere::ModelTests::Flags)
bool FDreamAtmosphereSkyTableLayoutTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	// What layout 1 stands for, by value: a change of the coordinates that keeps its number would have skies baked before
	// it read wrong without a word. If this fails, raise DSA_SKY_LAYOUT, bake the styles again and put the new values here.
	TestEqual(TEXT("the layout these values are of"), DSA_SKY_LAYOUT, 1);
	auto Holds = [this](const TCHAR* What, const float3& Uvw, float U, float V, float W)
	{
		TestTrue(FString::Printf(TEXT("%s: (%.5f, %.5f, %.5f), expected (%.5f, %.5f, %.5f)"), What, Uvw.x, Uvw.y, Uvw.z, U, V, W),
			FMath::IsNearlyEqual(Uvw.x, U, 1.0e-4f) && FMath::IsNearlyEqual(Uvw.y, V, 1.0e-4f) && FMath::IsNearlyEqual(Uvw.z, W, 1.0e-4f));
	};
	// (u: half the signed root of the view's z, from 0.5; v: sin 10, sin 45 and sin 90 degrees; w: the signed root of the
	// light's z between those of -0.342 and 1.)
	Holds(TEXT("20 degrees round, on the horizon, the light on it"), DSA_SkyUvw(0.0f, 0.9396926f, 0.0f), 0.5f, 0.1736482f, 0.3690086f);
	Holds(TEXT("90 degrees round, 0.25 up, the light 0.25 up"), DSA_SkyUvw(0.25f, 0.0f, 0.25f), 0.75f, 0.7071068f, 0.6845043f);
	Holds(TEXT("away from the light, 0.25 down, the light at the zenith"), DSA_SkyUvw(-0.25f, -1.0f, 1.0f), 0.25f, 1.0f, 1.0f);

	// A bake stands only for its air and only in the layout the sky is read with now.
	FDreamAtmosphereBakedSky Baked;
	TestEqual(TEXT("a style saved before bakes had a layout loads as layout 0"), Baked.Layout, 0);
	const FDreamAtmosphereParameters Air;
	Baked.Zenith.Init(FLinearColor::White, 2);
	Baked.Horizon.Init(FLinearColor::White, 2);
	TestTrue(TEXT("such a bake is there, but not used"), Baked.IsBaked() && !Baked.IsFor(Air));
	Baked.Layout = FDreamAtmosphereBakedSky::CurrentLayout();
	TestTrue(TEXT("one in the layout now is"), Baked.IsFor(Air));
	Baked.Layout = FDreamAtmosphereBakedSky::CurrentLayout() + 1;
	TestFalse(TEXT("nor is one of a later layout used"), Baked.IsFor(Air));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamAtmosphereSkyTableBetweenTest, "DreamAtmosphere.Model.SkyTableBetweenTexels", DreamAtmosphere::ModelTests::Flags)
bool FDreamAtmosphereSkyTableBetweenTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	using namespace DreamAtmosphere::ModelTests;
	// The sky between the table's texels round from the light, at the table's own size (TablesMatchCpu holds the texels
	// themselves to the model): read as the table is, it stands within that test's tolerance of the model, and it bends at
	// no texel more sharply than the table's other axis, the view's elevation, does in the same sky. (The axis spaced by
	// the angle's cosine had its first two texels 20.7 degrees apart: a third of the sky's light out between them by a
	// low sun, and a straight vertical edge either side of it.) Only this axis is read from texels here: the elevations
	// are the model's own.
	constexpr double Between = 0.04, BetweenTwilight = 0.08;
	const FDSA_Atmosphere A = Earth();
	const UDreamAtmosphereSettings* Settings = UDreamAtmosphereSettings::Get();
	const int32 Steps = FMath::Clamp(Settings->SkySteps, 8, 128);
	const int32 NumU = FMath::Max(Settings->SkySize.X, 2), NumV = FMath::Max(Settings->SkySize.Y, 2);
	const double Suns[] = { -4.0, 2.0, 9.5, 30.0, 60.0 };
	const double Views[] = { 1.0, 5.0, 10.0, 20.0, 45.0 };
	const double Sides[] = { 0.0, 10.0, 20.0, 40.0, 60.0 };
	auto Sin = [](double Degrees) { return float(FMath::Sin(FMath::DegreesToRadians(Degrees))); };
	auto Cos = [](double Degrees) { return float(FMath::Cos(FMath::DegreesToRadians(Degrees))); };
	// A direction's place along each axis, in texels, and where a texel lies, in degrees.
	auto VAt = [&](double Azimuth) { return double(DSA_SkyUvw(0.1f, Cos(Azimuth), 0.1f).y) * (NumV - 1); };
	auto UAt = [&](double Elevation) { return double(DSA_SkyUvw(Sin(Elevation), 1.0f, 0.1f).x) * (NumU - 1); };
	TArray<double> Azimuths, Elevations;
	for (int32 k = 0; k < NumV; ++k)
	{
		Azimuths.Add(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(double(DSA_SkyDirections(float3(0.5f, DSA_TableParam(float(k), float(NumV)), 0.5f)).y), -1.0, 1.0))));
	}
	for (int32 k = 0; k < NumU; ++k)
	{
		Elevations.Add(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(double(DSA_SkyDirections(float3(DSA_TableParam(float(k), float(NumU)), 0.0f, 0.5f)).x), -1.0, 1.0))));
	}
	TArray<double> Probes;
	for (double Azimuth = 0.0; Azimuth <= 180.0; Azimuth += Azimuth < 30.0 ? 1.0 : (Azimuth < 60.0 ? 2.5 : 10.0))
	{
		Probes.Add(Azimuth);
	}

	// Every value of the model wanted, worked out once and over the cores (one takes some hundredths of a second).
	struct FWanted { double Elevation, Azimuth, Sun; };
	TArray<FWanted> Wanted;
	auto Want = [&Wanted](double Elevation, double Azimuth, double Sun) { return Wanted.Add({ Elevation, Azimuth, Sun }); };
	TArray<int32> First;   // per sun and view: its probes, then its texels; per sun and side: its elevations' texels
	for (const double Sun : Suns)
	{
		for (const double View : Views)
		{
			First.Add(Wanted.Num());
			for (const double Azimuth : Probes) { Want(View, Azimuth, Sun); }
			for (const double Azimuth : Azimuths) { Want(View, Azimuth, Sun); }
		}
		for (const double Side : Sides)
		{
			First.Add(Wanted.Num());
			for (const double Elevation : Elevations) { Want(FMath::Clamp(Elevation, 0.0, 60.0), Side, Sun); }
		}
	}
	TArray<double> Model;
	Model.SetNumZeroed(Wanted.Num());
	ParallelFor(Wanted.Num(), [&](int32 i)
	{
		const FWanted& W = Wanted[i];
		Model[i] = Luma(DSA_SkyLuminance(A, 0.0f, Toward(float(W.Elevation), float(W.Azimuth)), Toward(float(W.Sun), 0.0f), Steps));
	});

	// How much the slope of the brightness' logarithm changes at once at texel k (per degree): At gives a direction's place
	// along the axis in texels, whose own slope there is smooth.
	auto BendAt = [&](const double* L, int32 k, double Degrees, TFunctionRef<double(double)> At)
	{
		constexpr double H = 0.25;
		return FMath::Abs((L[k + 1] - L[k]) - (L[k] - L[k - 1])) * FMath::Abs(At(Degrees + H) - At(Degrees - H)) / (2.0 * H) / FMath::Max(L[k], 1.0e-12);
	};
	int32 Row = 0;
	for (const double Sun : Suns)
	{
		double Worst = 0.0, WorstView = 0.0, WorstAt = 0.0, Bend = 0.0, BendView = 0.0, BendWhere = 0.0, OtherBend = 0.0;
		for (const double View : Views)
		{
			const double* Truth = &Model[First[Row++]];
			const double* Texels = Truth + Probes.Num();
			for (int32 i = 0; i < Probes.Num(); ++i)
			{
				const double V = VAt(Probes[i]);
				const int32 K = FMath::Clamp(int32(V), 0, NumV - 2);
				const double Off = FMath::Abs(FMath::Lerp(Texels[K], Texels[K + 1], V - K) - Truth[i]) / FMath::Max(Truth[i], 1.0e-12);
				if (Off > Worst)
				{
					Worst = Off;
					WorstView = View;
					WorstAt = Probes[i];
				}
			}
			for (int32 k = 1; k < NumV - 1 && Azimuths[k] < 60.0; ++k)
			{
				const double Here = BendAt(Texels, k, Azimuths[k], VAt);
				if (Here > Bend)
				{
					Bend = Here;
					BendView = View;
					BendWhere = Azimuths[k];
				}
			}
		}
		for (int32 Side = 0; Side < UE_ARRAY_COUNT(Sides); ++Side)
		{
			const double* Texels = &Model[First[Row++]];
			for (int32 k = 1; k < NumU - 1; ++k)
			{
				if (Elevations[k - 1] >= 1.0 && Elevations[k + 1] <= 45.0)
				{
					OtherBend = FMath::Max(OtherBend, BendAt(Texels, k, Elevations[k], UAt));
				}
			}
		}
		const double Tolerance = Sun < 0.0 ? BetweenTwilight : Between;
		TestTrue(FString::Printf(TEXT("the light %.1f degrees up: between the texels round from it the sky is the model's within %.0f%% (%.2f%% out at worst, %.1f degrees round, %.0f up)"),
			Sun, Tolerance * 100.0, Worst * 100.0, WorstAt, WorstView), Worst <= Tolerance);
		TestTrue(FString::Printf(TEXT("the light %.1f degrees up: no bend round from it sharper than the elevations' own (%.5f at %.1f degrees round, %.0f up, against %.5f)"),
			Sun, Bend, BendWhere, BendView, OtherBend), Bend <= OtherBend);
		AddInfo(FString::Printf(TEXT("the light %.1f up: %.2f%% out at worst (%.1f round, %.0f up); bend %.5f (%.1f round, %.0f up), the elevations' %.5f"), Sun, Worst * 100.0,
			WorstAt, WorstView, Bend, BendWhere, BendView, OtherBend));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamAtmosphereSkyTest, "DreamAtmosphere.Model.Sky", DreamAtmosphere::ModelTests::Flags)
bool FDreamAtmosphereSkyTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	using namespace DreamAtmosphere::ModelTests;
	const FDSA_Atmosphere A = Earth();
	constexpr int32 Steps = 24;
	auto Sky = [&](float ViewElevation, float ViewAzimuth, float SunElevation) { return DSA_SkyLuminance(A, 0.0f, Toward(ViewElevation, ViewAzimuth), Toward(SunElevation, 0.0f), Steps); };

	// The multiple scattering's series converges: each event passes on less than all of its light.
	const float3 Multi = DSA_MultiScatteringDirect(A, A.BottomRadius, 0.5f);
	TestTrue(FString::Printf(TEXT("light scattered many times is there and finite (%.4f, %.4f, %.4f)"), Multi.x, Multi.y, Multi.z),
		Multi.x > 0.0f && Multi.z > Multi.x && Multi.z < 10.0f);

	// Noon: a blue zenith, about as bright as clear skies are for their sun (zenith luminance some 3-8 % of the sun's
	// illuminance), and a paler, brighter horizon.
	const float3 Zenith = Sky(90.0f, 0.0f, 60.0f);
	TestTrue(FString::Printf(TEXT("the noon zenith is blue (%.4f, %.4f, %.4f)"), Zenith.x, Zenith.y, Zenith.z), Zenith.z > Zenith.y && Zenith.y > Zenith.x);
	TestTrue(FString::Printf(TEXT("and as bright as a clear sky (%.3f of the sun)"), Luma(Zenith)), Luma(Zenith) > 0.01f && Luma(Zenith) < 0.2f);
	const float3 Horizon = Sky(2.0f, 90.0f, 60.0f);
	TestTrue(FString::Printf(TEXT("the horizon brighter (%.3f)"), Luma(Horizon)), Luma(Horizon) > Luma(Zenith));
	TestTrue(TEXT("and paler"), Horizon.z / Horizon.x < Zenith.z / Zenith.x);
	TestTrue(TEXT("brightest about the sun (the haze's glow)"), Luma(Sky(55.0f, 0.0f, 60.0f)) > 2.0f * Luma(Sky(55.0f, 180.0f, 60.0f)));

	// Sunset: red at the horizon toward the sun, bluer away from it.
	const float3 TowardSun = Sky(1.0f, 0.0f, 2.0f);
	const float3 AwayFromSun = Sky(1.0f, 180.0f, 2.0f);
	TestTrue(FString::Printf(TEXT("the sunset horizon is warm (%.4f, %.4f, %.4f)"), TowardSun.x, TowardSun.y, TowardSun.z), TowardSun.x > TowardSun.z);
	TestTrue(TEXT("warmer toward the sun than away"), TowardSun.x / TowardSun.z > AwayFromSun.x / AwayFromSun.z);

	// The sky dims as the sun sinks, and keeps a glow after it sets until it is far under.
	const float Noon = Luma(Zenith);
	const float Low = Luma(Sky(90.0f, 0.0f, 10.0f));
	const float Set = Luma(Sky(90.0f, 0.0f, 0.0f));
	const float Civil = Luma(Sky(90.0f, 0.0f, -6.0f));
	const float Night = Luma(Sky(90.0f, 0.0f, -18.0f));
	TestTrue(FString::Printf(TEXT("dimmer as the sun sinks (%.4f, %.4f, %.4f)"), Noon, Low, Set), Noon > Low && Low > Set);
	TestTrue(FString::Printf(TEXT("a glow at civil twilight (%.5f of noon)"), Civil / Noon), Civil > 0.0f && Civil < 0.05f * Noon);
	TestTrue(FString::Printf(TEXT("dark by astronomical night (%.6f of noon)"), Night / Noon), Night < 0.002f * Noon);
	// The ozone keeps the twilight zenith blue.
	const float3 Twilight = Sky(90.0f, 0.0f, -4.0f);
	TestTrue(FString::Printf(TEXT("the twilight zenith stays blue (%.6f, %.6f, %.6f)"), Twilight.x, Twilight.y, Twilight.z), Twilight.z > Twilight.x);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamAtmosphereAerialModelTest, "DreamAtmosphere.Model.AerialPerspective", DreamAtmosphere::ModelTests::Flags)
bool FDreamAtmosphereAerialModelTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	using namespace DreamAtmosphere::ModelTests;
	const FDSA_Atmosphere A = Earth();
	const float3 Eye(0.0f, 0.0f, A.BottomRadius + 0.002f);
	const float3 Level(1.0f, 0.0f, 0.0f);
	const float3 Sun = Toward(30.0f, 90.0f);

	// Along the ground over 20 km the air takes out what the gas and the haze at the ground take (closed form; the ray
	// rises 30 m over it): the far blue fades most.
	const FDSA_Ray Far = DSA_WalkRay(A, Eye, Level, Sun, 20.0f, 8, false);
	const float3 Expected(FMath::Exp(-(5.802e-3f + 4.44e-3f) * 20.0f), FMath::Exp(-(13.558e-3f + 4.44e-3f) * 20.0f), FMath::Exp(-(33.1e-3f + 4.44e-3f) * 20.0f));
	TestTrue(FString::Printf(TEXT("20 km of air lets through (%.3f, %.3f, %.3f), as in closed form (%.3f, %.3f, %.3f)"), Far.Transmittance.x, Far.Transmittance.y, Far.Transmittance.z,
		Expected.x, Expected.y, Expected.z),
		FMath::IsNearlyEqual(Far.Transmittance.x, Expected.x, 0.02f) && FMath::IsNearlyEqual(Far.Transmittance.y, Expected.y, 0.02f) && FMath::IsNearlyEqual(Far.Transmittance.z, Expected.z, 0.02f));

	// The haze builds up with distance, blue (the gas scatters the sun's blue toward the eye), and none at the eye.
	const FDSA_Ray Near = DSA_WalkRay(A, Eye, Level, Sun, 1.0f, 8, false);
	const FDSA_Ray None = DSA_WalkRay(A, Eye, Level, Sun, 0.0f, 8, false);
	TestTrue(TEXT("no air, no haze"), None.Luminance.x == 0.0f && None.Transmittance.z == 1.0f);
	TestTrue(FString::Printf(TEXT("more haze farther (%.5f at 1 km, %.5f at 20 km)"), Luma(Near.Luminance), Luma(Far.Luminance)), Luma(Far.Luminance) > 5.0f * Luma(Near.Luminance));
	TestTrue(FString::Printf(TEXT("and blue (%.5f, %.5f, %.5f)"), Far.Luminance.x, Far.Luminance.y, Far.Luminance.z), Far.Luminance.z > Far.Luminance.x);
	// Looking toward a low sun the haze glows white-gold (the haze scatters forward); away from it, dimmer.
	const float3 LowSun = Toward(5.0f, 0.0f);
	TestTrue(TEXT("brighter toward the sun"), Luma(DSA_WalkRay(A, Eye, Level, LowSun, 20.0f, 8, false).Luminance) > 2.0f * Luma(DSA_WalkRay(A, Eye, float3(-1.0f, 0.0f, 0.0f), LowSun, 20.0f, 8, false).Luminance));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamAtmosphereEarthShadowTest, "DreamAtmosphere.Model.EarthShadow", DreamAtmosphere::ModelTests::Flags)
bool FDreamAtmosphereEarthShadowTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	using namespace DreamAtmosphere::ModelTests;
	const FDSA_Atmosphere A = Earth();
	constexpr int32 Steps = 64;
	auto Sky = [&](float ViewElevation, float SunElevation) { return DSA_SkyLuminance(A, 0.0f, Toward(ViewElevation, 180.0f), Toward(SunElevation, 0.0f), Steps); };
	// After sunset the low sky away from the sun lies in the earth's own shadow: dark and blue-grey, up to some twice the
	// sun's depression; over it the air still in the sun, lit by its reddened light from far off, glows pink (the Belt of
	// Venus).
	const float3 Shadow = Sky(1.0f, -3.0f), Belt = Sky(10.0f, -3.0f);
	TestTrue(FString::Printf(TEXT("sun 3 degrees down: the shadow low (%.2e) darker than the belt over it (%.2e)"), Luma(Shadow), Luma(Belt)), Luma(Shadow) < 0.6f * Luma(Belt));
	TestTrue(FString::Printf(TEXT("the shadow blue-grey (r/b %.2f)"), Shadow.x / Shadow.z), Shadow.x < Shadow.z);
	TestTrue(FString::Printf(TEXT("the belt pink (r/b %.2f, g/b %.2f)"), Belt.x / Belt.z, Belt.y / Belt.z), Belt.x > 1.3f * Belt.z && Belt.y < Belt.x);
	TestTrue(TEXT("the shadow rises as the sun sinks: 4 degrees up is in it at 3 down, not at 1 down"),
		Luma(Sky(4.0f, -3.0f)) < 0.6f * Luma(Sky(10.0f, -3.0f)) && Luma(Sky(4.0f, -1.0f)) > Luma(Sky(1.0f, -1.0f)));
	const float3 Before = Sky(1.0f, 1.0f);
	TestTrue(FString::Printf(TEXT("with the sun still up no shadow: the low sky warm (r/b %.2f)"), Before.x / Before.z), Before.x > Before.z);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
