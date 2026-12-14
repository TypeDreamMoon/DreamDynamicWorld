// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterBody.h"
#include "DreamWorldShowcaseSetup.h"
#include "DreamWeatherFog.h"
#include "DreamSurfaceCaustics.h"
#include "DreamSurfaceInteraction.h"
#include "DreamSurfaceWalker.h"
#include "DreamSurfaceSetup.h"
#include "DreamWindTerrainMap.h"

#include "DreamSky.h"
#include "DreamSkyConditions.h"
#include "DreamSkyModifier.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldSubsystem.h"
#include "DreamSurfaceRoofCapture.h"
#include "DreamWeather.h"
#include "DreamWeatherCloudPaint.h"
#include "DreamWeatherRadar.h"
#include "DreamWorldWidgets.h"
#include "DreamWeatherFallPaths.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWeatherTemperature.h"
#include "DreamWeatherZone.h"
#include "DreamWindForceComponent.h"
#include "DreamWindGlobalActor.h"
#include "DreamWindVortex.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldTracks.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Components/PointLightComponent.h"
#include "Engine/PointLight.h"
#include "Engine/SpotLight.h"
#include "Components/SpotLightComponent.h"
#include "Engine/StaticMesh.h"
#include "LevelSequence.h"
#include "Materials/MaterialInterface.h"
#include "Math/Box2D.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "LevelSequenceActor.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "MovieScene.h"
#include "PhysicsEngine/BodySetup.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWorld::ShowcaseTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	UWorld* LoadLevel(const TCHAR* Package)
	{
		const FString Path = FString::Printf(TEXT("%s.%s"), Package, *FPackageName::GetShortName(Package));
		return LoadObject<UWorld>(nullptr, *Path);
	}

	template <typename T>
	TArray<T*> ActorsOf(UWorld* World)
	{
		TArray<T*> Found;
		if (World && World->PersistentLevel)
		{
			for (AActor* Actor : World->PersistentLevel->Actors)
			{
				if (T* Typed = Cast<T>(Actor))
				{
					Found.Add(Typed);
				}
			}
		}
		return Found;
	}

	int32 CountLabelled(UWorld* World, const TCHAR* Prefix)
	{
		int32 Count = 0;
		for (AActor* Actor : ActorsOf<AActor>(World))
		{
			Count += Actor->GetActorLabel().StartsWith(Prefix) ? 1 : 0;
		}
		return Count;
	}

	int32 CountTagged(UWorld* World, const FName& Tag)
	{
		int32 Count = 0;
		for (AActor* Actor : ActorsOf<AActor>(World))
		{
			Count += Actor->Tags.Contains(Tag) ? 1 : 0;
		}
		return Count;
	}

	// Read the saved meshes. Find the join by topology, independent of vertex order and the number of transition rings.
	void CheckTerrainSeam(FAutomationTestBase& Test, const UStaticMeshComponent* Ground, const UStaticMeshComponent* Land)
	{
		using namespace DreamWorld::Setup;
		const UStaticMesh* FloorMesh = Ground ? Ground->GetStaticMesh() : nullptr;
		const UStaticMesh* LandMesh = Land->GetStaticMesh();
		const FMeshDescription* Floor = FloorMesh ? FloorMesh->GetMeshDescription(0) : nullptr;
		const FMeshDescription* Far = LandMesh ? LandMesh->GetMeshDescription(0) : nullptr;
		if (!Test.TestNotNull(TEXT("ground source mesh"), Floor) || !Test.TestNotNull(TEXT("far land source mesh"), Far))
		{
			return;
		}
		const FVector Centre(ShowcaseFarCenter, 0.0);
		Test.TestEqual(TEXT("the showcase far land"), LandMesh->GetName(), FPackageName::GetShortName(ShowcaseFarLandPackage));
		Test.TestTrue(TEXT("the meshes have their expected origins and scale"), Ground->GetRelativeTransform().Equals(FTransform::Identity, 0.001)
			&& Land->GetRelativeTransform().Equals(FTransform(Centre), 0.001));

		struct FSample { FVector Point; FVector3f Normal; };
		auto Border = [&](const FMeshDescription& Mesh, const FVector& Offset, const TCHAR* Name)
		{
			TMap<FIntPoint, FSample> Samples;
			const auto Normals = FStaticMeshConstAttributes(Mesh).GetVertexInstanceNormals();
			int32 Open = 0, Bad = 0;
			for (const FEdgeID Edge : Mesh.Edges().GetElementIDs())
			{
				const int32 Faces = Mesh.GetNumEdgeConnectedTriangles(Edge);
				if (Faces == 2)
				{
					continue;
				}
				const auto Vertices = Mesh.GetEdgeVertices(Edge);
				const FVector A = FVector(Mesh.GetVertexPosition(Vertices[0])) + Offset;
				const FVector B = FVector(Mesh.GetVertexPosition(Vertices[1])) + Offset;
				if (FMath::Min((A - Centre).SizeSquared2D(), (B - Centre).SizeSquared2D()) > FMath::Square(7300.0))
				{
					continue; // The distant outside edge.
				}
				++Open;
				Bad += Faces != 1 || !FMath::IsNearlyEqual((B - A).Size2D(), 50.0, 0.01) ? 1 : 0;
				for (const FVertexID Vertex : Vertices)
				{
					const FVector P = FVector(Mesh.GetVertexPosition(Vertex)) + Offset;
					const FIntPoint Key(FMath::RoundToInt32(P.X), FMath::RoundToInt32(P.Y));
					Bad += !FMath::IsNearlyEqual(FVector2D(P - Centre).GetAbsMax(), 4000.0, 0.01) ? 1 : 0;
					for (const FVertexInstanceID Instance : Mesh.GetVertexVertexInstanceIDs(Vertex))
					{
						const FVector3f N = Normals.IsValid() ? Normals[Instance] : FVector3f::ZeroVector;
						const FSample* Seen = Samples.Find(Key);
						Bad += N.Z < 0.9f || (Seen && (!Seen->Point.Equals(P, 0.01) || !Seen->Normal.Equals(N, 0.001f))) ? 1 : 0;
						Samples.Add(Key, FSample{ P, N });
					}
				}
			}
			Test.TestEqual(FString::Printf(TEXT("%s has only the square's open edges nearby"), Name), Open, 640);
			Test.TestEqual(FString::Printf(TEXT("%s has an intact 50 cm border"), Name), Bad, 0);
			Test.TestEqual(FString::Printf(TEXT("%s border vertices"), Name), Samples.Num(), 640);
			return Samples;
		};
		const auto Inside = Border(*Floor, FVector::ZeroVector, TEXT("ground"));
		const auto Outside = Border(*Far, Centre, TEXT("far land"));
		int32 Mismatches = 0;
		for (const auto& Pair : Inside)
		{
			const FSample* Other = Outside.Find(Pair.Key);
			Mismatches += !Other || !Pair.Value.Point.Equals(Other->Point, 0.01) || !Pair.Value.Normal.Equals(Other->Normal, 0.001f) ? 1 : 0;
		}
		Test.TestEqual(TEXT("matching positions and normals across the join"), Mismatches, 0);

		// The first metre is the ramp. Bound the whole triangle wherever its XY box touches the road, even
		// when no vertex is inside. A triangle cannot rise above its highest vertex.
		const FBox2D Road(ShowcaseRoadStart - ShowcaseFarCenter + FVector2D(-ShowcaseRoadWidth * 0.5, 100.0),
			ShowcaseRoadStart - ShowcaseFarCenter + FVector2D(ShowcaseRoadWidth * 0.5, 2500.0));
		double MinUp = 1.0, OuterError = -1.0, MinGap = 1.0e9, MaxGap = -1.0e9;
		for (const FMeshDescription* Mesh : { Floor, Far })
		{
			for (const FTriangleID Face : Mesh->Triangles().GetElementIDs())
			{
				const auto V = Mesh->GetTriangleVertices(Face);
				const FVector A(Mesh->GetVertexPosition(V[0])), B(Mesh->GetVertexPosition(V[1])), C(Mesh->GetVertexPosition(V[2]));
				if (Mesh == Far && FMath::Min3(A.SizeSquared2D(), B.SizeSquared2D(), C.SizeSquared2D()) > FMath::Square(7300.0))
				{
					continue;
				}
				MinUp = FMath::Min(MinUp, FVector::CrossProduct(C - A, B - A).GetSafeNormal().Z);
				if (Mesh == Floor)
				{
					continue;
				}
				FBox2D Bounds(ForceInit);
				for (const FVector& P : { A, B, C })
				{
					Bounds += FVector2D(P);
					// Original rings away from the road. Planet curvature here is under 0.05 cm.
					if (P.Y <= 0.0 && P.SizeSquared2D() >= FMath::Square(6700.0) && P.SizeSquared2D() <= FMath::Square(7300.0))
					{
						const double Expected = SurfaceSetup::GroundHeight(P.X + Centre.X, P.Y + Centre.Y) - 20.0;
						OuterError = FMath::Max(OuterError, FMath::Abs(Expected - P.Z));
					}
				}
				if (Road.Intersect(Bounds))
				{
					MinGap = FMath::Min(MinGap, ShowcaseRoadLevel - FMath::Max3(A.Z, B.Z, C.Z));
					MaxGap = FMath::Max(MaxGap, ShowcaseRoadLevel - FMath::Min3(A.Z, B.Z, C.Z));
				}
			}
		}
		Test.TestTrue(FString::Printf(TEXT("the join faces up without sharp drops (min Z %.3f)"), MinUp), MinUp > 0.8);
		Test.TestTrue(FString::Printf(TEXT("it rejoins the original terrain (max error %.3f cm)"), OuterError), OuterError >= 0.0 && OuterError < 0.25);
		Test.TestTrue(FString::Printf(TEXT("clearance below the road (%.2f to %.2f cm)"), MinGap, MaxGap), MinGap >= 4.0 && MaxGap >= MinGap && MaxGap <= 8.0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWorldShowcaseContentsTest, "DreamWorld.Showcase.Contents", DreamWorld::ShowcaseTests::Flags)
bool FDreamWorldShowcaseContentsTest::RunTest(const FString& Parameters)
{
	using namespace DreamWorld::ShowcaseTests;
	UWorld* World = LoadLevel(DreamWorld::Setup::ShowcaseMapPackage);
	if (!TestNotNull(TEXT("the showcase level (run Setup -WorldShowcase)"), World))
	{
		return false;
	}

	// The short day and the night's aurora.
	const TArray<ADreamSky*> Skies = ActorsOf<ADreamSky>(World);
	if (TestEqual(TEXT("one sky"), Skies.Num(), 1))
	{
		const ADreamSky* Sky = Skies[0];
		TestTrue(TEXT("a short day"), Sky->Clock.DayLengthMinutes > 0.0f && Sky->Clock.DayLengthMinutes <= 15.0f);
		bool bAurora = false;
		for (const FDreamSkyConditionalModifier& Entry : Sky->ConditionalModifiers)
		{
			bAurora |= Entry.Modifier && Entry.Modifier->Settings.bOverride_Aurora && Entry.Modifier->Settings.Aurora > 0.5f
				&& Entry.Condition.bHours && Entry.Condition.StartHour >= 18.0f && Entry.Condition.EndHour <= 6.0f;
		}
		TestTrue(TEXT("an aurora modifier for the night"), bAurora);
		bool bHalo = false;
		for (const FDreamSkyConditionalModifier& Entry : Sky->ConditionalModifiers)
		{
			bHalo |= Entry.Modifier && Entry.Modifier->Settings.bOverride_HighCloudCover && Entry.Modifier->Settings.HighCloudCover
				>= GetDefault<UDreamSkyStyle>()->Halos.HighCoverFull && Entry.Condition.bHours && Entry.Condition.StartHour < 12.0f;
		}
		TestTrue(TEXT("a sheet of high cloud for the morning's halo"), bHalo);
		bool bShine = false;
		for (const FDreamSkyConditionalModifier& Entry : Sky->ConditionalModifiers)
		{
			bShine |= Entry.Modifier && Entry.Modifier->Settings.bOverride_Noctilucent && Entry.Modifier->Settings.Noctilucent > 0.5f
				&& Entry.Condition.bHours && Entry.Condition.StartHour >= 17.0f && Entry.Condition.EndHour <= 21.0f;
		}
		TestTrue(TEXT("noctilucent clouds for the evening's twilight"), bShine);
		bool bStorm = false;
		for (const FDreamSkyConditionalModifier& Entry : Sky->ConditionalModifiers)
		{
			bStorm |= Entry.Modifier && Entry.Modifier->Settings.bOverride_Meteors && Entry.Modifier->Settings.Meteors > 1.0f && Entry.Condition.bHours
				&& Entry.Condition.StartHour >= 20.0f && Entry.Condition.EndHour <= 6.0f;
		}
		TestTrue(TEXT("a meteor storm for the night"), bStorm);
	}

	TestEqual(TEXT("a weather radar screen"), ActorsOf<ADreamWeatherRadarDisplay>(World).Num(), 1);
	TestEqual(TEXT("a screen of the clock and weather widgets"), ActorsOf<ADreamWorldWidgetsDisplay>(World).Num(), 1);
	{
		const TArray<ADreamCloudPaint*> Paints = ActorsOf<ADreamCloudPaint>(World);
		const UDreamCloudPainting* Painting = Paints.Num() == 1 ? Paints[0]->CloudPaint->Paint.Get() : nullptr;
		TestTrue(TEXT("a cloud painting"), Painting && Painting->IsValidPainting());
		// A bank of cloud in the north (12 km out), nothing painted over the set.
		TestTrue(TEXT("cloud painted in the north"), Painting && Painting->Sample(Paints[0]->CloudPaint->WorldToUV(FVector(1200000.0, 0.0, 0.0))).Y > 0.5f);
		TestTrue(TEXT("nothing painted over the set"), Painting && Painting->Sample(Paints[0]->CloudPaint->WorldToUV(FVector::ZeroVector)).Y < 0.01f);
	}

	// The day's weather in order, a cycle of a day.
	const TArray<ADreamWeather*> Weathers = ActorsOf<ADreamWeather>(World);
	const UDreamWeatherSelector_Sequence* Schedule = Weathers.Num() == 1 ? Cast<UDreamWeatherSelector_Sequence>(Weathers[0]->Selector) : nullptr;
	if (TestNotNull(TEXT("a weather schedule"), Schedule))
	{
		const TCHAR* Expected[] = { TEXT("WP_Clear"), TEXT("WP_Cloudy"), TEXT("WP_Rain"), TEXT("WP_Storm"), TEXT("WP_Overcast"), TEXT("WP_Snow"), TEXT("WP_Dust"), TEXT("WP_Clear") };
		if (TestEqual(TEXT("eight steps"), Schedule->Entries.Num(), int32(UE_ARRAY_COUNT(Expected))))
		{
			float Hours = 0.0f;
			for (int32 i = 0; i < Schedule->Entries.Num(); ++i)
			{
				const UDreamWeatherPreset* Preset = Schedule->Entries[i].Preset;
				TestEqual(*FString::Printf(TEXT("step %d"), i), Preset ? Preset->GetName() : FString(), FString(Expected[i]));
				Hours += Schedule->Entries[i].Hours;
			}
			TestEqual(TEXT("a cycle of 24 hours"), Hours, 24.0f, 0.01f);
		}
	}

	// The set.
	TestTrue(TEXT("a hut with walls, a doorway and a window"), CountLabelled(World, TEXT("Hut_Wall")) >= 6 && CountLabelled(World, TEXT("Hut_WindowPane")) == 1);

	// Enough light inside to see by: a wide window, and a dim warm lamp under the roof.
	for (AStaticMeshActor* Actor : ActorsOf<AStaticMeshActor>(World))
	{
		if (Actor->GetActorLabel().StartsWith(TEXT("Hut_WindowPane")))
		{
			const FVector Size = Actor->GetActorScale3D();   // of a 1 m cube: across, through, up
			TestTrue(*FString::Printf(TEXT("a wide window (%.1f m2)"), Size.X * Size.Z), Size.X * Size.Z >= 3.0);
		}
	}
	int32 Lamps = 0;
	for (APointLight* Lamp : ActorsOf<APointLight>(World))
	{
		const UPointLightComponent* Light = Cast<UPointLightComponent>(Lamp->GetLightComponent());
		const FVector At = Lamp->GetActorLocation();
		if (!Light || !Lamp->GetActorLabel().StartsWith(TEXT("Hut_Lamp")))
		{
			continue;
		}
		++Lamps;
		TestTrue(TEXT("the lamp is inside the hut, under its roof"), FMath::Abs(At.X - 2450.0) < 280.0 && FMath::Abs(At.Y - 700.0) < 280.0 && At.Z < 300.0);
		TestTrue(TEXT("the lamp is warm"), Light->bUseTemperature && Light->Temperature < 3500.0f);
		TestTrue(TEXT("the lamp is dim"), Light->IntensityUnits == ELightUnits::Candelas && Light->Intensity > 0.0f && Light->Intensity <= 50.0f);
	}
	TestEqual(TEXT("one lamp in the hut"), Lamps, 1);
	// The porch's lantern: a cone of lit air in a fog, so it scatters in the volumetric fog, and casts no shadow.
	int32 Lanterns = 0;
	for (ASpotLight* Lantern : ActorsOf<ASpotLight>(World))
	{
		const USpotLightComponent* Light = Cast<USpotLightComponent>(Lantern->GetLightComponent());
		if (!Light || !Lantern->GetActorLabel().StartsWith(TEXT("Porch_Lantern")))
		{
			continue;
		}
		++Lanterns;
		const FVector At = Lantern->GetActorLocation();
		TestTrue(TEXT("the lantern is under the porch roof"), FMath::Abs(At.X - 1960.0) < 200.0 && FMath::Abs(At.Y - 700.0) < 250.0 && At.Z > 150.0 && At.Z < 260.0);
		TestTrue(TEXT("shining down"), Light->GetDirection().Z < -0.99);
		TestTrue(TEXT("it scatters in the fog"), Light->VolumetricScatteringIntensity > 0.0f);
		TestFalse(TEXT("unshadowed"), Light->CastShadows != 0);
	}
	TestEqual(TEXT("one lantern on the porch"), Lanterns, 1);
	TestTrue(TEXT("roofs the rain knows (hut, porch)"), CountTagged(World, FDreamWeatherFallPaths::RoofTag) >= 2);
	TestEqual(TEXT("a porch roof capture box"), ActorsOf<ADreamSurfaceRoofCapture>(World).Num(), 1);
	TestEqual(TEXT("a fog bank"), ActorsOf<ADreamFogBank>(World).Num(), 1);
	TestEqual(TEXT("wind fog"), ActorsOf<ADreamWindFog>(World).Num(), 1);
	const TArray<ADreamSurfaceWalker*> Walkers = ActorsOf<ADreamSurfaceWalker>(World);
	if (TestEqual(TEXT("a walker"), Walkers.Num(), 1))
	{
		const ADreamSurfaceWalker* Walker = Walkers[0];
		TestNotNull(TEXT("with a body"), Walker->Body->GetStaticMesh().Get());
		TestTrue(TEXT("whose feet press prints and stir the puddles"), Walker->LeftFoot->bAffectsPuddles && Walker->RightFoot->bAffectsSnowAndDust);
		TestTrue(TEXT("going round the square"), FVector2D::Distance(Walker->Center, FVector2D(1300.0, 400.0)) < 200.0 && Walker->Radii.GetMin() > 200.0);
	}
	TestTrue(TEXT("a pond and a window in the open"), CountLabelled(World, TEXT("Pond")) == 1 && CountLabelled(World, TEXT("Window_Pane")) == 1);
	// Dispersion: the window's drops split what is seen through them, clear ice (icicles, a block) and a toon block.
	int32 Icicles = 0, IceBlocks = 0, ToonIce = 0;
	for (AStaticMeshActor* Actor : ActorsOf<AStaticMeshActor>(World))
	{
		const FString Label = Actor->GetActorLabel();
		const UMaterialInterface* Material = Actor->GetStaticMeshComponent()->GetMaterial(0);
		const FString MaterialName = Material ? Material->GetName() : FString();
		Icicles += Label.StartsWith(TEXT("Ice_Icicle")) && MaterialName == TEXT("M_DreamIceDemo") ? 1 : 0;
		IceBlocks += Label.StartsWith(TEXT("Ice_Block")) && MaterialName == TEXT("M_DreamIceDemo") ? 1 : 0;
		ToonIce += Label.StartsWith(TEXT("ToonIce")) && MaterialName == TEXT("MI_DreamIceToonDemo") ? 1 : 0;
		if (Label.StartsWith(TEXT("Window_Pane")))
		{
			TestEqual(TEXT("the window in the open shows its drops' dispersion"), MaterialName, FString(TEXT("MI_DreamGlassDispersionDemo")));
		}
	}
	TestTrue(TEXT("icicles of clear ice"), Icicles >= 5);
	TestEqual(TEXT("a block of clear ice"), IceBlocks, 1);
	TestEqual(TEXT("a block of toon ice"), ToonIce, 1);
	// Caustics in colour: the ice block and a glass ball throw them in the sun.
	int32 Casters = 0;
	for (AStaticMeshActor* Actor : ActorsOf<AStaticMeshActor>(World))
	{
		Casters += Actor->FindComponentByClass<UDreamCausticCasterComponent>() != nullptr ? 1 : 0;
	}
	TestEqual(TEXT("two caustic casters (the ice block, a glass ball)"), Casters, 2);
	TestTrue(TEXT("a grove of leaves"), CountTagged(World, FDreamWeatherFallPaths::LeavesTag) >= 3);

	bool bSnowField = false;
	ADreamWeatherStorm* Storm = nullptr;
	for (ADreamWeatherZone* Zone : ActorsOf<ADreamWeatherZone>(World))
	{
		if (ADreamWeatherStorm* AsStorm = Cast<ADreamWeatherStorm>(Zone))
		{
			Storm = AsStorm;
			continue;
		}
		bSnowField |= Zone->Zone->Shape == EDreamWeatherZoneShape::Polygon && Zone->Zone->Points.Num() >= 8
			&& Zone->Zone->Channels.FindRef(DreamWeather::Tags::Channel_SnowRatio) > 0.5f;
	}
	TestTrue(TEXT("an irregular snow field"), bSnowField);
	bool bHailField = false;
	for (ADreamWeatherZone* Zone : ActorsOf<ADreamWeatherZone>(World))
	{
		bHailField |= Zone->Zone->Channels.FindRef(DreamWeather::Tags::Channel_Hail) > 0.5f;
	}
	TestTrue(TEXT("a patch where it hails"), bHailField);
	TestTrue(TEXT("a storm that drifts through"), Storm && Storm->Zone->Motion.bEnabled && Storm->Zone->Motion.StartSeconds >= 0.0);

	bool bCampfire = false;
	for (ADreamTemperatureVolume* Volume : ActorsOf<ADreamTemperatureVolume>(World))
	{
		bCampfire |= Volume->Volume->Temperature > 10.0f;
	}
	TestTrue(TEXT("a campfire's warm air"), bCampfire);

	int32 Crates = 0;
	for (AStaticMeshActor* Actor : ActorsOf<AStaticMeshActor>(World))
	{
		Crates += Actor->FindComponentByClass<UDreamWindForceComponent>() && Actor->GetStaticMeshComponent()->BodyInstance.bSimulatePhysics ? 1 : 0;
	}
	TestTrue(TEXT("crates the wind pushes"), Crates >= 3);
	// The crates stay on the ground: it has collision a simulated body meets (its triangles), and each starts above it.
	bool bGround = false;
	const UStaticMeshComponent* GroundSurface = nullptr;
	for (AStaticMeshActor* Actor : ActorsOf<AStaticMeshActor>(World))
	{
		UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
		if (Actor->GetActorLabel() == TEXT("Ground"))
		{
			const UStaticMesh* Mesh = Component->GetStaticMesh();
			GroundSurface = Component;
			const UBodySetup* Body = Mesh ? Mesh->GetBodySetup() : nullptr;
			bGround = Body && (Body->CollisionTraceFlag == CTF_UseComplexAsSimple || Body->AggGeom.GetElementCount() > 0)
				&& Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision && Component->GetCollisionEnabled() != ECollisionEnabled::QueryOnly;
		}
		else if (Actor->FindComponentByClass<UDreamWindForceComponent>() && Component->BodyInstance.bSimulatePhysics)
		{
			// (From what is saved: the level is loaded, not played, so its components are not registered.)
			const FBox Box = Component->CalcBounds(FTransform(Component->GetRelativeRotation(), Component->GetRelativeLocation(), Component->GetRelativeScale3D())).GetBox();
			double Highest = -1.0e9;
			for (const FVector2D Corner : { FVector2D(Box.Min), FVector2D(Box.Max), FVector2D(Box.Min.X, Box.Max.Y), FVector2D(Box.Max.X, Box.Min.Y) })
			{
				Highest = FMath::Max(Highest, DreamWorld::SurfaceSetup::GroundHeight(Corner.X, Corner.Y));
			}
			TestTrue(*FString::Printf(TEXT("%s starts above the ground (bottom %.1f cm, ground up to %.1f cm)"), *Actor->GetActorLabel(), Box.Min.Z, Highest),
				Box.Min.Z >= Highest - 0.5);
		}
	}
	TestTrue(TEXT("the ground has collision the crates fall onto"), bGround);
	const TArray<ADreamWindGlobal*> Winds = ActorsOf<ADreamWindGlobal>(World);
	if (TestTrue(TEXT("wind with the level's heights baked"), Winds.Num() == 1 && Winds[0]->TerrainMap && Winds[0]->TerrainMap->IsValidMap()))
	{
		// The bake saw the set's collision: the hut's roof (its top near 320 cm) is in the heights, the square beside it is low.
		const UDreamWindTerrainMap* Map = Winds[0]->TerrainMap;
		auto HeightAt = [Map](double X, double Y) { return double(Map->Sample(FVector2D(X, Y)).W) + Map->HeightRange.X; };
		TestTrue(*FString::Printf(TEXT("the hut's roof in the heights (%.0f cm)"), HeightAt(2450.0, 700.0)), HeightAt(2450.0, 700.0) > 280.0);
		TestTrue(*FString::Printf(TEXT("the square low (%.0f cm)"), HeightAt(1100.0, 300.0)), HeightAt(1100.0, 300.0) < 50.0);
	}

	// The crowns in a muted green, not a toon colour.
	for (AStaticMeshActor* Actor : ActorsOf<AStaticMeshActor>(World))
	{
		if (Actor->Tags.Contains(FDreamWeatherFallPaths::LeavesTag))
		{
			const UMaterialInterface* Material = Actor->GetStaticMeshComponent()->GetMaterial(0);
			TestEqual(TEXT("a crown's material"), Material ? Material->GetName() : FString(), FString(TEXT("MI_DreamSurfaceLeaves")));
		}
	}

	// The pond's rim lies just inside the bank's waterline all round: under water at the rim, above it a little further out.
	for (AStaticMeshActor* Actor : ActorsOf<AStaticMeshActor>(World))
	{
		if (!Actor->GetActorLabel().StartsWith(TEXT("Pond")))
		{
			continue;
		}
		const UStaticMesh* Mesh = Actor->GetStaticMeshComponent()->GetStaticMesh();
		const FMeshDescription* Description = Mesh ? Mesh->GetMeshDescription(0) : nullptr;
		if (!TestNotNull(TEXT("the pond's own mesh"), Description))
		{
			break;
		}
		TestTrue(TEXT("the pond's level"), FMath::IsNearlyEqual(Actor->GetActorLocation().Z, DreamWorld::Setup::ShowcasePondLevel, 0.1));
		FStaticMeshConstAttributes Attributes(*Description);
		const TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
		int32 Rim = 0, Under = 0;
		for (const FVertexID Vertex : Description->Vertices().GetElementIDs())
		{
			const FVector2D Local(Positions[Vertex].X, Positions[Vertex].Y);
			if (Local.Size() < 1.0)
			{
				continue;
			}
			const FVector2D At = FVector2D(Actor->GetActorLocation()) + Local;
			++Rim;
			// Under the bank, above the pond's brim: the risen water still meets the bank all round.
			Under += DreamWorld::SurfaceSetup::GroundHeight(At.X, At.Y) >= DreamWorld::Setup::ShowcasePondLevel + DreamWorld::Setup::ShowcasePondRise ? 1 : 0;
		}
		TestTrue(*FString::Printf(TEXT("a round rim (%d sides)"), Rim), Rim >= 96);
		TestEqual(TEXT("the rim under the bank, above the brim, all round"), Under, Rim);
		const UDreamWaterBodyComponent* Body = Actor->FindComponentByClass<UDreamWaterBodyComponent>();
		if (TestNotNull(TEXT("the pond's water body"), Body))
		{
			TestTrue(TEXT("its mesh rides on its level"), Body->bMoveOwner);
			TestNearlyEqual(TEXT("its brim"), Body->Rules.MaxRise, float(DreamWorld::Setup::ShowcasePondRise), 0.01f);
		}
	}

	// The far land meets the ground and reaches the horizon, with no collision.
	int32 FarLands = 0;
	for (AStaticMeshActor* Actor : ActorsOf<AStaticMeshActor>(World))
	{
		if (!Actor->GetActorLabel().StartsWith(TEXT("FarLand")))
		{
			continue;
		}
		++FarLands;
		const UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
		CheckTerrainSeam(*this, GroundSurface, Component);
		const FBox Bounds = Component->GetStaticMesh() ? Component->GetStaticMesh()->GetBoundingBox() : FBox(ForceInit);
		TestTrue(*FString::Printf(TEXT("the far land reaches the horizon (%.0f km)"), Bounds.GetExtent().X / 1.0e5), Bounds.GetExtent().X > 3.0e6);
		TestTrue(*FString::Printf(TEXT("its peaks stand 1-2.5 km high (%.2f km)"), Bounds.Max.Z / 1.0e5), Bounds.Max.Z > 1.0e5 && Bounds.Max.Z < 2.5e5);
		TestTrue(TEXT("it has no collision"), Component->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
		TestTrue(TEXT("it wears the terrain's surface material (snow lies on it)"), Component->GetMaterial(0) && Component->GetMaterial(0)->GetName().Contains(TEXT("Terrain")));
	}
	TestEqual(TEXT("one far land"), FarLands, 1);
	TestEqual(TEXT("no sequence playing in the day level"), ActorsOf<ALevelSequenceActor>(World).Num(), 0);

	// The tornado in the afternoon's storm: one spawner's, no dust devils of its, half way through its life at the hour the
	// tours shoot it at (its stages' hours are the tours' too), crossing 2.5 km east of the hut.
	const TArray<ADreamWindVortexSpawner*> Spawners = ActorsOf<ADreamWindVortexSpawner>(World);
	const TArray<ADreamSky*> Clocks = ActorsOf<ADreamSky>(World);
	if (TestEqual(TEXT("one whirlwind spawner"), Spawners.Num(), 1) && Clocks.Num() == 1)
	{
		const ADreamWindVortexSpawner* Spawner = Spawners[0];
		TestTrue(TEXT("tornadoes only"), Spawner->DustDevilChance == FVector4f(0.0f, 0.0f, 0.0f, 0.0f));
		const double DayStart = DreamWorld::Celestial::FromDateTime(FDateTime(2026, 1, 20));
		const double Mid = DayStart + DreamWorld::Setup::ShowcaseTornadoMidHour * 3600.0;
		FDreamVortexPlan Plan;
		if (TestTrue(TEXT("a tornado on the showcase's day"), Spawner->PlanSlot(Clocks[0]->Clock.Seed, DreamWorld::Celestial::DayIndex(DayStart), Plan)
			&& Plan.Kind == EDreamVortexKind::Tornado))
		{
			const double U = (Mid - Plan.StartSeconds) / double(Plan.LifetimeSeconds);
			TestTrue(*FString::Printf(TEXT("half way through its life at the storm's hour (%.3f)"), U), FMath::Abs(U - 0.5) < 0.03);
			TestNearlyEqual(TEXT("its life"), Plan.LifetimeSeconds, DreamWorld::Setup::ShowcaseTornadoMinutes * 60.0f, 0.5f);
			TestTrue(TEXT("in the storm (13-15)"), DreamWorld::Celestial::HoursOfDay(Plan.StartSeconds) >= 13.0
				&& DreamWorld::Celestial::HoursOfDay(Plan.EndSeconds()) < 15.0);
			TestTrue(TEXT("crossing 2.5 km east of the hut"), FVector2D::Distance(Plan.FootAt(Mid), DreamWorld::Setup::ShowcaseTornadoPass) < 25000.0);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWorldShowcaseDuskTest, "DreamWorld.Showcase.DuskSequence", DreamWorld::ShowcaseTests::Flags)
bool FDreamWorldShowcaseDuskTest::RunTest(const FString& Parameters)
{
	using namespace DreamWorld::ShowcaseTests;
	UWorld* World = LoadLevel(DreamWorld::Setup::ShowcaseDuskMapPackage);
	if (!TestNotNull(TEXT("the dusk level (run Setup -WorldShowcase)"), World))
	{
		return false;
	}
	const TArray<ALevelSequenceActor*> Players = ActorsOf<ALevelSequenceActor>(World);
	if (!TestEqual(TEXT("one sequence player"), Players.Num(), 1))
	{
		return false;
	}
	const ALevelSequenceActor* Player = Players[0];
	TestTrue(TEXT("it plays at once, in cinematic mode"), Player->PlaybackSettings.bAutoPlay && Player->PlaybackSettings.bDisableMovementInput
		&& Player->PlaybackSettings.bHideHud);
	const ULevelSequence* Sequence = Cast<ULevelSequence>(Player->GetSequence());
	const UMovieScene* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!TestNotNull(TEXT("its sequence"), Scene))
	{
		return false;
	}
	const UDreamWorldTimeTrack* TimeTrack = Scene->FindTrack<UDreamWorldTimeTrack>();
	const UDreamWeatherTrack* WeatherTrack = Scene->FindTrack<UDreamWeatherTrack>();
	if (TestNotNull(TEXT("a time track"), TimeTrack) && TestEqual(TEXT("one time section"), TimeTrack->GetAllSections().Num(), 1))
	{
		const UDreamWorldTimeSection* Time = Cast<UDreamWorldTimeSection>(TimeTrack->GetAllSections()[0]);
		const TArrayView<const FMovieSceneFloatValue> Keys = Time ? Time->Hours.GetValues() : TArrayView<const FMovieSceneFloatValue>();
		TestTrue(TEXT("from dusk to night"), Keys.Num() == 2 && FMath::IsNearlyEqual(Keys[0].Value, 17.0f) && FMath::IsNearlyEqual(Keys[1].Value, 23.0f));
	}
	if (TestNotNull(TEXT("a weather track"), WeatherTrack) && TestEqual(TEXT("two weather sections"), WeatherTrack->GetAllSections().Num(), 2))
	{
		TArray<FString> Presets;
		for (UMovieSceneSection* Section : WeatherTrack->GetAllSections())
		{
			const UDreamWeatherPresetSection* AsPreset = Cast<UDreamWeatherPresetSection>(Section);
			Presets.Add(AsPreset && AsPreset->Preset ? AsPreset->Preset->GetName() : FString());
		}
		TestTrue(TEXT("clear, then rain"), Presets.Contains(TEXT("WP_Clear")) && Presets.Contains(TEXT("WP_Rain")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWorldShowcaseMomentSamplesTest, "DreamWorld.Showcase.MomentSamples", DreamWorld::ShowcaseTests::Flags)
bool FDreamWorldShowcaseMomentSamplesTest::RunTest(const FString& Parameters)
{
	using namespace DreamWorld::Setup;
	// The assets as Setup -MomentSamples writes them.
	for (int32 Which = 0; Which < int32(EMomentSample::Num); ++Which)
	{
		const FString Path = FString::Printf(TEXT("%s.%s"), MomentSamplePackages[Which], *FPackageName::GetShortName(MomentSamplePackages[Which]));
		const UDreamSkyModifier* Asset = LoadObject<UDreamSkyModifier>(nullptr, *Path);
		if (!TestNotNull(FString::Printf(TEXT("%s written"), MomentSamplePackages[Which]), Asset))
		{
			continue;
		}
		UDreamSkyModifier* Fresh = NewObject<UDreamSkyModifier>(GetTransientPackage());
		FillMomentSample(*Fresh, EMomentSample(Which));
		// (Field by field as text, as the asset keeps them: a curve's runtime handles differ once loaded.)
		for (TFieldIterator<FProperty> It(UDreamSkyModifier::StaticClass()); It; ++It)
		{
			if (!It->HasAnyPropertyFlags(CPF_Edit))
			{
				continue;
			}
			FString Was, Is;
			It->ExportText_InContainer(0, Was, Asset, Asset, nullptr, PPF_None);
			It->ExportText_InContainer(0, Is, Fresh, Fresh, nullptr, PPF_None);
			TestEqual(FString::Printf(TEXT("%s: %s as the sample has it"), MomentSamplePackages[Which], *It->GetName()), Was, Is);
		}
	}

	// Each played in a world of its own, at noon on midsummer's day with the clock running.
	struct FMomentWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamSkySubsystem* Sky = nullptr;
		FMomentWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
			Sky = World ? World->GetSubsystem<UDreamSkySubsystem>() : nullptr;
			if (!Clock || !Sky)
			{
				return;
			}
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			World->SpawnActor<ADreamSky>(Spawn);
			FDreamWorldClockConfig Config;
			Config.StartTime = FDateTime(2026, 6, 21, 12, 0, 0);
			Config.bAnimate = true;
			Config.DayLengthMinutes = 24.0f;
			Clock->ApplyClockConfig(Config, true);
			Clock->ReportView(FVector(0, 0, 170), FRotator(0, 90, 0), true);
			Clock->Tick(0.016f);
		}
		~FMomentWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
		void Run(float Seconds)
		{
			for (float Left = Seconds; Left > 0.0f; Left -= 0.1f)
			{
				Clock->Tick(0.1f);
			}
		}
	};
	auto Sample = [](EMomentSample Which)
	{
		UDreamSkyModifier* Moment = NewObject<UDreamSkyModifier>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UDreamSkyModifier::StaticClass(), TEXT("Sample")));
		FillMomentSample(*Moment, Which);
		return Moment;
	};

	{
		// The rainbow: artistic once faded in; gone by itself after its eight seconds and its fade.
		FMomentWorld W;
		if (!TestTrue(TEXT("rainbow: world"), W.Clock && W.Sky))
		{
			return false;
		}
		const FDreamSkyDirecting Before = W.Sky->GetDirected(EDreamSkyDirected::Rainbow);
		W.Sky->PlayMoment(Sample(EMomentSample::QuestRainbow));
		W.Run(3.0f);
		const FDreamSkyDirecting Bow = W.Sky->GetDirected(EDreamSkyDirected::Rainbow);
		TestTrue(TEXT("rainbow: in the artistic tier"), Bow.Mode == EDreamSkyEffectMode::Art);
		TestEqual(TEXT("rainbow: in the stack"), W.Sky->GetModifierStack().Num(), 1);
		W.Run(13.0f);
		TestEqual(TEXT("rainbow: gone by itself"), W.Sky->GetModifierStack().Num(), 0);
		TestTrue(TEXT("rainbow: as the style has it again"), W.Sky->GetDirected(EDreamSkyDirected::Rainbow).Mode == Before.Mode);
	}
	{
		// The memory: every layer toon once the dissolve is through, back as the style has them once let go.
		FMomentWorld W;
		if (!TestTrue(TEXT("memory: world"), W.Clock && W.Sky))
		{
			return false;
		}
		UDreamSkyModifier* Memory = Sample(EMomentSample::Memory);
		W.Sky->PlayMoment(Memory);
		W.Run(1.5f);
		TestTrue(TEXT("memory: dissolving half way into its fade"), W.Sky->GetLayerLookMix() < 1.0f);
		W.Run(3.0f);
		TestEqual(TEXT("memory: the dissolve through"), W.Sky->GetLayerLookMix(), 1.0f);
		for (int32 Layer = 0; Layer < int32(EDreamSkyLayer::Num); ++Layer)
		{
			const EDreamSkyLayerLook Expected = EDreamSkyLayer(Layer) == EDreamSkyLayer::Optics ? EDreamSkyLayerLook::AsStyle : EDreamSkyLayerLook::Toon;
			TestEqual(FString::Printf(TEXT("memory look for layer %d"), Layer), W.Sky->GetLayerLook(EDreamSkyLayer(Layer)), Expected);
		}
		W.Sky->RemoveModifier(Memory);
		W.Run(6.0f);
		for (int32 Layer = 0; Layer < int32(EDreamSkyLayer::Num); ++Layer)
		{
			TestTrue(FString::Printf(TEXT("memory: layer %d as the style has it again"), Layer), W.Sky->GetLayerLook(EDreamSkyLayer(Layer)) == EDreamSkyLayerLook::AsStyle);
		}
	}
	{
		// The boss: the sun held ahead of the view and the clock stopped while it does; both let go with the moment.
		FMomentWorld W;
		if (!TestTrue(TEXT("boss: world"), W.Clock && W.Sky))
		{
			return false;
		}
		UDreamSkyModifier* Boss = Sample(EMomentSample::BossEclipse);
		W.Sky->PlayMoment(Boss);
		W.Run(5.0f);
		TestTrue(TEXT("boss: the sun held"), W.Clock->GetSunPin().IsSet());
		TestTrue(TEXT("boss: the clock stopped"), W.Clock->IsPaused());
		TestEqual(TEXT("boss: the eclipse directed, its conditions waived"), W.Sky->GetDirected(EDreamSkyDirected::Eclipse).Waive, 1.0f);
		W.Sky->RemoveModifier(Boss);
		W.Run(6.0f);
		TestFalse(TEXT("boss: the sun let go"), W.Clock->GetSunPin().IsSet());
		TestFalse(TEXT("boss: the clock running"), W.Clock->IsPaused());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
