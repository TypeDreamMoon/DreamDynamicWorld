// Copyright DreamMoon. All Rights Reserved.
// Included by DreamWaterStudy.cpp under WITH_EDITOR. A single connected basin, in metres.
namespace Journey
{
	static FVector WorldPoint(FVector Point)
	{
		return Origin + Point * 100.;
	}

	static AActor* Group(UWorld& World, FVector P = FVector::ZeroVector)
	{
		AActor* Set = World.SpawnActor<AActor>(AActor::StaticClass(), WorldPoint(P), FRotator::ZeroRotator, SpawnParams());
		if (Set)
		{
			Set->Tags.Add(StudyTag);
			USceneComponent* Base = NewObject<USceneComponent>(Set, NAME_None, RF_Transient);
			Set->SetRootComponent(Base);
			Base->RegisterComponent();
			Base->SetWorldLocation(WorldPoint(P));
		}
		return Set;
	}

	static UDreamWaterDryVolumeComponent* VoidBox(AActor* Owner, FVector P, FVector Extent, bool bHull)
	{
		auto* Box = NewObject<UDreamWaterDryVolumeComponent>(Owner, NAME_None, RF_Transient);
		Box->SetupAttachment(Owner->GetRootComponent());
		Box->SetRelativeLocation(P * 100.);
		Box->Extent = 100. * Extent;
		Box->bHullInterior = bHull;
		Box->bDrainGround = !bHull;
		Box->RegisterComponent();
		return Box;
	}

	// Position and width keys are shared by the cross sections and the visible riverbanks.
	struct FReach
	{
		double X, Y, Z, Width, Depth, Discharge;
	};
	static constexpr FReach Head[] = {
		{ -11., 0., 11., 15., 1.50, 1. }, { 0., 0., 11., 15., 1.50, 1. },
		{ 12., 0., 11., 15., 1.35, 1. }, { 20., 2., 10.94, 13., 1.2, 1.06 },
		{ 29., 1.4, 10.88, 12., .97, 1.18 }, { 40., -2., 10.79, 14., 1.10, .96 },
		{ 50., -2., 10.65, 12.4, .87, 1.22 }, { 59., 1.5, 10.61, 12., .86, 1.38 },
		{ 65., 1.4, 10.42, 10.5, .49, 1.55 }, { 68., .84, 9.89, 10., .85, 1.42 },
		{ 73., 0., 9.74, 9.9, .44, 1.62 }, { 76., 0., 9.2, 10., .69, 1.31 },
		{ 81., 0., 9.08, 9.0, .74, 1.15 }, { 84., 0., 9., 8.4, .63, 1.17 }
	};
	static constexpr FReach Run[] = {
		{ 83.6, 0., .46, 19., 4.1, .3 }, { 91., 0., .46, 22., 4.2, .43 },
		{ 100., 1.1, .4, 20., 2.2, .86 }, { 110., 3.9, .27, 17., 1.65, 1.21 },
		{ 121., 2.9, .12, 20., 1.76, 1.12 }, { 128., 0., 0., 23., 2.2, .98 },
		{ 140., 0., 0., 23., 2.4, .86 }, { 151., 0., 0., 23., 2.4, .84 }
	};
	static constexpr FReach Sound[] = {
		{ 221., 0., 0., 21., 3.2, .82 }, { 232., 0., 0., 21., 3.2, .84 },
		{ 244., 0., 0., 21., 3.1, 1. }, { 251., -1., 0., 23., 2.8, 1.15 },
		{ 258., 0., 0., 29., 2.2, .92 }, { 270., 0., 0., 29., 2.1, .71 },
		{ 281., 0., 0., 29., 2., .61 }
	};
	static const FVector Boulders[] = {
		{ 15., -2.9, .85 }, { 22., 5.2, .78 }, { 29., .81, 1.19 },
		{ 30.2, 4.89, .67 }, { 32., -1.96, .97 }, { 36., 1.4, .81 },
		{ 42., -2.24, .91 }, { 47.8, -5., .8 }, { 53., 1.92, 1.05 },
		{ 59., 1.9, .65 }, { 63., -1., 1.04 }, { 66., 4., .9 },
		{ 71., 1.9, .73 }, { 75., -3.2, .69 }, { 80., 3.1, 1.13 }
	};
	static FReach ChannelAt(TConstArrayView<FReach> Keys, double X)
	{
		for (int32 I = 1; I < Keys.Num(); ++I)
		{
			const FReach& A = Keys[I-1];
			const FReach& B = Keys[I];
			if (X > B.X) continue;
			const FReach& P = Keys[FMath::Max(0, I-2)];
			const FReach& Q = Keys[FMath::Min(Keys.Num()-1, I+1)];
			const double T = FMath::Clamp((X - A.X) / (B.X - A.X), 0., 1.);
			const double Y = FMath::CubicInterp(A.Y, .5 * (B.Y - P.Y), B.Y, .5 * (Q.Y - A.Y), T);
			return { X, Y, FMath::Lerp(A.Z, B.Z, T), FMath::Lerp(A.Width, B.Width, T),
				FMath::Lerp(A.Depth, B.Depth, T), FMath::Lerp(A.Discharge, B.Discharge, T) };
		}
		return Keys.Last();
	}

	static double Level(double X)
	{
		return X <= 84. ? ChannelAt(Head, X).Z : ChannelAt(Run, X).Z;
	}

	// The lake's shallow western beach and the river mouths share one height function. No
	// depth capture or physics query is needed for the beds of these transient, visual meshes.
	static double LakeEdge(double X, double Y)
	{
		const double R = FMath::Sqrt(FMath::Square((X - 186.) / 42.) + FMath::Square(Y / 44.));
		const double Profile = (1. - R) * 42. + 2.2 * Noise(X, Y, 9.) + .44 * Noise(X, Y, 2.5);
		const double Beach = Ease(151., 162., X) * (1. - Ease(173., 184., X)) * (1. - Ease(-14., -3., Y));
		return FMath::Lerp(Profile, Y + 22.7 + .16 * (X - 167.) + .08 * Noise(X, Y, 3.), Beach);
	}

	static double Edge(double X, double Y)
	{
		if (X < 84.)
		{
			const FReach R = ChannelAt(Head, X);
			const double Cold = 20. - FVector2D((X + 23.) * .91, Y).Size() + 1.94 * Noise(X, Y, 7.);
			const double Feed = FMath::Min(X + 19., R.Width * .394 - FMath::Abs(Y - R.Y)) + .42 * Noise(X, Y, 3.);
			return FMath::Max(Cold, Feed);
		}
		const FReach R = X < 186. ? ChannelAt(Run, X) : ChannelAt(Sound, X);
		const double Mouth = FMath::Min(X < 186. ? 158. - X : X - 212., .407 * R.Width - FMath::Abs(Y - R.Y))
			+ .65 * Noise(X, Y, 3.8);
		return FMath::Max(LakeEdge(X, Y), Mouth);
	}

	static double Valley(double X, double Y)
	{
		const double D = Edge(X, Y);
		const double Z = Level(X);
		const double Local = .15 * Noise(X, Y, 2.3) + .056 * Noise(X, Y, .67);
		const double Beach = Ease(151., 162., X) * (1. - Ease(173., 184., X)) * (1. - Ease(-14., -3., Y));
		if (D > 0.)
		{
			const FReach R = X < 84. ? ChannelAt(Head, X) : X < 186. ? ChannelAt(Run, X) : ChannelAt(Sound, X);
			const double Range = FMath::Max(.5, R.Width * .40);
			const double Across = FMath::Clamp(D / Range, 0., 1.);
			const double RiverDepth = R.Depth * (1. - FMath::Square(1. - Across));
			const double LakeDepth = (X < 0. ? 2.7 : 3.75) * (1. - FMath::Exp(-.144 * D));
			const double TrueDepth = FMath::Lerp(RiverDepth, LakeDepth, X < 84.
				? 1. - Ease(-10., 0., X) : Ease(141., 162., X) * (1. - Ease(217., 232., X)));
			return Z - FMath::Lerp(TrueDepth, D * .212, Beach) + Local * (1. - .87 * Beach) * Ease(.15, 1., D);
		}
		const double Rise = FMath::Min(-D, 12.) * (.23 + .25 * (1. - Beach) + .31 * Noise(X, Y, 11.));
		const double Hills = .37 * -D * (1.04 + Noise(X, Y, 25.) + .42 * Noise(X + 7., Y, 8.));
		const double Cliff = (1. - Ease(62., 106., X)) * Ease(3., 23., -D) * (8. + 3.4 * Noise(X, Y, 6.));
		const double Headland = Ease(176.,247.,X) * Ease(67.,116.,Y);
		return Z + Rise + Local + Hills * Ease(6., 35., -D) * (1. - .927 * Headland) + Cliff;
	}

	struct FBasin
	{
		ADreamWaterSurface *Ice = nullptr, *Lake = nullptr, *Ocean = nullptr;
		ADreamWaterRiver *Brook = nullptr, *Delta = nullptr, *Estuary = nullptr;
		ADreamWaterfall* Fall = nullptr;
		UMaterialInstanceDynamic *Bank = nullptr, *LakeBank = nullptr, *IceBank = nullptr;
		UPointLightComponent *StoneLight = nullptr, *NightLight = nullptr;

		double Ground(double X, double Y) const
		{
			if (X < 254.) return Valley(X, Y);
			const double Coast = .01 * (Ocean->Coast->ShoreHeight(WorldPoint({X,Y,0.})) - Origin.Z);
			const double Join = Ease(254., 274., X) * (1. - Ease(8., 15., FMath::Abs(Y)));
			const double Shore = Ease(255., 284., X) * Ease(8., 15., FMath::Abs(Y));
			const double Dunes = Ease(1., 5., Coast) * (2.1 * Noise(X, Y, 11.) + 1.12 * Noise(X, Y, 4.));
			const double Inland = FMath::Lerp(Valley(X, Y), FMath::Min(6., Coast) + Dunes, FMath::Clamp(Join + Shore, 0., 1.));
			return FMath::Lerp(Inland, Coast, Ease(280., 286., X));
		}

		static void Shelter(UDreamWaterCoastComponent& Coast, double X, double Y, float Radius)
		{
			auto& Hide = Coast.Shelters.AddDefaulted_GetRef();
			Hide.Center = FVector2D(WorldPoint({ X,Y,0. }) - Coast.GetOwner()->GetActorLocation());
			Hide.Radius = Radius * 100.f;
			Hide.Exposure = .085f;
		}

		static void Tune(ADreamWaterSurface& Surface, float Depth, float Grid)
		{
			Surface.Tags.Add(StudyTag);
			Surface.WaterBody->bHold = true;
			Surface.WaterBody->Depth = Depth;
			Surface.WaterBody->CausticFadeDepth = 540.f;
			Surface.WaterBody->CausticStrength = 1.14f;
			Surface.GridSpacing = Grid;
			Surface.bHydrodynamics = true;
			Surface.bLocalReflections = true;
			Surface.bExitLens = true;
			Surface.ExitLensSeconds = 4.f;
			Surface.ExitLensStrength = 1.46f;
			Surface.Foam = .94f;
			Surface.Absorption = FLinearColor(.31f, .096f, .064f);
			Surface.Scattering = FLinearColor(.012f, .074f, .081f);
		}

		static void Fill(ADreamWaterSurface& Water, FVector2D Extent, int32 Count)
		{
			Water.Extent = Extent * 100.;
			auto& Bed = Water.BedGrid;
			Bed.LocalMin = -Water.Extent;
			Bed.LocalMax = Water.Extent;
			Bed.Size = {Count, Count};
			Bed.Depths.SetNumUninitialized(Count * Count);
			const FVector Centre = (Water.GetActorLocation() - Origin) * .01;
			for (int32 J = 0; J < Count; ++J)
			{
				const double Y = Centre.Y + Extent.Y * (2. * J / (Count - 1) - 1.);
				for (int32 I = 0; I < Count; ++I)
				{
					const double X = Centre.X + Extent.X * (2. * I / (Count - 1) - 1.);
					Bed.Depths[J*Count+I] = float(100. * (Centre.Z - Valley(X, Y)));
				}
			}
			Water.Coast->bLocalWind = true;
			Water.Coast->RegionExtent = Water.Extent * 1.08;
		}

		static void Coastline(ADreamWaterSurface& Surface)
		{
			Surface.Extent = FVector2D(500000., 600000.);
			Surface.WaveHeading = 164.f;
			Surface.Absorption = FLinearColor(.385f, .113f, .057f);
			Surface.Scattering = FLinearColor(.008f, .062f, .088f);
			auto& C = *Surface.Coast;
			C.bOcean = C.bLocalWind = C.bBioluminescence = true;
			C.RegionCenter = FVector2D(-494000., 0.);
			C.RegionExtent = FVector2D(6600., 10000.);
			C.OceanNearRadius = 9500.f;
			C.Resolution = 192;
			C.SwellLength = 3900.f;
			C.TideRange = 27.f;
			C.TidePeriod = 39.f;
			C.TidePhase = -106.f;
			C.BayCenter = FVector2D(-497000.,6000.);
			C.BayRadius = 2600.f;
			C.GlowGain = 2.5f;
			Shelter(C, 301., 141., 13.f);
			Shelter(C, 310., 91., 4.4f);
			Shelter(C, 315., 102., 7.f);
			const auto Knot = [&C](double X, double Y, float Slope, float Hard, float Exposure)
			{
				auto& K = C.Shore.AddDefaulted_GetRef();
				K.Position = FVector2D(X - 5270., Y - 80.) * 100.;
				K.Slope = Slope;
				K.Hardness = Hard;
				K.Exposure = Exposure;
			};
			Knot(325., -130., .22f, .5f, .93f);
			Knot(303., -38., .18f, .48f, .8f);
			Knot(281., -19., .13f, .37f, .77f);
			Knot(248., -9., .10f, .1f, .55f);
			Knot(245., 0., .093f, .07f, .51f);
			Knot(250., 9., .095f, .15f, .57f);
			Knot(280., 19., .08f, .08f, .74f);
			Knot(297., 29., .085f, .04f, .98f);
			Knot(296., 45., .078f, .03f, 1.f);
			Knot(297., 56., .099f, .06f, .97f);
			Knot(301., 65., .124f, .16f, .94f);
			Knot(304., 72., .31f, .69f, 1.f);
			Knot(311., 82., .47f, .96f, 1.f);
			Knot(311., 87., .44f, .95f, .95f);
			Knot(308., 93., .26f, .82f, .7f);
			Knot(315., 99., .48f, .98f, 1.f);
			Knot(311., 109., .29f, .86f, .86f);
			Knot(300., 122., .105f, .13f, .77f);
			Knot(294.65, 140., .09f, .03f, .78f);
			Knot(298., 153., .108f, .07f, .95f);
			Knot(308., 166., .27f, .64f, .86f);
			Knot(314., 187., .42f, .9f, .9f);
			auto& Pool = C.Pools.AddDefaulted_GetRef();
			Pool.Center = FVector2D(-496095., 440.);
			Pool.Radius = 263.f;
			Pool.Sill = 12.f;
			Pool.Floor = -33.f;

			// The sub-metre marks use the same coordinates as the physical
			// objects in the sand. The bank mesh carries the negative relief.
			auto Detail = [&C](double X, double Y, double RX, double RY, float Rise)
			{
				FDreamWaterShoreDetail& D = C.ShoreDetails.AddDefaulted_GetRef();
				D.Center = FVector2D(X - 5270., Y - 80.) * 100.;
				D.Radii = FVector2D(RX, RY);
				D.Rise = Rise;
			};
			Detail(295.67, 45.08, 9.5, 10., 5.6f);
			Detail(295.44, 45.415, 4.1, 4.3, 3.3f);
			Detail(295.99, 44.435, 3.5, 3.2, 2.5f);
			Detail(311.35, 82.65, 43., 40., 36.f);
			Detail(311.78, 83.60, 29., 26., 22.f);
			Detail(311.28, 84.43, 38., 34., 28.f);
			for (int32 I = 0; I < 4; ++I)
			{
				const double Side = I % 2 ? -1. : 1.;
				const double X = 295.13 + Side * .105 + .04 * I, Y = 44.12 + I * .61;
				Detail(X, Y, 4.8, 6.45, -2.22f);
				Detail(X - Side * .013, Y + .083, 3.7, 6.35, -1.51f);
				Detail(X + Side * .009, Y + .143, 6., 7.86, -2.46f);
			}
		}

		static void Carve(ADreamWaterRiver& Flow, TConstArrayView<FReach> Keys, float Speed,
			ADreamWaterSurface* Inlet, ADreamWaterSurface* Outfall)
		{
			Flow.InletTarget = Inlet;
			Flow.InletLength = 1040.f;
			Flow.ConfluenceTarget = Outfall;
			Flow.ConfluenceLength = 1040.f;
			Flow.FlowSpeed = Speed;
			Flow.BankShoaling = .68f;
			Flow.Path->SetClosedLoop(false, false);
			Flow.Path->ClearSplinePoints(false);
			Flow.Sections.Reset();
			Flow.FlowObstacles.Reset();
			for (int32 I = 0; I < Keys.Num(); ++I)
			{
				const FReach& K = Keys[I];
				const FReach& A = Keys[FMath::Max(0, I - 1)];
				const FReach& B = Keys[FMath::Min(Keys.Num()-1, I + 1)];
				FVector T(B.X - A.X, B.Y - A.Y, B.Z - A.Z);
				T *= (I == 0 || I == Keys.Num() - 1) ? 100. : 50.;
				Flow.Path->AddPoint(FSplinePoint(float(I), FVector(K.X, K.Y, K.Z) * 100.,
					T, T, FRotator::ZeroRotator, FVector::OneVector), false);
				auto& S = Flow.Sections.AddDefaulted_GetRef();
				S.Width = float(100. * K.Width);
				S.Depth = float(100. * K.Depth);
				S.SpeedScale = float(K.Discharge);
				S.BankReflection = Speed > 200.f ? .69f : .29f;
			}
			Flow.Path->UpdateSpline();
			FDreamWaterState Column;
			Column.Turbidity = Speed > 200.f ? .08f : Speed > 100.f ? .425f : .15f;
			Flow.WaterBody->SetState(Column);
		}

		bool Create(UWorld& World, AActor* Set, UMaterialInterface* Material)
		{
			const FActorSpawnParameters Params = SpawnParams();
			Ice = World.SpawnActor<ADreamWaterSurface>(WorldPoint({ -24.,0.,11. }), FRotator::ZeroRotator, Params);
			Brook = World.SpawnActor<ADreamWaterRiver>(Origin, FRotator::ZeroRotator, Params);
			Delta = World.SpawnActor<ADreamWaterRiver>(Origin, FRotator::ZeroRotator, Params);
			Lake = World.SpawnActor<ADreamWaterSurface>(WorldPoint({186.,0.,0.}), FRotator::ZeroRotator, Params);
			Estuary = World.SpawnActor<ADreamWaterRiver>(Origin, FRotator::ZeroRotator, Params);
			Ocean = World.SpawnActor<ADreamWaterSurface>(WorldPoint({5270.,80.,0.}), FRotator::ZeroRotator, Params);
			if (!Ice || !Brook || !Delta || !Lake || !Estuary || !Ocean) return false;

			Tune(*Ice, 320.f, 32.f);
			Ice->WaveHeight = 1.7f;
			Fill(*Ice, {24.,26.}, 97);
			Ice->Coast->bLakeIce = true;
			Ice->Coast->Resolution = 96;
			Ice->Coast->InitialIce = 4.5f;
			Ice->Coast->BearingThickness = 14.f;
			Ice->Coast->TemperatureOverride = 8.5f;
			Ice->Coast->ClimateHoursPerSecond = .271f;
			Shelter(*Ice->Coast, -18., 4.2, 8.f);
			Ice->RebuildSurface();

			Tune(*Lake, 440.f, 41.f);
			Lake->ApplyOpenWaterWaves();
			Lake->Foam = 1.18f;
			Fill(*Lake, {46.,65.}, 193);
			Lake->Coast->Resolution = 128;
			Shelter(*Lake->Coast, 155., -8., 13.f);
			Shelter(*Lake->Coast, 176., -17., 9.f);
			Shelter(*Lake->Coast, 213., 2.1, 6.4f);
			Lake->RebuildSurface();

			Tune(*Ocean, 6400.f, 45.f);
			Coastline(*Ocean);
			Ocean->ApplyOpenWaterWaves();
			Ocean->RebuildSurface();

			Tune(*Brook, 245.f, 27.f);
			Brook->WaveHeight = 3.6f;
			Carve(*Brook, Head, 237.f, Ice, nullptr);
			Brook->Rapids = 1.4f;
			for (const FVector& P : Boulders)
			{
				auto& Stone = Brook->FlowObstacles.AddDefaulted_GetRef();
				Stone.Center = FVector2D(P) * 100.;
				Stone.Radius = float(P.Z * 89.);
			}
			Brook->RebuildSurface();

			Tune(*Delta, 470.f, 33.f);
			Delta->WaveHeight = 3.1f;
			Carve(*Delta, Run, 142.f, nullptr, Lake);
			Delta->RebuildSurface();
			Tune(*Estuary, 420.f, 38.f);
			Estuary->WaveHeight = 2.6f;
			Carve(*Estuary, Sound, 85.f, Lake, Ocean);
			Estuary->RebuildSurface();
			Fall = World.SpawnActor<ADreamWaterfall>(WorldPoint({83.94,0.,9.015}), FRotator::ZeroRotator, Params);
			if (!Fall) return false;
			Fall->Tags.Add(StudyTag);
			Fall->Width = 730.f;
			Fall->Drop = 854.f;
			Fall->LipSpeed = 260.f;
			Fall->Basin = Delta;
			Fall->Upstream = Brook;

			Bank = UMaterialInstanceDynamic::Create(Material, Set);
			LakeBank = UMaterialInstanceDynamic::Create(Material, Set);
		IceBank = UMaterialInstanceDynamic::Create(Material, Set);
		if (!Bank || !LakeBank || !IceBank) return false;
			Material->EnsureIsComplete();
			if (Lake->SurfaceMaterial) Lake->SurfaceMaterial->EnsureIsComplete();
			if (Lake->UnderwaterMaterial) Lake->UnderwaterMaterial->EnsureIsComplete();
			return true;
		}

		void Paint(double T)
		{
			if (StoneLight) StoneLight->SetIntensity(float(28100. * Ease(115.,127.,T) * (1.-Ease(146.,155.,T))));
			if (NightLight) NightLight->SetIntensity(float(2860. * Ease(149.,158.,T)));
			Ocean->Coast->Bind(Bank);
		Lake->Coast->Bind(LakeBank);
		Ice->Coast->Bind(IceBank);
			const FVector P = Fall->GetLandingPoint() + FVector(0., 0., 117.);
			Bank->SetVectorParameterValue(TEXT("FallWet"), FLinearColor(P.X, P.Y, P.Z, Fall->GetRockWetness() * 910.f));
		}
	};
}
