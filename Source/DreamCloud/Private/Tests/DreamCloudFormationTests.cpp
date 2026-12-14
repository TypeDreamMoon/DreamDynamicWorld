// Copyright DreamMoon. All Rights Reserved.

#include "DreamCloudField.h"
#include "DreamCloudVolumeComponent.h"

#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCloudFormationBakeTest, "DreamCloud.Bake.SeededFormations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamCloudFormationBakeTest::RunTest(const FString& Parameters)
{
	DreamCloudBake::FSettings Settings;
	constexpr float Span = 4000.0f;
	for (const EDreamCloudFormation Kind : { EDreamCloudFormation::Cumulus, EDreamCloudFormation::Lenticular, EDreamCloudFormation::Supercell })
	{
		Settings.Resolution = Kind == EDreamCloudFormation::Lenticular ? 64 : 40;
		FDreamCloudField A, Again, Other;
		A.SourceHash = 17;
		if (!TestTrue(TEXT("seeded field"), DreamCloudBake::FromFormation(Kind, 42, Span, Settings, A) && A.IsValid())
			|| !TestTrue(TEXT("repeated seed"), DreamCloudBake::FromFormation(Kind, 42, Span, Settings, Again))
			|| !TestTrue(TEXT("alternate seed"), DreamCloudBake::FromFormation(Kind, 19, Span, Settings, Other)))
		{
			return false;
		}
		TestTrue(TEXT("same seed reproduces box and every texel"), A.Resolution == Again.Resolution
			&& A.Center == Again.Center && A.Size == Again.Size && A.Distances == Again.Distances);
		TestTrue(TEXT("changing the seed changes the outline"), A.Distances != Other.Distances);
		TestTrue(TEXT("caller hash retained, no mesh payload"), A.SourceHash == 17 && A.Packed.IsEmpty());
		TestFalse(TEXT("half floats are finite"), A.Distances.ContainsByPredicate([](uint16 Bits) { return (Bits & 0x7c00u) == 0x7c00u; }));

		auto Bands = [&](double X, double Y)
		{
			int32 Count = 0;
			bool bInside = false;
			for (int32 Z = 0; Z < A.Resolution.Z; ++Z)
			{
				const bool bHere = A.Sample(FVector(X * Span, Y * Span, A.TexelCenter(0, 0, Z).Z)) < 0.0f;
				Count += bHere && !bInside ? 1 : 0;
				bInside = bHere;
			}
			return Count;
		};
		if (Kind == EDreamCloudFormation::Lenticular)
		{
			TestEqual(TEXT("clear air between three lenses"), Bands(0.0, 0.0), 3);
		}
		else if (Kind == EDreamCloudFormation::Supercell)
		{
			TestTrue(TEXT("wall below the core"), A.Sample(FVector(-0.09, 0.0, -0.20) * Span) < 0.0f);
			TestTrue(TEXT("anvil reaches downwind"), A.Sample(FVector(0.33, 0.03, 0.25) * Span) < 0.0f);
			bool bGap = false;
			for (int32 I = -6; I <= 6; ++I)
			{
				bGap |= Bands(0.05 * I, -0.22) >= 2;
			}
			TestTrue(TEXT("the wrapped shelf leaves open air"), bGap);
		}
		else
		{
			TestTrue(TEXT("bank under the crown"), A.Sample(FVector(0.0, 0.0, -0.145) * Span) < 0.0f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCloudFormationSwitchTest, "DreamCloud.Volume.FormationSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDreamCloudFormationSwitchTest::RunTest(const FString& Parameters)
{
	UDreamCloudVolumeComponent* Cloud = NewObject<UDreamCloudVolumeComponent>();
	Cloud->Resolution = 32;
	Cloud->Look = EDreamCloudLook::Painted;
	Cloud->ShapeMesh = Cloud->GetStaticMesh();
	Cloud->Primitives[0].Size = FVector(700.0);
	if (!TestTrue(TEXT("hand-shaped field"), Cloud->Rebake()))
	{
		return false;
	}
	const uint32 Original = Cloud->Field.SourceHash;
	Cloud->ShapeSeed = -987;
	TestFalse(TEXT("the manual field ignores procedural edits"), Cloud->NeedsBake());
	if (!TestTrue(TEXT("select a seeded cloud"), Cloud->SetFormation(EDreamCloudFormation::Cumulus, 42)))
	{
		return false;
	}
	const FVector P(0.0, 0.0, -580.0);
	Cloud->Carve(P, P + FVector(10.0, 0.0, 0.0), 350.0f);
	TestTrue(TEXT("same recipe preserves a passage"), Cloud->SetFormation(EDreamCloudFormation::Cumulus, 42)
		&& Cloud->GetCarving(P) > 0.9f && !Cloud->NeedsBake());
	Cloud->ShapeSeed = 17;
	TestTrue(TEXT("new seed invalidates the field"), Cloud->NeedsBake());
	TestTrue(TEXT("rebake clears old carving"), Cloud->Rebake() && Cloud->GetCarving(P) == 0.0f);
	Cloud->FormationSize *= 2.0f;
	TestTrue(TEXT("new span invalidates the field"), Cloud->NeedsBake());
	Cloud->FormationSize *= 0.5f;
	Cloud->Formation = EDreamCloudFormation::Supercell;
	TestTrue(TEXT("new formation invalidates the field"), Cloud->NeedsBake());
	Cloud->ShapeSource = EDreamCloudShapeSource::Primitives;
	TestTrue(TEXT("return to the original handmade shape"), Cloud->Rebake() && Cloud->Field.SourceHash == Original);
	TestTrue(TEXT("mesh and look untouched"), Cloud->ShapeMesh.Get() == Cloud->GetStaticMesh() && Cloud->Look == EDreamCloudLook::Painted);

	// Unit component scale. Check the same values the material gets, converted to the light grid's units.
	auto CheckLight = [&](const TCHAR* Label, float Erosion, float Tile, float Edge, float Sigma)
	{
		const auto Light = Cloud->GetLightState(FVector::UpVector);
		TestTrue(Label, FMath::IsNearlyEqual(Light.ErodeDepth, Erosion, 0.001f)
			&& FMath::IsNearlyEqual(Light.InvNoise, 1.0f / Tile, 1.e-8f)
			&& FMath::IsNearlyEqual(Light.Edge, Edge, 0.001f)
			&& FMath::IsNearlyEqual(Light.SigmaPerUnit, Sigma, 1.e-6f));
	};
	CheckLight(TEXT("manual shape uses literal defaults"), 250.0f, 1500.0f, 50.0f, 0.015f);
	Cloud->SetFormation(EDreamCloudFormation::Cumulus, 42);
	CheckLight(TEXT("cumulus"), 220.0f, 1520.0f, 64.0f, 0.0105f);
	Cloud->SetFormation(EDreamCloudFormation::Lenticular, 78, 5000.0f);
	CheckLight(TEXT("lens"), 120.0f, 1600.0f, 115.0f, 0.0084f);
	Cloud->SetFormation(EDreamCloudFormation::Supercell, 19, 6000.0f);
	CheckLight(TEXT("supercell"), 276.0f, 1920.0f, 96.0f, 0.007f);
	Cloud->NoiseErosion = 0.0f;
	CheckLight(TEXT("zero erosion is a manual override"), 0.0f, 1920.0f, 96.0f, 0.007f);
	Cloud->SetAutoFormationAppearance(false);
	CheckLight(TEXT("opting out restores authored values"), 0.0f, 1500.0f, 50.0f, 0.015f);
	TestFalse(TEXT("appearance changes do not invalidate the field"), Cloud->NeedsBake());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
