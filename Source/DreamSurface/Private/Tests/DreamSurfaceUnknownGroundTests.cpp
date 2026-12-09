// Copyright DreamMoon. All Rights Reserved.

// Where the wind's runtime terrain map has no ground (captured, nothing there: the ground is tagged pass-through, or there
// is none) or has not captured yet, nothing that reads its heights may take a made-up height for ground: no lows
// (puddles), floods, lees, roofs or wind from it, whatever height the camera is at. Each test also checks, on ground that
// is captured, that the thing it looks for is there to be found. Needs a renderer.

#include "DreamSurfaceMaps.h"
#include "DreamSurfaceMask.h"
#include "DreamSurfaceRoofCapture.h"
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
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Misc/ScopeExit.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceRuntimeEdgeLowTest, "DreamSurface.Gpu.RuntimeEdgeLow", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceRuntimeEdgeLowTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	// No baked map, and the runtime map's window narrowed (128 m) so that where it stops covering lies inside the cover map
	// (its ±64 m): beyond that edge there is no height at all, and the lows of the ground just inside it may not be judged
	// against one. Even ground 30 cm under the world's origin all over; a trough 2 m wide and 20 cm deeper at x 20 m is the
	// control.
	UDreamWindSettings* WindSettings = GetMutableDefault<UDreamWindSettings>();
	const float OldExtent = WindSettings->RuntimeNearExtent;
	ON_SCOPE_EXIT { WindSettings->RuntimeNearExtent = OldExtent; };
	WindSettings->RuntimeNearExtent = 12800.0f;
	FRig R({ { Channel_CloudCoverage, 0.05f } });
	constexpr double Top = -30.0;
	R.Slab(FVector(-3050.0, 0.0, Top), FVector2D(9900.0, 16000.0));
	R.Slab(FVector(2000.0, 0.0, Top - 20.0), FVector2D(200.0, 16000.0));
	R.Slab(FVector(5050.0, 0.0, Top), FVector2D(5900.0, 16000.0));
	R.Settle(FVector(0.0, 0.0, 300.0));

	const FDreamSurfaceMaps* Maps = R.Surface->GetMaps();
	const FDreamWindFrameData& F = R.Wind->GetFrameData();
	const FReadMap Height(F.L1NearHeight.Get());
	const FReadMap Cover(Maps ? Maps->GetCoverMap() : nullptr);
	if (!TestTrue(TEXT("the terrain map and the cover map run in this world"), Height.IsValid() && Cover.IsValid() && F.L1Near.W > 0.5f))
	{
		return false;
	}
	TestTrue(TEXT("no baked map here"), F.T1.X < 0.5f);
	TestEqual(TEXT("the runtime window is 128 m"), F.L1Near.Z, 1.0f / 12800.0f, 1.0e-9f);
	const float Radius = UDreamSurfaceSettings::Get()->LowRadius;
	// How far inside the runtime map's covered square a point is (cm; DW_L1Weight > 0.99 inside it).
	const double Covered = 0.5 / F.L1Near.Z * (1.0 - 0.99 / 8.0);
	auto Inside = [&F, Covered](const FVector2D& P)
	{
		return Covered - FMath::Max(FMath::Abs(P.X - F.L1Near.X), FMath::Abs(P.Y - F.L1Near.Y));
	};
	float WorstBand = 0.0f, WorstMiddle = 0.0f;
	int32 InBand = 0, InMiddle = 0, BandCaptured = 0;
	const double Texel = Maps->GetNearExtent() / Cover.Size;
	for (int32 Ty = 0; Ty < Cover.Size; ++Ty)
	{
		for (int32 Tx = 0; Tx < Cover.Size; ++Tx)
		{
			const FVector2D P = Maps->GetNearCenter() + (FVector2D(Tx + 0.5, Ty + 0.5) * Texel - Maps->GetNearExtent() * 0.5);
			const double In = Inside(P);
			const float Low = FMath::Abs(Cover.Pixels[Ty * Cover.Size + Tx].B);
			if (In > 0.0 && In <= Radius + Texel && FMath::Abs(P.X - 2000.0) > Radius + 200.0)
			{
				WorstBand = FMath::Max(WorstBand, Low);
				++InBand;
				BandCaptured += FMath::Abs(Height.Ring(F.L1Near, P.X, P.Y).R - Top) < 1.0f ? 1 : 0;
			}
			else if (In > Radius + Texel && FMath::Abs(P.X - 2000.0) > Radius + 200.0)
			{
				WorstMiddle = FMath::Max(WorstMiddle, Low);
				++InMiddle;
			}
		}
	}
	const float InTrough = Cover.Near(*Maps, FVector2D(2000.0, 0.0)).B;
	AddInfo(FString::Printf(TEXT("the band %.0f cm inside the runtime map's edge: largest |Low| %.3f cm over %d texels (%d captured at the ground's top); "
		"the middle: %.3f cm over %d; the trough's low %.2f cm"), Radius, WorstBand, InBand, BandCaptured, WorstMiddle, InMiddle, InTrough));
	TestTrue(TEXT("control: the band lies in the cover map, its ground captured"), InBand > 0 && BandCaptured == InBand);
	TestTrue(TEXT("control: the trough is a low"), InTrough > 5.0f);
	TestTrue(TEXT("even ground in the middle is no low"), InMiddle > 0 && WorstMiddle < 0.5f);
	TestTrue(TEXT("nor by the runtime map's edge, with no baked map beyond it"), WorstBand < 0.5f);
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

// ---- The near map moving ---------------------------------------------------------------------------------------------

namespace DreamSurfaceUnknownGroundTests
{
	/** Where the near map lies (the cover and the mask maps with it): its middle and its width. */
	struct FNearPlace
	{
		FVector2D Center = FVector2D::ZeroVector;
		double Extent = 0.0;

		bool Is(const FNearPlace& Other) const { return Center.Equals(Other.Center, 0.1) && FMath::IsNearlyEqual(Extent, Other.Extent, 0.1); }
		FString Text() const { return FString::Printf(TEXT("(%.0f, %.0f) %.0f"), Center.X, Center.Y, Extent); }
	};

	/** Where the world's materials look for the near map now (DDW_SurfaceNear). */
	FNearPlace MaterialPlace(const FRig& R)
	{
		FNearPlace Out;
		FLinearColor V(0.0f, 0.0f, 0.0f, 0.0f);
		UMaterialParameterCollection* Collection = R.Clock->GetParameterCollection();
		const UMaterialParameterCollectionInstance* Instance = Collection ? R.World->GetParameterCollectionInstance(Collection) : nullptr;
		if (Instance && Instance->GetVectorParameterValue(TEXT("DDW_SurfaceNear"), V) && V.A > 0.5f && V.B > 0.0f)
		{
			Out.Center = FVector2D(-V.R, -V.G);
			Out.Extent = 1.0 / V.B;
		}
		return Out;
	}

	/** The cover and the mask maps, read back whole. */
	struct FCoverAndMask
	{
		FReadMap Cover;
		FReadMap Mask;

		explicit FCoverAndMask(const FDreamSurfaceMaps& Maps) : Cover(Maps.GetCoverMap()), Mask(Maps.GetMaskMap()) {}
		bool IsValid() const { return Cover.IsValid() && Mask.IsValid() && Cover.Size == Mask.Size; }

		/** The texel a point lies in (-1: none), for a map lying at Place. */
		int32 Texel(const FNearPlace& Place, const FVector2D& P) const
		{
			const FVector2D UV = (P - Place.Center) / Place.Extent + 0.5;
			const int32 X = FMath::FloorToInt32(UV.X * Cover.Size), Y = FMath::FloorToInt32(UV.Y * Cover.Size);
			return X >= 0 && Y >= 0 && X < Cover.Size && Y < Cover.Size ? Y * Cover.Size + X : -1;
		}

		/** The middle of a texel of a map lying at Place. */
		FVector2D Middle(const FNearPlace& Place, int32 Index) const
		{
			return Place.Center + (FVector2D(Index % Cover.Size + 0.5, Index / Cover.Size + 0.5) / Cover.Size - 0.5) * Place.Extent;
		}
	};

	/** A place where one thing the two maps hold stands out, and how that is told. */
	struct FNearProbe
	{
		enum EKind { Low, Height, Mask };
		const TCHAR* Name;
		FVector2D At;
		EKind Kind;

		/** What it stands for first, then the cover's strength (and the mask's other channels). */
		TArray<float> Values(const FCoverAndMask& Maps, int32 Index) const
		{
			const FLinearColor C = Maps.Cover.Pixels[Index], M = Maps.Mask.Pixels[Index];
			switch (Kind)
			{
			case Low: return { C.B, C.G };
			case Height: return { C.R, C.G };
			default: return { M.G, C.G, M.R, M.B, M.A };
			}
		}
		float Allowed(int32 Value) const { return Value == 0 && Kind != Mask ? 0.1f : 0.01f; }
		/** How far apart the right value and one from a wrong place must be for the probe to tell them apart. */
		float Apart() const { return Kind == Low ? 5.0f : Kind == Height ? 250.0f : 0.5f; }

		bool Same(const TArray<float>& A, const TArray<float>& B) const
		{
			bool bSame = A.Num() == B.Num();
			for (int32 i = 0; bSame && i < A.Num(); ++i)
			{
				bSame = FMath::Abs(A[i] - B[i]) <= Allowed(i);   // (a NaN is the same as nothing)
			}
			return bSame;
		}
	};

	FString NearValuesText(const TArray<float>& Values)
	{
		return FString::JoinBy(Values, TEXT(" "), [](float V) { return FString::Printf(TEXT("%.4f"), V); });
	}

	/** Frames to run from rest, and what must be seen in them. */
	struct FNearMove
	{
		FString Name;
		/** The view in each frame, and the near map's width from the first on. */
		TArray<FVector> Views;
		float Extent = 12800.0f;
		/** The first frame in which the materials read the maps at their new place. */
		int32 Switch = 0;
		/**
		 * Where the maps would lie in a frame if they were drawn at once where the near map is going (or, while the
		 * cover's interval holds them back, where they were) instead of where the materials read them. Only to know where
		 * a wrong value comes from, and that a probe would show it.
		 */
		TFunction<FNearPlace(int32)> Drawn;
		/** Let the cover's interval go by before the first frame. */
		bool bIntervalGone = false;
	};

	struct FNearMoves
	{
		FAutomationTestBase& Test;
		FRig& R;
		const TArray<FNearProbe>& Probes;

		/** Runs a move from rest at Before. From: the maps at rest over the wrong places (null: those read here at rest). */
		TUniquePtr<FCoverAndMask> Run(const FNearMove& Move, const FVector& Before, const FCoverAndMask* From = nullptr, const FNearPlace* FromPlace = nullptr)
		{
			UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
			// At rest: every slice done, and the cover drawn just now, whatever its interval.
			R.Frame(Before, 2 * FMath::Max(S->IntegrateSlices, 1) + 12);
			FPlatformProcess::Sleep(S->CoverInterval > 0.0f ? S->CoverInterval + 0.1f : 0.0f);
			const double DrawnAt = FPlatformTime::Seconds();
			R.Frame(Before);
			const FDreamSurfaceMaps* Maps = R.Surface->GetMaps();
			const FNearPlace Rest = MaterialPlace(R);
			const FVector4f LevelBefore = R.Wind->GetFrameData().L1Near;
			TUniquePtr<FCoverAndMask> Still = Maps ? MakeUnique<FCoverAndMask>(*Maps) : nullptr;
			if (!Test.TestTrue(Move.Name + TEXT(": the maps can be read"), Still && Still->IsValid() && Rest.Extent > 0.0))
			{
				return nullptr;
			}
			Test.AddInfo(FString::Printf(TEXT("%s: at rest at %s, cover CRC %08x, mask CRC %08x"), *Move.Name, *Rest.Text(),
				FCrc::MemCrc32(Still->Cover.Pixels.GetData(), Still->Cover.Pixels.Num() * sizeof(FLinearColor)),
				FCrc::MemCrc32(Still->Mask.Pixels.GetData(), Still->Mask.Pixels.Num() * sizeof(FLinearColor))));
			const FCoverAndMask& Wrongs = From ? *From : *Still;
			const FNearPlace WrongsPlace = FromPlace ? *FromPlace : Rest;

			// What each probe shows at rest; it must be there to be missed.
			TArray<TArray<float>> Right;
			for (const FNearProbe& P : Probes)
			{
				const int32 Index = Still->Texel(Rest, P.At);
				Right.Add(Index >= 0 ? P.Values(*Still, Index) : TArray<float>());
				const TArray<float>& V = Right.Last();
				const bool bThere = V.Num() > 0 && (P.Kind == FNearProbe::Low ? FMath::Abs(V[0]) >= 5.0f
					: P.Kind == FNearProbe::Height ? V[0] >= 250.0f && V[1] >= 0.9f : V[0] <= 0.3f);
				Test.TestTrue(FString::Printf(TEXT("%s: control: the %s is there (%s)"), *Move.Name, P.Name, *NearValuesText(V)), bThere);
				if (!bThere)
				{
					return nullptr;
				}
			}
			if (Move.bIntervalGone)
			{
				FPlatformProcess::Sleep(S->CoverInterval + 0.1f);
			}

			S->NearMapExtent = Move.Extent;
			const double Snap = Move.Extent / 8.0;
			int32 Expected = 0, AsExpected = 0, FromThere = 0, Elsewhere = 0;
			TArray<FString> WrongFrames;
			double Took = 0.0;
			for (int32 i = 0; i < Move.Views.Num(); ++i)
			{
				R.Frame(Move.Views[i]);
				const FNearPlace Place = MaterialPlace(R);
				const FNearPlace Own{ Maps->GetNearCenter(), Maps->GetNearExtent() };
				const FNearPlace Target{ FVector2D(FMath::GridSnap(Move.Views[i].X, Snap), FMath::GridSnap(Move.Views[i].Y, Snap)), Move.Extent };
				const FNearPlace Wanted = i < Move.Switch ? Rest : Target;
				Test.TestTrue(FString::Printf(TEXT("%s, frame %d: the materials read at %s (%s wanted), where the near map says it is (%s)"), *Move.Name, i,
					*Place.Text(), *Wanted.Text(), *Own.Text()), Place.Is(Wanted) && Place.Is(Own));
				const FCoverAndMask Now(*Maps);
				Took = FPlatformTime::Seconds() - DrawnAt;
				if (!Test.TestTrue(FString::Printf(TEXT("%s, frame %d: the maps can be read"), *Move.Name, i), Now.IsValid() && Place.Extent > 0.0))
				{
					return nullptr;
				}
				const FNearPlace Drawn = Move.Drawn ? Move.Drawn(i) : Place;
				for (int32 k = 0; k < Probes.Num(); ++k)
				{
					const FNearProbe& P = Probes[k];
					const int32 Index = Now.Texel(Place, P.At);
					const TArray<float> Got = Index >= 0 ? P.Values(Now, Index) : TArray<float>();
					// Where the texel would lie if the map lay at Drawn, and what was at rest there.
					const FVector2D There = Index >= 0 ? Now.Middle(Drawn, Index) : FVector2D::ZeroVector;
					const int32 ThereIndex = Wrongs.Texel(WrongsPlace, There);
					const TArray<float> Wrong = ThereIndex >= 0 ? P.Values(Wrongs, ThereIndex) : TArray<float>();
					const bool bMisplaced = !Drawn.Is(Place);
					bool bFinite = Got.Num() == Right[k].Num();
					for (const float V : Got)
					{
						bFinite = bFinite && FMath::IsFinite(V);
					}
					const bool bApart = !bMisplaced || (Wrong.Num() > 0 && FMath::Abs(Wrong[0] - Right[k][0]) >= P.Apart());
					if (!bFinite || !bApart)
					{
						Test.AddError(FString::Printf(TEXT("%s, frame %d: control: the %s reads %s (finite wanted); from a wrong place it would read %s, right %s (%.1f apart wanted)"),
							*Move.Name, i, P.Name, *NearValuesText(Got), *NearValuesText(Wrong), *NearValuesText(Right[k]), P.Apart()));
					}
					const bool bRight = P.Same(Got, Right[k]);
					const bool bFromThere = !bRight && bMisplaced && P.Same(Got, Wrong);
					Expected += bMisplaced ? 1 : 0;
					AsExpected += bMisplaced && !bRight ? 1 : 0;
					FromThere += bFromThere ? 1 : 0;
					Elsewhere += !bMisplaced && !bRight ? 1 : 0;
					if (!bRight)
					{
						WrongFrames.AddUnique(FString::FromInt(i));
						Test.AddError(FString::Printf(TEXT("%s, frame %d: the %s at (%.0f, %.0f) reads %s, not %s; the maps read at %s; %s"), *Move.Name, i, P.Name, P.At.X, P.At.Y,
							*NearValuesText(Got), *NearValuesText(Right[k]), *Place.Text(), bMisplaced
							? *FString::Printf(TEXT("drawn at %s they would give (%.0f, %.0f)'s %s: %s"), *Drawn.Text(), There.X, There.Y, *NearValuesText(Wrong), bFromThere ? TEXT("THE SAME") : TEXT("not the same"))
							: TEXT("no reason is known")));
					}
				}
			}
			const FVector4f LevelAfter = R.Wind->GetFrameData().L1Near;
			Test.TestTrue(Move.Name + TEXT(": control: the wind's near level stayed where it was"), LevelBefore == LevelAfter);
			Test.AddInfo(FString::Printf(TEXT("%s: %d frames, over %.3f s after the last draw at rest (cover interval %.2f s). Readings a map drawn elsewhere would spoil: %d, wrong of these: %d, the value of the place expected: %d. Wrong otherwise: %d. Frames with a wrong one: %s"),
				*Move.Name, Move.Views.Num(), Took, S->CoverInterval, Expected, AsExpected, FromThere, Elsewhere, WrongFrames.IsEmpty() ? TEXT("none") : *FString::Join(WrongFrames, TEXT(" "))));
			return Still;
		}
	};
}

// The near map moves with the last slice of its integration, frames after the view has crossed into another cell; the
// materials read the cover (roofs, the ground's lows) and the mask where the near map lies. So the two must hold, in every
// frame, what belongs where they are read: never another place's, not for the frames in between either.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceCoverMovesTest, "DreamSurface.Gpu.CoverMovesWithNearMap", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceCoverMovesTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	UDreamSurfaceSettings* S = GetMutableDefault<UDreamSurfaceSettings>();
	struct FRestore
	{
		UDreamSurfaceSettings* Settings;
		const float Extent = Settings->NearMapExtent;
		const int32 Slices = Settings->IntegrateSlices;
		const float Interval = Settings->CoverInterval;
		~FRestore()
		{
			Settings->NearMapExtent = Extent;
			Settings->IntegrateSlices = Slices;
			Settings->CoverInterval = Interval;
		}
	} Restore{ S };
	if (!TestTrue(FString::Printf(TEXT("the defaults this is about: four slices, 128 m, the cover every half second (%d, %.0f, %.2f)"), Restore.Slices, Restore.Extent, Restore.Interval),
		Restore.Slices == 4 && Restore.Extent == 12800.0f && Restore.Interval == 0.5f))
	{
		return false;
	}

	// Flat ground with, well apart: a block 2 m wide and 60 cm high (the ground's lows stop at 40 cm: the middle of its
	// top has the same low all over), a roof 4 m wide, 3 m up, and a brush that takes most of the water.
	FRig R({ { Channel_CloudCoverage, 0.2f } });
	R.Slab(FVector(0.0, 0.0, 0.0), FVector2D(14000.0, 14000.0));
	R.Slab(FVector(-1000.0, -800.0, 60.0), FVector2D(200.0, 200.0));
	R.Slab(FVector(1200.0, -2000.0, 300.0), FVector2D(400.0, 400.0));
	ADreamSurfaceMask* Brush = R.World->SpawnActor<ADreamSurfaceMask>(FVector(-1800.0, 1600.0, 0.0), FRotator::ZeroRotator, R.Params);
	Brush->Mask->Extent = FVector2D(200.0, 200.0);
	Brush->Mask->FadeDistance = 50.0f;
	Brush->Mask->Wetness = 1.0f;
	Brush->Mask->Water = 0.2f;
	Brush->Mask->Snow = 1.0f;
	Brush->Mask->Dust = 1.0f;
	const TArray<FNearProbe> Probes = {
		{ TEXT("low"), FVector2D(-975.0, -775.0), FNearProbe::Low },
		{ TEXT("roof"), FVector2D(1225.0, -1975.0), FNearProbe::Height },
		{ TEXT("mask"), FVector2D(-1775.0, 1625.0), FNearProbe::Mask } };
	FNearMoves Moves{ *this, R, Probes };

	const FVector A(700.0, 0.0, 300.0), B(900.0, 0.0, 300.0);
	auto Stay = [](const FVector& View, int32 Frames) { TArray<FVector> Out; Out.Init(View, Frames); return Out; };
	// Drawn at a new place from the first frame, read at the old one until the last slice: the cell's own offset.
	auto AtOnce = [](const FVector2D& Center, double Extent) { return [Center, Extent](int32) { return FNearPlace{ Center, Extent }; }; };
	R.Settle(A);

	FNearMove Move;
	Move.Name = TEXT("1 one cell on");
	Move.Views = Stay(B, 12);
	Move.Switch = 3;
	Move.Drawn = AtOnce(FVector2D(1600.0, 0.0), 12800.0);
	Moves.Run(Move, A);

	Move.Name = TEXT("2 and back");
	Move.Views = Stay(A, 12);
	Move.Drawn = AtOnce(FVector2D(0.0, 0.0), 12800.0);
	Moves.Run(Move, B);

	Move.Name = TEXT("3 on again while the slices run");
	Move.Views = Stay(B, 2);
	Move.Views.Append(Stay(FVector(900.0, 900.0, 300.0), 12));
	Move.Switch = 5;
	Move.Drawn = [](int32 i) { return FNearPlace{ i < 2 ? FVector2D(1600.0, 0.0) : FVector2D(1600.0, 1600.0), 12800.0 }; };
	Moves.Run(Move, A);

	Move.Name = TEXT("4 across a corner");
	Move.Views = Stay(FVector(900.0, 900.0, 300.0), 12);
	Move.Switch = 3;
	Move.Drawn = AtOnce(FVector2D(1600.0, 1600.0), 12800.0);
	Moves.Run(Move, FVector(700.0, 700.0, 300.0));

	S->IntegrateSlices = 1;
	Move.Name = TEXT("5 in one slice");
	Move.Views = Stay(B, 12);
	Move.Switch = 0;
	Move.Drawn = AtOnce(FVector2D(1600.0, 0.0), 12800.0);
	Moves.Run(Move, A);
	S->IntegrateSlices = Restore.Slices;

	S->CoverInterval = Restore.Interval;
	Move.Name = TEXT("6 with the cover's own interval");
	Move.Switch = 3;
	Moves.Run(Move, A);

	// The width changed, the middle not: the materials take the new width with the last slice. Until the interval has
	// gone by nothing else has the cover drawn again: it would be read at the new width, drawn at the old one.
	const FVector Middle(0.0, 0.0, 300.0);
	const FNearPlace Wide{ FVector2D::ZeroVector, 12800.0 };
	Move.Name = TEXT("7a narrower, the middle as it was");
	Move.Views = Stay(Middle, 8);
	Move.Extent = 9600.0f;
	Move.Drawn = AtOnce(FVector2D::ZeroVector, 12800.0);
	const TUniquePtr<FCoverAndMask> AtWide = Moves.Run(Move, Middle);

	// And wider again, the interval long gone: drawn at the new width at once, read at the old one until the last slice.
	Move.Name = TEXT("7b wider again");
	Move.Extent = 12800.0f;
	Move.bIntervalGone = true;
	if (TestTrue(TEXT("the maps at the wide width were kept"), AtWide.IsValid()))
	{
		Moves.Run(Move, Middle, AtWide.Get(), &Wide);
	}
	return true;
}

// A cover draw that fails leaves the cover and the mask holding what was drawn before, wherever that was. The materials
// must not read them in the wrong place: not at all from the frame the failure is known (the render thread's a frame
// later, nothing waiting on it; the game thread's at once), and drawn again at once, whatever asked for the draw (a roof
// captured again, the map moving), not at the cover's next interval.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceCoverFailsTest, "DreamSurface.Gpu.CoverDrawFails", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceCoverFailsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	// The world of DreamSurface.Gpu.CoverMovesWithNearMap, and a roof capture over a slab of its own.
	FRig R({ { Channel_CloudCoverage, 0.2f } });
	R.Slab(FVector(0.0, 0.0, 0.0), FVector2D(14000.0, 14000.0));
	R.Slab(FVector(-1000.0, -800.0, 60.0), FVector2D(200.0, 200.0));
	R.Slab(FVector(1200.0, -2000.0, 300.0), FVector2D(400.0, 400.0));
	ADreamSurfaceMask* Brush = R.World->SpawnActor<ADreamSurfaceMask>(FVector(-1800.0, 1600.0, 0.0), FRotator::ZeroRotator, R.Params);
	Brush->Mask->Extent = FVector2D(200.0, 200.0);
	Brush->Mask->FadeDistance = 50.0f;
	Brush->Mask->Wetness = 1.0f;
	Brush->Mask->Water = 0.2f;
	Brush->Mask->Snow = 1.0f;
	Brush->Mask->Dust = 1.0f;
	const FVector2D RoofAt(2500.0, 2500.0);
	AStaticMeshActor* RoofSlab = R.Slab(FVector(RoofAt, 250.0), FVector2D(300.0, 300.0));
	ADreamSurfaceRoofCapture* Box = R.World->SpawnActor<ADreamSurfaceRoofCapture>(FVector(RoofAt, 150.0), FRotator::ZeroRotator, R.Params);
	Box->Roof->Extent = FVector(400.0, 400.0, 200.0);
	Box->Roof->Resolution = 64;
	const TArray<FNearProbe> Probes = {
		{ TEXT("low"), FVector2D(-975.0, -775.0), FNearProbe::Low },
		{ TEXT("roof"), FVector2D(1225.0, -1975.0), FNearProbe::Height },
		{ TEXT("mask"), FVector2D(-1775.0, 1625.0), FNearProbe::Mask } };
	// Only a roof captured again or the map moving has the cover drawn again (the rig draws it every frame).
	GetMutableDefault<UDreamSurfaceSettings>()->CoverInterval = 1000.0f;

	const FVector A(700.0, 0.0, 300.0), B(900.0, 0.0, 300.0);
	R.Settle(A);
	FDreamSurfaceMaps* Maps = R.Surface->GetMaps();
	if (!TestNotNull(TEXT("maps"), Maps))
	{
		return false;
	}
	// What each probe holds, read where the materials read the maps.
	auto Read = [&R, &Probes](const FNearPlace& Place)
	{
		TArray<TArray<float>> Out;
		const FCoverAndMask Now(*R.Surface->GetMaps());
		for (const FNearProbe& P : Probes)
		{
			const int32 Index = Now.IsValid() ? Now.Texel(Place, P.At) : -1;
			Out.Add(Index >= 0 ? P.Values(Now, Index) : TArray<float>());
		}
		return Out;
	};
	auto AllSame = [&Probes](const TArray<TArray<float>>& Got, const TArray<TArray<float>>& Want)
	{
		bool bSame = Got.Num() == Want.Num();
		for (int32 k = 0; bSame && k < Got.Num(); ++k)
		{
			bSame = Probes[k].Same(Got[k], Want[k]);
		}
		return bSame;
	};
	const FNearPlace Rest = MaterialPlace(R);
	const TArray<TArray<float>> Right = Read(Rest);
	if (!TestTrue(TEXT("control: at rest the materials read the near maps"), Rest.Extent > 0.0)
		|| !TestTrue(TEXT("control: the probes stand out"), Right.Num() == Probes.Num() && Right[0].Num() > 0 && FMath::Abs(Right[0][0]) >= 5.0f
			&& Right[1][0] >= 250.0f && Right[2][0] <= 0.3f))
	{
		return false;
	}

	// The near map moves one cell on while every cover draw fails; then nothing fails.
	auto FailingMove = [&](const TCHAR* Name, int32 OnGameThread, int32 OnRenderThread, int32 Late)
	{
		R.Settle(A);
		const FNearPlace Start = MaterialPlace(R);
		TestTrue(FString::Printf(TEXT("%s: control: at rest, read where the near map is"), Name), Start.Is(FNearPlace{ Maps->GetNearCenter(), Maps->GetNearExtent() }));
		Maps->FailCoverDrawsForTest(OnGameThread, OnRenderThread);
		int32 Switch = INDEX_NONE, Off = 0, Wrong = 0, LateWrong = 0;
		for (int32 i = 0; i < 12; ++i)
		{
			R.Frame(B);
			if (Switch == INDEX_NONE && !Maps->GetNearCenter().Equals(Start.Center, 0.1))
			{
				Switch = i;
			}
			const FNearPlace Place = MaterialPlace(R);
			if (Place.Extent <= 0.0)
			{
				++Off;
				continue;
			}
			if (!AllSame(Read(Place), Right))
			{
				if (Switch != INDEX_NONE && i < Switch + Late)
				{
					++LateWrong;
				}
				else
				{
					++Wrong;
					AddError(FString::Printf(TEXT("%s, frame %d (the near map moved in frame %d): the materials read the cover and the mask at %s, which do not hold that place's"),
						Name, i, Switch, *Place.Text()));
				}
			}
		}
		Maps->FailCoverDrawsForTest(0, 0);
		R.Frame(B, 2);
		const FNearPlace After = MaterialPlace(R);
		AddInfo(FString::Printf(TEXT("%s: the near map moved in frame %d; frames the materials read no near map %d, read it wrongly %d (in the frame%s before the failure was known %d)"),
			Name, Switch, Off, Wrong, Late == 1 ? TEXT("") : TEXT("s"), LateWrong));
		TestTrue(FString::Printf(TEXT("%s: control: the near map moved"), Name), Switch != INDEX_NONE);
		TestTrue(FString::Printf(TEXT("%s: while the draws failed the materials stopped reading the near maps"), Name), Off > 0);
		TestTrue(FString::Printf(TEXT("%s: nothing failing, they read them again where the near map is, %s"), Name, *After.Text()),
			After.Extent > 0.0 && After.Is(FNearPlace{ Maps->GetNearCenter(), Maps->GetNearExtent() }));
		TestTrue(FString::Printf(TEXT("%s: and the cover and the mask hold that place's"), Name), After.Extent > 0.0 && AllSame(Read(After), Right));
	};
	FailingMove(TEXT("on the render thread"), 0, 1000, 1);
	FailingMove(TEXT("on the game thread"), 1000, 0, 0);

	// A roof captured again, its draw failing once on the game thread: drawn the frame after, not at the next interval.
	R.Settle(A);
	auto RoofHeight = [&R, &RoofAt]()
	{
		const FDreamSurfaceMaps* M = R.Surface->GetMaps();
		const FCoverAndMask Now(*M);
		const int32 Index = Now.IsValid() ? Now.Texel(FNearPlace{ M->GetNearCenter(), M->GetNearExtent() }, RoofAt + FVector2D(25.0, 25.0)) : -1;
		return Index >= 0 ? Now.Cover.Pixels[Index].R : -1.0e9f;
	};
	Box->Roof->CaptureNow();
	R.Frame(A);
	const float Before = RoofHeight();
	RoofSlab->AddActorWorldOffset(FVector(0.0, 0.0, 100.0));
	Maps->FailCoverDrawsForTest(1, 0);
	Box->Roof->CaptureNow();
	R.Frame(A);
	const float Failed = RoofHeight();
	R.Frame(A);
	const float Then = RoofHeight();
	AddInfo(FString::Printf(TEXT("the roof slab's top in the cover: captured %.1f; raised 1 m and captured again, its draw failing %.1f; the frame after %.1f"), Before, Failed, Then));
	TestTrue(TEXT("control: the roof capture's slab is in the cover"), FMath::Abs(Before - 250.0f) < 6.0f);
	TestTrue(TEXT("control: the failed draw left it as it was"), FMath::Abs(Failed - 250.0f) < 6.0f);
	TestTrue(TEXT("the frame after, the cover has the slab raised"), FMath::Abs(Then - 350.0f) < 6.0f);
	return true;
}

// ---- The air at the ground ---------------------------------------------------------------------------------------------

namespace DreamSurfaceUnknownGroundTests
{
	/** The near maps' state over a point (the state map's four parts, then the ice map's) and the middle of its texel. */
	struct FAirGroundTexel
	{
		TArray<float> Parts;
		FVector2D Middle = FVector2D::ZeroVector;
		bool bRead = false;
	};

	FAirGroundTexel AirGroundRead(const FDreamSurfaceMaps& Maps, const FVector2D& P)
	{
		FAirGroundTexel Out;
		const FReadMap State(Maps.GetNearMap());
		const FReadMap Ice(Maps.GetNearIceMap());
		if (!State.IsValid() || !Ice.IsValid() || State.Size != Ice.Size)
		{
			return Out;
		}
		const FVector2D UV = (P - Maps.GetNearCenter()) / Maps.GetNearExtent() + 0.5;
		const int32 X = FMath::Clamp(FMath::FloorToInt32(UV.X * State.Size), 0, State.Size - 1);
		const int32 Y = FMath::Clamp(FMath::FloorToInt32(UV.Y * State.Size), 0, State.Size - 1);
		const FLinearColor S = State.Pixels[Y * State.Size + X];
		const FLinearColor C = Ice.Pixels[Y * Ice.Size + X];
		Out.Parts = { S.R, S.G, S.B, S.A, C.R, C.G, C.B, C.A };
		Out.Middle = Maps.GetNearCenter() + (FVector2D(X + 0.5, Y + 0.5) / State.Size - 0.5) * Maps.GetNearExtent();
		Out.bRead = true;
		return Out;
	}

	/** A query's state in the same order: wet, water, snow, dust, ice, frost, rime, frozen water. */
	TArray<float> AirGroundParts(const FDreamSurfaceState& S)
	{
		return { S.Wetness, S.Water, S.Snow, S.Dust, S.Ice, S.Frost, S.Rime, S.FrozenWater };
	}

	/** The largest difference of any part. */
	float AirGroundApart(const TArray<float>& A, const TArray<float>& B)
	{
		if (A.Num() != B.Num())
		{
			return TNumericLimits<float>::Max();
		}
		float Out = 0.0f;
		for (int32 i = 0; i < A.Num(); ++i)
		{
			Out = FMath::Max(Out, FMath::Abs(A[i] - B[i]));
		}
		return Out;
	}

	FString AirGroundText(const TArray<float>& V)
	{
		FString Out;
		for (const float X : V)
		{
			Out += FString::Printf(TEXT("%s%.4f"), Out.IsEmpty() ? TEXT("") : TEXT(" "), X);
		}
		return Out;
	}
}

// The ground's wet and snow do not follow the camera's height (the surface steps take the air at the ground under the view,
// not at the view), and a texel well above that ground takes the air at its own height, as the query at its point does.
// A platform 150 m up on the near map, the air at the ground just above freezing: the platform's air is about a degree
// colder, below freezing, so more of a snowfall lands there as snow and stays -- the control that the height is taken.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceAirAtTheGroundTest, "DreamSurface.Gpu.AirAtTheGround", DreamSurfaceUnknownGroundTests::Flags)
bool FDreamSurfaceAirAtTheGroundTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurfaceUnknownGroundTests;
	if (!CanRun(*this))
	{
		return true;
	}
	FRig R({ { Channel_CloudCoverage, 1.0f }, { Channel_Wind, 0.05f } });
	UDreamWeatherSubsystem* Weather = R.World->GetSubsystem<UDreamWeatherSubsystem>();
	if (!TestNotNull(TEXT("weather"), Weather))
	{
		return false;
	}
	constexpr double PlatformZ = 15000.0;
	const FVector2D GroundP(0.0, 0.0), PlatformP(4000.0, 0.0);
	R.Slab(FVector(GroundP, 0.0), FVector2D(3000.0, 3000.0));
	R.Slab(FVector(PlatformP, PlatformZ), FVector2D(1000.0, 1000.0));
	const FVector Low(0.0, 0.0, 200.0), High(0.0, 0.0, 90000.0);
	R.Settle(Low);

	// Under a closed cover, the air at the ground at +0.5 C in the early afternoon (the day's warmest hours, nearly flat):
	// dry until 13:00, a snowfall's worth of precipitation for an hour and a half, then it stops; read at 15:00.
	const double Start = R.Clock->GetWorldSeconds();
	const double Middle = Start + 4.0 * 3600.0;
	const float Offset = 0.5f - Weather->GetBaseTemperatureAt(FVector(GroundP, 0.0), 0.0f, 1.0f, Middle);
	AddInfo(FString::Printf(TEXT("at 14:00 the air at the ground %.2f C, on the platform %.2f C (offset %.2f)"),
		Weather->GetBaseTemperatureAt(FVector(GroundP, 0.0), Offset, 1.0f, Middle), Weather->GetBaseTemperatureAt(FVector(PlatformP, PlatformZ), Offset, 1.0f, Middle), Offset));
	auto Overcast = [Offset](float Precipitation)
	{
		return MakePreset({ { Channel_CloudCoverage, 1.0f }, { Channel_Precipitation, Precipitation }, { Channel_Wind, 0.05f }, { Channel_Temperature, Offset } });
	};
	Weather->ForceWeather(Overcast(0.0f), 0.0f);
	R.RunHours(3.0, Low);
	Weather->ForceWeather(Overcast(0.6f), 0.0f);
	R.RunHours(1.5, Low);
	Weather->ForceWeather(Overcast(0.0f), 0.0f);
	R.RunHours(0.5, Low);

	struct FReading
	{
		FAirGroundTexel Ground;
		FAirGroundTexel Platform;
	};
	auto Read = [&R, GroundP, PlatformP](const FVector& View, FReading& Out)
	{
		R.Settle(View);
		const FDreamSurfaceMaps* Maps = R.Surface->GetMaps();
		if (!Maps)
		{
			return false;
		}
		Out.Ground = AirGroundRead(*Maps, GroundP);
		Out.Platform = AirGroundRead(*Maps, PlatformP);
		return Out.Ground.bRead && Out.Platform.bRead;
	};
	FReading AtLow, AtHigh;
	if (!TestTrue(TEXT("the near maps could be read, the camera 2 m up"), Read(Low, AtLow)) || !TestTrue(TEXT("and 900 m up"), Read(High, AtHigh)))
	{
		return false;
	}
	// (the queries at the points themselves: each lies in the middle of its flat slab, the texel's middle no more than half a
	// texel away)
	const TArray<float> CpuGround = AirGroundParts(R.Surface->SampleSurface(FVector(GroundP, 0.0)));
	const TArray<float> CpuPlatform = AirGroundParts(R.Surface->SampleSurface(FVector(PlatformP, PlatformZ)));
	AddInfo(FString::Printf(TEXT("ground (wet water snow dust | ice frost rime frozen): GPU camera 2 m %s, camera 900 m %s, CPU %s"),
		*AirGroundText(AtLow.Ground.Parts), *AirGroundText(AtHigh.Ground.Parts), *AirGroundText(CpuGround)));
	AddInfo(FString::Printf(TEXT("platform 150 m up: GPU camera 2 m %s, camera 900 m %s, CPU %s; the texels' middles (%.0f, %.0f) and (%.0f, %.0f)"),
		*AirGroundText(AtLow.Platform.Parts), *AirGroundText(AtHigh.Platform.Parts), *AirGroundText(CpuPlatform),
		AtLow.Ground.Middle.X, AtLow.Ground.Middle.Y, AtLow.Platform.Middle.X, AtLow.Platform.Middle.Y));

	// 1. The camera's height changes nothing on the ground nor on the platform.
	const float GroundMoved = AirGroundApart(AtLow.Ground.Parts, AtHigh.Ground.Parts);
	const float PlatformMoved = AirGroundApart(AtLow.Platform.Parts, AtHigh.Platform.Parts);
	TestTrue(FString::Printf(TEXT("the camera 2 m or 900 m up, the ground's state is the same (largest difference %.5f, at most 0.002)"), GroundMoved), GroundMoved <= 0.002f);
	TestTrue(FString::Printf(TEXT("and the platform's (largest difference %.5f, at most 0.002)"), PlatformMoved), PlatformMoved <= 0.002f);
	// 2 and 3. The map holds the query's state at the texel, the platform at its own height (both camera heights).
	for (const FReading* Reading : { &AtLow, &AtHigh })
	{
		const TCHAR* Camera = Reading == &AtLow ? TEXT("camera 2 m up") : TEXT("camera 900 m up");
		const float PlatformApart = AirGroundApart(Reading->Platform.Parts, CpuPlatform);
		const float GroundApart = AirGroundApart(Reading->Ground.Parts, CpuGround);
		TestTrue(FString::Printf(TEXT("%s: the platform 150 m up holds the query's state at its height (largest difference %.5f, at most 0.01)"), Camera, PlatformApart), PlatformApart <= 0.01f);
		TestTrue(FString::Printf(TEXT("%s: the ground holds the query's state (largest difference %.5f, at most 0.01)"), Camera, GroundApart), GroundApart <= 0.01f);
	}
	// 4. Control: the platform's colder air shows (without it the test cannot tell whether the height is taken).
	const float MoreSnow = AtLow.Platform.Parts[2] - AtLow.Ground.Parts[2];
	TestTrue(FString::Printf(TEXT("control: more snow lies on the platform than on the ground (%.4f more, at least 0.05; less: the test cannot tell)"), MoreSnow), MoreSnow >= 0.05f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
