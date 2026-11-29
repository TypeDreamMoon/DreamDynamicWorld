// Copyright DreamMoon. All Rights Reserved.

// Caustics in colour from glass and ice (UDreamSurfaceCausticsSubsystem): the light through a piece (DSF_LensExit), which
// casters are drawn, and the assets the pass draws with.

#include "DreamSurfaceCaustics.h"
#include "DreamSurfaceHlslShim.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSurface::CausticsTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceCausticsLensTest, "DreamSurface.Caustics.Lens", DreamSurface::CausticsTests::Flags)
bool FDreamSurfaceCausticsLensTest::RunTest(const FString& Parameters)
{
	using namespace DreamWind::Hlsl;
	const float3 Sun(0.0f, 0.0f, 1.0f);

	// A face square to the sun (a slab, the top of a ball): the light goes through as it came.
	const float3 Straight = DSF_LensExit(Sun, Sun, 1.5f);
	TestTrue(TEXT("square to the sun: straight through"), FMath::IsNearlyEqual(Straight.z, -1.0f, 1.0e-4f));

	// Off the axis of a rounded piece (its face turned out toward +x): bent back toward the axis, a lens focusing it.
	const float3 Side = normalize(float3(0.4f, 0.0f, 1.0f));
	const float3 Red = DSF_LensExit(Sun, Side, 1.5f - 0.01f);
	const float3 Green = DSF_LensExit(Sun, Side, 1.5f);
	const float3 Blue = DSF_LensExit(Sun, Side, 1.5f + 0.01f);
	AddInfo(FString::Printf(TEXT("a face turned 22 degrees: green leaves %.1f degrees off the sun's way, red %.2f and blue %.2f"),
		FMath::RadiansToDegrees(std::acos(-Green.z)), FMath::RadiansToDegrees(std::acos(-Red.z)), FMath::RadiansToDegrees(std::acos(-Blue.z))));
	TestTrue(TEXT("bent toward the axis (focused)"), Green.x < -0.05f && Green.z < 0.0f);
	TestTrue(TEXT("blue bent more than red"), Blue.x < Green.x && Green.x < Red.x);
	TestTrue(TEXT("in the plane of the face's tilt"), FMath::Abs(Green.y) < 1.0e-5f);
	TestTrue(TEXT("a unit direction"), FMath::IsNearlyEqual(length(Green), 1.0f, 1.0e-4f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceCausticsPickTest, "DreamSurface.Caustics.Pick", DreamSurface::CausticsTests::Flags)
bool FDreamSurfaceCausticsPickTest::RunTest(const FString& Parameters)
{
	TestNotNull(TEXT("the normal proxy's material is built (DShader/Surface/M_DreamCausticNormal.dss)"),
		LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Surface/M_DreamCausticNormal.M_DreamCausticNormal")));
	TestNotNull(TEXT("the decal's material is built (DShader/Surface/M_DreamGlassCaustics.dss)"),
		LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Surface/M_DreamGlassCaustics.M_DreamGlassCaustics")));

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!TestNotNull(TEXT("a sphere mesh"), Sphere))
	{
		return false;
	}
	TestNotNull(TEXT("the caustics' subsystem"), UDreamSurfaceCausticsSubsystem::Get(World));
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto Piece = [&](const FVector& At)
	{
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator, Spawn);
		Actor->GetStaticMeshComponent()->SetStaticMesh(Sphere);
		UDreamCausticCasterComponent* Caster = NewObject<UDreamCausticCasterComponent>(Actor, TEXT("Caster"));
		Caster->SetupAttachment(Actor->GetRootComponent());
		Caster->RegisterComponent();
		return Caster;
	};
	UDreamCausticCasterComponent* Near = Piece(FVector(300, 0, 50));
	UDreamCausticCasterComponent* Middle = Piece(FVector(1200, 0, 50));
	UDreamCausticCasterComponent* Far = Piece(FVector(9000, 0, 50));
	TestEqual(TEXT("the piece is its owner's mesh"), Near->GetSources().Num(), 1);
	TestTrue(TEXT("its bounds are the mesh's"), FMath::IsNearlyEqual(Near->GetPieceBounds().SphereRadius, Near->GetSources()[0]->Bounds.SphereRadius, 0.01));

	const TArray<UDreamCausticCasterComponent*> All = { Far, Middle, Near };
	const FVector View(0, 0, 170);
	const FVector Noon = FVector(0.3, 0.1, 0.9).GetSafeNormal();
	const TArray<UDreamCausticCasterComponent*> Picked = UDreamSurfaceCausticsSubsystem::PickCasters(All, View, Noon, 4, 3000.0f);
	TestTrue(TEXT("in the sun, the nearest first, none beyond the distance"), Picked.Num() == 2 && Picked[0] == Near && Picked[1] == Middle);
	TestTrue(TEXT("at most as many as allowed"), UDreamSurfaceCausticsSubsystem::PickCasters(All, View, Noon, 1, 3000.0f).Num() == 1);
	TestEqual(TEXT("with the sun down: none"), UDreamSurfaceCausticsSubsystem::PickCasters(All, View, FVector(0.3, 0.0, -0.2), 4, 3000.0f).Num(), 0);
	TestEqual(TEXT("with the sun on the horizon: none"), UDreamSurfaceCausticsSubsystem::PickCasters(All, View, FVector(1.0, 0.0, 0.02), 4, 3000.0f).Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
