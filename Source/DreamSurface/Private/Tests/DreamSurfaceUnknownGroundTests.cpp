// Copyright DreamMoon. All Rights Reserved.

// Where the wind's runtime terrain map has no ground (captured, nothing there: the ground is tagged pass-through, or there
// is none) or has not captured yet, nothing that reads its heights may take a made-up height for ground: no lows
// (puddles), floods, lees, roofs or wind from it, whatever height the camera is at. Each test also checks, on ground that
// is captured, that the thing it looks for is there to be found. Needs a renderer.

#include "DreamSurfaceMaps.h"
#include "DreamSurfaceSettings.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWaterBody.h"
#include "DreamWeather.h"
#include "DreamWeatherChannels.h"
#include "DreamWeatherModule.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSelector.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWindSettings.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSurfaceUnknownGroundTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	using namespace DreamWeather::Tags;
	using FChannels = TArray<TPair<FGameplayTag, float>>;

	/** The heights' values for "captured, nothing there" and "not captured yet" (cm), written out: the contract under test. */
	constexpr float Unknown = -1.0e7f;
	constexpr float NotCaptured = -2.0e7f;

	bool CanRun(FAutomationTestBase& Test)
	{
		if (FApp::CanEverRender() && !GUsingNullRHI)
		{
			return true;
		}
		Test.AddInfo(TEXT("No RHI: skipped (run it in an editor that renders)."));
		return false;
	}

	UDreamWeatherPreset* MakePreset(const FChannels& Channels)
	{
		UDreamWeatherPreset* Preset = NewObject<UDreamWeatherPreset>(GetTransientPackage());
		for (const TPair<FGameplayTag, float>& C : Channels)
		{
			Preset->Channels.Add(C.Key, C.Value);
		}
		return Preset;
	}

	/** A game world with the clock, the wind, the weather and the surfaces, the cover map redrawn every frame (whether a
	 *  redraw falls on a bad frame must not be left to chance). Nothing stands in it. */
	struct FRig
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamWindSubsystem* Wind = nullptr;
		UDreamSurfaceSubsystem* Surface = nullptr;
		FActorSpawnParameters Params;
		float OldInterval = 0.0f;

		explicit FRig(const FChannels& Channels)
		{
			UDreamSurfaceSettings* Settings = GetMutableDefault<UDreamSurfaceSettings>();
			OldInterval = Settings->CoverInterval;
			Settings->CoverInterval = 0.0f;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			World = UWorld::CreateWorld(EWorldType::Game, false);
			Clock = World->GetSubsystem<UDreamWorldSubsystem>();
			Wind = World->GetSubsystem<UDreamWindSubsystem>();
			Surface = World->GetSubsystem<UDreamSurfaceSubsystem>();
			ADreamWeather* Weather = World->SpawnActor<ADreamWeather>(Params);
			UDreamWeatherSelector_Fixed* Fixed = NewObject<UDreamWeatherSelector_Fixed>(Weather);
			Fixed->Preset = MakePreset(Channels);
			Weather->Selector = Fixed;
			FDreamWorldClockConfig Config;
			Config.StartTime = FDateTime(2026, 6, 21, 10, 0, 0);
			Config.bAnimate = false;
			Config.Seed = 5;
			Clock->ApplyClockConfig(Config, true);
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
		}

		~FRig()
		{
			World->DestroyWorld(false);
			GetMutableDefault<UDreamSurfaceSettings>()->CoverInterval = OldInterval;
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		}

		/** A thin slab, the middle of its top at a point (thin: a tilted one shows the capture no side worth a texel). */
		AStaticMeshActor* Slab(const FVector& Top, const FVector2D& Size, const FRotator& Turn = FRotator::ZeroRotator)
		{
			AStaticMeshActor* A = World->SpawnActor<AStaticMeshActor>(Top - Turn.RotateVector(FVector(0.0, 0.0, 1.0)), Turn, Params);
			A->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			A->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			A->SetActorScale3D(FVector(Size.X / 100.0, Size.Y / 100.0, 0.02));
			return A;
		}

		void Pond(const FVector& At, double HalfSize)
		{
			AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
			UDreamWaterBodyComponent* Body = NewObject<UDreamWaterBodyComponent>(Actor, TEXT("Water"));
			Actor->SetRootComponent(Body);
			Body->Extent = FVector2D(HalfSize, HalfSize);
			Body->Depth = 100.0f;
			Body->bHold = true;
			Body->bCaustics = false;
			// (in place before it registers: it takes its level from where it is then)
			Body->SetRelativeLocation(At);
			Body->RegisterComponent();
		}

		void Frame(const FVector& View, int32 Count = 1)
		{
			for (int32 i = 0; i < Count; ++i)
			{
				Clock->ReportView(View, FRotator::ZeroRotator, true);
				Wind->ReportViewOrigin(View, true);
				Wind->Tick(1.0f / 30.0f);
				Clock->Tick(1.0f / 30.0f);
				FlushRenderingCommands();
			}
		}

		/** Frames in which every refresh strip of both levels is captured once (the levels take turns). */
		int32 Cycle() const
		{
			const UDreamWindSettings* S = UDreamWindSettings::Get();
			return 2 * S->RuntimeRefreshStrips * FMath::Max(S->RuntimeRefreshInterval, 1);
		}

		void Settle(const FVector& View) { Frame(View, 2 * Cycle() + 20); }

		/** Runs the clock on, the surface maps following every step. */
		void RunHours(double Hours, const FVector& View)
		{
			const double End = Clock->GetWorldSeconds() + Hours * 3600.0;
			while (Clock->GetWorldSeconds() < End - 1.0)
			{
				Clock->SetWorldSeconds(FMath::Min(Clock->GetWorldSeconds() + UDreamSurfaceSubsystem::StepSeconds(), End));
				Frame(View, 2 * FMath::Max(UDreamSurfaceSettings::Get()->IntegrateSlices, 1) + 2);
			}
		}
	};

	/** A map read back whole. */
	struct FReadMap
	{
		TArray<FLinearColor> Pixels;
		int32 Size = 0;

		explicit FReadMap(UTextureRenderTarget2D* Map)
		{
			FlushRenderingCommands();
			if (Map && Map->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels) && Pixels.Num() == Map->SizeX * Map->SizeX)
			{
				Size = Map->SizeX;
			}
		}

		bool IsValid() const { return Size > 0; }

		/** A wind level's texel over a world point (a ring buffer: DW_UnpackL1Level's z is 1 / the window's width). */
		FLinearColor Ring(const FVector4f& Level, double X, double Y) const
		{
			const double U = X * Level.Z, V = Y * Level.Z;
			const int32 Tx = FMath::Clamp(int32((U - FMath::FloorToDouble(U)) * Size), 0, Size - 1);
			const int32 Ty = FMath::Clamp(int32((V - FMath::FloorToDouble(V)) * Size), 0, Size - 1);
			return Pixels[Ty * Size + Tx];
		}

		/** A near surface map's texel over a world point. */
		FLinearColor Near(const FDreamSurfaceMaps& Maps, const FVector2D& P) const
		{
			const FVector2D UV = (P - Maps.GetNearCenter()) / Maps.GetNearExtent() + 0.5;
			return Pixels[FMath::Clamp(int32(UV.Y * Size), 0, Size - 1) * Size + FMath::Clamp(int32(UV.X * Size), 0, Size - 1)];
		}
	};
}

// ---- Lows (puddles) ------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceEmptyGroundLowTest, "DreamSurface.Gpu.EmptyGroundLow", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceEmptyGroundLowTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	// Real ground over y -6000..-2000, its top at 0; nothing beside it.
	FRig R({ { Channel_CloudCoverage, 1.0f }, { Channel_Precipitation, 0.9f } });
	AStaticMeshActor* Slab = R.Slab(FVector(0.0, -4000.0, 0.0), FVector2D(12000.0, 4000.0));
	constexpr double EmptyY = 2000.0, GroundY = -4000.0;
	auto Read = [&R](double Y, TArray<float>& Heights, TArray<float>& Lows)
	{
		Heights.Reset();
		Lows.Reset();
		const FDreamSurfaceMaps* Maps = R.Surface->GetMaps();
		const FDreamWindFrameData& F = R.Wind->GetFrameData();
		const FReadMap Height(F.L1NearHeight.Get());
		const FReadMap Cover(Maps ? Maps->GetCoverMap() : nullptr);
		if (!Height.IsValid() || !Cover.IsValid() || F.L1Near.W < 0.5f)
		{
			return false;
		}
		for (double X = -4000.0; X <= 4000.0; X += 50.0)
		{
			Heights.Add(Height.Ring(F.L1Near, X, Y).R);
			Lows.Add(Cover.Near(*Maps, FVector2D(X, Y)).B);
		}
		return true;
	};
	auto Largest = [](const TArray<float>& V) { float Out = 0.0f; for (float A : V) { Out = FMath::Max(Out, FMath::Abs(A)); } return Out; };

	R.Settle(FVector(0.0, 0.0, 320.0));
	TArray<float> H, L, GroundH, GroundL;
	if (!TestTrue(TEXT("the terrain map and the cover map run in this world"), Read(EmptyY, H, L) && Read(GroundY, GroundH, GroundL)))
	{
		return false;
	}
	TestTrue(TEXT("control: the slab's top is captured"), Largest(GroundH) < 0.1f);
	TestTrue(TEXT("settled: where no ground was captured, the height says so"), FMath::Min(H) == Unknown && FMath::Max(H) == Unknown);
	TestTrue(TEXT("settled: no low there, nor on the flat slab"), Largest(L) == 0.0f && Largest(GroundL) < 0.01f);

	// Nothing but the view's height changes, over whole refresh cycles: the strips redrawn and those not yet must agree.
	for (const double Z : { 280.0, 150.0 })
	{
		float WorstLow = 0.0f, WorstApart = 0.0f;
		bool bGroundStays = true, bRead = true;
		for (int32 i = 0; i < R.Cycle() + 20; ++i)
		{
			R.Frame(FVector(0.0, 0.0, Z));
			TArray<float> NowH, NowL, NowGroundH, NowGroundL;
			bRead = bRead && Read(EmptyY, NowH, NowL) && Read(GroundY, NowGroundH, NowGroundL);
			if (bRead)
			{
				WorstLow = FMath::Max(WorstLow, Largest(NowL));
				WorstApart = FMath::Max(WorstApart, FMath::Max(NowH) - FMath::Min(NowH));
				bGroundStays = bGroundStays && NowGroundH == GroundH && NowGroundL == GroundL;
			}
		}
		AddInfo(FString::Printf(TEXT("view to %.0f cm: the empty ground's largest |Low| %.3f cm, its heights up to %.1f cm apart"), Z, WorstLow, WorstApart));
		TestTrue(FString::Printf(TEXT("view to %.0f cm: every frame's maps could be read"), Z), bRead);
		TestTrue(FString::Printf(TEXT("view to %.0f cm: no low where no ground was captured"), Z), WorstLow == 0.0f && WorstApart == 0.0f);
		TestTrue(FString::Printf(TEXT("control, view to %.0f cm: the captured slab stays as it was, to the bit"), Z), bGroundStays);
	}

	// The refresh does run here: every strip finds the slab 20 cm higher (or the part above proved nothing).
	Slab->AddActorWorldOffset(FVector(0.0, 0.0, 20.0));
	R.Frame(FVector(0.0, 0.0, 150.0), R.Cycle() + 20);
	if (TestTrue(TEXT("read again"), Read(GroundY, GroundH, GroundL)))
	{
		TestTrue(TEXT("control: the refresh found the raised slab everywhere"), FMath::Min(GroundH) > 19.5f && FMath::Max(GroundH) < 20.5f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceGroundEdgeLowTest, "DreamSurface.Gpu.GroundEdgeLow", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceGroundEdgeLowTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	// Islands of even ground with nothing round them: an even slope is no hollow, up to its very edge, however the edge
	// lies to the map's texels. A real dip by an edge is the control.
	FRig R({ { Channel_CloudCoverage, 0.05f } });
	struct FIsland
	{
		const TCHAR* Name;
		FVector2D At;
		FRotator Turn;
	};
	const double Slope = FMath::RadiansToDegrees(FMath::Atan(0.1));
	const FIsland Islands[] = {
		{ TEXT("flat"), FVector2D(-4000.0, -4000.0), FRotator::ZeroRotator },
		{ TEXT("flat, turned 30 degrees"), FVector2D(0.0, -4000.0), FRotator(0.0, 30.0, 0.0) },
		{ TEXT("a 10 % slope along x"), FVector2D(4000.0, -4000.0), FRotator(Slope, 0.0, 0.0) },
		{ TEXT("a 10 % slope along y"), FVector2D(-4000.0, 0.0), FRotator(0.0, 0.0, Slope) },
		{ TEXT("a 10 % slope turned 30 degrees"), FVector2D(0.0, 0.0), FRotator(Slope, 30.0, 0.0) },
		{ TEXT("a 10 % slope turned 45 degrees"), FVector2D(4000.0, 0.0), FRotator(Slope, 45.0, 0.0) },
	};
	for (const FIsland& I : Islands)
	{
		R.Slab(FVector(I.At, 100.0), FVector2D(2000.0, 2000.0), I.Turn);
	}
	// The control: flat ground with a trough 20 cm deep and 2 m wide, 4 m from where the ground ends (x -1000 of it).
	const FVector2D Dip(0.0, 4500.0);
	R.Slab(FVector(Dip.X - 800.0, Dip.Y, 100.0), FVector2D(400.0, 2000.0));
	R.Slab(FVector(Dip.X - 500.0, Dip.Y, 80.0), FVector2D(200.0, 2000.0));
	R.Slab(FVector(Dip.X + 300.0, Dip.Y, 100.0), FVector2D(1400.0, 2000.0));

	for (const double Z : { 500.0, 460.0 })
	{
		const bool bMoved = Z < 500.0;
		TMap<FString, float> Worst;
		float WorstVoid = 0.0f;
		int32 OnGround = 0, InVoid = 0;
		const int32 Looks = bMoved ? R.Cycle() + 20 : 1;
		if (!bMoved)
		{
			R.Settle(FVector(0.0, 0.0, Z));
		}
		for (int32 Look = 0; Look < Looks; ++Look)
		{
			if (bMoved)
			{
				R.Frame(FVector(0.0, 0.0, Z));
			}
			const FDreamSurfaceMaps* Maps = R.Surface->GetMaps();
			const FDreamWindFrameData& F = R.Wind->GetFrameData();
			const FReadMap Height(F.L1NearHeight.Get());
			const FReadMap Cover(Maps ? Maps->GetCoverMap() : nullptr);
			if (!TestTrue(TEXT("the maps could be read"), Height.IsValid() && Cover.IsValid()))
			{
				return false;
			}
			for (const FIsland& I : Islands)
			{
				for (double Y = -1475.0; Y < 1500.0; Y += 50.0)
				{
					for (double X = -1475.0; X < 1500.0; X += 50.0)
					{
						const FVector2D P = I.At + FVector2D(X, Y);
						const float Low = FMath::Abs(Cover.Near(*Maps, P).B);
						if (Height.Ring(F.L1Near, P.X, P.Y).R > -1.0e5f + 1000.0f)
						{
							Worst.FindOrAdd(I.Name) = FMath::Max(Worst.FindOrAdd(I.Name), Low);
							++OnGround;
						}
						else
						{
							WorstVoid = FMath::Max(WorstVoid, Low);
							++InVoid;
						}
					}
				}
			}
			if (Look == Looks - 1)
			{
				const float InDip = Cover.Near(*Maps, Dip + FVector2D(-475.0, 25.0)).B;
				AddInfo(FString::Printf(TEXT("view at %.0f cm: the trough's low %.2f cm"), Z, InDip));
				TestTrue(FString::Printf(TEXT("control, view at %.0f cm: a real dip by the ground's edge is still a low"), Z), InDip > 5.0f);
			}
		}
		FString Said;
		for (const TPair<FString, float>& W : Worst)
		{
			Said += FString::Printf(TEXT(" %s %.3f;"), *W.Key, W.Value);
			TestTrue(FString::Printf(TEXT("view at %.0f cm: %s: no false hollow or rise up to its edge (|Low| %.3f cm)"), Z, *W.Key, W.Value), W.Value < 0.5f);
		}
		AddInfo(FString::Printf(TEXT("view at %.0f cm (%s): largest |Low| cm:%s nothing captured %.3f (%d and %d texels looked at)"),
			Z, bMoved ? TEXT("every frame of a cycle after the move") : TEXT("settled"), *Said, WorstVoid, OnGround, InVoid));
		TestEqual(FString::Printf(TEXT("view at %.0f cm: every island was found"), Z), Worst.Num(), int32(UE_ARRAY_COUNT(Islands)));
		TestTrue(FString::Printf(TEXT("view at %.0f cm: no low beside the islands"), Z), InVoid > 0 && WorstVoid == 0.0f);
	}
	return true;
}

// ---- Floods and the wind where a surface lies --------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceUnknownGroundFloodTest, "DreamSurface.Gpu.UnknownGroundFlood", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceUnknownGroundFloodTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	// A pond where no ground is known, and one standing half a metre over captured ground (the control).
	FRig R({ { Channel_CloudCoverage, 0.05f } });
	R.Slab(FVector(0.0, -3000.0, 0.0), FVector2D(3000.0, 3000.0));
	R.Pond(FVector(0.0, 3000.0, 50.0), 800.0);
	R.Pond(FVector(0.0, -3000.0, 50.0), 800.0);
	const FVector View(0.0, 0.0, 320.0);
	R.Settle(View);
	R.RunHours(1.0, View);
	const FDreamSurfaceMaps* Maps = R.Surface->GetMaps();
	const FReadMap Hail(Maps ? Maps->GetNearHailMap() : nullptr);
	if (!TestTrue(TEXT("the near map could be read"), Hail.IsValid()))
	{
		return false;
	}
	const float OverNothing = Hail.Near(*Maps, FVector2D(0.0, 3000.0)).G, OverGround = Hail.Near(*Maps, FVector2D(0.0, -3000.0)).G;
	AddInfo(FString::Printf(TEXT("flooded: the pond over nothing %.3f, over the ground %.3f"), OverNothing, OverGround));
	TestEqual(TEXT("control: under the pond the captured ground is flooded"), OverGround, 1.0f, 0.01f);
	TestEqual(TEXT("where no ground is known, none is flooded"), OverNothing, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceUnknownGroundWindTest, "DreamSurface.Gpu.UnknownGroundWindFactor", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceUnknownGroundWindTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	// A short windy snowfall on a captured island, a wall across the wind on it. Where nothing is known the wind factor is
	// 1, beside the island as far from it: the snow there is the same to the bit. The wall's lee is the control.
	FRig R({ { Channel_CloudCoverage, 0.05f }, { Channel_Temperature, -25.0f }, { Channel_Wind, 0.9f } });
	R.Slab(FVector(0.0, 0.0, 0.0), FVector2D(3000.0, 3000.0));
	const FVector View(0.0, 0.0, 320.0);
	R.Frame(View, 2);
	const FVector WindDir = R.Wind->GetGlobalWindDirection();
	const FVector2D Down = FVector2D(WindDir.X, WindDir.Y).GetSafeNormal();
	const FVector2D Side(-Down.Y, Down.X);
	AStaticMeshActor* Wall = R.Slab(FVector(Down * -700.0, 0.0), FVector2D(200.0, 1400.0), FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(Down.Y, Down.X)), 0.0));
	Wall->SetActorScale3D(FVector(2.0, 14.0, 6.0));
	R.Settle(View);
	R.World->GetSubsystem<UDreamWeatherSubsystem>()->ForceWeather(MakePreset({ { Channel_CloudCoverage, 1.0f }, { Channel_Precipitation, 0.4f }, { Channel_SnowRatio, 1.0f },
		{ Channel_Temperature, -25.0f }, { Channel_Wind, 0.9f } }), 0.0f);
	R.RunHours(1.0, View);
	const FDreamSurfaceMaps* Maps = R.Surface->GetMaps();
	const FReadMap State(Maps ? Maps->GetNearMap() : nullptr);
	if (!TestTrue(TEXT("the near map could be read"), State.IsValid()))
	{
		return false;
	}
	auto Snow = [&](const FVector2D& P) { return State.Near(*Maps, P).B; };
	const float Open = Snow(Side * 5800.0), Lee = Snow(Down * -300.0);
	AddInfo(FString::Printf(TEXT("snow: far from the island %.4f, in the wall's lee on it %.4f"), Open, Lee));
	TestTrue(TEXT("some snow lies, not the most there can be"), Open > 0.001f && Open < 0.9f);
	TestTrue(TEXT("control: more snow lies in a captured wall's lee"), Lee > 1.2f * Open);
	for (const double Away : { 2000.0, 2500.0, 3500.0 })
	{
		for (const FVector2D& Dir : { Down, Down * -1.0, Side, Side * -1.0 })
		{
			const float Here = Snow(Dir * Away);
			TestTrue(FString::Printf(TEXT("%.0f m from the middle of the island towards (%.1f, %.1f), where nothing is known, the wind factor is 1 (snow %.6f, open %.6f)"),
				Away / 100.0, Dir.X, Dir.Y, Here, Open), Here == Open);
		}
	}
	return true;
}

// ---- The far level's shapes ----------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceUnknownFarShapesTest, "DreamSurface.Gpu.UnknownGroundFarShapes", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceUnknownFarShapesTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	// Islands with nothing round them: flat, a slope, a step, one cell alone. What the far level makes of the known
	// heights, worked out anew here: for each cell the plain mean of every known height in the square round it (in one
	// go, in doubles), not the shader's two passes.
	FRig R({ { Channel_CloudCoverage, 0.05f } });
	const UDreamWindSettings* S = UDreamWindSettings::Get();
	const double Cell = double(S->RuntimeFarExtent) / S->RuntimeFarResolution;
	struct FPlace
	{
		const TCHAR* Name;
		FIntPoint At;        // the far cell in its middle
		bool bFlat;
	};
	const FPlace Places[] = {
		{ TEXT("flat"), FIntPoint(0, 0), true }, { TEXT("flat, 1234.5 cm up"), FIntPoint(-60, 0), true }, { TEXT("slope"), FIntPoint(60, 0), false },
		{ TEXT("step"), FIntPoint(0, 60), false }, { TEXT("one cell"), FIntPoint(60, 60), true } };
	auto Corner = [Cell](const FIntPoint& C) { return FVector2D(C.X * Cell, C.Y * Cell); };
	R.Slab(FVector(Corner(Places[0].At), 0.0), FVector2D(10.0 * Cell, 10.0 * Cell));
	R.Slab(FVector(Corner(Places[1].At), 1234.5), FVector2D(10.0 * Cell, 10.0 * Cell));
	R.Slab(FVector(Corner(Places[2].At), 0.0), FVector2D(10.0 * Cell, 10.0 * Cell), FRotator(4.0, 25.0, 0.0));
	R.Slab(FVector(Corner(Places[3].At) - FVector2D(2.5 * Cell, 0.0), 0.0), FVector2D(5.0 * Cell, 10.0 * Cell));
	R.Slab(FVector(Corner(Places[3].At) + FVector2D(2.5 * Cell, 0.0), 300.0), FVector2D(5.0 * Cell, 10.0 * Cell));
	R.Slab(FVector(Corner(Places[4].At) + FVector2D(0.5 * Cell, 0.5 * Cell), 50.0), FVector2D(0.9 * Cell, 0.9 * Cell));

	const FDreamWindTerrainBakeSettings& Shape = S->RuntimeShape;
	const int32 Radius = FMath::Clamp(FMath::RoundToInt(Shape.BlurRadius / float(Cell) / 2.0f), 1, 32);
	for (const double Z : { 2000.0, 1500.0 })
	{
		R.Settle(FVector(0.0, 0.0, Z));
		const FDreamWindFrameData& F = R.Wind->GetFrameData();
		const FReadMap Height(F.L1FarHeight.Get());
		const FReadMap Derived(F.L1FarDerived.Get());
		if (!TestTrue(TEXT("the far level runs and could be read"), Height.IsValid() && Derived.IsValid() && F.L1Far.W > 0.5f))
		{
			return false;
		}
		auto H = [&](const FIntPoint& C) { return double(Height.Ring(F.L1Far, (C.X + 0.5) * Cell, (C.Y + 0.5) * Cell).R); };
		auto Known = [&](const FIntPoint& C) { return H(C) > -50000.0; };
		auto Mean = [&](const FIntPoint& C, double& Out)
		{
			double Sum = 0.0;
			int32 Count = 0;
			for (int32 Y = -Radius; Y <= Radius; ++Y)
			{
				for (int32 X = -Radius; X <= Radius; ++X)
				{
					const FIntPoint Q = C + FIntPoint(X, Y);
					if (Known(Q))
					{
						Sum += H(Q);
						++Count;
					}
				}
			}
			Out = Count > 0 ? Sum / Count : 0.0;
			return Count > 0;
		};
		for (const FPlace& P : Places)
		{
			int32 KnownCells = 0, UnknownCells = 0, NeighboursMissing = 0, BadUnknown = 0, NotExact = 0;
			double WorstSpeed = 0.0, WorstSteer = 0.0, LargestSteer = 0.0;
			for (int32 Y = -12; Y < 12; ++Y)
			{
				for (int32 X = -12; X < 12; ++X)
				{
					const FIntPoint C = P.At + FIntPoint(X, Y);
					const FLinearColor D = Derived.Ring(F.L1Far, (C.X + 0.5) * Cell, (C.Y + 0.5) * Cell);
					if (!Known(C))
					{
						++UnknownCells;
						BadUnknown += D.R != 1.0f || D.G != 0.0f || D.B != 0.0f ? 1 : 0;
						continue;
					}
					++KnownCells;
					// A known cell lies in its neighbours' squares: their means exist.
					double Here = 0.0, Xp = 0.0, Xm = 0.0, Yp = 0.0, Ym = 0.0;
					const bool bAll = Mean(C, Here) && Mean(C + FIntPoint(1, 0), Xp) && Mean(C - FIntPoint(1, 0), Xm) && Mean(C + FIntPoint(0, 1), Yp) && Mean(C - FIntPoint(0, 1), Ym);
					NeighboursMissing += bAll ? 0 : 1;
					const double Speed = 1.0 + Shape.ExposureGain * FMath::Clamp((H(C) - Here) / FMath::Max(double(Shape.ExposureScale), 1.0), -1.0, 1.0);
					FVector2D Steer = FVector2D(Xp - Xm, Yp - Ym) * (-Shape.SteerGain / (2.0 * Cell));
					if (Steer.Size() > Shape.MaxSteer)
					{
						Steer *= Shape.MaxSteer / Steer.Size();
					}
					WorstSpeed = FMath::Max(WorstSpeed, FMath::Abs(Speed - D.R));
					WorstSteer = FMath::Max(WorstSteer, (Steer - FVector2D(D.G, D.B)).Size());
					LargestSteer = FMath::Max(LargestSteer, Steer.Size());
					NotExact += D.R != 1.0f || D.G != 0.0f || D.B != 0.0f ? 1 : 0;
				}
			}
			AddInfo(FString::Printf(TEXT("view at %.0f cm, %s: %d known cells, %d not; off the worked-out speed by up to %.6f, steering by up to %.6f (the largest due %.4f); speed not 1 or steered on %d"),
				Z, P.Name, KnownCells, UnknownCells, WorstSpeed, WorstSteer, LargestSteer, NotExact));
			const FString At = FString::Printf(TEXT("view at %.0f cm, %s: "), Z, P.Name);
			TestTrue(*(At + TEXT("there are known cells and unknown ones")), KnownCells > 0 && UnknownCells > 0);
			TestEqual(*(At + TEXT("every known cell's neighbours have a mean")), NeighboursMissing, 0);
			TestEqual(*(At + TEXT("cells with no known ground: exactly 1, no steering")), BadUnknown, 0);
			TestTrue(*(At + TEXT("the speed-up is the known heights' own")), WorstSpeed < 1.0e-4);
			TestTrue(*(At + TEXT("the steering is the known heights' own")), WorstSteer < 1.0e-4);
			if (P.bFlat)
			{
				TestEqual(*(At + TEXT("on flat ground the speed is exactly 1 and nothing steers")), NotExact, 0);
			}
			else
			{
				TestTrue(*(At + TEXT("control: this ground does shape the wind")), NotExact > 0 && LargestSteer > 0.01);
			}
		}
	}
	return true;
}

// ---- Cells not captured yet ----------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceNotCapturedTest, "DreamSurface.Gpu.GroundNotCapturedYet", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceNotCapturedTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	// Another world leaves the shared maps full of ground 30 m up.
	{
		FRig Before({ { Channel_CloudCoverage, 0.05f } });
		Before.Slab(FVector(0.0, 0.0, 3000.0), FVector2D(230000.0, 230000.0));
		Before.Settle(FVector(0.0, 0.0, 4000.0));
		const FDreamWindFrameData& F = Before.Wind->GetFrameData();
		const FReadMap Far(F.L1FarHeight.Get());
		TestTrue(TEXT("control: the world before left its ground in the far level"), Far.IsValid() && FMath::IsNearlyEqual(Far.Ring(F.L1Far, 50000.0, 50000.0).R, 3000.0f, 1.0f));
	}
	FRig R({ { Channel_CloudCoverage, 0.05f } });
	// Blocks 5 m high at the window's -x and -y edges: the cells that come in at +x and +y wrap onto them.
	R.Slab(FVector(-11200.0, 0.0, 500.0), FVector2D(2000.0, 8000.0));
	R.Slab(FVector(0.0, -11200.0, 500.0), FVector2D(8000.0, 2000.0));
	const FVector View(0.0, 0.0, 320.0);

	// The first frame captures the near level; the far one has nothing of this world's yet, and nothing else's.
	R.Frame(View);
	{
		const FDreamWindFrameData& F = R.Wind->GetFrameData();
		const FReadMap Height(F.L1FarHeight.Get());
		const FReadMap Derived(F.L1FarDerived.Get());
		if (!TestTrue(TEXT("the far level could be read"), Height.IsValid() && Derived.IsValid()))
		{
			return false;
		}
		int32 Stale = 0, BadDerived = 0;
		for (int32 i = 0; i < Height.Pixels.Num(); ++i)
		{
			Stale += Height.Pixels[i].R != NotCaptured ? 1 : 0;
			const FLinearColor& D = Derived.Pixels[i];
			BadDerived += D.R != 1.0f || D.G != 0.0f || D.B != 0.0f || D.A > -1.0e6f ? 1 : 0;
		}
		AddInfo(FString::Printf(TEXT("first frame: far level on (mode %.0f); %d of %d cells hold something else than \"not captured\" (the first %.1f cm), %d of its derived cells shape the wind"),
			F.L1Far.W, Stale, Height.Pixels.Num(), Height.Pixels[0].R, BadDerived));
		TestTrue(TEXT("first frame: the far level is on (or there was nothing to check)"), F.L1Far.W > 0.5f);
		TestEqual(TEXT("first frame: no height of another world's"), Stale, 0);
		TestEqual(TEXT("first frame: nor anything derived from one"), BadDerived, 0);
	}

	R.Settle(View);
	{
		const FDreamWindFrameData& F = R.Wind->GetFrameData();
		const FReadMap Height(F.L1NearHeight.Get());
		TestTrue(TEXT("control: the blocks are captured"), Height.IsValid() && FMath::IsNearlyEqual(Height.Ring(F.L1Near, -11200.0, 0.0).R, 500.0f, 1.0f)
			&& FMath::IsNearlyEqual(Height.Ring(F.L1Near, 0.0, -11200.0).R, 500.0f, 1.0f));
	}
	// The window moves diagonally: one strip is captured a frame, the other waits. Nothing stands in either.
	const FVector Moved(3300.0, 3300.0, 320.0);
	bool bSawWaiting = false;
	for (int32 Frame = 1; Frame <= 4; ++Frame)
	{
		R.Frame(Moved);
		const FDreamWindFrameData& F = R.Wind->GetFrameData();
		const FReadMap Height(F.L1NearHeight.Get());
		const FReadMap Derived(F.L1NearDerived.Get());
		if (!TestTrue(TEXT("the near level could be read"), Height.IsValid() && Derived.IsValid()))
		{
			return false;
		}
		TestTrue(TEXT("control: the window moved"), F.L1Near.X > 3000.0f && F.L1Near.Y > 3000.0f);
		int32 Stale = 0, Waiting = 0, GhostLee = 0, Cells = 0;
		float Worst = NotCaptured;
		for (double Along = -9000.0; Along < 15900.0; Along += 100.0)
		{
			for (double In = 12850.0; In < 16000.0; In += 100.0)
			{
				for (const FVector2D& P : { FVector2D(In, Along), FVector2D(Along, In) })
				{
					const float H = Height.Ring(F.L1Near, P.X, P.Y).R;
					++Cells;
					Stale += H != Unknown && H != NotCaptured ? 1 : 0;
					Waiting += H == NotCaptured ? 1 : 0;
					GhostLee += Derived.Ring(F.L1Near, P.X, P.Y).A > -1.0e6f ? 1 : 0;
					Worst = FMath::Max(Worst, H);
				}
			}
		}
		bSawWaiting = bSawWaiting || Waiting > 0;
		AddInfo(FString::Printf(TEXT("%d frame(s) after the move: of %d cells that came in, %d hold a made-up height (the highest %.1f cm), %d wait for their capture, %d have a lee of something that is not there"),
			Frame, Cells, Stale, Worst, Waiting, GhostLee));
		TestEqual(FString::Printf(TEXT("%d frame(s) after the move: no height from the window's other side"), Frame), Stale, 0);
		TestEqual(FString::Printf(TEXT("%d frame(s) after the move: nor a lee derived from one"), Frame), GhostLee, 0);
	}
	TestTrue(TEXT("a strip was seen waiting for its capture (or there was nothing to check)"), bSawWaiting);
	return true;
}

// ---- A camera higher than the capture reaches ------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceHighCameraTest, "DreamSurface.Gpu.GroundFromHighCamera", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceHighCameraTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	// The capture sees ground down to 100000 cm below the camera. Higher up there is no ground to know, and none is made up:
	// no roof over the real ground, no lee.
	FRig R({ { Channel_CloudCoverage, 0.05f } });
	R.Slab(FVector(0.0, 0.0, 0.0), FVector2D(3000.0, 3000.0));
	for (const double Z : { 320.0, 90000.0, 150000.0, 320.0 })
	{
		const bool bReaches = Z < 100000.0;
		R.Settle(FVector(0.0, 0.0, Z));
		const FDreamSurfaceMaps* Maps = R.Surface->GetMaps();
		const FDreamWindFrameData& F = R.Wind->GetFrameData();
		const FReadMap Height(F.L1NearHeight.Get());
		const FReadMap Derived(F.L1NearDerived.Get());
		const FReadMap Cover(Maps ? Maps->GetCoverMap() : nullptr);
		if (!TestTrue(TEXT("the maps could be read"), Height.IsValid() && Derived.IsValid() && Cover.IsValid()))
		{
			return false;
		}
		const float Ground = Height.Ring(F.L1Near, 0.0, 0.0).R, Nothing = Height.Ring(F.L1Near, 4000.0, 4000.0).R;
		const FLinearColor Over = Cover.Near(*Maps, FVector2D::ZeroVector), Beside = Cover.Near(*Maps, FVector2D(4000.0, 4000.0));
		float Lee = NotCaptured;
		for (const FLinearColor& D : Derived.Pixels)
		{
			Lee = FMath::Max(Lee, D.A);
		}
		AddInfo(FString::Printf(TEXT("camera %.0f m up: the ground at 0 reads %.1f cm (cover map %.1f, strength %.1f), nothing reads %.1f (cover map %.1f, strength %.1f); the highest lee %.1f cm"),
			Z / 100.0, Ground, Over.R, Over.G, Nothing, Beside.R, Beside.G, Lee));
		const FString At = FString::Printf(TEXT("camera %.0f m up: "), Z / 100.0);
		TestEqual(*(At + TEXT("no ground where there is none")), Nothing, Unknown);
		TestTrue(*(At + TEXT("and nothing overhead there")), Beside.G == 0.0f && Beside.B == 0.0f);
		if (bReaches)
		{
			TestEqual(*(At + TEXT("control: the ground is known")), Ground, 0.0f, 0.1f);
			TestTrue(*(At + TEXT("control: the cover map has its height")), FMath::IsNearlyEqual(Over.R, 0.0f, 0.1f) && Over.G == 1.0f);
		}
		else
		{
			TestEqual(*(At + TEXT("the ground out of reach is not known")), Ground, Unknown);
			TestTrue(*(At + TEXT("and has nothing overhead")), Over.G == 0.0f);
			TestTrue(*(At + TEXT("nor is there any lee")), Lee < -1.0e6f);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
