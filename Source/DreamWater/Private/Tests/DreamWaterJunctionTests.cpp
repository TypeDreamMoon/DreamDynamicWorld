// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterBody.h"
#include "DreamWaterCoast.h"
#include "DreamWaterFlow.h"
#include "DreamWaterHydro.h"
#include "DreamWaterInteraction.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSurface.h"

#include "Components/SplineComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "RHI.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterJunctionTest, "DreamWater.Hydro.TidalJunction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamWaterJunctionTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UDreamWaterSubsystem* System = UDreamWaterSubsystem::Get(World);
	ADreamWaterRiver* River = World->SpawnActor<ADreamWaterRiver>();
	if (!TestNotNull(TEXT("registry"), System) || !TestNotNull(TEXT("river"), River)
		|| !TestNotNull(TEXT("path"), River->Path.Get())) { return false; }

	// Two mirrored, oblique mouths with nonuniform scales. The receiving
	// rectangles overlap the river well before the actual low-water line.
	auto MakeSheet = [&](int32 Sign)
	{
		const FTransform Pose(FRotator(0., Sign * 17., 0.), FVector(Sign * 1800., 0., 0.), FVector(.96, 1.07, 1.));
		ADreamWaterSurface* Sheet = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), Pose);
		if (!Sheet || !Sheet->WaterBody || !Sheet->Coast) { return static_cast<ADreamWaterSurface*>(nullptr); }
		Sheet->Extent = FVector2D(900., 1100.);
		Sheet->GridSpacing = 80.f;
		Sheet->WaveHeight = Sheet->WeatherInfluence = Sheet->FlowSpeed = 0.f;
		Sheet->WaterBody->Depth = 250.f;
		Sheet->WaterBody->bHold = true;
		Sheet->Coast->bOcean = true;
		Sheet->Coast->SwellHeight = Sheet->Coast->SandDepth = 0.f;
		Sheet->Coast->TideRange = 34.f;
		Sheet->Coast->TidePeriod = 20.f;
		Sheet->Coast->TidePhase = 0.f;
		Sheet->Coast->Resolution = 32;
		Sheet->Coast->RegionExtent = Sheet->Extent;
		Sheet->BedGrid.Size = FIntPoint(2, 2);
		Sheet->BedGrid.LocalMin = -Sheet->Extent;
		Sheet->BedGrid.LocalMax = Sheet->Extent;
		for (int32 Y : { -1, 1 })
		{
			for (int32 X : { -1, 1 })
			{
				Sheet->BedGrid.Depths.Add(2.f + .12f * (900.f + X * Sign * 900.f) + .025f * Y * 1100.f);
			}
		}
		Sheet->FinishSpawning(Pose);
		return Sheet;
	};
	ADreamWaterSurface* Lake = MakeSheet(-1);
	ADreamWaterSurface* Sea = MakeSheet(1);
	if (!TestNotNull(TEXT("inlet"), Lake) || !TestNotNull(TEXT("outlet"), Sea)) { return false; }
	River->Path->SetSplinePoints({FVector(-2100, 0, 0), FVector(0, 0, 0), FVector(2100, 0, 0)}, ESplineCoordinateSpace::Local, false);
	for (int32 I = 0; I < 3; ++I) { River->Path->SetSplinePointType(I, ESplinePointType::Linear, false); }
	River->Path->UpdateSpline();
	River->Width = 980.f;
	River->GridSpacing = 40.f;
	River->WaterBody->Depth = 160.f;
	River->WaterBody->bHold = true;
	River->bHydrodynamics = true;
	River->Rapids = River->FlowSpeed = River->WaveHeight = River->WeatherInfluence = 0.f;
	River->ConfluenceTarget = Sea;
	River->InletTarget = Lake;
	River->InletLength = River->ConfluenceLength = 600.f;
	River->RebuildSurface();
	River->SetWaveTime(0.f, true);

	AActor* Hull = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("hull"), Hull)) { return false; }
	UDreamWaterInteractionComponent* Contact = NewObject<UDreamWaterInteractionComponent>(Hull);
	Hull->SetRootComponent(Contact);
	Contact->bBuoyancy = true;
	Contact->Pontoons[0].Radius = 54.f;
	// Move fast enough to detect a repeated entry. Ordinary wake spacing
	// exceeds a whole round trip, so it cannot hide a second entry.
	Contact->WakeSpacing = 10000.f;
	Contact->RegisterComponent();
	auto Move = [&](FVector At)
	{
		Contact->SetWorldLocation(At);
		Contact->TickComponent(.1f, LEVELTICK_All, &Contact->PrimaryComponentTick);
	};

	FDreamWaterChannel Atlas;
	Atlas.Prepare(*River);
	TObjectPtr<UTexture2D> Texture = nullptr;
	const bool bRender = FApp::CanEverRender() && !GUsingNullRHI;
	uint32 HighStamp = 0;
	TArray<FFloat16Color> HighPixels;
	for (int32 Stage = 0; Stage < 3; ++Stage)
	{
		const bool bEbb = Stage == 1;
		for (ADreamWaterSurface* Sheet : {Lake, Sea}) { Sheet->SetWaveTime(bEbb ? 15.f : 5.f, true); }
		Atlas.Rasterize(*River, Texture);
		if (bRender && !TestTrue(TEXT("two hydro panels published"), Atlas.bReady && Texture.Get())) { return false; }
		if (!TestTrue(TEXT("mouth strips retain previously hidden river samples"), !Atlas.Mouths.IsEmpty())) { return false; }
		if (Stage == 0)
		{
			HighStamp = Atlas.Revision;
			HighPixels = Atlas.Pixels;
		}
		else
		{
			TestEqual(TEXT("tide does not invalidate the static channel"), Atlas.Revision, HighStamp);
			const bool bSame = Atlas.Pixels.Num() == HighPixels.Num() && FMemory::Memcmp(Atlas.Pixels.GetData(),
				HighPixels.GetData(), HighPixels.Num() * sizeof(FFloat16Color)) == 0;
			TestEqual(TEXT("returning tide restores both half-float panels including their filtered borders"), bSame, !bEbb);
		}
		for (int32 Sign : { -1, 1 })
		{
			ADreamWaterSurface* Target = Sign > 0 ? Sea : Lake;
			const FVector Seam(Sign * 970., 72., 0.);
			FDreamWaterHydroSample H;
			float Cover = 0.f;
			double Base = 0.;
			const bool bRiverHere = Atlas.Evaluate(*River, Seam, H, false, &Base, &Cover);
			TestTrue(TEXT("dry shelf reverts to the still-wet river at either end"),
				bRiverHere == bEbb && H.bOwnsColumn == bEbb && (Cover >= .5f) == bEbb && Sign * H.Mix > 0.f);
			TestEqual(TEXT("no rectangular cut through the exposed shelf"), Target->WaterBody->Covers(Seam), !bEbb);
			const FVector2D UV = (FVector2D(Seam) - FVector2D(Atlas.Mapping.R, Atlas.Mapping.G))
				* FVector2D(Atlas.Mapping.B * Atlas.Size.X, Atlas.Mapping.A * Atlas.Size.Y);
			const int32 I = int32(UV.Y) * Atlas.Size.X + int32(UV.X);
			const int32 Panel = Atlas.Size.X * Atlas.Size.Y;
			if (!TestTrue(TEXT("probe is in the atlas"), I >= 0 && I < Panel)) { return false; }
			const FFloat16Color& Mix = Atlas.Pixels[I + Panel];
			const float Lift = Atlas.Pixels[I].B.GetFloat();
			TestTrue(TEXT("both shader panels follow the CPU ownership and tidal displacement"),
				(Mix.B.GetFloat() >= .5f) == bEbb && Sign * Mix.R.GetFloat() > 0.f
				&& FMath::Abs(Lift - H.RestHeight) < .8f && Lift + Mix.G.GetFloat() > 0.f);

			Contact->ResetInteraction();
			Move(FVector(Sign * 640., 72., 110.));
			Move(FVector(Sign * 640., 72., 0.));
			TestEqual(TEXT("one physical entry before the crossing"), Contact->GetSplashCount(), 1);
			River->ClearRipples();
			int32 Changes = 0;
			bool bOnRiver = true;
			float LastTop = 0.f, LastWet = Contact->GetImmersion();
			for (int32 Step = 0; Step <= 600; ++Step)
			{
				const FVector At(Sign * (640. + 3. * (300 - FMath::Abs(300 - Step))), 72., 0.);
				FDreamWaterSample A, B;
				const bool bA = River->SampleHullWater(At, Hull, A);
				const bool bB = Target->SampleHullWater(At, Hull, B);
				ADreamWaterSurface* Owner = bA ? River : Target;
				const FDreamWaterSample& Sample = bA ? A : B;
				Move(At);
				const float Wet = Contact->GetImmersion();
				const double Expected = Contact->Pontoons[0].ImmersedFraction(Sample.Height, Sample.BottomHeight);
				if (bA == bB || System->FindWaterAt(At) != Owner->WaterBody.Get() || !Contact->IsInWater()
					|| FMath::Abs(Expected - Wet) > .0001 || FMath::Abs(Wet - LastWet) > .045f
					|| (Step && FMath::Abs(Sample.Height - LastTop) > .8f))
				{
					AddError(FString::Printf(TEXT("tidal passage stage %d sign %d step %d xy=(%.2f,%.2f) owners=%d/%d top=%.3f bed=%.3f wet=%.6f expected=%.6f"),
						Stage, Sign, Step, At.X, At.Y, bA, bB, Sample.Height, Sample.BottomHeight, Wet, Expected));
					return false;
				}
				if (bOnRiver != bA) { ++Changes; }
				bOnRiver = bA;
				LastTop = Sample.Height;
				LastWet = Wet;
			}
			TestTrue(TEXT("one transfer each way and no replayed entry"), Changes == 2 && bOnRiver && Contact->GetSplashCount() == 1);
		}
	}

	const FVector Seam(970., 72., 0.);
	const FVector Mudflat(1200., -680., 0.);
	Sea->SetWaveTime(15.f, true);
	FDreamWaterSample H;
	TestTrue(TEXT("a dry flat beyond the river never acquires an owner or a ripple"),
		!System->FindWaterAt(Mudflat) && !Sea->SampleWater(Mudflat, H) && !River->SplashAt(Mudflat));
	AActor* Dam = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("dry mask owner"), Dam)) { return false; }
	UDreamWaterDryVolumeComponent* Dry = NewObject<UDreamWaterDryVolumeComponent>(Dam);
	Dam->SetRootComponent(Dry);
	Dry->Extent = FVector(35., 35., 100.);
	Dry->RegisterComponent();
	Dam->SetActorLocation(Seam);
	for (float T : {15.f, 5.f})
	{
		Sea->SetWaveTime(T, true);
		TestTrue(TEXT("a volume masks both possible owners before contact"),
			!System->FindWaterAt(Seam) && !River->SampleHullWater(Seam, Hull, H) && !Sea->SampleHullWater(Seam, Hull, H)
			&& !River->SplashAt(Seam) && !Sea->SplashAt(Seam));
	}
	Dry->UnregisterComponent();

	Sea->SetWaveTime(15.f, true);
	TestTrue(TEXT("the exposed mouth reopens immediately"), System->FindWaterAt(Seam) == River->WaterBody.Get());
	FDreamWaterState Flood;
	Flood.LevelOffset = 28.f;
	Sea->WaterBody->Rules.MaxRise = 50.f;
	Sea->WaterBody->SetState(Flood);
	Sea->SetWaveTime(15.f, true);
	Atlas.Rasterize(*River, Texture);
	TestTrue(TEXT("a level change reconnects the mouth without rebuilding the static panel"),
		System->FindWaterAt(Seam) == Sea->WaterBody.Get() && !River->SampleHullWater(Seam, Hull, H)
		&& Sea->SampleHullWater(Seam, Hull, H) && FMath::IsNearlyEqual(H.Height, -6.f, .01f)
		&& Atlas.Revision == HighStamp);

	// On the same shelf, a crest can reach above a dry mean bed and a
	// trough can uncover a wet one. The hull and the registry must agree.
	Sea->WaterBody->SetState(FDreamWaterState());
	Sea->Coast->TideRange = 0.f;
	Sea->WaveHeight = 45.f;
	for (float Depth : {-1.f, 1.f})
	{
		Sea->BedGrid.Depths.Init(Depth, 4);
		Sea->RebuildSurface();
		bool bCrest = false, bTrough = false;
		for (int32 I = 0; I < 64 && !(bCrest && bTrough); ++I)
		{
			Sea->SetWaveTime(I * .17f, true);
			const float Wave = Sea->BackgroundWave(Seam).X;
			if (FMath::Abs(Wave) < 2.f) { continue; }
			const bool bSea = Wave > 0.f;
			FDreamWaterSample A, B;
			if (Sea->SampleHullWater(Seam, Hull, A) != bSea || River->SampleHullWater(Seam, Hull, B) == bSea
				|| System->FindWaterAt(Seam) != (bSea ? Sea->WaterBody.Get() : River->WaterBody.Get()))
			{
				AddError(TEXT("receiver ownership disagrees with the instantaneous shelf"));
				return false;
			}
			bCrest |= bSea;
			bTrough |= !bSea;
		}
		TestTrue(TEXT("both sides of the oscillating waterline exercised"), bCrest && bTrough);
	}

	// Compare the incremental batch to a fresh, scalar projection, including
	// guard texels. Exercise both projected ends on a single cell, live bed
	// edits, a moving receiver and the return film on an authored shore.
	if (bRender)
	{
		River->InletLength = River->ConfluenceLength = 1600.f;
		Sea->Coast->Shore.SetNum(2);
		Sea->Coast->Shore[0].Position = FVector2D(-842., -1000.);
		Sea->Coast->Shore[1].Position = FVector2D(-738., 1000.);
		Sea->Coast->TideRange = 33.f;
		Sea->Coast->SwellHeight = 18.f;
		Sea->RebuildSurface();
		Lake->WaveHeight = 22.f;
		Atlas.Rasterize(*River, Texture);
		TestTrue(TEXT("projection includes dual-reach texels and spans worker batches"),
			Atlas.Projections.Num() > Atlas.Mouths.Num() && Atlas.Mouths.Num() > 1024);
		uint32 Shape = Atlas.Revision;
		FDreamWaterChannel LocalBed;
		TObjectPtr<UTexture2D> LocalTexture = nullptr;
		LocalBed.Rasterize(*Lake, LocalTexture);
		const auto PreviousBed = LocalBed.Pixels;
		bool bReturn = false;
		FDreamWaterChannel Reference;
		TObjectPtr<UTexture2D> ReferenceTexture = nullptr;
		for (int32 Step = 0; Step < 7; ++Step)
		{
			if (Step == 2)
			{
				Lake->BedGrid.Depths[2] += 61.f;
				LocalBed.Rasterize(*Lake, LocalTexture);
				TestTrue(TEXT("a grid edit updates the owner's own material too"),
					PreviousBed.Num() == LocalBed.Pixels.Num() && PreviousBed.Num() > 0 &&
					FMemory::Memcmp(PreviousBed.GetData(), LocalBed.Pixels.GetData(), PreviousBed.Num() * sizeof(FFloat16Color)) != 0);
			}
			if (Step == 4) { Sea->Coast->Shore[0].Position.X += 23.; }
			if (Step == 5) { Lake->AddActorWorldOffset(FVector(0., 0., 17.)); }
			Sea->FlowSpeed = Step % 2 ? 135.f : -91.f;
			Sea->SetWaveTime(3.57f * Step, false);
			for (int32 K = 0; K < 4; ++K) { Sea->Tick(1.f / 15.f); }
			if (Step != 2 && Step != 4 && !bReturn)
			{
				bReturn = Atlas.Mouths.ContainsByPredicate([Sea](const FDreamWaterChannel::FMouth& M)
				{
					return M.Reach[0] != INDEX_NONE && Sea->Coast->ReturnFlow(FVector(M.XY, 0.)).SizeSquared() > .01;
				});
			}
			Lake->SetWaveTime(4.11f * Step, true);
			Atlas.Rasterize(*River, Texture);
			Reference.Invalidate();
			Reference.Prepare(*River);
			Reference.Rasterize(*River, ReferenceTexture);
			const bool bStaticEdit = Step == 2 || Step == 4;
			TestEqual(TEXT("only footprint or authored bed edits invalidate the projection"),
				Atlas.Revision != Shape, bStaticEdit);
			Shape = Atlas.Revision;
			if (!Atlas.bReady || !Reference.bReady || Atlas.Pixels.Num() != Reference.Pixels.Num()
				|| FMemory::Memcmp(Atlas.Pixels.GetData(), Reference.Pixels.GetData(), Atlas.Pixels.Num() * sizeof(FFloat16Color)))
			{
				AddError(FString::Printf(TEXT("projected confluence differs from scalar panels at step %d"), Step));
				return false;
			}
		}
		TestTrue(TEXT("nonzero return film sampled during incremental projection"), bReturn);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterDetailJunctionTest, "DreamWater.Hydro.DetailJunction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamWaterDetailJunctionTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("detail junction world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Registry = UDreamWaterSubsystem::Get(World);
	auto* River = World->SpawnActor<ADreamWaterRiver>();
	if (!TestNotNull(TEXT("registry"), Registry) || !River || !River->Path || !River->WaterBody) { return false; }
	River->Path->SetSplinePoints({FVector(-1200.,0.,0.), FVector(1200.,0.,0.)}, ESplineCoordinateSpace::Local, false);
	for (int32 I = 0; I < 2; ++I) { River->Path->SetSplinePointType(I, ESplinePointType::Linear, false); }
	River->Path->UpdateSpline();
	River->Width = 360.f;
	River->GridSpacing = 40.f;
	River->WaterBody->Depth = 160.f;
	River->WaterBody->bHold = true;
	River->bHydrodynamics = true;
	River->Rapids = River->FlowSpeed = River->WaveHeight = River->WeatherInfluence = 0.f;
	River->InletLength = River->ConfluenceLength = 1600.f;

	struct FSite
	{
		ADreamWaterSurface* Sheet = nullptr;
		int32 Sign = 0, Index = INDEX_NONE;
		FVector Probe = FVector::ZeroVector;
		FVector2D Local = FVector2D::ZeroVector;
	} Sites[2];
	for (int32 I = 0; I < 2; ++I)
	{
		auto& Site = Sites[I];
		Site.Sign = I ? 1 : -1;
		const FTransform Pose(FRotator(I ? .35 : 0., Site.Sign * 17., 0.), FVector(Site.Sign * 1080., 0., 0.), FVector(.96,1.07,1.));
		auto* Sheet = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), Pose);
		if (!Sheet || !Sheet->WaterBody || !Sheet->Coast) { AddError(TEXT("missing receiving sheet")); return false; }
		Site.Sheet = Sheet;
		Sheet->Extent = FVector2D(480.,440.);
		Sheet->GridSpacing = 48.f;
		Sheet->WaterBody->Depth = 180.f;
		Sheet->WaterBody->Rules.MaxRise = 50.f;
		Sheet->WaterBody->bHold = true;
		Sheet->WaveHeight = Sheet->WeatherInfluence = Sheet->FlowSpeed = 0.f;
		Sheet->Coast->SwellHeight = Sheet->Coast->TideRange = Sheet->Coast->SandDepth = 0.f;
		Sheet->Coast->Resolution = 32;
		Sheet->Coast->RegionExtent = Sheet->Extent;
		Sheet->FinishSpawning(Pose);
	}
	River->InletTarget = Sites[0].Sheet;
	River->ConfluenceTarget = Sites[1].Sheet;
	River->RebuildSurface();
	River->SetWaveTime(0.f, true);
	FDreamWaterChannel Atlas, Reference;
	TObjectPtr<UTexture2D> Texture = nullptr, Fresh = nullptr;
	const bool bRender = FApp::CanEverRender() && !GUsingNullRHI;
	Atlas.Prepare(*River);
	Atlas.Rasterize(*River, Texture);
	// Pick two real texel centres, each well inside one rotated, nonuniformly
	// scaled receiver. The local shoreline is 25 cm seawards of each probe.
	for (auto& Site : Sites)
	{
		double Best = 100.;
		for (const auto& M : Atlas.Mouths)
		{
			const double D = (M.XY - FVector2D(Site.Sign * 930.,0.)).SizeSquared();
			if (D < Best)
			{
				Best = D;
				Site.Probe = FVector(M.XY,0.);
				Site.Index = M.Index;
			}
		}
		if (!TestTrue(TEXT("covered texel at either end"), Site.Index != INDEX_NONE)) { return false; }
		auto& Sheet = *Site.Sheet;
		double Base, Edge;
		FVector2D Direction;
		if (!TestTrue(TEXT("sheet projects the probe"), Sheet.QueryRestSurface(Site.Probe, Base, Direction, Edge))) { return false; }
		Site.Local = FVector2D(Sheet.GetActorTransform().InverseTransformPosition(FVector(Site.Probe.X, Site.Probe.Y, Base)));
		for (double Y : {-800.,800.})
		{
			auto& Knot = Sheet.Coast->Shore.AddDefaulted_GetRef();
			Knot.Position = FVector2D(Site.Local.X + 25.,Y);
			Knot.Slope = .05f;
			Knot.Hardness = 0.f;
		}
		Sheet.RebuildSurface();
	}

	uint32 Previous = Atlas.Revision;
	for (int32 Stage = 0; Stage <= 7; ++Stage)
	{
		const bool bHigh = Stage == 3 || Stage == 4;
		const bool bReceiver = Stage == 1 || bHigh || Stage == 6;
		const bool bEdit = Stage <= 2 || Stage >= 6;
		for (const auto& Site : Sites)
		{
			auto& Sheet = *Site.Sheet;
			auto& Details = Sheet.Coast->ShoreDetails;
			if (Stage == 1)
			{
				auto& Track = Details.AddDefaulted_GetRef();
				Track.Center = Site.Local;
				Track.Radii = FVector2D(37.,40.);
				Track.Rise = -4.f;
			}
			if (Stage == 2)
			{
				// This frame is still and dry. Later flooding and reversal must
				// recover the lateral deflection without another static build.
				auto& Stone = Details.AddDefaulted_GetRef();
				Stone.Center = Site.Local + FVector2D(24.,-12.);
				Stone.Radii = FVector2D(40.,30.);
				Stone.Rise = 24.f;
			}
			if (Stage == 6) { Details[1].Center.X += 270.; }
			if (Stage == 7) { Details.Reset(); }
			Sheet.FlowSpeed = Stage == 3 ? 115.f : Stage == 4 ? -113.f : 0.f;
			FDreamWaterState Level;
			Level.LevelOffset = bHigh ? 16.f : 0.f;
			Sheet.WaterBody->SetState(Level);
			Sheet.SetWaveTime(0.f, true);
		}
		Atlas.Rasterize(*River, Texture);
		TestEqual(TEXT("only static mark edits change the signature"), Atlas.Revision != Previous, bEdit);
		Previous = Atlas.Revision;
		TestEqual(TEXT("cache entries exist only for affected reaches"), !Atlas.DetailPoints.IsEmpty(), Stage > 0 && Stage < 7);
		TestTrue(TEXT("local details do not allocate a second full atlas"), Atlas.DetailPoints.Num() < Atlas.Projections.Num());
		if (bRender && !bEdit)
		{
			Reference.Invalidate();
			Reference.Prepare(*River);
			Reference.Rasterize(*River, Fresh);
			if (!TestTrue(TEXT("live two-ended flow matches a fresh scalar projection including filter guards"),
				Atlas.bReady && Reference.bReady && Atlas.Pixels.Num() == Reference.Pixels.Num()
				&& FMemory::Memcmp(Atlas.Pixels.GetData(), Reference.Pixels.GetData(), Atlas.Pixels.Num() * sizeof(FFloat16Color)) == 0))
			{
				return false;
			}
		}
		for (const auto& Site : Sites)
		{
			FDreamWaterHydroSample Source, Target, Near;
			FDreamWaterSample A, B;
			float Coverage = 0.f;
			const FVector HighProbe = Site.Probe + FVector(0.,0.,2200.);
			const bool bSheet = Site.Sheet->QueryHydro(HighProbe, Target);
			const bool bNear = Site.Sheet->QueryHydro(Site.Probe, Near);
			const bool bChannel = Atlas.Evaluate(*River, HighProbe, Source, false, nullptr, &Coverage);
			const auto* Owner = bReceiver ? Site.Sheet->WaterBody.Get() : River->WaterBody.Get();
			const int32 Panel = Atlas.Size.X * Atlas.Size.Y;
			const auto& Flow = Atlas.Pixels[Site.Index];
			const auto& Mix = Atlas.Pixels[Panel + Site.Index];
			const FVector2D Velocity(Flow.R.GetFloat(), Flow.G.GetFloat());
			const bool bDeflected = !bHigh || FMath::Abs(Target.Velocity | FVector2D(Site.Sheet->GetActorRightVector())) > 35.;
			if (bSheet != bReceiver || bNear != bSheet || bChannel == bReceiver || Source.bOwnsColumn == bReceiver
				|| Near.BottomHeight != Target.BottomHeight || !Near.Velocity.Equals(Target.Velocity, 1.e-5)
				|| Site.Sheet->SampleHullWater(Site.Probe, nullptr, A) != bReceiver
				|| River->SampleHullWater(Site.Probe, nullptr, B) == bReceiver || Registry->FindWaterAt(Site.Probe) != Owner
				|| (Coverage < .5f) != bReceiver || (Mix.B.GetFloat() < .5f) != bReceiver || Mix.R.GetFloat() * Site.Sign <= 0.f
				|| !bDeflected || !Source.Velocity.Equals(Target.Velocity * double(FMath::Abs(Source.Mix)), 1.e-4)
				|| !Velocity.Equals(Source.Velocity, .13) || FMath::Abs(Mix.G.GetFloat() + Source.BottomHeight) > .04f)
			{
				AddError(FString::Printf(TEXT("shore detail mismatch stage=%d sign=%d owners=%d/%d coverage=%.4f bed=%.3f flow=(%.2f,%.2f)"),
					Stage, Site.Sign, bSheet, bChannel, Mix.B.GetFloat(), Target.BottomHeight, Velocity.X, Velocity.Y));
				return false;
			}
		}
	}
	return true;
}

#endif
