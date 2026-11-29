// Copyright DreamMoon. All Rights Reserved.

// Caustics in colour from glass and ice (UDreamSurfaceCausticsSubsystem): the light through a piece (DSF_LensExit), which
// casters are drawn, and the assets the pass draws with.

#include "DreamSurfaceCaustics.h"
#include "DreamSurfaceSettings.h"
#include "DreamSurfaceHlslShim.h"

#include "Components/DecalComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/App.h"
#include "RenderingThread.h"
#include "UObject/UObjectIterator.h"
#include "DreamWorldSubsystem.h"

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
	// The surface the light lands on is taken as a middling ground, as it physically is (CausticSurfaceAlbedo; higher, brighter).
	TestNearlyEqual(TEXT("the surface taken at an albedo of 0.3 by default"), GetDefault<UDreamSurfaceSettings>()->CausticSurfaceAlbedo, 0.3f, 1e-6f);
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

// Worlds with casters made and destroyed over and over: each draws its pieces' caustics (with a renderer), keeps two
// captures, three pictures and a decal a piece however often it ticks, and once destroyed and collected leaves nothing
// behind -- no captures, pictures, decals, proxies or worlds.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceCausticsWorldsTest, "DreamSurface.Caustics.WorldsComeAndGo", DreamSurface::CausticsTests::Flags)
bool FDreamSurfaceCausticsWorldsTest::RunTest(const FString& Parameters)
{
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!TestNotNull(TEXT("a sphere mesh"), Sphere))
	{
		return false;
	}
	struct FCounts
	{
		int32 Worlds = 0, Captures = 0, Targets = 0, Decals = 0, Meshes = 0;
		bool operator==(const FCounts& O) const { return Worlds == O.Worlds && Captures == O.Captures && Targets == O.Targets && Decals == O.Decals && Meshes == O.Meshes; }
		FString ToString() const { return FString::Printf(TEXT("%d worlds, %d captures, %d render targets, %d decals, %d mesh components"), Worlds, Captures, Targets, Decals, Meshes); }
	};
	auto Count = []()
	{
		FCounts C;
		for (TObjectIterator<UWorld> It; It; ++It) { ++C.Worlds; }
		for (TObjectIterator<USceneCaptureComponent2D> It; It; ++It) { ++C.Captures; }
		for (TObjectIterator<UTextureRenderTarget2D> It; It; ++It) { ++C.Targets; }
		for (TObjectIterator<UDecalComponent> It; It; ++It) { ++C.Decals; }
		for (TObjectIterator<UStaticMeshComponent> It; It; ++It) { ++C.Meshes; }
		return C;
	};
	auto InWorld = [](UWorld* World, auto Class)
	{
		int32 N = 0;
		for (TObjectIterator<std::remove_pointer_t<decltype(Class)>> It; It; ++It)
		{
			N += It->GetWorld() == World && !It->IsUnreachable() && IsValid(*It) ? 1 : 0;
		}
		return N;
	};
	const bool bRenders = FApp::CanEverRender();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	const FCounts Before = Count();
	for (int32 Round = 0; Round < 4; ++Round)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
		if (!TestNotNull(TEXT("world"), World))
		{
			return false;
		}
		UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
		UDreamSurfaceCausticsSubsystem* Caustics = UDreamSurfaceCausticsSubsystem::Get(World);
		if (Clock && Caustics)
		{
			Clock->SetPaused(true);
			Clock->SetTimeOfDay(12.0f);
			Clock->ReportViewLocation(FVector(0, 0, 170), true);
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(FVector(300, 0, 50), FRotator::ZeroRotator, Spawn);
			Actor->GetStaticMeshComponent()->SetStaticMesh(Sphere);
			UDreamCausticCasterComponent* Caster = NewObject<UDreamCausticCasterComponent>(Actor, TEXT("Caster"));
			Caster->SetupAttachment(Actor->GetRootComponent());
			Caster->RegisterComponent();
			Caustics->Tick(0.1f);
			const int32 Captures = InWorld(World, (USceneCaptureComponent2D*)nullptr);
			const int32 Decals = InWorld(World, (UDecalComponent*)nullptr);
			for (int32 Tick = 0; Tick < 5; ++Tick)
			{
				Caustics->Tick(0.1f);
			}
			if (bRenders)
			{
				TestEqual(TEXT("the piece is drawn"), Caustics->GetDrawnCasters().Num(), 1);
				TestEqual(TEXT("two captures for it"), Captures, 2);
				TestEqual(TEXT("one decal"), Decals, 1);
			}
			TestEqual(TEXT("no more captures however often it ticks"), InWorld(World, (USceneCaptureComponent2D*)nullptr), Captures);
			TestEqual(TEXT("no more decals"), InWorld(World, (UDecalComponent*)nullptr), Decals);
		}
		FlushRenderingCommands();
		World->DestroyWorld(false);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		const FCounts After = Count();
		TestTrue(FString::Printf(TEXT("round %d leaves nothing behind (%s; before: %s)"), Round, *After.ToString(), *Before.ToString()), After == Before);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
