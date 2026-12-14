// Copyright DreamMoon. All Rights Reserved.

#include "DreamWorldShowcaseSetup.h"
#include "DreamDynamicWorldModule.h"
#include "DreamSky.h"
#include "DreamSkyConditions.h"
#include "DreamSkyModifier.h"
#include "DreamSkyStyle.h"
#include "DreamSurfaceMask.h"
#include "DreamSurfaceRoofCapture.h"
#include "DreamSurfaceDripLine.h"
#include "DreamSurfaceSetup.h"
#include "DreamSurfaceCaustics.h"
#include "DreamSurfaceVehicleGlass.h"
#include "DreamSurfaceWalker.h"
#include "DreamWeather.h"
#include "DreamWeatherFallPaths.h"
#include "DreamTerrainFog.h"
#include "DreamWaterBody.h"
#include "DreamWeatherFog.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWeatherTemperature.h"
#include "DreamWeatherZone.h"
#include "DreamWindEditorLibrary.h"
#include "DreamWindForceComponent.h"
#include "DreamWindGlobalActor.h"
#include "DreamWindPassThroughComponent.h"
#include "DreamWindTestMap.h"
#include "DreamWindVortex.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldInterior.h"
#include "DreamWorldTracks.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/PointLight.h"
#include "Engine/SpotLight.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceConstant.h"
#include "EngineUtils.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "DreamWeatherCloudPaint.h"
#include "DreamWeatherRadar.h"
#include "DreamWorldWidgets.h"
#include "GameFramework/PlayerStart.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "Materials/MaterialInterface.h"
#include "MovieScene.h"
#include "MovieSceneMetaData.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

namespace DreamWorld::ShowcaseSetup
{
	/** The showcase's day: in January, so the snow settles; the weather cycle starts at midnight. */
	const FDateTime Day(2026, 1, 20, 0, 0, 0);

	UDreamWeatherPreset* Preset(const TCHAR* Name)
	{
		return LoadObject<UDreamWeatherPreset>(nullptr, *FString::Printf(TEXT("/DreamDynamicWorld/Weather/Presets/%s.%s"), Name, Name));
	}

	/** An asset object made afresh in its own package (what is there is replaced). */
	template <typename T>
	T* FreshAsset(const TCHAR* PackagePath)
	{
		UPackage* Package = SurfaceSetup::FreshPackage(PackagePath);
		T* Asset = NewObject<T>(Package, *FPackageName::GetShortName(PackagePath), RF_Public | RF_Standalone);
		FAssetRegistryModule::AssetCreated(Asset);
		return Asset;
	}

	/**
	 * The hand-painted cloud cover's demo: a bank of cloud painted along the north, 9-17 km out, over a 40 km square
	 * round the set. It only ever adds cloud (and only where nothing else rains), so the weathers shown over the set
	 * stay as they are.
	 */
	UDreamCloudPainting* EnsureCloudPaint()
	{
		UDreamCloudPainting* Paint = FreshAsset<UDreamCloudPainting>(Setup::ShowcaseCloudPaintPackage);
		Paint->Initialize(256);
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			for (int32 i = 0; i <= 60; ++i)
			{
				const double T = i / 60.0;
				const FVector2D UV(0.8 + 0.035 * FMath::Sin(T * 9.0 + Pass) + 0.012 * Pass, FMath::Lerp(0.16, 0.84, T));
				Paint->PaintAt(UV, 0.065f - 0.012f * Pass, 1.0f, 0.45f);
			}
		}
		// A few loose heaps ahead of the bank.
		const FVector2D Heaps[] = { FVector2D(0.7, 0.3), FVector2D(0.68, 0.55), FVector2D(0.72, 0.74) };
		for (const FVector2D& UV : Heaps)
		{
			Paint->PaintAt(UV, 0.03f, 1.0f, 0.8f);
		}
		return SurfaceSetup::SaveAsset(Paint) ? Paint : nullptr;
	}

	/** A sheet of high ice cloud: the halo and the sun dogs round a low sun. */
	UDreamSkyModifier* EnsureHalo()
	{
		UDreamSkyModifier* Halo = FreshAsset<UDreamSkyModifier>(Setup::ShowcaseHaloPackage);
		Halo->Settings.bOverride_HighCloudCover = true;
		Halo->Settings.HighCloudCover = 0.9f;
		Halo->FadeInSeconds = 6.0f;
		Halo->FadeOutSeconds = 6.0f;
		return SurfaceSetup::SaveAsset(Halo) ? Halo : nullptr;
	}

	/** Noctilucent clouds whatever the place and the season (they still show only in the deep twilight). */
	UDreamSkyModifier* EnsureNoctilucent()
	{
		UDreamSkyModifier* Shine = FreshAsset<UDreamSkyModifier>(Setup::ShowcaseNoctilucentPackage);
		Shine->Settings.bOverride_Noctilucent = true;
		Shine->Settings.Noctilucent = 1.0f;
		Shine->FadeInSeconds = 6.0f;
		Shine->FadeOutSeconds = 6.0f;
		return SurfaceSetup::SaveAsset(Shine) ? Shine : nullptr;
	}

	/** A meteor storm for the night (the date's own shower, or the sporadic ones, ten times over). */
	UDreamSkyModifier* EnsureMeteors()
	{
		UDreamSkyModifier* Storm = FreshAsset<UDreamSkyModifier>(Setup::ShowcaseMeteorsPackage);
		Storm->Settings.bOverride_Meteors = true;
		Storm->Settings.Meteors = 10.0f;
		Storm->FadeInSeconds = 6.0f;
		Storm->FadeOutSeconds = 6.0f;
		return SurfaceSetup::SaveAsset(Storm) ? Storm : nullptr;
	}

	/** The night's aurora: a sky modifier that lights it fully (the sky shows it only once it is dark). */
	UDreamSkyModifier* EnsureAurora()
	{
		UDreamSkyModifier* Aurora = FreshAsset<UDreamSkyModifier>(Setup::ShowcaseAuroraPackage);
		Aurora->Settings.bOverride_Aurora = true;
		Aurora->Settings.Aurora = 1.0f;
		Aurora->FadeInSeconds = 6.0f;
		Aurora->FadeOutSeconds = 6.0f;
		return SurfaceSetup::SaveAsset(Aurora) ? Aurora : nullptr;
	}

	/**
	 * Dusk into night as the clear sky turns to rain, twenty seconds: the time track from five in the afternoon to eleven
	 * at night, the weather track clear for the first eight seconds, then rain eased in over four.
	 */
	ULevelSequence* EnsureDuskSequence()
	{
		ULevelSequence* Sequence = FreshAsset<ULevelSequence>(Setup::ShowcaseDuskSequencePackage);
		Sequence->Initialize();
		// Initialize stamps the machine's user name as author; the shipped asset should not carry it.
		Sequence->RemoveMetaData<UMovieSceneMetaData>();
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameRate Tick = Scene->GetTickResolution();
		auto At = [&Tick](double Seconds) { return (Seconds * Tick).FloorToFrame(); };
		const FFrameNumber End = At(20.0);
		Scene->SetPlaybackRange(TRange<FFrameNumber>(0, End));

		UDreamWorldTimeTrack* TimeTrack = Scene->AddTrack<UDreamWorldTimeTrack>();
		UDreamWorldTimeSection* Time = Cast<UDreamWorldTimeSection>(TimeTrack->CreateNewSection());
		Time->SetRange(TRange<FFrameNumber>(0, End));
		Time->Hours.AddLinearKey(0, 17.0f);
		Time->Hours.AddLinearKey(End, 23.0f);
		TimeTrack->AddSection(*Time);

		UDreamWeatherTrack* WeatherTrack = Scene->AddTrack<UDreamWeatherTrack>();
		UDreamWeatherPresetSection* Clear = Cast<UDreamWeatherPresetSection>(WeatherTrack->CreateNewSection());
		Clear->Preset = Preset(TEXT("WP_Clear"));
		Clear->SetRange(TRange<FFrameNumber>(0, At(12.0)));
		WeatherTrack->AddSection(*Clear);
		UDreamWeatherPresetSection* Rain = Cast<UDreamWeatherPresetSection>(WeatherTrack->CreateNewSection());
		Rain->Preset = Preset(TEXT("WP_Rain"));
		Rain->SetRange(TRange<FFrameNumber>(At(8.0), End));
		Rain->Easing.bManualEaseIn = true;
		Rain->Easing.ManualEaseInDuration = At(4.0).Value;
		Rain->SetRowIndex(1);
		WeatherTrack->AddSection(*Rain);
		return SurfaceSetup::SaveAsset(Sequence) ? Sequence : nullptr;
	}

	/**
	 * The pond's water: a disc whose rim lies under the bank, on the line where the ground (SurfaceSetup's height) stands
	 * ShowcasePondReach above the pond's usual level -- above its brim, so the water, raised by the rain, still meets the
	 * bank and its shore moves out over the hollow's sides (and at the usual level the bank hides what lies beyond the
	 * waterline). The rim is found along each ray from the middle, so the outline is as round or as long as the hollow
	 * is. Centred on the pond's middle, at its level.
	 */
	UStaticMesh* EnsurePond()
	{
		constexpr int32 Sides = 128;
		const FVector2D Center = Setup::ShowcasePondCenter;
		const double Level = Setup::ShowcasePondLevel + Setup::ShowcasePondReach;
		auto Above = [&](const FVector2D& Dir, double R) { const FVector2D P = Center + Dir * R; return SurfaceSetup::GroundHeight(P.X, P.Y) >= Level; };
		TArray<FVector2D> Rim;
		double Reach = 0.0;
		for (int32 i = 0; i < Sides; ++i)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * i / Sides;
			const FVector2D Dir(FMath::Cos(Angle), FMath::Sin(Angle));
			double Out = 10.0;
			while (Out < 9000.0 && !Above(Dir, Out))
			{
				Out += 10.0;
			}
			double In = Out - 10.0;
			for (int32 Step = 0; Step < 16; ++Step)
			{
				const double Mid = 0.5 * (In + Out);
				(Above(Dir, Mid) ? Out : In) = Mid;
			}
			const double R = FMath::Max(Out, 10.0);
			Rim.Add(Dir * R);
			Reach = FMath::Max(Reach, R);
		}

		auto Build = [&](bool bFlip)
		{
			FMeshDescription Description;
			FStaticMeshAttributes Attributes(Description);
			Attributes.Register();
			TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
			TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
			const FPolygonGroupID Group = Description.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Water");
			auto Add = [&](const FVector2D& P)
			{
				const FVertexID Vertex = Description.CreateVertex();
				Positions[Vertex] = FVector3f(float(P.X), float(P.Y), 0.0f);
				const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertex);
				UVs.Set(Instance, 0, FVector2f(float(P.X / (2.0 * Reach) + 0.5), float(P.Y / (2.0 * Reach) + 0.5)));
				return Instance;
			};
			const FVertexInstanceID Middle = Add(FVector2D::ZeroVector);
			TArray<FVertexInstanceID> Ring;
			for (const FVector2D& P : Rim)
			{
				Ring.Add(Add(P));
			}
			for (int32 i = 0; i < Sides; ++i)
			{
				const FVertexInstanceID A = Ring[i];
				const FVertexInstanceID B = Ring[(i + 1) % Sides];
				Description.CreateTriangle(Group, bFlip ? TArray<FVertexInstanceID>{ Middle, B, A } : TArray<FVertexInstanceID>{ Middle, A, B });
			}
			FStaticMeshOperations::ComputeTriangleTangentsAndNormals(Description);
			FStaticMeshOperations::ComputeTangentsAndNormals(Description, EComputeNTBsFlags::Normals | EComputeNTBsFlags::Tangents | EComputeNTBsFlags::WeightedNTBs);
			return Description;
		};
		// Whichever winding faces up.
		FMeshDescription Description = Build(false);
		bool bDown = false;
		{
			FStaticMeshAttributes Attributes(Description);
			bDown = Attributes.GetVertexInstanceNormals()[FVertexInstanceID(0)].Z < 0.0f;
		}
		if (bDown)
		{
			Description = Build(true);
		}
		UStaticMesh* Mesh = SurfaceSetup::SaveMesh(Setup::ShowcasePondPackage, MoveTemp(Description), TEXT("Water"));
		if (!Mesh)
		{
			return nullptr;
		}
		// Its surface is its collision: the rain lands on the water, not on the bed beneath it.
		Mesh->CreateBodySetup();
		Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseComplexAsSimple;
		Mesh->GetBodySetup()->InvalidatePhysicsData();
		Mesh->GetBodySetup()->CreatePhysicsMeshes();
		return SurfaceSetup::SaveAsset(Mesh) ? Mesh : nullptr;
	}

	/** A range of the far land: a band of distance from the set's middle, a span of azimuth, and how high it rises. */
	struct FFarRange
	{
		double Azimuth0, Azimuth1;   // degrees clockwise from north (+X), the span it stands in
		double Near, Far;            // cm from the middle, the band it stands in
		double Peak;                 // cm, its highest
		double Scale;                // cm, the size of its ridges
	};

	/** The far land's ranges: near hills, mid mountains and a far range in different directions, low hills all round. */
	const FFarRange FarRanges[] = {
		{ 195.0, 265.0, 500000.0, 750000.0, 60000.0, 220000.0 },      // near hills, south-west, 5-7.5 km, to 600 m
		{ 10.0, 110.0, 550000.0, 800000.0, 45000.0, 200000.0 },       // near hills, north-east (behind the wide shot's set)
		{ 240.0, 330.0, 1200000.0, 1600000.0, 130000.0, 400000.0 },   // mid mountains, west, 12-16 km, to 1.3 km
		{ 140.0, 230.0, 2400000.0, 3000000.0, 200000.0, 600000.0 },   // the far range, south, 24-30 km, to 2 km
		{ 0.0, 360.0, 2000000.0, 3300000.0, 60000.0, 500000.0 },      // low ranges all round, closing the horizon
	};

	/**
	 * How far the sea's surface lies under ShowcaseSeaLevel at a distance from the set's middle (cm), bending away with
	 * the sky's planet (FDreamAtmosphereSettings' PlanetRadius, 6360 km): the drop to a sphere's surface, near enough.
	 */
	double SeaDrop(double Distance)
	{
		constexpr double PlanetRadius = 636000000.0;
		return Distance * Distance / (2.0 * PlanetRadius);
	}

	/** How far a point lies in the open horizon's sector, 0 outside .. 1 well inside (soft over 15 degrees each side). */
	double OpenSector(double X, double Y)
	{
		const FVector2D P = FVector2D(X, Y) - FVector2D(Setup::ShowcaseFarCenter);
		const double Azimuth = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(P.Y, P.X)) + 360.0, 360.0);
		return FMath::SmoothStep(Setup::ShowcaseOpenAzimuth0 - 15.0, Setup::ShowcaseOpenAzimuth0 + 5.0, Azimuth)
			* (1.0 - FMath::SmoothStep(Setup::ShowcaseOpenAzimuth1 - 5.0, Setup::ShowcaseOpenAzimuth1 + 15.0, Azimuth));
	}

	/** How far the land rises above the set's level at a point (cm): the ranges, each ridged and broken up. */
	double FarHeight(double X, double Y)
	{
		const FVector2D Middle(Setup::ShowcaseFarCenter);
		const FVector2D P = FVector2D(X, Y) - Middle;
		const double R = P.Size();
		const double Azimuth = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(P.Y, P.X)) + 360.0, 360.0);
		double H = 0.0;
		for (const FFarRange& Range : FarRanges)
		{
			// Soft in distance and in azimuth, so a range rises and falls away rather than standing in a box.
			const double Mid = 0.5 * (Range.Near + Range.Far), Half = 0.5 * (Range.Far - Range.Near);
			const double InBand = FMath::Exp(-FMath::Square((R - Mid) / Half) * 1.5);
			const double Span = Range.Azimuth1 - Range.Azimuth0;
			const double Into = FMath::Fmod(Azimuth - Range.Azimuth0 + 360.0, 360.0);
			const double InSpan = Span >= 359.0 ? 1.0 : (Into <= Span ? FMath::Sin(UE_DOUBLE_PI * Into / Span) : 0.0);
			if (InBand * InSpan < 1.0e-3)
			{
				continue;
			}
			// Ridges: two octaves of folded noise, peaks sharp, valleys broad.
			const FVector2D Q = FVector2D(X, Y) / Range.Scale + FVector2D(Range.Azimuth0 * 0.37, Range.Near * 1.0e-6);
			const double Ridge = 1.0 - FMath::Abs(FMath::PerlinNoise2D(Q)) * 1.2;
			const double Detail = 1.0 - FMath::Abs(FMath::PerlinNoise2D(Q * 2.7 + FVector2D(13.1, 7.7)));
			const double Shape = FMath::Clamp(0.65 * Ridge + 0.35 * Detail, 0.0, 1.0);
			H = FMath::Max(H, Range.Peak * InBand * FMath::Pow(InSpan, 0.6) * (0.25 + 0.75 * FMath::Square(Shape)));
		}
		// (No range in the open horizon's sector.)
		return H * (1.0 - OpenSector(X, Y));
	}

	/**
	 * The land around the set out to the horizon. The inner strip meets the ground's exact border and blends
	 * to the surrounding terrain. From a few hundred metres out it rises into the far ranges, and past
	 * them it sinks under the sea (FarLandHeight's coast). For the air between the eye and the land (aerial
	 * perspective, fog) and the snow on the far peaks.
	 */
	double FarLandHeight(double X, double Y)
	{
		const double R = (FVector2D(X, Y) - FVector2D(Setup::ShowcaseFarCenter)).Size();
		const double Land = FMath::Lerp(SurfaceSetup::GroundHeight(X, Y) - 20.0, FarHeight(X, Y) - 3.0, FMath::SmoothStep(15000.0, 250000.0, R));
		// The road's corridor levelled a little under it, the sides falling away to the land over some metres.
		const double FromRoad = FMath::Abs(X - Setup::ShowcaseRoadStart.X) - Setup::ShowcaseRoadWidth * 0.5;
		const double AlongRoad = Y - Setup::ShowcaseRoadStart.Y;
		const double Corridor = (1.0 - FMath::SmoothStep(600.0, 2000.0, FromRoad)) * FMath::SmoothStep(-400.0, 0.0, AlongRoad)
			* (1.0 - FMath::SmoothStep(Setup::ShowcaseRoadLength, Setup::ShowcaseRoadLength + 3000.0, AlongRoad));
		const double Levelled = FMath::Lerp(Land, Setup::ShowcaseRoadLevel - 6.0, Corridor);
		// In the open horizon's sector the land sinks under the sea from some 700 m out: a shore, then open water to the
		// horizon. All round, past the far ranges, it sinks under the sea too, on a coast some 30-34 km out that
		// wanders with the azimuth (the land an island, its edge never seen from high up).
		const FVector2D Round = (FVector2D(X, Y) - FVector2D(Setup::ShowcaseFarCenter)).GetSafeNormal();
		const double Coast = 3200000.0 + 150000.0 * FMath::PerlinNoise2D(Round * 2.3 + FVector2D(5.3, 1.7));
		const double Under = FMath::Max(OpenSector(X, Y) * FMath::SmoothStep(70000.0, 110000.0, R),
			FMath::SmoothStep(Coast - 250000.0, Coast + 50000.0, R));
		// (All of it bending away with the sea, SeaDrop: some 8 m down 10 km out, 80 m at the coast, nil at the set.)
		return FMath::Lerp(Levelled, Setup::ShowcaseSeaLevel - 400.0, Under) - SeaDrop(R);
	}

	/**
	 * The open sea: a disc at ShowcaseSeaLevel round the set's middle (placed there), out 600 km -- past the horizon
	 * seen from 20 km up, some 500 km off -- bending away with the sky's planet (SeaDrop), so from high up it meets the
	 * sky on the planet's own horizon. Rings closer near the middle (a few metres there, some 45 km at the rim: the
	 * chords sag no more than some 40 m under the bend), with a vertex in the middle.
	 */
	UStaticMesh* EnsureSea()
	{
		constexpr int32 Rings = 120, Sides = 256;
		const double Inner = 5000.0, Outer = 60000000.0;
		auto Build = [&](bool bFlip)
		{
			FMeshDescription Description;
			FStaticMeshAttributes Attributes(Description);
			Attributes.Register();
			TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
			TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
			const FPolygonGroupID Group = Description.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Water");
			auto Add = [&](double X, double Y)
			{
				const FVertexID Vertex = Description.CreateVertex();
				Positions[Vertex] = FVector3f(float(X), float(Y), float(-SeaDrop(FVector2D(X, Y).Size())));
				const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertex);
				UVs.Set(Instance, 0, FVector2f(float(X / 2000.0), float(Y / 2000.0)));
				return Instance;
			};
			auto Triangle = [&](FVertexInstanceID A, FVertexInstanceID B, FVertexInstanceID C)
			{
				Description.CreateTriangle(Group, bFlip ? TArray<FVertexInstanceID>{ A, C, B } : TArray<FVertexInstanceID>{ A, B, C });
			};
			const FVertexInstanceID Middle = Add(0.0, 0.0);
			TArray<FVertexInstanceID> Instances;
			Instances.Reserve(Rings * Sides);
			for (int32 Ring = 0; Ring < Rings; ++Ring)
			{
				const double R = Inner * FMath::Pow(Outer / Inner, double(Ring) / (Rings - 1));
				for (int32 Side = 0; Side < Sides; ++Side)
				{
					const double Angle = 2.0 * UE_DOUBLE_PI * Side / Sides;
					Instances.Add(Add(R * FMath::Cos(Angle), R * FMath::Sin(Angle)));
				}
			}
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				// (Wound as the rings below are, so the check on the middle's normal holds for them all.)
				Triangle(Middle, Instances[Side], Instances[(Side + 1) % Sides]);
			}
			for (int32 Ring = 0; Ring + 1 < Rings; ++Ring)
			{
				for (int32 Side = 0; Side < Sides; ++Side)
				{
					const int32 Next = (Side + 1) % Sides;
					const FVertexInstanceID A = Instances[Ring * Sides + Side];
					const FVertexInstanceID B = Instances[Ring * Sides + Next];
					const FVertexInstanceID C = Instances[(Ring + 1) * Sides + Next];
					const FVertexInstanceID D = Instances[(Ring + 1) * Sides + Side];
					Triangle(A, C, B);
					Triangle(A, D, C);
				}
			}
			FStaticMeshOperations::ComputeTriangleTangentsAndNormals(Description);
			FStaticMeshOperations::ComputeTangentsAndNormals(Description, EComputeNTBsFlags::Normals | EComputeNTBsFlags::Tangents | EComputeNTBsFlags::WeightedNTBs);
			return Description;
		};
		// Whichever winding faces up.
		FMeshDescription Description = Build(false);
		bool bDown = false;
		{
			FStaticMeshAttributes Attributes(Description);
			bDown = Attributes.GetVertexInstanceNormals()[FVertexInstanceID(0)].Z < 0.0f;
		}
		if (bDown)
		{
			Description = Build(true);
		}
		return SurfaceSetup::SaveMesh(Setup::ShowcaseSeaPackage, MoveTemp(Description), TEXT("Water"), 0.0f);
	}

	/**
	 * The summer road: a ribbon of asphalt ShowcaseRoadWidth wide from ShowcaseRoadStart straight east (+Y) for
	 * ShowcaseRoadLength, level at ShowcaseRoadLevel in the corridor of FarLandHeight except for the two ends.
	 */
	UStaticMesh* EnsureRoad()
	{
		const FVector2D Start(Setup::ShowcaseRoadStart);
		const double HalfWidth = Setup::ShowcaseRoadWidth * 0.5;
		// Meet the actual ground across the entrance. Sink the shoulders through the road bed so the
		// asphalt has no floating edges, even when viewed at ground level in the rain.
		const double Sides[] = { -HalfWidth - 36.0, -HalfWidth, -HalfWidth * 0.5, 0.0, HalfWidth * 0.5, HalfWidth, HalfWidth + 36.0 };
		constexpr int32 Columns = UE_ARRAY_COUNT(Sides);
		TArray<double> Along = { 0.0, 50.0 };
		for (double D = 200.0; D < Setup::ShowcaseRoadLength - 100.0; D += FMath::Clamp(D * 0.02, 200.0, 2000.0))
		{
			Along.Add(D);
		}
		Along.Add(Setup::ShowcaseRoadLength - 50.0);
		Along.Add(Setup::ShowcaseRoadLength);
		auto Build = [&](bool bFlip)
		{
			FMeshDescription Description;
			FStaticMeshAttributes Attributes(Description);
			Attributes.Register();
			TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
			TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
			const FPolygonGroupID Group = Description.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Road");
			TArray<FVertexInstanceID> Instances;
			for (const double D : Along)
			{
				for (const double Side : Sides)
				{
					double Z = D == 0.0 ? SurfaceSetup::GroundHeight(Start.X + Side, Start.Y) - 3.0 : Setup::ShowcaseRoadLevel;
					if (FMath::Abs(Side) > HalfWidth || D == Setup::ShowcaseRoadLength)
					{
						Z -= 22.0;
					}
					const FVertexID Vertex = Description.CreateVertex();
					Positions[Vertex] = FVector3f(float(Side), float(D), float(Z));
					const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertex);
					UVs.Set(Instance, 0, FVector2f(float((Side + HalfWidth) / 400.0), float(D / 400.0)));
					Instances.Add(Instance);
				}
			}
			for (int32 Row = 0; Row + 1 < Along.Num(); ++Row)
			{
				for (int32 Col = 0; Col + 1 < Columns; ++Col)
				{
					const int32 I = Row * Columns + Col;
					const FVertexInstanceID A = Instances[I], B = Instances[I + 1], C = Instances[I + Columns + 1], E = Instances[I + Columns];
					Description.CreateTriangle(Group, bFlip ? TArray<FVertexInstanceID>{ A, C, B } : TArray<FVertexInstanceID>{ A, B, C });
					Description.CreateTriangle(Group, bFlip ? TArray<FVertexInstanceID>{ A, E, C } : TArray<FVertexInstanceID>{ A, C, E });
				}
			}
			FStaticMeshOperations::ComputeTriangleTangentsAndNormals(Description);
			FStaticMeshOperations::ComputeTangentsAndNormals(Description, EComputeNTBsFlags::Normals | EComputeNTBsFlags::Tangents | EComputeNTBsFlags::WeightedNTBs);
			return Description;
		};
		// Whichever winding faces up.
		FMeshDescription Description = Build(false);
		bool bDown = false;
		{
			FStaticMeshAttributes Attributes(Description);
			bDown = Attributes.GetVertexInstanceNormals()[FVertexInstanceID(0)].Z < 0.0f;
		}
		if (bDown)
		{
			Description = Build(true);
		}
		return SurfaceSetup::SaveMesh(Setup::ShowcaseRoadPackage, MoveTemp(Description), TEXT("Road"), 0.0f);
	}

	/** Use the exact border of the ground. Even a small step is visible in the reflections and low rain mist. */
	UStaticMesh* EnsureFarLand(UStaticMesh* Ground)
	{
		constexpr int32 Rings = 150, Sides = 360, Join = 12;
		const double Inner = 3900.0, Outer = 3500000.0;
		const FVector2D Middle(Setup::ShowcaseFarCenter);
		const FMeshDescription* Floor = Ground ? Ground->GetMeshDescription(0) : nullptr;
		if (!Floor)
		{
			UE_LOG(LogDreamWorld, Error, TEXT("Showcase: the ground mesh needs its source to join the far land."));
			return nullptr;
		}
		struct FBorder
		{
			FVector2D Local;
			double Angle;
			float Height;
			FVector3f Normal;
		};
		TArray<FBorder> Border;
		const FStaticMeshConstAttributes FloorAttributes(*Floor);
		const auto Points = FloorAttributes.GetVertexPositions();
		const auto Normals = FloorAttributes.GetVertexInstanceNormals();
		for (const FVertexInstanceID ID : Floor->VertexInstances().GetElementIDs())
		{
			const FVector3f P = Points[Floor->GetVertexInstanceVertex(ID)];
			const FVector2D Local = FVector2D(P.X, P.Y) - Middle;
			if (Local.GetAbsMax() == 4000.0)
			{
				const double Angle = FMath::Atan2(Local.Y, Local.X);
				Border.Add({ Local, Angle < 0.0 ? Angle + 2.0 * UE_DOUBLE_PI : Angle, P.Z, Normals[ID] });
			}
		}
		Border.Sort([](const FBorder& A, const FBorder& B) { return A.Angle < B.Angle; });
		if (Border.Num() != 640 || Border[0].Angle != 0.0)
		{
			UE_LOG(LogDreamWorld, Error, TEXT("Showcase: expected the 80 m ground with a vertex every 50 cm."));
			return nullptr;
		}

		auto RadiusAt = [&](int32 Ring) { return Inner * FMath::Pow(Outer / Inner, double(Ring) / Rings); };
		auto Build = [&](bool bFlip)
		{
			FMeshDescription Description;
			FStaticMeshAttributes Attributes(Description);
			Attributes.Register();
			TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
			TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
			const FPolygonGroupID Group = Description.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Land");
			TArray<FVertexInstanceID> Instances;
			Instances.Reserve(Join * Border.Num() + (Rings + 1 - Join) * Sides);
			int32 PreviousCount = 0;
			for (int32 Ring = 0; Ring <= Rings; ++Ring)
			{
				// Retain the original rings from 67 m out. Run a ray from each edge vertex out to the first
				// circle, with shorter steps next to the ground. The road needs its full clearance at 1 m.
				const int32 Start = Instances.Num();
				const int32 Count = Ring < Join ? Border.Num() : Sides;
				const double R = RadiusAt(FMath::Max(Ring, Join));
				const double T = FMath::Pow(double(Ring) / Join, 1.5);
				for (int32 Side = 0; Side < Count; ++Side)
				{
					FVector2D P;
					if (Ring < Join)
					{
						const FVector2D Edge = Border[Side].Local;
						P = FMath::Lerp(Edge, Edge.GetSafeNormal() * R, T);
					}
					else
					{
						const double Angle = 2.0 * UE_DOUBLE_PI * Side / Sides;
						P = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * R;
					}
					const double X = Middle.X + P.X, Y = Middle.Y + P.Y;
					double Z = FarLandHeight(X, Y);
					if (Ring == 0)
					{
						Z = Border[Side].Height;
					}
					else if (Ring < Join)
					{
						const double Shoulder = FMath::Abs(X - Setup::ShowcaseRoadStart.X) - Setup::ShowcaseRoadWidth * 0.5;
						const double Run = Y >= Setup::ShowcaseRoadStart.Y ? FMath::Lerp(45.0, 900.0, FMath::SmoothStep(80.0, 850.0, Shoulder)) : 900.0;
						Z = FMath::Lerp(SurfaceSetup::GroundHeight(X, Y), Z, FMath::SmoothStep(0.0, Run, P.GetAbsMax() - 4000.0));
					}
					const FVertexID Vertex = Description.CreateVertex();
					Positions[Vertex] = FVector3f(float(P.X), float(P.Y), float(Z));
					const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertex);
					UVs.Set(Instance, 0, FVector2f(float(X / 2000.0), float(Y / 2000.0)));
					Instances.Add(Instance);
				}

				// Walk both contours in increasing azimuth. At the join there are 640 inner and 360
				// outer vertices. Advancing just one edge per triangle leaves no unmatched vertices.
				if (PreviousCount)
				{
					auto NextAngle = [&](int32 Size, int32 Next)
					{
						if (Next == Size)
						{
							return 2.0 * UE_DOUBLE_PI;
						}
						return Size == Sides ? 2.0 * UE_DOUBLE_PI * Next / Sides : Border[Next].Angle;
					};
					int32 I = 0, J = 0;
					while (I < PreviousCount || J < Count)
					{
						const FVertexInstanceID A = Instances[Start - PreviousCount + I % PreviousCount];
						const FVertexInstanceID C = Instances[Start + J % Count];
						const bool bAdvanceInner = J == Count || (I < PreviousCount && NextAngle(PreviousCount, I + 1) < NextAngle(Count, J + 1));
						const FVertexInstanceID B = bAdvanceInner
							? Instances[Start - PreviousCount + (++I) % PreviousCount]
							: Instances[Start + (++J) % Count];
						Description.CreateTriangle(Group, bFlip ? TArray<FVertexInstanceID>{ A, C, B } : TArray<FVertexInstanceID>{ A, B, C });
					}
				}
				PreviousCount = Count;
			}
			FStaticMeshOperations::ComputeTriangleTangentsAndNormals(Description);
			FStaticMeshOperations::ComputeTangentsAndNormals(Description, EComputeNTBsFlags::Normals | EComputeNTBsFlags::Tangents | EComputeNTBsFlags::WeightedNTBs);
			return Description;
		};
		// Whichever winding faces up.
		FMeshDescription Description = Build(false);
		bool bDown = false;
		{
			FStaticMeshAttributes Attributes(Description);
			bDown = Attributes.GetVertexInstanceNormals()[FVertexInstanceID(0)].Z < 0.0f;
		}
		if (bDown)
		{
			Description = Build(true);
		}
		{
			// Match the shared normals too, so wet specular highlights and slope-dependent snow cross the join.
			FStaticMeshAttributes Attributes(Description);
			auto LandNormals = Attributes.GetVertexInstanceNormals();
			for (int32 I = 0; I < Border.Num(); ++I)
			{
				LandNormals[FVertexInstanceID(I)] = Border[I].Normal;
			}
		}
		return SurfaceSetup::SaveMesh(Setup::ShowcaseFarLandPackage, MoveTemp(Description), TEXT("Land"), 0.0f);
	}

	struct FShowcaseKit
	{
		UStaticMesh* Cube = nullptr;
		UStaticMesh* Cylinder = nullptr;
		UStaticMesh* Sphere = nullptr;
		UStaticMesh* Cone = nullptr;
		UStaticMesh* Ground = nullptr;
		UStaticMesh* Figure = nullptr;
		UMaterialInterface* Terrain = nullptr;
		UMaterialInterface* Water = nullptr;
		UMaterialInterface* Glass = nullptr;
		UMaterialInterface* Stone = nullptr;
		UMaterialInterface* Paving = nullptr;
		UMaterialInterface* Metal = nullptr;
		UMaterialInterface* Wood = nullptr;
		UMaterialInterface* ToonRed = nullptr;
		UMaterialInterface* ToonBlue = nullptr;
		UMaterialInterface* ToonYellow = nullptr;
		UMaterialInterface* Leaves = nullptr;
		UStaticMesh* Pond = nullptr;
		UStaticMesh* FarLand = nullptr;
		UStaticMesh* Sea = nullptr;
		UStaticMesh* Plane = nullptr;
		UMaterialInterface* VehicleGlass = nullptr;
		UMaterialInterface* GlassDispersion = nullptr;   // the window glass whose drops show the scene behind bent and split
		UMaterialInterface* Ice = nullptr;
		UMaterialInterface* IceToon = nullptr;
		UMaterialInterface* Asphalt = nullptr;
		UStaticMesh* Road = nullptr;

		bool Load()
		{
			Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
			Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
			Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
			Ground = SurfaceSetup::EnsureGround();
			Figure = SurfaceSetup::EnsureFigure();
			const TCHAR* Demo = TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamSurfaceDemo.M_DreamSurfaceDemo");
			const TCHAR* Toon = TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamSurfaceToonDemo.M_DreamSurfaceToonDemo");
			Terrain = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamSurfaceTerrainDemo.M_DreamSurfaceTerrainDemo"));
			Water = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamSurfaceWaterDemo.M_DreamSurfaceWaterDemo"));
			Glass = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamGlassDemo.M_DreamGlassDemo"));
			GlassDispersion = EnsureGlassDispersion();
			Ice = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamIceDemo.M_DreamIceDemo"));
			IceToon = EnsureIceToon();
			// The surface test level's instances (the same names and values: made afresh, they come out the same).
			Stone = SurfaceSetup::EnsureInstance(TEXT("MI_DreamSurfaceStone"), Demo, FLinearColor(0.42f, 0.4f, 0.37f), 0.8f, 0.0f);
			Paving = SurfaceSetup::EnsureInstance(TEXT("MI_DreamSurfacePaving"), Demo, FLinearColor(0.5f, 0.47f, 0.43f), 0.7f, 0.0f);
			Metal = SurfaceSetup::EnsureInstance(TEXT("MI_DreamSurfaceMetal"), Demo, FLinearColor(0.85f, 0.86f, 0.88f), 0.3f, 1.0f);
			Wood = SurfaceSetup::EnsureInstance(TEXT("MI_DreamSurfaceWood"), Demo, FLinearColor(0.4f, 0.26f, 0.14f), 0.6f, 0.0f);
			ToonRed = SurfaceSetup::EnsureInstance(TEXT("MI_DreamSurfaceToonRed"), Toon, FLinearColor(0.85f, 0.36f, 0.3f), 0.6f, -1.0f);
			ToonBlue = SurfaceSetup::EnsureInstance(TEXT("MI_DreamSurfaceToonBlue"), Toon, FLinearColor(0.3f, 0.46f, 0.82f), 0.6f, -1.0f);
			ToonYellow = SurfaceSetup::EnsureInstance(TEXT("MI_DreamSurfaceToonYellow"), Toon, FLinearColor(0.92f, 0.78f, 0.35f), 0.5f, -1.0f);
			// A muted green for the grove's crowns.
			Leaves = SurfaceSetup::EnsureInstance(TEXT("MI_DreamSurfaceLeaves"), Demo, FLinearColor(0.2f, 0.27f, 0.16f), 0.75f, 0.0f);
			Pond = EnsurePond();
			FarLand = EnsureFarLand(Ground);
			Sea = EnsureSea();
			Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
			VehicleGlass = EnsureVehicleGlass();
			// Dark, worn asphalt for the summer road (the hot air's mirage lies on it).
			Asphalt = SurfaceSetup::EnsureInstance(TEXT("MI_DreamSurfaceAsphalt"), Demo, FLinearColor(0.055f, 0.055f, 0.06f), 0.85f, 0.0f);
			Road = EnsureRoad();
			return Cube && Cylinder && Sphere && Cone && Ground && Figure && Terrain && Water && Glass && Stone && Paving && Metal && Wood
				&& ToonRed && ToonBlue && ToonYellow && Leaves && Pond && FarLand && Sea && Plane && VehicleGlass && GlassDispersion && Ice && IceToon
				&& Asphalt && Road;
		}

		/**
		 * The demo cars' windscreen glass: M_DreamVehicleGlassDemo with two wipers on the windscreen (AddCar's: the pane
		 * 85 cm up its slope and 150 cm across, the mesh's x down the slope, y across).
		 */
		static UMaterialInterface* EnsureVehicleGlass()
		{
			UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamVehicleGlassDemo.M_DreamVehicleGlassDemo"));
			if (!Parent)
			{
				UE_LOG(LogDreamWorld, Error, TEXT("M_DreamVehicleGlassDemo is missing (compile the DreamSurface demo materials first)."));
				return nullptr;
			}
			const TCHAR* Name = TEXT("MI_DreamVehicleGlassDemo");
			UPackage* Package = SurfaceSetup::FreshPackage(TEXT("/DreamDynamicWorld/Surface/Materials/MI_DreamVehicleGlassDemo"));
			UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, Name, RF_Public | RF_Standalone);
			Instance->SetParentEditorOnly(Parent);
			// Pivots by the windscreen's lower edge (x down the slope), the blades lying along it to the left when parked.
			Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("WiperPivot")), FLinearColor(38.0f, -48.0f, 0.0f, 62.0f));
			Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("WiperPivot2")), FLinearColor(38.0f, 12.0f, 0.0f, 62.0f));
			Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("WiperAngles")), FLinearColor(6.0f, 118.0f, 0.0f, 0.0f));
			Instance->PostEditChange();
			FAssetRegistryModule::AssetCreated(Instance);
			return SurfaceSetup::SaveAsset(Instance) ? Instance : nullptr;
		}

		/** An instance of a demo material made afresh, its parameters set by Set (made the same, it comes out the same). */
		template <typename SetFn>
		static UMaterialInterface* EnsureDemoInstance(const TCHAR* Name, const TCHAR* ParentPath, SetFn&& Set)
		{
			UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, ParentPath);
			if (!Parent)
			{
				UE_LOG(LogDreamWorld, Error, TEXT("%s is missing (compile the DreamSurface demo materials first)."), ParentPath);
				return nullptr;
			}
			UPackage* Package = SurfaceSetup::FreshPackage(*(FString(TEXT("/DreamDynamicWorld/Surface/Materials/")) + Name));
			UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, Name, RF_Public | RF_Standalone);
			Instance->SetParentEditorOnly(Parent);
			Set(*Instance);
			Instance->PostEditChange();
			FAssetRegistryModule::AssetCreated(Instance);
			return SurfaceSetup::SaveAsset(Instance) ? Instance : nullptr;
		}

		/** The window glass with its drops' dispersion on (MF_DreamGlassRain's Glass Dispersion switch), at its defaults. */
		static UMaterialInterface* EnsureGlassDispersion()
		{
			return EnsureDemoInstance(TEXT("MI_DreamGlassDispersionDemo"), TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamGlassDemo.M_DreamGlassDemo"),
				[](UMaterialInstanceConstant& Instance) { Instance.SetStaticSwitchParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Glass Dispersion")), true); });
		}

		/** Clear ice in the toon look: its colour fringes in two hard steps a side. */
		static UMaterialInterface* EnsureIceToon()
		{
			return EnsureDemoInstance(TEXT("MI_DreamIceToonDemo"), TEXT("/DreamDynamicWorld/Surface/Materials/M_DreamIceDemo.M_DreamIceDemo"),
				[](UMaterialInstanceConstant& Instance) { Instance.SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("DispersionToonBands")), 2.0f); });
		}
	};

	/**
	 * A raised stone basin of clear water in the sun: a pale floor, low walls, a translucent water surface 40 cm up with
	 * a water body on it (its level rising a few cm with the rain, its caustics thrown on the floor and walls).
	 */

	/** A box of this size (cm) centred here, a 1 m cube scaled. */
	AStaticMeshActor* AddBox(UWorld& World, const FShowcaseKit& Kit, UMaterialInterface* Material, const FVector& Center, const FVector& Size, const TCHAR* Label)
	{
		return SurfaceSetup::AddMesh(World, Kit.Cube, Material, Center, Size / 100.0, FRotator::ZeroRotator, Label);
	}

	/** Left out of the wind's level heights: its top is no roof over the ground beside it. */
	void PassThrough(AActor* Actor)
	{
		if (Actor)
		{
			Actor->Tags.AddUnique(UDreamWindPassThroughComponent::PassThroughTag);
		}
	}

	/** Drip lines along the lower edges of a flat roof (HalfX, HalfY: its half sizes; Z: its underside), all four but the
	 *  one numbered Skip (0 -X, 1 +X, 2 -Y, 3 +Y; -1 none): an edge against a wall or another roof does not drip. */
	void AddEaves(UWorld& World, const FVector& Center, double HalfX, double HalfY, double Z, const TCHAR* Label, int32 Skip = -1)
	{
		const struct { FVector At; double Yaw; double Length; } Edges[] = {
			{ FVector(-HalfX, 0.0, 0.0), 90.0, 2.0 * HalfY }, { FVector(HalfX, 0.0, 0.0), 90.0, 2.0 * HalfY },
			{ FVector(0.0, -HalfY, 0.0), 0.0, 2.0 * HalfX }, { FVector(0.0, HalfY, 0.0), 0.0, 2.0 * HalfX },
		};
		for (int32 i = 0; i < 4; ++i)
		{
			if (i == Skip)
			{
				continue;
			}
			const auto& Edge = Edges[i];
			ADreamSurfaceDripLine* Line = World.SpawnActor<ADreamSurfaceDripLine>(FVector(Center.X, Center.Y, Z) + Edge.At, FRotator(0.0, Edge.Yaw, 0.0));
			Line->Drips->Length = float(Edge.Length);
			Line->SetActorLabel(Label);
		}
	}

	/**
	 * A hut to step into: stone walls, a doorway on the -X side, a wide window on the -Y side, a wooden roof (the rain's
	 * roof); a table and a stool inside, and a dim warm lamp over the table. The window and the lamp light the room enough
	 * to see into it. The room is a Dream Interior (indoors for the view, the sound, the weather and the wind), the
	 * doorway an open portal the air goes through, the window a portal that lets the light and the sound in but not the
	 * air (its glass).
	 */
	void AddHut(UWorld& World, const FShowcaseKit& Kit, const FVector& Center)
	{
		const double Half = 300.0, Height = 300.0, Wall = 20.0, Door = 120.0, DoorHeight = 220.0;
		const double WindowWide = 260.0, Sill = 80.0, Head = 240.0;
		AddBox(World, Kit, Kit.Stone, Center + FVector(Half, 0.0, Height * 0.5), FVector(Wall, 2.0 * Half, Height), TEXT("Hut_WallBack"));
		AddBox(World, Kit, Kit.Stone, Center + FVector(0.0, Half, Height * 0.5), FVector(2.0 * Half, Wall, Height), TEXT("Hut_WallLeft"));
		// The -Y wall round the window.
		const double Side = (2.0 * Half - WindowWide) * 0.5;
		AddBox(World, Kit, Kit.Stone, Center + FVector(-(WindowWide * 0.5 + Side * 0.5), -Half, Height * 0.5), FVector(Side, Wall, Height), TEXT("Hut_WallRight"));
		AddBox(World, Kit, Kit.Stone, Center + FVector(WindowWide * 0.5 + Side * 0.5, -Half, Height * 0.5), FVector(Side, Wall, Height), TEXT("Hut_WallRight"));
		AddBox(World, Kit, Kit.Stone, Center + FVector(0.0, -Half, Sill * 0.5), FVector(WindowWide, Wall, Sill), TEXT("Hut_UnderWindow"));
		AddBox(World, Kit, Kit.Stone, Center + FVector(0.0, -Half, (Head + Height) * 0.5), FVector(WindowWide, Wall, Height - Head), TEXT("Hut_OverWindow"));
		SurfaceSetup::AddMesh(World, Kit.Cube, Kit.Glass, Center + FVector(0.0, -Half, (Sill + Head) * 0.5), FVector(WindowWide / 100.0, 0.02, (Head - Sill) / 100.0),
			FRotator::ZeroRotator, TEXT("Hut_WindowPane"));
		// The -X wall either side of the doorway, and above it.
		const double DoorSide = (2.0 * Half - Door) * 0.5;
		AddBox(World, Kit, Kit.Stone, Center + FVector(-Half, -(Door * 0.5 + DoorSide * 0.5), Height * 0.5), FVector(Wall, DoorSide, Height), TEXT("Hut_WallFront"));
		AddBox(World, Kit, Kit.Stone, Center + FVector(-Half, Door * 0.5 + DoorSide * 0.5, Height * 0.5), FVector(Wall, DoorSide, Height), TEXT("Hut_WallFront"));
		AddBox(World, Kit, Kit.Stone, Center + FVector(-Half, 0.0, (DoorHeight + Height) * 0.5), FVector(Wall, Door, Height - DoorHeight), TEXT("Hut_Lintel"));
		if (AStaticMeshActor* Roof = AddBox(World, Kit, Kit.Wood, Center + FVector(0.0, 0.0, Height + 10.0), FVector(2.0 * Half + 60.0, 2.0 * Half + 60.0, 20.0), TEXT("Hut_Roof")))
		{
			Roof->Tags.Add(FDreamWeatherFallPaths::RoofTag);
		}
		AddEaves(World, Center, Half + 30.0, Half + 30.0, Center.Z + Height, TEXT("Hut_Eave"));

		// The room inside its walls, its doorway (out along -X) and its window (out along -Y).
		if (ADreamInterior* Room = World.SpawnActor<ADreamInterior>(Center + FVector(0.0, 0.0, Height * 0.5), FRotator::ZeroRotator))
		{
			Room->Interior->Extent = FVector(Half - Wall * 0.5, Half - Wall * 0.5, Height * 0.5);
			Room->RerunConstructionScripts();
			Room->SetActorLabel(TEXT("Hut_Interior"));
		}
		if (ADreamPortal* Doorway = World.SpawnActor<ADreamPortal>(Center + FVector(-Half, 0.0, DoorHeight * 0.5), FRotator(0.0, 180.0, 0.0)))
		{
			Doorway->Portal->Width = Door;
			Doorway->Portal->Height = DoorHeight;
			Doorway->Portal->Depth = Wall + 40.0;
			Doorway->RerunConstructionScripts();
			Doorway->SetActorLabel(TEXT("Hut_Doorway"));
		}
		if (ADreamPortal* Window = World.SpawnActor<ADreamPortal>(Center + FVector(0.0, -Half, (Sill + Head) * 0.5), FRotator(0.0, -90.0, 0.0)))
		{
			Window->Portal->Width = WindowWide;
			Window->Portal->Height = Head - Sill;
			Window->Portal->Depth = Wall + 40.0;
			Window->Portal->bVentilate = false;
			Window->RerunConstructionScripts();
			Window->SetActorLabel(TEXT("Hut_Window"));
		}
		PassThrough(AddBox(World, Kit, Kit.Wood, Center + FVector(80.0, 60.0, 40.0), FVector(140.0, 90.0, 80.0), TEXT("Hut_Table")));
		PassThrough(SurfaceSetup::AddMesh(World, Kit.Cylinder, Kit.Wood, Center + FVector(-20.0, 60.0, 22.0), FVector(0.4, 0.4, 0.45), FRotator::ZeroRotator, TEXT("Hut_Stool")));

		// A lamp under the roof over the table: warm (3200 K) and dim (1.5 cd): by day the window lights the room, the lamp
		// only warms its corners; by night it is what the room is seen by.
		APointLight* Lamp = World.SpawnActor<APointLight>(Center + FVector(60.0, 60.0, Height - 50.0), FRotator::ZeroRotator);
		UPointLightComponent* Light = CastChecked<UPointLightComponent>(Lamp->GetLightComponent());
		Light->SetMobility(EComponentMobility::Movable);
		Light->IntensityUnits = ELightUnits::Candelas;
		Light->SetIntensity(1.5f);
		Light->bUseTemperature = true;
		Light->SetTemperature(3200.0f);
		Light->SetAttenuationRadius(800.0f);
		Light->SetSourceRadius(8.0f);
		Lamp->SetActorLabel(TEXT("Hut_Lamp"));
	}

	/** A porch before the hut's door: a roof on four posts that only a roof capture box tells the weather about. */
	void AddPorch(UWorld& World, const FShowcaseKit& Kit, const FVector& Center)
	{
		const double HalfX = 170.0, HalfY = 220.0, Height = 260.0;
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector Corner((i & 1) ? HalfX : -HalfX, (i & 2) ? HalfY : -HalfY, Height * 0.5);
			PassThrough(SurfaceSetup::AddMesh(World, Kit.Cylinder, Kit.Wood, Center + Corner, FVector(0.2, 0.2, Height / 100.0), FRotator::ZeroRotator, TEXT("Porch_Post")));
		}
		AStaticMeshActor* Roof = AddBox(World, Kit, Kit.Wood, Center + FVector(0.0, 0.0, Height + 10.0), FVector(2.0 * HalfX + 60.0, 2.0 * HalfY + 60.0, 20.0), TEXT("Porch_Roof"));
		PassThrough(Roof);
		if (Roof)
		{
			Roof->Tags.Add(FDreamWeatherFallPaths::RoofTag);
		}
		// Its back edge runs under the hut's roof.
		AddEaves(World, Center, HalfX + 30.0, HalfY + 30.0, Center.Z + Height, TEXT("Porch_Eave"), 1);
		ADreamSurfaceRoofCapture* Capture = World.SpawnActor<ADreamSurfaceRoofCapture>(Center + FVector(0.0, 0.0, 180.0), FRotator::ZeroRotator);
		Capture->Roof->Extent = FVector(HalfX + 60.0, HalfY + 60.0, 180.0);
		Capture->SetActorLabel(TEXT("Porch_RoofCapture"));

		// A lantern under the porch roof, shining down by the door (warm, 2700 K, as bright as a 60 W bulb): a pool of
		// light on the ground on a clear night, a cone of lit air in a fog (the engine's volumetric fog). No shadows: the
		// cone is the spot's own, and an unshadowed light costs the fog next to nothing.
		ASpotLight* Lantern = World.SpawnActor<ASpotLight>(Center + FVector(HalfX - 40.0, 0.0, Height - 25.0), FRotator::ZeroRotator);
		// (Set after: a spawn rotation is put on top of the spot's own, which already points down.)
		Lantern->SetActorRotation(FRotator(-90.0, 0.0, 0.0));
		USpotLightComponent* Light = CastChecked<USpotLightComponent>(Lantern->GetLightComponent());
		Light->SetMobility(EComponentMobility::Movable);
		Light->IntensityUnits = ELightUnits::Candelas;
		Light->SetIntensity(60.0f);
		Light->bUseTemperature = true;
		Light->SetTemperature(2700.0f);
		Light->SetAttenuationRadius(1200.0f);
		Light->SetInnerConeAngle(20.0f);
		Light->SetOuterConeAngle(40.0f);
		Light->SetSourceRadius(5.0f);
		Light->SetCastShadows(false);
		Light->SetVolumetricScatteringIntensity(1.0f);
		Lantern->SetActorLabel(TEXT("Porch_Lantern"));
	}

	/** A window standing in the open, the rain on its glass. */
	void AddWindow(UWorld& World, const FShowcaseKit& Kit, const FVector& Window)
	{
		SurfaceSetup::AddMesh(World, Kit.Cube, Kit.GlassDispersion, Window, FVector(0.01, 2.0, 1.5), FRotator::ZeroRotator, TEXT("Window_Pane"));
		AddBox(World, Kit, Kit.Wood, Window + FVector(0.0, 0.0, 80.0), FVector(10.0, 220.0, 10.0), TEXT("Window_Head"));
		AddBox(World, Kit, Kit.Wood, Window - FVector(0.0, 0.0, 80.0), FVector(14.0, 220.0, 10.0), TEXT("Window_Sill"));
		AddBox(World, Kit, Kit.Wood, Window + FVector(0.0, 105.0, 0.0), FVector(10.0, 10.0, 170.0), TEXT("Window_Jamb"));
		AddBox(World, Kit, Kit.Wood, Window - FVector(0.0, 105.0, 0.0), FVector(10.0, 10.0, 170.0), TEXT("Window_Jamb"));
		AddBox(World, Kit, Kit.Wood, Window - FVector(0.0, 0.0, Window.Z * 0.5 + 42.5), FVector(10.0, 40.0, Window.Z - 85.0), TEXT("Window_Stand"));
	}

	void AddCausticCaster(AActor* Piece, float Ior, float Spread);

	/**
	 * Clear ice (M_DreamIceDemo: what lies behind it bent and split into colours): a row of icicles hanging from a bar
	 * on two posts, and a block of ice at its foot. The cold morning's views look at it against the square.
	 */
	void AddIceDisplay(UWorld& World, const FShowcaseKit& Kit, const FVector& Center)
	{
		constexpr double Bar = 190.0;
		PassThrough(AddBox(World, Kit, Kit.Wood, Center + FVector(0.0, 0.0, Bar + 6.0), FVector(12.0, 170.0, 12.0), TEXT("Ice_Bar")));
		PassThrough(AddBox(World, Kit, Kit.Wood, Center + FVector(0.0, -80.0, Bar * 0.5), FVector(12.0, 12.0, Bar), TEXT("Ice_Post")));
		PassThrough(AddBox(World, Kit, Kit.Wood, Center + FVector(0.0, 80.0, Bar * 0.5), FVector(12.0, 12.0, Bar), TEXT("Ice_Post")));
		// The basic cone is a metre tall about its middle: turned over, its tip hangs down.
		const double Lengths[] = { 38.0, 62.0, 30.0, 75.0, 46.0, 55.0, 34.0 };
		for (int32 i = 0; i < UE_ARRAY_COUNT(Lengths); ++i)
		{
			const double Length = Lengths[i];
			const double Thick = 0.06 + 0.012 * double(i % 3);
			PassThrough(SurfaceSetup::AddMesh(World, Kit.Cone, Kit.Ice, Center + FVector(0.0, -60.0 + 20.0 * i, Bar - Length * 0.5),
				FVector(Thick, Thick, Length / 100.0), FRotator(180.0, 15.0 * i, 0.0), *FString::Printf(TEXT("Ice_Icicle%d"), i)));
		}
		AStaticMeshActor* Block = SurfaceSetup::AddMesh(World, Kit.Cube, Kit.Ice, Center + FVector(-30.0, 10.0, 30.0), FVector(0.45, 0.45, 0.6),
			FRotator(0.0, 28.0, 0.0), TEXT("Ice_Block"));
		PassThrough(Block);
		// The sun through the block and through a glass ball on a white plinth beside it throws caustics in colour.
		AddCausticCaster(Block, 1.31f, 0.01f);
		const FVector Plinth = Center + FVector(-60.0, 130.0, 0.0);
		PassThrough(AddBox(World, Kit, Kit.Paving, Plinth + FVector(0.0, 0.0, 40.0), FVector(70.0, 70.0, 80.0), TEXT("Glass_Plinth")));
		AStaticMeshActor* Ball = SurfaceSetup::AddMesh(World, Kit.Sphere, Kit.Ice, Plinth + FVector(0.0, 0.0, 80.0 + 14.0), FVector(0.28),
			FRotator::ZeroRotator, TEXT("Glass_Ball"));
		PassThrough(Ball);
		AddCausticCaster(Ball, 1.5f, 0.02f);
	}

	/** A Dream Caustic Caster on a piece of glass or ice: the sun through it lands bent and split into colour under it. */
	void AddCausticCaster(AActor* Piece, float Ior, float Spread)
	{
		if (!Piece)
		{
			return;
		}
		UDreamCausticCasterComponent* Caster = NewObject<UDreamCausticCasterComponent>(Piece, TEXT("Caustics"));
		Caster->Ior = Ior;
		Caster->Spread = Spread;
		Caster->SetupAttachment(Piece->GetRootComponent());
		Piece->AddInstanceComponent(Caster);
		Caster->RegisterComponent();
	}

	/** A few trees on the rolling ground whose crowns are leaves to the rain (the rain sounds on them, drips under them). */
	void AddGrove(UWorld& World, const FShowcaseKit& Kit, const FVector2D& Center)
	{
		const FVector2D Spots[] = { { 0, 0 }, { 420, 160 }, { -380, 240 }, { 180, -400 }, { -300, -320 }, { 560, -260 } };
		int32 Index = 0;
		for (const FVector2D& Spot : Spots)
		{
			const double Scale = 0.85 + 0.1 * double(Index % 3);
			const FVector2D At = Center + Spot;
			const FVector Base(At, SurfaceSetup::GroundHeight(At.X, At.Y));
			SurfaceSetup::AddMesh(World, Kit.Cylinder, Kit.Wood, Base + FVector(0.0, 0.0, 200.0 * Scale), FVector(0.4, 0.4, 4.0) * Scale, FRotator::ZeroRotator,
				*FString::Printf(TEXT("Grove_Trunk%d"), Index));
			if (AStaticMeshActor* Crown = SurfaceSetup::AddMesh(World, Kit.Sphere, Kit.Leaves, Base + FVector(0.0, 0.0, 520.0 * Scale), FVector(3.6, 3.6, 3.0) * Scale,
				FRotator::ZeroRotator, *FString::Printf(TEXT("Grove_Crown%d"), Index)))
			{
				Crown->Tags.Add(FDreamWeatherFallPaths::LeavesTag);
			}
			++Index;
		}
	}

	/** A campfire: warm air (a temperature volume), no snow or puddles round it (a mask brush), and the fire itself. */
	void AddBasin(UWorld& World, const FShowcaseKit& Kit, const FVector2D& Center)
	{
		// Level, on the highest of the ground under it.
		const FVector2D In = Setup::ShowcaseBasinSize;
		constexpr double Wall = 20.0, Height = 50.0, Water = 40.0;
		double Ground = -1.0e9;
		for (int32 I = -1; I <= 1; ++I)
		{
			for (int32 J = -1; J <= 1; ++J)
			{
				Ground = FMath::Max(Ground, SurfaceSetup::GroundHeight(Center.X + I * 0.6 * In.X, Center.Y + J * 0.6 * In.Y));
			}
		}
		const double Floor = Ground + 8.0;
		const double Outer = In.X + 2.0 * Wall;
		AddBox(World, Kit, Kit.Paving, FVector(Center, Floor - 14.0), FVector(Outer, In.Y + 2.0 * Wall, 28.0), TEXT("Basin_Floor"));
		AddBox(World, Kit, Kit.Stone, FVector(Center.X, Center.Y + 0.5 * (In.Y + Wall), Floor + 0.5 * Height), FVector(Outer, Wall, Height), TEXT("Basin_WallN"));
		AddBox(World, Kit, Kit.Stone, FVector(Center.X, Center.Y - 0.5 * (In.Y + Wall), Floor + 0.5 * Height), FVector(Outer, Wall, Height), TEXT("Basin_WallS"));
		AddBox(World, Kit, Kit.Stone, FVector(Center.X + 0.5 * (In.X + Wall), Center.Y, Floor + 0.5 * Height), FVector(Wall, In.Y, Height), TEXT("Basin_WallE"));
		AddBox(World, Kit, Kit.Stone, FVector(Center.X - 0.5 * (In.X + Wall), Center.Y, Floor + 0.5 * Height), FVector(Wall, In.Y, Height), TEXT("Basin_WallW"));
		// A stone lying in it, for the light to play on.
		SurfaceSetup::AddMesh(World, Kit.Sphere, Kit.Stone, FVector(Center + FVector2D(60.0, -30.0), Floor + 10.0), FVector(0.45, 0.35, 0.25), FRotator::ZeroRotator, TEXT("Basin_Stone"));
		// The water: clear, 40 cm deep, its level rising a few cm with the rain (to the walls' brim), its caustics on all
		// under it.
		UMaterialInterface* Clear = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Water/M_DreamWaterClearDemo.M_DreamWaterClearDemo"));
		if (AStaticMeshActor* Surface = SurfaceSetup::AddMesh(World, Kit.Plane, Clear ? Clear : Kit.Glass, FVector(Center, Floor + Water), FVector(In.X / 100.0, In.Y / 100.0, 1.0), FRotator::ZeroRotator, TEXT("Basin_Water")))
		{
			Surface->GetStaticMeshComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Surface->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			UDreamWaterBodyComponent* Body = NewObject<UDreamWaterBodyComponent>(Surface, TEXT("BasinWater"));
			Body->Extent = FVector2D(0.5 * In.X, 0.5 * In.Y);
			Body->Depth = float(Water);
			Body->bMoveOwner = true;
			Body->Rules.CatchmentRatio = 0.2f;   // its own surface and the walls' tops
			Body->Rules.MaxRise = float(Height - Water - 2.0);
			Body->Rules.MaxDrop = 15.0f;
			Body->Rules.HighAbove = 3.0f;
			Body->Rules.LowBelow = 8.0f;
			Body->Rules.TurbidityPerCm = 0.01f;
			Body->CausticStrength = 0.8f;
			Body->CausticSize = 35.0f;
			Body->CausticFadeDepth = 300.0f;
			Body->SetupAttachment(Surface->GetRootComponent());
			Surface->AddInstanceComponent(Body);
			Body->RegisterComponent();
		}
	}

	void AddCampfire(UWorld& World, const FShowcaseKit& Kit, const FVector& At)
	{
		ADreamTemperatureVolume* Warmth = World.SpawnActor<ADreamTemperatureVolume>(At + FVector(0.0, 0.0, 50.0), FRotator::ZeroRotator);
		Warmth->Volume->Temperature = 20.0f;
		Warmth->Volume->Extent = FVector(150.0);
		Warmth->Volume->Falloff = 350.0f;
		Warmth->SetActorLabel(TEXT("Campfire_Warmth"));
		ADreamSurfaceMask* Melted = World.SpawnActor<ADreamSurfaceMask>(At, FRotator::ZeroRotator);
		Melted->Mask->Shape = EDreamSurfaceMaskShape::Circle;
		Melted->Mask->Extent = FVector2D(220.0, 220.0);
		Melted->Mask->FadeDistance = 150.0f;
		Melted->Mask->Wetness = 0.3f;
		Melted->Mask->Water = 0.0f;
		Melted->Mask->Snow = 0.0f;
		Melted->Mask->Dust = 1.0f;
		Melted->SetActorLabel(TEXT("Campfire_Melted"));
		PassThrough(SurfaceSetup::AddMesh(World, Kit.Cone, Kit.ToonRed, At + FVector(0.0, 0.0, 30.0), FVector(0.6, 0.6, 0.6), FRotator::ZeroRotator, TEXT("Campfire")));
		for (int32 i = 0; i < 6; ++i)
		{
			const FVector Ring(FMath::Cos(i * PI / 3.0) * 55.0, FMath::Sin(i * PI / 3.0) * 55.0, 8.0);
			PassThrough(SurfaceSetup::AddMesh(World, Kit.Sphere, Kit.Stone, At + Ring, FVector(0.22, 0.22, 0.16), FRotator::ZeroRotator, TEXT("Campfire_Stone")));
		}
	}

	/**
	 * A row of street lamps along the set, From toward To: a post, a bright bulb (M_DreamLampDemo) and a warm light under it
	 * each. By night their bulbs are what the lens's glare and, in a freezing fog, the light pillars are drawn from.
	 */
	void AddLampRow(UWorld& World, const FShowcaseKit& Kit, const FVector& From, const FVector& To, int32 Count)
	{
		UMaterialInterface* Bulb = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Showcase/Materials/M_DreamLampDemo.M_DreamLampDemo"));
		if (!Bulb)
		{
			UE_LOG(LogDreamWorld, Warning, TEXT("Showcase: M_DreamLampDemo is missing (compile the DreamShader sources): the street lamps are left out."));
			return;
		}
		const double Height = 420.0;
		for (int32 i = 0; i < Count; ++i)
		{
			const FVector At = FMath::Lerp(From, To, Count > 1 ? double(i) / double(Count - 1) : 0.0);
			PassThrough(SurfaceSetup::AddMesh(World, Kit.Cylinder, Kit.Metal, At + FVector(0.0, 0.0, Height * 0.5), FVector(0.12, 0.12, Height / 100.0),
				FRotator::ZeroRotator, TEXT("StreetLamp_Post")));
			PassThrough(SurfaceSetup::AddMesh(World, Kit.Sphere, Bulb, At + FVector(0.0, 0.0, Height + 12.0), FVector(0.3), FRotator::ZeroRotator, TEXT("StreetLamp_Bulb")));
			APointLight* Lamp = World.SpawnActor<APointLight>(At + FVector(0.0, 0.0, Height - 20.0), FRotator::ZeroRotator);
			UPointLightComponent* Light = CastChecked<UPointLightComponent>(Lamp->GetLightComponent());
			Light->SetMobility(EComponentMobility::Movable);
			Light->IntensityUnits = ELightUnits::Candelas;
			Light->SetIntensity(40.0f);
			Light->bUseTemperature = true;
			Light->SetTemperature(3000.0f);
			Light->SetAttenuationRadius(1200.0f);
			Light->SetSourceRadius(12.0f);
			Light->SetCastShadows(false);
			// (In a fog the volumetric fog's glow round each lamp stays a halo, not a cloud of light over the street.)
			Light->SetVolumetricScatteringIntensity(0.35f);
			Lamp->SetActorLabel(TEXT("StreetLamp_Light"));
		}
	}

	/**
	 * The summer road (EnsureRoad, dark asphalt, no collision beyond the set: nothing drives on it) and the sea in the open
	 * horizon's sector: one wide still sea (EnsureSea) at ShowcaseSeaLevel, under the land everywhere but where the
	 * land sinks beneath it -- in the sector, and all round past the far ranges -- and out past the horizon seen from
	 * 20 km up (some 500 km off), so from high up the sea runs on to the horizon, not ending on the sky's ground.
	 */
	void AddRoadAndSea(UWorld& World, const FShowcaseKit& Kit)
	{
		if (AStaticMeshActor* Road = SurfaceSetup::AddMesh(World, Kit.Road, Kit.Asphalt, FVector(Setup::ShowcaseRoadStart.X, Setup::ShowcaseRoadStart.Y, 0.0),
			FVector(1.0), FRotator::ZeroRotator, TEXT("SummerRoad")))
		{
			PassThrough(Road);
		}
		// (EnsureSea's disc, round the set's middle. The set's ground and the land round it stand over it everywhere,
		// the pond's bed included, but where they sink under it.)
		if (AStaticMeshActor* Sea = SurfaceSetup::AddMesh(World, Kit.Sea, Kit.Water, FVector(Setup::ShowcaseFarCenter, Setup::ShowcaseSeaLevel),
			FVector(1.0), FRotator::ZeroRotator, TEXT("OpenSea")))
		{
			Sea->GetStaticMeshComponent()->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Sea->GetStaticMeshComponent()->SetCastShadow(false);
			PassThrough(Sea);
		}
	}

	/**
	 * A wall of glass by the road: four standing panes in a row (two of the window glass, two of the glass that splits
	 * what is seen through its drops), each 1.6 m wide and 2.6 m tall between slim metal posts, facing south and north --
	 * for the sky's reflection, the low sun through them and their dispersion.
	 */
	void AddGlassWall(UWorld& World, const FShowcaseKit& Kit, const FVector& From)
	{
		const double Width = 160.0, Height = 260.0, Gap = 12.0;
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector At = From + FVector(i * (Width + Gap), 0.0, 0.0);
			const double Ground = SurfaceSetup::GroundHeight(At.X + Width * 0.5, At.Y);
			UMaterialInterface* Pane = (i == 1 || i == 2) ? Kit.GlassDispersion : Kit.Glass;
			PassThrough(SurfaceSetup::AddMesh(World, Kit.Cube, Pane, FVector(At.X + Width * 0.5, At.Y, Ground + 20.0 + Height * 0.5), FVector(Width / 100.0, 0.02, Height / 100.0),
				FRotator::ZeroRotator, TEXT("GlassWall_Pane")));
			PassThrough(SurfaceSetup::AddMesh(World, Kit.Cube, Kit.Metal, FVector(At.X - Gap * 0.5, At.Y, Ground + (Height + 20.0) * 0.5), FVector(0.06, 0.06, (Height + 20.0) / 100.0),
				FRotator::ZeroRotator, TEXT("GlassWall_Post")));
		}
		const double End = From.X + 4.0 * (Width + Gap) - Gap * 0.5;
		PassThrough(SurfaceSetup::AddMesh(World, Kit.Cube, Kit.Metal, FVector(End, From.Y, SurfaceSetup::GroundHeight(End, From.Y) + (Height + 20.0) * 0.5),
			FVector(0.06, 0.06, (Height + 20.0) / 100.0), FRotator::ZeroRotator, TEXT("GlassWall_Post")));
	}

	/** Wooden crates of 15-25 kg the wind slides and tips. */
	/**
	 * A small car (boxes, wheels, a windscreen and a rear window of vehicle glass) with a DreamSurface Vehicle Glass
	 * component: ExtraVelocity shows it as if it drove (cm/s, forward), the wipers running or parked.
	 */
	void AddCar(UWorld& World, const FShowcaseKit& Kit, const FVector& At, float Yaw, const FVector& ExtraVelocity, bool bWipers, const TCHAR* Label)
	{
		AActor* Car = World.SpawnActor<AActor>(At, FRotator(0.0, Yaw, 0.0));
		USceneComponent* Root = NewObject<USceneComponent>(Car, TEXT("Root"));
		Car->SetRootComponent(Root);
		Car->AddInstanceComponent(Root);
		Root->RegisterComponent();
		Root->SetWorldLocationAndRotation(At, FRotator(0.0, Yaw, 0.0));
		auto Part = [&](UStaticMesh* Mesh, UMaterialInterface* Material, const FVector& Location, const FVector& Scale, const FRotator& Rotation, const TCHAR* Name)
		{
			UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Car, Name);
			Component->SetupAttachment(Root);
			Component->SetStaticMesh(Mesh);
			Component->SetMaterial(0, Material);
			Component->SetRelativeLocationAndRotation(Location, Rotation);
			Component->SetRelativeScale3D(Scale);
			Car->AddInstanceComponent(Component);
			Component->RegisterComponent();
			return Component;
		};
		Part(Kit.Cube, Kit.Metal, FVector(0.0, 0.0, 55.0), FVector(4.2, 1.8, 0.7), FRotator::ZeroRotator, TEXT("Body"));
		// The cabin dark behind its glass.
		Part(Kit.Cube, Kit.Stone, FVector(-40.0, 0.0, 111.0), FVector(2.3, 1.6, 0.42), FRotator::ZeroRotator, TEXT("Cabin"));
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector Wheel((i < 2 ? 1.0 : -1.0) * 130.0, (i % 2 ? 1.0 : -1.0) * 88.0, 33.0);
			Part(Kit.Cylinder, Kit.Stone, Wheel, FVector(0.66, 0.66, 0.22), FRotator(0.0, 0.0, 90.0), TEXT("Wheel"));
		}
		// The windscreen raked 30 degrees from the level, its x down the slope; the rear window steeper.
		UStaticMeshComponent* Screen = Part(Kit.Plane, Kit.VehicleGlass, FVector(112.0, 0.0, 112.0), FVector(0.85, 1.5, 1.0), FRotator(-30.0, 0.0, 0.0), TEXT("Windscreen"));
		UStaticMeshComponent* Rear = Part(Kit.Plane, Kit.VehicleGlass, FVector(-176.0, 0.0, 112.0), FVector(0.55, 1.4, 1.0), FRotator(37.0, 0.0, 0.0), TEXT("RearWindow"));
		Screen->ComponentTags.Add(TEXT("DreamGlass"));
		Rear->ComponentTags.Add(TEXT("DreamGlass"));
		UDreamSurfaceVehicleGlassComponent* Glass = NewObject<UDreamSurfaceVehicleGlassComponent>(Car, TEXT("VehicleGlass"));
		Glass->ExtraVelocity = ExtraVelocity;
		Glass->bWipers = bWipers;
		Car->AddInstanceComponent(Glass);
		Glass->RegisterComponent();
		Glass->UpdateGlass();
		Car->SetActorLabel(Label);
	}

	void AddCrates(UWorld& World, const FShowcaseKit& Kit, const FVector2D& At)
	{
		for (int32 i = 0; i < 5; ++i)
		{
			const double Size = 60.0 - 6.0 * i;
			AStaticMeshActor* Crate = AddBox(World, Kit, Kit.Wood, FVector(At.X + 90.0 * i, At.Y + 60.0 * (i % 2), Size * 0.5), FVector(Size),
				*FString::Printf(TEXT("WindCrate%d"), i));
			if (!Crate)
			{
				continue;
			}
			PassThrough(Crate);
			UStaticMeshComponent* Mesh = Crate->GetStaticMeshComponent();
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetSimulatePhysics(true);
			Mesh->SetMassOverrideInKg(NAME_None, 25.0f - 2.5f * i, true);
			UDreamWindForceComponent* Force = NewObject<UDreamWindForceComponent>(Crate, TEXT("WindForce"));
			Force->ForceScale = 1.0f;
			Crate->AddInstanceComponent(Force);
		}
	}

	/** A snow field of an irregular outline (a polygon zone): cold, snowing, its edge breaking up on the ground. */
	void AddSnowField(UWorld& World, const FVector& Center)
	{
		ADreamWeatherZone* Field = World.SpawnActor<ADreamWeatherZone>(Center, FRotator::ZeroRotator);
		const double Radii[] = { 1500, 1150, 1650, 1300, 900, 1250, 1700, 1400, 1000, 1350, 1600, 1100 };
		TArray<FVector2D> Outline;
		for (int32 i = 0; i < UE_ARRAY_COUNT(Radii); ++i)
		{
			const double Angle = 2.0 * PI * i / UE_ARRAY_COUNT(Radii);
			Outline.Add(FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radii[i]);
		}
		Field->Zone->Shape = EDreamWeatherZoneShape::Polygon;
		Field->Zone->SetPolygonPoints(Outline);
		Field->Zone->BlendDistance = 400.0f;
		Field->Zone->Channels.Add(DreamWeather::Tags::Channel_CloudCoverage, 1.0f);
		Field->Zone->Channels.Add(DreamWeather::Tags::Channel_Precipitation, 0.6f);
		Field->Zone->Channels.Add(DreamWeather::Tags::Channel_SnowRatio, 1.0f);
		Field->Zone->Channels.Add(DreamWeather::Tags::Channel_Temperature, -20.0f);
		Field->SetActorLabel(TEXT("SnowField"));
	}

	/**
	 * A patch where it always hails, on the open ground south-east of the start: the stones falling and bouncing, the
	 * ground white with them (on the winter's frozen ground they do not melt), the edge where the patch ends.
	 */
	void AddHailField(UWorld& World, const FVector& Center)
	{
		ADreamWeatherZone* Field = World.SpawnActor<ADreamWeatherZone>(Center, FRotator::ZeroRotator);
		Field->Zone->Shape = EDreamWeatherZoneShape::Circle;
		Field->Zone->Extent = FVector2D(650.0, 650.0);
		Field->Zone->BlendDistance = 350.0f;
		Field->Zone->Channels.Add(DreamWeather::Tags::Channel_CloudCoverage, 1.0f);
		Field->Zone->Channels.Add(DreamWeather::Tags::Channel_Precipitation, 0.85f);
		Field->Zone->Channels.Add(DreamWeather::Tags::Channel_Hail, 0.8f);
		Field->Zone->Channels.Add(DreamWeather::Tags::Channel_Sleet, 0.0f);
		Field->SetActorLabel(TEXT("HailField"));
	}

	/** A storm that drifts in from the west in the morning: over the area around eleven, gone by early afternoon. */
	void AddStorm(UWorld& World)
	{
		ADreamWeatherStorm* Storm = World.SpawnActor<ADreamWeatherStorm>(FVector(-3500000.0, 0.0, 0.0), FRotator::ZeroRotator);
		Storm->Zone->Preset = Preset(TEXT("WP_Storm"));
		Storm->Zone->Extent = FVector2D(800000.0, 800000.0);
		Storm->Zone->BlendDistance = 600000.0f;
		Storm->Zone->Motion.bEnabled = true;
		Storm->Zone->Motion.Velocity = FVector2D(25.0, 0.0);
		Storm->Zone->Motion.LifetimeHours = 4.0f;
		Storm->Zone->Motion.bDestroyWhenDone = false;
		Storm->Zone->Motion.StartSeconds = DreamWorld::Celestial::FromDateTime(Day + FTimespan(9, 30, 0));
		Storm->SetActorLabel(TEXT("DriftingStorm"));
	}

	/**
	 * A shower passing out over the sea in the late afternoon, close and broad, 4 km across: over the shore's edge at four
	 * (the set stays dry), it drifts slowly off east along the line the evening sun's rainbow stands on -- its near edge some
	 * 200 m off the shore by a quarter to five -- gone by six: the whole bow before its rain curtain. (Its rain stands under
	 * the cloud base, 600 m up: the top of a bow some 40 degrees up, in the low sun, stands in rain no more than some 700 m
	 * off.)
	 */
	void AddPassingShower(UWorld& World)
	{
		const double Toward = FMath::DegreesToRadians(80.0);
		const FVector2D Away(FMath::Cos(Toward), FMath::Sin(Toward));
		const FVector2D Start = FVector2D(3300.0, 82000.0) + Away * 180000.0;
		ADreamWeatherZone* Shower = World.SpawnActor<ADreamWeatherZone>(FVector(Start.X, Start.Y, 0.0), FRotator::ZeroRotator);
		Shower->Zone->Preset = Preset(TEXT("WP_Rain"));
		Shower->Zone->Shape = EDreamWeatherZoneShape::Circle;
		Shower->Zone->Extent = FVector2D(200000.0, 200000.0);
		Shower->Zone->BlendDistance = 15000.0f;
		Shower->Zone->Motion.bEnabled = true;
		Shower->Zone->Motion.Velocity = Away * 0.5;
		Shower->Zone->Motion.LifetimeHours = 2.0f;
		Shower->Zone->Motion.FadeInHours = 0.25f;
		Shower->Zone->Motion.FadeOutHours = 0.5f;
		Shower->Zone->Motion.bDestroyWhenDone = false;
		Shower->Zone->Motion.StartSeconds = DreamWorld::Celestial::FromDateTime(Day + FTimespan(16, 0, 0));
		Shower->SetActorLabel(TEXT("PassingShower"));
	}

	/** The weather of the showcase's day, a cycle of 24 hours from midnight. */
	UDreamWeatherSelector* MakeSchedule(UObject* Outer)
	{
		UDreamWeatherSelector_Sequence* Schedule = NewObject<UDreamWeatherSelector_Sequence>(Outer, TEXT("Selector_Showcase"));
		const TPair<const TCHAR*, float> Steps[] = {
			{ TEXT("WP_Clear"), 9.0f },     // the night before, the morning: clear (an aurora until five)
			{ TEXT("WP_Cloudy"), 2.0f },    // 9-11
			{ TEXT("WP_Rain"), 2.0f },      // 11-13
			{ TEXT("WP_Storm"), 2.0f },     // 13-15: thunder
			{ TEXT("WP_Overcast"), 2.0f },  // 15-17: after the rain, still wet
			{ TEXT("WP_Snow"), 3.0f },      // 17-20
			{ TEXT("WP_Dust"), 2.0f },      // 20-22
			{ TEXT("WP_Clear"), 2.0f },     // 22-24: a clear night, the aurora
		};
		for (const TPair<const TCHAR*, float>& Step : Steps)
		{
			FDreamWeatherSequenceEntry& Entry = Schedule->Entries.AddDefaulted_GetRef();
			Entry.Preset = Preset(Step.Key);
			Entry.Hours = Step.Value;
		}
		return Schedule;
	}

	/**
	 * The tornado in the afternoon's storm (13-15): a spawner's, whole from beside the hut -- forming, touching down,
	 * moving on, roping out and breaking -- crossing 2.5 km east of it from south to north. A tornado in every day's slot,
	 * on one line at one speed for one life; its seed offset the first whose tornado on the showcase's day is half way
	 * through its life at ShowcaseTornadoMidHour, so every run of the level has the same one at the same moments.
	 */
	void AddTornadoSpawner(UWorld& World, int32 Seed)
	{
		using namespace DreamWorld::Setup;
		ADreamWindVortexSpawner* Spawner = World.SpawnActor<ADreamWindVortexSpawner>(FVector(ShowcaseTornadoPass, 0.0), FRotator::ZeroRotator);
		if (!Spawner)
		{
			return;
		}
		Spawner->SetActorLabel(TEXT("TornadoSpawner"));
		Spawner->SlotHours = 24.0f;
		Spawner->DustDevilChance = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
		Spawner->TornadoChance = FVector4f(1.0f, 1.0f, 1.0f, 1.0f);
		Spawner->TornadoMinutes = FVector2D(ShowcaseTornadoMinutes, ShowcaseTornadoMinutes);
		Spawner->TornadoSpeed = FVector2D(550.0, 550.0);
		Spawner->PassRadius = 0.0f;
		Spawner->PrevailingYaw = 90.0f;
		Spawner->DirectionVariation = 0.0f;
		const double DayStart = DreamWorld::Celestial::FromDateTime(Day);
		const int64 Slot = DreamWorld::Celestial::DayIndex(DayStart);
		const double Mid = DayStart + ShowcaseTornadoMidHour * 3600.0;
		for (int32 Offset = 0; Offset < 1000000; ++Offset)
		{
			Spawner->SeedOffset = Offset;
			FDreamVortexPlan Plan;
			if (Spawner->PlanSlot(Seed, Slot, Plan) && Plan.Kind == EDreamVortexKind::Tornado
				&& FMath::Abs((Mid - Plan.StartSeconds) / double(Plan.LifetimeSeconds) - 0.5) < 0.03)
			{
				const FVector2D Foot = Plan.FootAt(Mid);
				UE_LOG(LogDreamWorld, Display, TEXT("Showcase: the tornado (seed offset %d) from %.3f h for %.1f minutes, at %.3f h at (%.0f, %.0f), scale %.2f, spin %d."),
					Offset, DreamWorld::Celestial::HoursOfDay(Plan.StartSeconds), Plan.LifetimeSeconds / 60.0f, ShowcaseTornadoMidHour, Foot.X, Foot.Y,
					Plan.Scale, Plan.Spin);
				return;
			}
		}
		UE_LOG(LogDreamWorld, Warning, TEXT("Showcase: no seed offset puts the tornado in the storm; it comes when its seed says."));
	}

	bool BuildOne(const TCHAR* PackagePath, UDreamSkyStyle* Style, const FShowcaseKit& Kit, UDreamSkyModifier* Aurora, UDreamSkyModifier* Halo, UDreamSkyModifier* Shine, UDreamSkyModifier* Storm, ULevelSequence* Dusk,
		UDreamCloudPainting* Clouds)
	{
		UPackage* Package = SurfaceSetup::FreshPackage(PackagePath);
		UWorld::InitializationValues Values;
		Values.RequiresHitProxies(false);
		Values.ShouldSimulatePhysics(false);
		Values.EnableTraceCollision(true);   // the wind terrain bake traces the level
		Values.CreateNavigation(false);
		Values.CreateAISystem(false);
		Values.AllowAudioPlayback(false);
		Values.CreatePhysicsScene(true);
		UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, FName(FPackageName::GetShortName(PackagePath)), Package, true, ERHIFeatureLevel::Num, &Values);
		if (!World)
		{
			return false;
		}
		World->SetFlags(RF_Public | RF_Standalone);

		// The sky and the short day: twelve minutes a day, from eight in the morning of a January day.
		ADreamSky* Sky = World->SpawnActor<ADreamSky>(FVector::ZeroVector, FRotator::ZeroRotator);
		Sky->Style = Style;
		Sky->Clock.StartTime = Day + FTimespan(8, 0, 0);
		Sky->Clock.DayLengthMinutes = 12.0f;
		Sky->TimeOfDay = 8.0f;
		if (Aurora)
		{
			FDreamSkyConditionalModifier& Night = Sky->ConditionalModifiers.AddDefaulted_GetRef();
			Night.Modifier = Aurora;
			Night.Condition.bHours = true;
			Night.Condition.StartHour = 20.0f;
			Night.Condition.EndHour = 5.0f;
			Night.Condition.FadeHours = 1.0f;
			Night.BlendSeconds = 4.0f;
		}
		if (Halo)
		{
			// (The clear morning, 8 to 9: the sun low in the south-east.)
			FDreamSkyConditionalModifier& Sheet = Sky->ConditionalModifiers.AddDefaulted_GetRef();
			Sheet.Modifier = Halo;
			Sheet.Condition.bHours = true;
			Sheet.Condition.StartHour = 8.0f;
			Sheet.Condition.EndHour = 9.0f;
			Sheet.Condition.FadeHours = 0.25f;
			Sheet.BlendSeconds = 4.0f;
		}
		if (Shine)
		{
			// (The evening's deep twilight, 17:30 to 20.)
			FDreamSkyConditionalModifier& Evening = Sky->ConditionalModifiers.AddDefaulted_GetRef();
			Evening.Modifier = Shine;
			Evening.Condition.bHours = true;
			Evening.Condition.StartHour = 17.5f;
			Evening.Condition.EndHour = 20.0f;
			Evening.Condition.FadeHours = 0.25f;
			Evening.BlendSeconds = 4.0f;
		}
		if (Storm)
		{
			// (The clear night, 22 to 4.)
			FDreamSkyConditionalModifier& Night = Sky->ConditionalModifiers.AddDefaulted_GetRef();
			Night.Modifier = Storm;
			Night.Condition.bHours = true;
			Night.Condition.StartHour = 22.0f;
			Night.Condition.EndHour = 4.0f;
			Night.Condition.FadeHours = 0.25f;
			Night.BlendSeconds = 4.0f;
		}
		Sky->SetActorLabel(TEXT("DreamSky"));

		ADreamWeather* Weather = World->SpawnActor<ADreamWeather>(FVector(0.0, 0.0, 200.0), FRotator::ZeroRotator);
		Weather->Selector = MakeSchedule(Weather);
		Weather->SetActorLabel(TEXT("DreamWeather"));

		// The ground and the paved square.
		SurfaceSetup::AddMesh(*World, Kit.Ground, Kit.Terrain, FVector::ZeroVector, FVector(1.0), FRotator::ZeroRotator, TEXT("Ground"));
		SurfaceSetup::AddMesh(*World, Kit.Cube, Kit.Paving, FVector(1300.0, 400.0, 0.0), FVector(14.0, 10.0, 0.1), FRotator::ZeroRotator, TEXT("Square"));

		// Realistic props, and the toon group in the square's far corner.
		PassThrough(SurfaceSetup::AddMesh(*World, Kit.Cube, Kit.Stone, FVector(1050.0, -50.0, 60.0), FVector(1.0), FRotator(0.0, 20.0, 0.0), TEXT("StoneBlock")));
		PassThrough(SurfaceSetup::AddMesh(*World, Kit.Sphere, Kit.Metal, FVector(1180.0, 160.0, 60.0), FVector(1.0), FRotator::ZeroRotator, TEXT("MetalBall")));
		PassThrough(SurfaceSetup::AddMesh(*World, Kit.Cylinder, Kit.Wood, FVector(1380.0, -40.0, 50.0), FVector(0.8), FRotator::ZeroRotator, TEXT("WoodPost")));
		PassThrough(SurfaceSetup::AddMesh(*World, Kit.Cube, Kit.ToonRed, FVector(1550.0, 720.0, 50.0), FVector(0.9), FRotator(0.0, 35.0, 0.0), TEXT("ToonBox")));
		PassThrough(SurfaceSetup::AddMesh(*World, Kit.Sphere, Kit.ToonYellow, FVector(1380.0, 600.0, 50.0), FVector(0.9), FRotator::ZeroRotator, TEXT("ToonBall")));
		PassThrough(SurfaceSetup::AddMesh(*World, Kit.Cone, Kit.ToonRed, FVector(1720.0, 520.0, 50.0), FVector(0.8), FRotator::ZeroRotator, TEXT("ToonCone")));
		PassThrough(SurfaceSetup::AddMesh(*World, Kit.Figure, Kit.ToonBlue, FVector(1300.0, 380.0, 5.0), FVector(1.0), FRotator(0.0, 200.0, 0.0), TEXT("ToonFigure")));
		// A block of toon ice in the toon group (its fringes in hard steps).
		PassThrough(SurfaceSetup::AddMesh(*World, Kit.Cube, Kit.IceToon, FVector(1460.0, 780.0, 30.0), FVector(0.4, 0.4, 0.6), FRotator(0.0, 20.0, 0.0), TEXT("ToonIce")));

		// The hut beyond the square, its porch before the door; a window in the open; the pond in the dip.
		AddHut(*World, Kit, FVector(2450.0, 700.0, -3.0));
		AddPorch(*World, Kit, FVector(1960.0, 700.0, -3.0));
		AddWindow(*World, Kit, FVector(850.0, 820.0, 120.0));
		// Clear ice on the near side of the square: icicles on a bar, a block at its foot.
		AddIceDisplay(*World, Kit, FVector(760.0, -420.0, SurfaceSetup::GroundHeight(760.0, -420.0)));
		// The pond fills with the rain and drains after (its water body: the mesh rides on its level, the shore moving out
		// over the hollow's sides as it rises), turning muddy; and a clear basin in the sun shows the caustics.
		if (AStaticMeshActor* Pond = SurfaceSetup::AddMesh(*World, Kit.Pond, Kit.Water, FVector(Setup::ShowcasePondCenter, Setup::ShowcasePondLevel), FVector(1.0), FRotator::ZeroRotator, TEXT("Pond")))
		{
			Pond->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);   // it rides on the level
			// Out of collision: the wind's terrain map then sees the ground under it, which the surfaces flood by.
			Pond->GetStaticMeshComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			UDreamWaterBodyComponent* Body = NewObject<UDreamWaterBodyComponent>(Pond, TEXT("PondWater"));
			Body->Extent = FVector2D(900.0, 900.0);
			Body->Depth = 45.0f;
			Body->bMoveOwner = true;
			Body->bCaustics = false;   // dark, opaque water: nothing shows under it
			Body->Rules.CatchmentRatio = 30.0f;
			Body->Rules.MaxRise = float(Setup::ShowcasePondRise);
			Body->Rules.MaxDrop = 30.0f;
			Body->Rules.HighAbove = 15.0f;
			Body->Rules.LowBelow = 15.0f;
			Body->SetupAttachment(Pond->GetRootComponent());
			Pond->AddInstanceComponent(Body);
			Body->RegisterComponent();
		}
		AddBasin(*World, Kit, Setup::ShowcaseBasinCenter);

		// The land out to the horizon, its ranges in the distance: no collision (nothing walks or lands there), left out
		// of the wind's level heights.
		if (AStaticMeshActor* Far = SurfaceSetup::AddMesh(*World, Kit.FarLand, Kit.Terrain, FVector(Setup::ShowcaseFarCenter, 0.0), FVector(1.0), FRotator::ZeroRotator, TEXT("FarLand")))
		{
			Far->GetStaticMeshComponent()->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			// The far land casts no shadow: under a sun a few degrees up, its own shadow map took the flat ground by the road in
			// and out of shadow all at once from one minute to the next. The set's shadows still fall on it.
			Far->GetStaticMeshComponent()->SetCastShadow(false);
			PassThrough(Far);
		}

		// The grove on the rolling ground to the left, the campfire and the crates to the right, the snow field far ahead.
		AddGrove(*World, Kit, FVector2D(500.0, 2100.0));
		AddCampfire(*World, Kit, FVector(2050.0, -450.0, -3.0));
		// Street lamps along the set's near side, for the night's glare and the cold's light pillars.
		AddLampRow(*World, Kit, FVector(900.0, -1250.0, 0.0), FVector(2700.0, -1250.0, 0.0), 4);
		// The summer road out to the open horizon, the sea beyond the shore, and a wall of glass panes by the road.
		AddRoadAndSea(*World, Kit);
		AddGlassWall(*World, Kit, FVector(4300.0, 1700.0, 0.0));
		AddCrates(*World, Kit, FVector2D(1600.0, -800.0));
		// A bank of ground fog in the dip round the pond, as thick as the weather's fog; and wisps blown low over the set
		// in a foggy wind.
		if (ADreamFogBank* Bank = World->SpawnActor<ADreamFogBank>(FVector(Setup::ShowcasePondCenter, Setup::ShowcasePondLevel), FRotator::ZeroRotator))
		{
			Bank->Extent = FVector(1600.0, 1300.0, 260.0);
			Bank->SetActorLabel(TEXT("FogBank"));
		}
		if (ADreamWindFog* Wisps = World->SpawnActor<ADreamWindFog>(FVector(1300.0, 400.0, -20.0), FRotator::ZeroRotator))
		{
			Wisps->SetActorLabel(TEXT("WindFog"));
		}
		// Terrain fog that comes by itself after a clear, calm night: a morning mist over the set, pooling in the dip and
		// the low ground, and valley fog in the hills to the south-west (seen from the set, lit by the sunrise). Between
		// them they keep within the engine's 32 local fog volumes a view (the fog bank's draw only in a foggy weather).
		if (ADreamTerrainFog* Mist = World->SpawnActor<ADreamTerrainFog>(FVector(Setup::ShowcaseFarCenter, 0.0), FRotator::ZeroRotator))
		{
			Mist->Extent = FVector(3800.0, 3800.0, 600.0);
			Mist->Cells = 48;
			Mist->GroundFilter = 3;   // the shelter, the board and the props off the ground the mist lies on
			Mist->Humidity = 0.92f;
			Mist->PoolDepth = 400.0f;
			Mist->MistThickness = 200.0f;
			Mist->Density = 2.0f;
			Mist->MistDensity = 1.5f;
			Mist->Patches = 12;
			Mist->MistPatches = 2;
			Mist->PatchCells = 3.0f;
			Mist->SetActorLabel(TEXT("MorningMist"));
		}
		{
			const double Azimuth = FMath::DegreesToRadians(230.0), Out = 625000.0;
			const FVector2D Valley = Setup::ShowcaseFarCenter + FVector2D(FMath::Cos(Azimuth), FMath::Sin(Azimuth)) * Out;
			if (ADreamTerrainFog* Valleys = World->SpawnActor<ADreamTerrainFog>(FVector(Valley, 30000.0), FRotator::ZeroRotator))
			{
				Valleys->Extent = FVector(180000.0, 180000.0, 60000.0);
				Valleys->Cells = 40;
				Valleys->Humidity = 0.9f;
				Valleys->PoolDepth = 8000.0f;
				Valleys->MistThickness = 0.0f;
				Valleys->MistPatches = 0;
				Valleys->Patches = 16;
				Valleys->PatchCells = 3.0f;
				// The far land has no collision: its heights handed in, kept with the level.
				TArray<float> Land;
				for (int32 Y = 0; Y < Valleys->Cells; ++Y)
				{
					for (int32 X = 0; X < Valleys->Cells; ++X)
					{
						const double Step = 2.0 * Valleys->Extent.X / Valleys->Cells;
						Land.Add(float(FarLandHeight(Valley.X - Valleys->Extent.X + (X + 0.5) * Step, Valley.Y - Valleys->Extent.Y + (Y + 0.5) * Step)));
					}
				}
				Valleys->SetTerrainHeights(Land);
				Valleys->SetActorLabel(TEXT("ValleyFog"));
			}
		}
		// A walker going round the square and its puddles, its feet stepping in turn: prints in the snow and the dust,
		// the puddles pushed away and ringing, whatever the weather.
		if (ADreamSurfaceWalker* Walker = World->SpawnActor<ADreamSurfaceWalker>(FVector(1870.0, 430.0, 0.0), FRotator::ZeroRotator))
		{
			Walker->Body->SetStaticMesh(Kit.Figure);
			Walker->Body->SetMaterial(0, Kit.ToonRed);
			Walker->Center = FVector2D(1350.0, 430.0);
			Walker->Radii = FVector2D(520.0, 360.0);
			Walker->SetActorLabel(TEXT("Walker"));
			// and a body in the wind fluid: the grass parts behind it
			DreamWorld::Setup::AddWindMover(*Walker);
		}
		// Two cars south of the set, side by side facing north: one parked (the snow lies on its windscreen, the drops sit), one shown as if it drove at
		// 60 km/h with its wipers running.
		AddCar(*World, Kit, FVector(200.0, -1000.0, SurfaceSetup::GroundHeight(200.0, -1000.0)), 90.0f, FVector::ZeroVector, false, TEXT("ParkedCar"));
		AddCar(*World, Kit, FVector(-200.0, -1000.0, SurfaceSetup::GroundHeight(-200.0, -1000.0)), 90.0f, FVector(1670.0, 0.0, 0.0), true, TEXT("DrivingCar"));
		AddSnowField(*World, FVector(4800.0, -2300.0, 0.0));
		AddHailField(*World, FVector(-900.0, 2300.0, 0.0));
		// A dust devil turning on the open ground west of the square: its dust, its pull on the grass, the leaves and the
		// rain are the wind's. A middling one (a core some 8 m across, 100 m high), so it still reads as a faint column
		// from the far side of the plain. The tornado is a spawner's, in the afternoon's storm, 2.5 km east.
		if (ADreamWindVortex* Devil = World->SpawnActor<ADreamWindVortex>(FVector(-2200.0, -2000.0, 0.0), FRotator::ZeroRotator))
		{
			Devil->SetKind(EDreamVortexKind::DustDevil, 1.6f);
			Devil->Height = 10000.0f;
			Devil->SetActorLabel(TEXT("DustDevil"));
		}
		AddTornadoSpawner(*World, Sky->Clock.Seed);
		AddStorm(*World);
		AddPassingShower(*World);

		// The wind, with level heights baked over the set: roofs keep the rain off, puddles follow the dips. The bake
		// traces the set's collision, which a world built a moment ago may not have yet: build it now.
		SurfaceSetup::ReadyCollision(*World);
		ADreamWindGlobal* Wind = World->SpawnActor<ADreamWindGlobal>(FVector::ZeroVector, FRotator::ZeroRotator);
		Wind->SetActorLabel(TEXT("Wind"));
		Wind->TerrainBakeBounds = FBox(FVector(-1500.0, -4000.0, -500.0), FVector(6500.0, 4000.0, 1500.0));
		Wind->TerrainBakeSettings.Resolution = 512;
		if (!UDreamWindEditorLibrary::BakeTerrainMapForActor(Wind))
		{
			UE_LOG(LogDreamWorld, Warning, TEXT("Showcase: the wind terrain map could not be baked; puddles follow the hollow pattern only."));
		}

		// The dusk level plays its sequence at once, in cinematic mode.
		if (Dusk)
		{
			ALevelSequenceActor* Player = World->SpawnActor<ALevelSequenceActor>(FVector::ZeroVector, FRotator::ZeroRotator);
			Player->SetSequence(Dusk);
			Player->PlaybackSettings.bAutoPlay = true;
			Player->PlaybackSettings.bDisableMovementInput = true;
			Player->PlaybackSettings.bDisableLookAtInput = true;
			Player->PlaybackSettings.bHidePlayer = true;
			Player->PlaybackSettings.bHideHud = true;
			Player->SetActorLabel(TEXT("DuskSequence"));
		}

		World->SpawnActor<APlayerStart>(FVector(600.0, 300.0, 100.0), FRotator(0.0, 10.0, 0.0));
		// The weather radar on a screen ahead of the start, facing it: the plane's face toward -X, its texture's across to
		// the viewer's right (+Y), its down down.
		{
			const FVector2D At(1500.0, 120.0);
			const FRotator Facing = FRotationMatrix::MakeFromXZ(FVector(0.0, 1.0, 0.0), FVector(-1.0, 0.0, 0.0)).Rotator();
			ADreamWeatherRadarDisplay* Radar = World->SpawnActor<ADreamWeatherRadarDisplay>(FVector(At, SurfaceSetup::GroundHeight(At.X, At.Y) + 260.0),
				Facing);
			Radar->SetActorScale3D(FVector(2.4, 2.4, 1.0));
			Radar->SetActorLabel(TEXT("WeatherRadar"));
		}
		// The UMG examples (the clock, the weather, the radar on a card) on a screen beside it, facing the start.
		{
			const FVector2D At(1500.0, -230.0);
			ADreamWorldWidgetsDisplay* Widgets = World->SpawnActor<ADreamWorldWidgetsDisplay>(FVector(At, SurfaceSetup::GroundHeight(At.X, At.Y) + 200.0),
				FRotator(0.0, 180.0, 0.0));
			Widgets->SetActorScale3D(FVector(0.45));
			Widgets->SetActorLabel(TEXT("WorldWidgets"));
		}
		// The hand-painted cloud: a bank along the north.
		if (Clouds)
		{
			ADreamCloudPaint* Paint = World->SpawnActor<ADreamCloudPaint>(FVector::ZeroVector, FRotator::ZeroRotator);
			Paint->CloudPaint->Paint = Clouds;
			Paint->CloudPaint->Size = 4000000.0;
			Paint->SetActorLabel(TEXT("CloudPaint"));
		}
		ACameraActor* Camera = World->SpawnActor<ACameraActor>(FVector(200.0, -300.0, 320.0), FRotator(-10.0, 18.0, 0.0));
		if (FProperty* AutoActivate = ACameraActor::StaticClass()->FindPropertyByName(TEXT("AutoActivateForPlayer")))
		{
			*AutoActivate->ContainerPtrToValuePtr<uint8>(Camera) = uint8(EAutoReceiveInput::Player0);
		}
		Camera->GetCameraComponent()->SetFieldOfView(80.0f);
		Camera->GetCameraComponent()->bConstrainAspectRatio = false;
		Camera->SetActorLabel(TEXT("ShotCamera"));

		const bool bSaved = SurfaceSetup::SaveAsset(World);
		World->DestroyWorld(false);
		return bSaved;
	}
}

bool DreamWorld::Setup::BuildShowcaseTerrain()
{
	UStaticMesh* Ground = LoadObject<UStaticMesh>(nullptr, TEXT("/DreamDynamicWorld/Surface/Meshes/SM_DreamSurfaceGround.SM_DreamSurfaceGround"));
	return ShowcaseSetup::EnsureFarLand(Ground) && ShowcaseSetup::EnsureRoad();
}

bool DreamWorld::Setup::BuildShowcaseMaps(UDreamSkyStyle* Style)
{
	ShowcaseSetup::FShowcaseKit Kit;
	if (!Kit.Load())
	{
		UE_LOG(LogDreamWorld, Error, TEXT("Showcase: a mesh or material is missing (compile the DreamSurface demo materials first)."));
		return false;
	}
	UDreamSkyModifier* Aurora = ShowcaseSetup::EnsureAurora();
	UDreamSkyModifier* Halo = ShowcaseSetup::EnsureHalo();
	UDreamSkyModifier* Shine = ShowcaseSetup::EnsureNoctilucent();
	UDreamSkyModifier* Storm = ShowcaseSetup::EnsureMeteors();
	ULevelSequence* Dusk = ShowcaseSetup::EnsureDuskSequence();
	UDreamCloudPainting* Clouds = ShowcaseSetup::EnsureCloudPaint();
	bool bOk = Aurora && Halo && Shine && Storm && Dusk && Clouds;
	bOk &= ShowcaseSetup::BuildOne(ShowcaseMapPackage, Style, Kit, Aurora, Halo, Shine, Storm, nullptr, Clouds);
	bOk &= ShowcaseSetup::BuildOne(ShowcaseDuskMapPackage, Style, Kit, Aurora, Halo, Shine, Storm, Dusk, Clouds);
	return bOk;
}

void DreamWorld::Setup::FillMomentSample(UDreamSkyModifier& Modifier, EMomentSample Which)
{
	FDreamSkyModifierSettings& S = Modifier.Settings;
	switch (Which)
	{
	case EMomentSample::QuestRainbow:
	{
		// (The artistic tier: the weather and the day not asked, placed and sized for the picture.)
		FDreamSkyDirectingOverride& Bow = S.Directing.AddDefaulted_GetRef();
		Bow.Effect = EDreamSkyDirected::Rainbow;
		Bow.Directing.Mode = EDreamSkyEffectMode::Art;
		Modifier.Priority = 10;
		Modifier.FadeInSeconds = 2.0f;
		Modifier.HoldSeconds = 8.0f;
		Modifier.FadeOutSeconds = 4.0f;
		break;
	}
	case EMomentSample::Memory:
		for (int32 Layer = 0; Layer < int32(EDreamSkyLayer::Num); ++Layer)
		{
			if (!FDreamSkyLayerLooks::SupportsLook(EDreamSkyLayer(Layer)))
			{
				continue;
			}
			FDreamSkyLayerLookOverride& Look = S.Looks.AddDefaulted_GetRef();
			Look.Layer = EDreamSkyLayer(Layer);
			Look.Look = EDreamSkyLayerLook::Toon;
		}
		S.bOverride_SkySaturation = true;
		S.SkySaturation = 0.6f;
		Modifier.Priority = 20;
		Modifier.FadeInSeconds = 2.0f;
		Modifier.FadeOutSeconds = 2.0f;
		Modifier.LookDissolveSeconds = 2.0f;
		break;
	case EMomentSample::BossEclipse:
	{
		S.bOverride_SolarEclipse = true;
		S.SolarEclipse = 1.0f;
		FDreamSkyDirectingOverride& Dark = S.Directing.AddDefaulted_GetRef();
		Dark.Effect = EDreamSkyDirected::Eclipse;
		Dark.Directing.Mode = EDreamSkyEffectMode::Custom;
		Dark.Directing.Waive = 1.0f;
		Dark.Directing.Presence = 1.0f;
		S.bOverride_SunPlace = true;
		S.SunPlace.Frame = EDreamSkySunFrame::FromView;
		S.SunPlace.Azimuth = 0.0f;
		S.SunPlace.Elevation = 15.0f;
		Modifier.bPauseClock = true;
		Modifier.Priority = 30;
		Modifier.FadeInSeconds = 4.0f;
		Modifier.FadeOutSeconds = 4.0f;
		break;
	}
	default:
		break;
	}
}

bool DreamWorld::Setup::BuildMomentSamples()
{
	bool bOk = true;
	for (int32 Which = 0; Which < int32(EMomentSample::Num); ++Which)
	{
		UDreamSkyModifier* Moment = ShowcaseSetup::FreshAsset<UDreamSkyModifier>(MomentSamplePackages[Which]);
		FillMomentSample(*Moment, EMomentSample(Which));
		bOk &= SurfaceSetup::SaveAsset(Moment);
	}
	return bOk;
}