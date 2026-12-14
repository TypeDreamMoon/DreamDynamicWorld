// Copyright DreamMoon. All Rights Reserved.

#include "DreamWorldQuality.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "Misc/App.h"
#include "RHIShaderPlatform.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWorld::SurfaceLookTests
{
	struct FScalar
	{
		const TCHAR* Name;
		float Default;
	};

	struct FVector3
	{
		const TCHAR* Name;
		FLinearColor Default;
	};

	/** The realistic look's parameters (MF_DreamSurfaceWeather, MF_DreamSurfaceWeatherTerrain) and their defaults. */
	const FScalar RealisticScalars[] = {
		{ TEXT("WetValueHard"), 0.85f }, { TEXT("WetValuePorous"), 0.4f }, { TEXT("WetRoughHard"), 0.2f }, { TEXT("WetRoughPorous"), 0.35f },
		{ TEXT("PuddleValue"), 0.35f }, { TEXT("PuddleRoughness"), 0.02f }, { TEXT("RippleStrength"), 0.35f }, { TEXT("WaveStrength"), 0.6f },
		{ TEXT("SnowRoughness"), 0.6f }, { TEXT("SnowCoverGain"), 1.0f }, { TEXT("PrintDarken"), 0.12f },
		{ TEXT("DustAmount"), 0.85f }, { TEXT("DustRoughness"), 0.95f },
		{ TEXT("IceRoughness"), 0.06f }, { TEXT("IceValue"), 0.8f }, { TEXT("FrozenPuddleRoughness"), 0.15f },
		{ TEXT("FrostRoughness"), 0.75f }, { TEXT("FrostCoverGain"), 1.0f }, { TEXT("FrostGlints"), 0.5f }, { TEXT("RimeBrightness"), 1.04f },
		{ TEXT("FrostAmount"), 0.5f }, { TEXT("RimeAmount"), 0.9f },
		{ TEXT("CrystalIor"), 1.31f }, { TEXT("CrystalDispersion"), 0.012f }, { TEXT("CrystalFire"), 1.0f },
	};
	const FVector3 RealisticVectors[] = {
		{ TEXT("SnowColor"), FLinearColor(0.88f, 0.9f, 0.93f, 1.0f) }, { TEXT("DustColor"), FLinearColor(0.55f, 0.46f, 0.34f, 1.0f) },
		{ TEXT("IceTint"), FLinearColor(0.92f, 0.95f, 1.0f, 1.0f) }, { TEXT("FrozenPuddleColor"), FLinearColor(0.62f, 0.68f, 0.74f, 1.0f) },
		{ TEXT("FrostColor"), FLinearColor(0.86f, 0.89f, 0.93f, 1.0f) },
	};

	/** The toon look's parameters (MF_DreamSurfaceWeatherToon) and their defaults. */
	const FScalar ToonScalars[] = {
		{ TEXT("ToonWetValueDrop"), 0.18f }, { TEXT("ToonWetSaturationBoost"), 0.35f }, { TEXT("ToonWetRoughnessScale"), 0.35f },
		{ TEXT("ToonEdgeWidth"), 0.05f }, { TEXT("ToonRoughnessFloor"), 0.4f },
		{ TEXT("ToonPuddleThreshold"), 0.5f }, { TEXT("ToonPuddleValue"), 0.45f }, { TEXT("ToonPuddleSkyReflection"), 0.55f },
		{ TEXT("ToonPuddleRoughness"), 0.05f }, { TEXT("ToonPuddleRimWidth"), 0.2f }, { TEXT("ToonRippleBrightness"), 0.18f }, { TEXT("ToonWaveThreshold"), 0.15f }, { TEXT("ToonWaveBrightness"), 0.2f },
		{ TEXT("ToonSnowThreshold"), 0.5f }, { TEXT("ToonSnowRoughness"), 0.7f }, { TEXT("ToonPrintThreshold"), 0.5f },
		{ TEXT("ToonDustThreshold"), 0.4f }, { TEXT("ToonDustAmount"), 0.8f }, { TEXT("ToonDustRoughness"), 0.95f },
		{ TEXT("ToonIceThreshold"), 0.5f }, { TEXT("ToonIceTintAmount"), 0.35f }, { TEXT("ToonIceRoughnessScale"), 0.25f },
		{ TEXT("ToonFrozenPuddleThreshold"), 0.5f }, { TEXT("ToonCrackBrightness"), 0.15f }, { TEXT("ToonFrostThreshold"), 0.45f },
		{ TEXT("ToonFrostRoughness"), 0.8f }, { TEXT("ToonFrostCoverGain"), 1.0f }, { TEXT("ToonGlintBrightness"), 0.25f },
		{ TEXT("ToonFrostAmount"), 0.5f }, { TEXT("ToonRimeAmount"), 0.9f },
		{ TEXT("ToonCrystalIor"), 1.31f }, { TEXT("ToonCrystalDispersion"), 0.012f }, { TEXT("ToonCrystalFire"), 1.0f }, { TEXT("ToonFireBands"), 2.0f },
	};
	const FVector3 ToonVectors[] = {
		{ TEXT("ToonPuddleRimColor"), FLinearColor(0.12f, 0.12f, 0.12f, 1.0f) }, { TEXT("ToonSnowColor"), FLinearColor(0.9f, 0.93f, 1.0f, 1.0f) },
		{ TEXT("ToonDustColor"), FLinearColor(0.6f, 0.5f, 0.36f, 1.0f) },
		{ TEXT("ToonIceTint"), FLinearColor(0.82f, 0.9f, 1.0f, 1.0f) }, { TEXT("ToonFrozenPuddleColor"), FLinearColor(0.7f, 0.8f, 0.88f, 1.0f) },
		{ TEXT("ToonFrostColor"), FLinearColor(0.88f, 0.93f, 1.0f, 1.0f) },
	};

	template <int32 NumScalars, int32 NumVectors>
	void CheckLook(FAutomationTestBase& Test, const TCHAR* MaterialPath, const FScalar (&Scalars)[NumScalars], const FVector3 (&Vectors)[NumVectors])
	{
		const UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, MaterialPath);
		if (!Test.TestNotNull(*FString::Printf(TEXT("%s (compile the DreamSurface demo materials)"), MaterialPath), Material))
		{
			return;
		}
		for (const FScalar& Scalar : Scalars)
		{
			float Value = -1.0f;
			const bool bFound = Material->GetScalarParameterDefaultValue(FHashedMaterialParameterInfo(FName(Scalar.Name)), Value);
			Test.TestTrue(*FString::Printf(TEXT("%s: a parameter %s"), *Material->GetName(), Scalar.Name), bFound);
			Test.TestEqual(*FString::Printf(TEXT("%s: %s's default"), *Material->GetName(), Scalar.Name), Value, Scalar.Default, 1.0e-4f);
		}
		for (const FVector3& Vector : Vectors)
		{
			FLinearColor Value(FLinearColor::Black);
			const bool bFound = Material->GetVectorParameterDefaultValue(FHashedMaterialParameterInfo(FName(Vector.Name)), Value);
			Test.TestTrue(*FString::Printf(TEXT("%s: a parameter %s"), *Material->GetName(), Vector.Name), bFound);
			Test.TestTrue(*FString::Printf(TEXT("%s: %s's default"), *Material->GetName(), Vector.Name), Value.Equals(Vector.Default, 1.0e-4f));
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceLookParametersTest, "DreamWorld.SurfaceLook.Parameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamSurfaceLookParametersTest::RunTest(const FString& Parameters)
{
	using namespace DreamWorld::SurfaceLookTests;
	// The weather's look on a surface is set in the editor, per material instance: every shift, edge and colour the
	// material functions apply is a parameter, its default the look as it was drawn before.
	CheckLook(*this, TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamSurfaceDemo.M_DreamSurfaceDemo"), RealisticScalars, RealisticVectors);
	CheckLook(*this, TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamSurfaceTerrainDemo.M_DreamSurfaceTerrainDemo"), RealisticScalars, RealisticVectors);
	CheckLook(*this, TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamSurfaceToonDemo.M_DreamSurfaceToonDemo"), ToonScalars, ToonVectors);
	return true;
}

namespace DreamWorld::SurfaceLookTests
{
	const FScalar DispersionScalars[] = {
		{ TEXT("DispersionIor"), 1.31f }, { TEXT("DispersionSpread"), 0.01f }, { TEXT("DispersionDepth"), 100.0f },
		{ TEXT("DispersionToonBands"), 0.0f }, { TEXT("DispersionToonStep"), 0.04f },
	};
	const FScalar GlassDispersionScalars[] = {
		{ TEXT("DropIor"), 1.33f }, { TEXT("DropDispersion"), 0.01f }, { TEXT("DropRefraction"), 40.0f },
		{ TEXT("GlassToonBands"), 0.0f }, { TEXT("GlassToonStep"), 0.04f },
	};
	const FVector3 IceVectors[] = { { TEXT("IceColor"), FLinearColor(0.55f, 0.68f, 0.76f, 1.0f) } };
	const FVector3 GlassVectors[] = { { TEXT("GlassSnowColor"), FLinearColor(0.9f, 0.92f, 0.95f, 1.0f) } };

	const TCHAR* IceDemo = TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamIceDemo.M_DreamIceDemo");
	const TCHAR* IceToonDemo = TEXT("/DreamDynamicWorld/Surface/Materials/MI_DreamIceToonDemo.MI_DreamIceToonDemo");
	const TCHAR* GlassDemo = TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamGlassDemo.M_DreamGlassDemo");
	const TCHAR* GlassDispersionDemo = TEXT("/DreamDynamicWorld/Surface/Materials/MI_DreamGlassDispersionDemo.MI_DreamGlassDispersionDemo");

	bool Switch(const UMaterialInterface* Material, const TCHAR* Name, bool& bOutValue)
	{
		FGuid Guid;
		return Material && Material->GetStaticSwitchParameterValue(FHashedMaterialParameterInfo(FName(Name)), bOutValue, Guid);
	}

	/** Compiles the material for this machine's renderer (where one runs) and tells whether its shaders read the scene colour. */
	bool ReadsSceneColor(FAutomationTestBase& Test, UMaterialInterface* Material, bool& bOutReads)
	{
		FMaterialResource* Resource = Material ? Material->GetMaterialResource(GMaxRHIShaderPlatform) : nullptr;
		if (!Resource)
		{
			return false;
		}
		Resource->FinishCompilation();
		for (const FString& Error : Resource->GetCompileErrors())
		{
			Test.AddError(FString::Printf(TEXT("%s: %s"), *Material->GetName(), *Error));
		}
		bOutReads = Resource->RequiresSceneColorCopy_GameThread();
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceLookDispersionTest, "DreamWorld.SurfaceLook.Dispersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamSurfaceLookDispersionTest::RunTest(const FString& Parameters)
{
	using namespace DreamWorld::SurfaceLookTests;
	// Clear ice (MF_DreamDispersion): translucent, its parameters at their defaults.
	CheckLook(*this, IceDemo, DispersionScalars, IceVectors);
	const UMaterial* Ice = LoadObject<UMaterial>(nullptr, IceDemo);
	if (TestNotNull(TEXT("M_DreamIceDemo"), Ice))
	{
		TestEqual(TEXT("the ice is translucent (it reads the scene colour)"), Ice->BlendMode.GetValue(), BLEND_Translucent);
	}
	UMaterialInterface* IceToon = LoadObject<UMaterialInterface>(nullptr, IceToonDemo);
	float Bands = 0.0f;
	TestTrue(TEXT("the toon ice sets its fringes in two steps a side"), IceToon && IceToon->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("DispersionToonBands")), Bands) && Bands == 2.0f);

	// Window glass (MF_DreamGlassRain): the drops' dispersion behind a static switch, off by default so an opaque glass
	// compiles; the demo instance turns it on.
	CheckLook(*this, GlassDemo, GlassDispersionScalars, GlassVectors);
	UMaterialInterface* Glass = LoadObject<UMaterialInterface>(nullptr, GlassDemo);
	UMaterialInterface* GlassOn = LoadObject<UMaterialInterface>(nullptr, GlassDispersionDemo);
	bool bGlass = true, bGlassOn = false;
	TestTrue(TEXT("Glass Dispersion is off by default"), Switch(Glass, TEXT("Glass Dispersion"), bGlass) && !bGlass);
	TestTrue(TEXT("the dispersion glass instance turns it on"), Switch(GlassOn, TEXT("Glass Dispersion"), bGlassOn) && bGlassOn);

	// The samples of the spectrum by the quality level: three (red, green, blue) low and medium, five high, seven up.
	bool bSamples = false;
	for (const FDreamWorldQualitySetting& Setting : UDreamWorldQuality::QualityTable(EDreamWorldQualityGroup::Particles))
	{
		if (FCString::Strcmp(Setting.Name, TEXT("DreamSurface.Dispersion.Samples")) == 0)
		{
			bSamples = FCString::Atoi(Setting.Values[0]) == 3 && FCString::Atoi(Setting.Values[1]) == 3 && FCString::Atoi(Setting.Values[2]) == 5
				&& FCString::Atoi(Setting.Values[3]) == 7 && FCString::Atoi(Setting.Values[4]) == 7;
		}
	}
	TestTrue(TEXT("the quality levels set the spectrum's samples: 3, 3, 5, 7, 7"), bSamples);

	// Where a renderer runs: compiled, the glass reads the scene colour only with the switch on, the ice always, an opaque
	// surface with frost's fire never.
	if (FApp::CanEverRender())
	{
		bool bReads = false;
		if (ReadsSceneColor(*this, Glass, bReads))
		{
			TestFalse(TEXT("the glass with the switch off does not read the scene colour"), bReads);
		}
		if (ReadsSceneColor(*this, GlassOn, bReads))
		{
			TestTrue(TEXT("with it on it does"), bReads);
		}
		if (ReadsSceneColor(*this, LoadObject<UMaterialInterface>(nullptr, IceDemo), bReads))
		{
			TestTrue(TEXT("the ice does"), bReads);
		}
		if (ReadsSceneColor(*this, LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamSurfaceDemo.M_DreamSurfaceDemo")), bReads))
		{
			TestFalse(TEXT("an opaque surface (the frost's fire drawn from its own geometry) does not"), bReads);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceSnowPrintLookTest, "DreamWorld.SurfaceLook.SnowPrints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamSurfaceSnowPrintLookTest::RunTest(const FString& Parameters)
{
	using namespace DreamWorld::SurfaceLookTests;
	UMaterialInterface* Terrain = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamSurfaceTerrainDemo.M_DreamSurfaceTerrainDemo"));
	if (!TestNotNull(TEXT("Terrain weather material"), Terrain))
	{
		return false;
	}

	const FScalar Settings[] = {
		{ TEXT("PrintDepth"), 6.0f }, { TEXT("SnowGrain"), 1.0f },
		{ TEXT("PrintOcclusion"), 1.45f }, { TEXT("PrintPixelDepthScale"), 0.0125f },
	};
	for (const FScalar& Setting : Settings)
	{
		float Value = -1.0f;
		TestTrue(Setting.Name, Terrain->GetScalarParameterDefaultValue(FHashedMaterialParameterInfo(FName(Setting.Name)), Value));
		TestEqual(Setting.Name, Value, Setting.Default, 1.0e-4f);
	}

	bool bDense = true, bTessellated = true;
	TestTrue(TEXT("Coarse terrain uses the parallax path"), Switch(Terrain, TEXT("Dense Snow Prints"), bDense) && !bDense);
	TestTrue(TEXT("Tessellation is opt-in"), Switch(Terrain, TEXT("Nanite Tessellation"), bTessellated) && !bTessellated);
	if (FApp::CanEverRender())
	{
		bool bReads = false;
		if (TestTrue(TEXT("The terrain has a material resource"), ReadsSceneColor(*this, Terrain, bReads)))
		{
			TestFalse(TEXT("Snow imprints on opaque ground do not sample scene colour"), bReads);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
