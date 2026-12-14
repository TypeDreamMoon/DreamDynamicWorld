// Copyright DreamMoon. All Rights Reserved.

// Rain and snow against the light: how much of the sun's light a drop or flake sends toward the eye
// (Shaders/Shared/DreamWeatherShared.h, DWX_ForwardScatter), and the materials that take it.

#include "DreamWeatherHlslShim.h"

#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWeatherFX::ScatterTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** The phase averaged over every direction (by the cosine, uniform over the sphere). */
	double Average(float G, float Cap)
	{
		constexpr int32 Steps = 20000;
		double Sum = 0.0;
		for (int32 i = 0; i < Steps; ++i)
		{
			Sum += DreamWind::Hlsl::DWX_ForwardScatter(-1.0f + 2.0f * (float(i) + 0.5f) / float(Steps), G, Cap);
		}
		return Sum / Steps;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWeatherForwardScatterTest, "DreamWeather.FX.ForwardScatter", DreamWeatherFX::ScatterTests::Flags)
bool FDreamWeatherForwardScatterTest::RunTest(const FString& Parameters)
{
	using namespace DreamWeatherFX::ScatterTests;
	using DreamWind::Hlsl::DWX_ForwardScatter;

	// An even scatter is 1 everywhere; a forward one averages 1 over every direction.
	TestNearlyEqual(TEXT("G 0: even, 1 against the light"), DWX_ForwardScatter(1.0f, 0.0f, 100.0f), 1.0f, 1.0e-5f);
	TestNearlyEqual(TEXT("and 1 with it behind the eye"), DWX_ForwardScatter(-1.0f, 0.0f, 100.0f), 1.0f, 1.0e-5f);
	TestNearlyEqual(TEXT("rain's scatter averages 1 (it brings no light of its own)"), Average(0.6f, 1000.0f), 1.0, 0.01);
	TestNearlyEqual(TEXT("snow's too"), Average(0.35f, 1000.0f), 1.0, 0.01);

	// Rain against the light glows, with the light behind the eye it goes dim; snow less so.
	const float RainInto = DWX_ForwardScatter(1.0f, 0.6f, 1000.0f), RainAway = DWX_ForwardScatter(-1.0f, 0.6f, 1000.0f);
	const float SnowInto = DWX_ForwardScatter(1.0f, 0.35f, 1000.0f), SnowAway = DWX_ForwardScatter(-1.0f, 0.35f, 1000.0f);
	AddInfo(FString::Printf(TEXT("rain: %.2f into the light, %.2f across it, %.2f away; snow: %.2f, %.2f, %.2f"),
		RainInto, DWX_ForwardScatter(0.0f, 0.6f, 1000.0f), RainAway, SnowInto, DWX_ForwardScatter(0.0f, 0.35f, 1000.0f), SnowAway));
	TestTrue(TEXT("rain against the light glows (several times an even scatter)"), RainInto > 5.0f);
	TestTrue(TEXT("rain with the light behind the eye is dim"), RainAway < 0.25f);
	TestTrue(TEXT("snow scatters more evenly"), SnowInto < RainInto && SnowAway > RainAway && SnowInto > 2.0f);
	bool bFalls = true;
	for (float C = 1.0f; C > -1.0f; C -= 0.05f)
	{
		bFalls &= DWX_ForwardScatter(C - 0.05f, 0.6f, 1000.0f) <= DWX_ForwardScatter(C, 0.6f, 1000.0f);
	}
	TestTrue(TEXT("it falls away from the light"), bFalls);
	TestNearlyEqual(TEXT("the cap holds the peak"), DWX_ForwardScatter(1.0f, 0.6f, 6.0f), 6.0f, 1.0e-5f);

	// The materials take it, with rain's and snow's own defaults.
	struct FCase { const TCHAR* Path; float G; float Cap; };
	for (const FCase& Case : { FCase{ TEXT("/DreamDynamicWorld/Weather/M_DreamRainDrop.M_DreamRainDrop"), 0.6f, 6.0f },
		FCase{ TEXT("/DreamDynamicWorld/Weather/M_DreamFallingRain.M_DreamFallingRain"), 0.6f, 6.0f },
		FCase{ TEXT("/DreamDynamicWorld/Weather/M_DreamFallingSnow.M_DreamFallingSnow"), 0.35f, 4.0f },
		FCase{ TEXT("/DreamDynamicWorld/Weather/M_DreamSnowFlake.M_DreamSnowFlake"), 0.35f, 4.0f } })
	{
		const UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, Case.Path);
		float G = -1.0f, Cap = -1.0f;
		TestTrue(*FString::Printf(TEXT("%s scatters forward by %.2f"), Case.Path, Case.G), Material
			&& Material->GetScalarParameterDefaultValue(FHashedMaterialParameterInfo(TEXT("ForwardScatterG")), G) && FMath::IsNearlyEqual(G, Case.G, 1.0e-4f));
		TestTrue(*FString::Printf(TEXT("%s caps it at %.0f"), Case.Path, Case.Cap), Material
			&& Material->GetScalarParameterDefaultValue(FHashedMaterialParameterInfo(TEXT("ForwardScatterCap")), Cap) && FMath::IsNearlyEqual(Cap, Case.Cap, 1.0e-4f));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
