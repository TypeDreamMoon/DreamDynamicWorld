// Copyright DreamMoon. All Rights Reserved.
// Geometry belongs to the transient study. All heights and distances below are in metres.
namespace Journey
{
	static const FLinearColor Cedar(.236f, .116f, .056f);
	static const FLinearColor Honey(.57f, .32f, .128f);
	static const FLinearColor Iron(.044f, .053f, .052f);

	static UPointLightComponent* Lantern(AActor* Stage, FLand& Model, FVector Base, float Intensity)
	{
		const FVector Up = FVector::UpVector;
		Model.Geo.Layer = .18f;
		Model.Trunk(Base, Base + .088 * Up, .118, .13, Iron, 8);
		Model.Geo.Layer = .033f;
		Model.Trunk(Base + .088 * Up, Base + .353 * Up, .09, .085, {.96f,.51f,.134f}, 12);
		Model.Geo.Layer = .18f;
		for (int32 I = 0; I < 4; ++I)
		{
			const FVector R = Base + Radial(I * Turn * .25 + .44) * .094;
			Model.Trunk(R + .08 * Up, R + .36 * Up, .009, .007, Iron, 4);
		}
		Model.Trunk(Base + .35 * Up, Base + .47 * Up, .154, .047, Iron, 8);
		Model.Trunk(Base + .47 * Up, Base + .51 * Up, .047, .042, Honey);
		auto* Glow = NewObject<UPointLightComponent>(Stage, NAME_None, RF_Transient);
		Glow->SetMobility(EComponentMobility::Movable);
		Glow->SetupAttachment(Stage->GetRootComponent());
		Glow->SetRelativeLocation(Base * 100. + Up * 22.);
		Glow->SetIntensityUnits(ELightUnits::Lumens);
		Glow->SetIntensity(Intensity);
		Glow->SetLightColor(FLinearColor(1.f, .49f, .16f));
		Glow->SetSourceRadius(11.f);
		Glow->SetAttenuationRadius(420.f);
		Glow->SetCastShadows(false);
		Glow->RegisterComponent();
		return Glow;
	}

	struct FScenery : FLand
	{
		FBasin& Water;
		AActor* Anchor;
		bool bSuccess = true;

		FScenery(FBasin& Basin, AActor* Set) : FLand(false), Water(Basin), Anchor(Set)
		{
			Random.Initialize(21027);
			CustomBed = [this](double X, double Y){ return Water.Ground(X, Y); };
			CustomShore = [this](double X, double Y){ return X < 262. ? Edge(X,Y) : -4. * Bed(X,Y); };
		}

		void Flush(bool bShadow = true, UMaterialInstanceDynamic* BedMaterial = nullptr)
		{
			if (!Geo.Faces.IsEmpty() && !Geo.Attach(Anchor, BedMaterial ? BedMaterial : Water.Bank, bShadow)) bSuccess = false;
		}

		static TArray<double> Steps(bool bAcross)
		{
			TArray<double> V;
			auto To = [&V](double Limit, double Step)
			{
				const double First = V.Last();
				const int32 Count = FMath::Max(1, int32(FMath::CeilToDouble((Limit - First) / Step)));
				for (int32 I = 1; I <= Count; ++I) V.Add(FMath::Lerp(First, Limit, double(I) / Count));
			};
			if (bAcross)
			{
				V.Add(-285.);
				To(-55., 3.5); To(-27., .94); To(-11., .48); To(12., .295);
				To(34., .57); To(160., .87); To(202., 2.); To(375., 4.3);
			}
			else
			{
				V.Add(-330.);
				To(-48., 4.1); To(-21., .8); To(63., .415); To(84., .296); To(84.22, .22);
				To(141., .56); To(180., .445); To(245., .69); To(285., .65); To(322., .245);
				To(360., 1.7); To(462., 4.);
			}
			// Retain the original tile edges while sampling the short stretch
			// containing the footprints. The coastal strip already splits Y in three.
			for (int32 I = 0; I <= (bAcross ? 57 : 31); ++I)
			{
				const double Value = bAcross ? 43.98 + .041 * I : 294.932 + .015 * I;
				if (!V.ContainsByPredicate([Value](double T){ return FMath::Abs(T - Value) < .002; })) { V.Add(Value); }
			}
			V.Sort();
			return V;
		}

		FLinearColor Soil(double X, double Y, double H, double Z) const
		{
			const float Grain = float(Noise(X, Y, .41) * .16 + Noise(X, Y, 3.4) * .23 + Noise(X, Y, 8.) * .21);
			const float Bare = float(Ease(-.64, .6, Noise(X + 1., Y, 3.) + .51 * Noise(X, Y, 1.6)));
			const FLinearColor Deep(.21f, .185f, .114f);
			const FLinearColor Sand(.566f,.455f,.281f);
			const FLinearColor River(.29f,.254f,.203f);
			const FLinearColor Grass = FMath::Lerp(FLinearColor(.065f,.119f,.055f), FLinearColor(.298f,.286f,.099f), Bare);
			const FLinearColor DryStone = FMath::Lerp(FLinearColor(.151f,.146f,.142f), River, Bare);
			const double Bank = H - Z;
			const double Cove = Ease(260., 287., X);
			const double CoastalRock = Ease(64.,75.,Y) * (1. - Ease(106.,117.,Y));
			const float Ochre = float(FMath::Lerp(Ease(121., 143., X), 1. - CoastalRock, Cove));
			const FLinearColor Gravel = FMath::Lerp(River, Sand, Ochre);
			const float Green = float(Ease(.19 + 1.33 * Cove, .75 + 1.7 * Cove, Bank + Grain));
			const float Cliff = float(FMath::Max(Cove * CoastalRock, Ease(3.9, 16., Bank + 5. * Grain)));
			const FLinearColor Colour = FMath::Lerp(FMath::Lerp(FMath::Lerp(Deep, Gravel, float(Ease(-5., -1., Bank))),
				Grass, Green), DryStone, Cliff);
			const double Snow = Ease(11., 16., H + 2.4 * Grain) * (1. - Ease(-13., 36., X));
			return FMath::Lerp(Colour, FLinearColor(.74f, .807f, .84f), float(Snow)) * (1.f + Grain);
		}

		void Ground()
		{
			const TArray<double> GridX = Steps(false), GridY = Steps(true);
			// The coast needs denser longitudinal spacing than the distant valley. Subdivide the
			// same shared edges and reuse positions at tile boundaries, with extra samples near the tide pools.
			// Split the shared bed in dry gaps between coast atlases. In particular,
			// a boot stirring up lake sand must address the lake's own wet history.
			const int32 Breaks[] = {
				GridX.IndexOfByPredicate([](double X){ return X >= 14.; }),
				GridX.IndexOfByPredicate([](double X){ return X >= 128.; }),
				GridX.IndexOfByPredicate([](double X){ return X >= 252.; })
			};
			for (int32 X0 = 0; X0 < GridX.Num()-1; )
			{
				int32 X1 = FMath::Min((X0 / 78 + 1) * 78, GridX.Num()-1);
				for (int32 EdgeIndex : Breaks)
				{
					if (EdgeIndex > X0) X1 = FMath::Min(X1, EdgeIndex);
				}
				const int32 NX = X1-X0+1;
				UMaterialInstanceDynamic* Tile = X0 < Breaks[0] ? Water.IceBank
					: X0 >= Breaks[1] && X0 < Breaks[2] ? Water.LakeBank : Water.Bank;
				const int32 Sub = GridX[X0] >= 270. && GridX[X0] < 328. ? 3 : 1;
				for (int32 Y0 = 0; Y0 < GridY.Num()-1; Y0 += 84)
				{
					const int32 NY = FMath::Min(85, GridY.Num()-Y0);
					const int32 Rows = Sub * (NY - 1) + 1;
					Geo.Points.Reserve(NX * Rows);
					Geo.Faces.Reserve((NX-1)*(Rows-1)*2);
					for (int32 I = 0; I < NX; ++I)
					{
						const double X = GridX[X0 + I], Z = Level(X);
						Geo.ReferenceZ = float(Origin.Z + 100. * Z);
						for (int32 J = 0; J < Rows; ++J)
						{
							const int32 K = Y0 + J / Sub;
							const double Y = J % Sub ? FMath::Lerp(GridY[K], GridY[K+1], double(J%Sub)/Sub) : GridY[K];
							double H = Bed(X,Y);
							float Track = 0.f;
							if (X > 294.9 && X < 295.43 && Y > 43.91 && Y < 46.37)
							{
								const FVector2D Local = FVector2D(X - 5270., Y - 80.) * 100.;
								for (const auto& D : Water.Ocean->Coast->ShoreDetails)
								{
									if (D.Rise < 0.f) { Track = FMath::Min(Track, D.Relief(Local)); }
								}
								H += .01 * Track;
							}
							Geo.Layer = ((H - Z) > 4. || (X > 285. && Y > 71. && Y < 111.)) ? .71f : .95f;
							const int32 Id = Geo.Add(FVector(X,Y,H), Soil(X,Y,H,Z) * (1.f + .083f * Track));
							if (I && J) Geo.Quad(Id - Rows - 1, Id-1, Id, Id-Rows);
						}
					}
					Flush(true, Tile);
				}
				X0 = X1;
			}
		}

		void Peaks()
		{
			Geo.Layer = .62f;
			Geo.ReferenceZ = 12000.f;
			for (int32 Belt = 0; Belt < 2; ++Belt)
			{
				const int32 First = Geo.Points.Num();
				for (int32 I = 0; I <= 540; ++I)
				{
					const double A = Turn * I / 540.;
					const FVector Ray = Radial(A);
					const double Open = 1. - Ease(.04, .44, Ray.X + .08 * Ray.Y);
					const double Crest = FMath::Max(23., 108. + Belt * 66. + 76. * Noise(A, Belt, .32)
						+ 49. * Noise(A, Belt + 17., .143) + 28. * Noise(A, 3., .053) + Range(-5., 5.));
					for (int32 J = 0; J < 13; ++J)
					{
						const double U = J / 12.;
						const double Height = FMath::Lerp(-22., Crest * Open - 12. + Range(-5.,5.), U);
						const double Distance = 297. + 244. * U + 244. * Belt + 62. * Noise(A, U, .41) + Range(-7.,7.);
						const FVector At = FVector(100., 20., Height) + Ray * Distance;
						const FLinearColor Split = FMath::Lerp(FLinearColor(.106f,.128f,.108f), FLinearColor(.285f,.273f,.246f), float(U));
						const float Snow = float(Ease(108., 139., Height + 58. * Noise(A,U,.09)));
						Geo.Add(At, FMath::Lerp(Split, FLinearColor(.791f,.808f,.866f), Snow) * float(Range(.74,1.08)));
						if (I && J)
						{
							const int32 K = First + I * 13 + J;
							Geo.Quad(K-14, K-1, K, K-13);
						}
					}
				}
			}
			Flush(false);
		}

		void Banks()
		{
			Geo.Layer = .64f;
			for (const FVector& R : Boulders)
			{
				Geo.ReferenceZ = float(Origin.Z + 100. * Level(R.X));
				const double Bottom = Bed(R.X, R.Y);
				const double H = Level(R.X) - Bottom;
				// Centre this particular stone on the waterline rather than above its own gravel bed.
				const int32 First = Geo.Points.Num();
				Stone(R.X, R.Y, R.Z * .76, 0.);
				for (int32 I = First; I < Geo.Points.Num(); ++I) Geo.Points[I].Position.Z += float(H * 100.);

				// A rock narrows above the stream. Give it a dark, broader foot matching
				// its hydraulic radius, down to the actual bed even at the deepest riffle.
				constexpr int32 N = 19;
				const FLinearColor Shade = Geo.Points.Last().Albedo.ReinterpretAsLinear();
				const FLinearColor Slate(.149f, .146f, .130f);
				const FLinearColor Wet = FMath::Lerp(Slate, Shade, .33f);
				const double Plane = Level(R.X);
				const int32 Foot = Geo.Points.Num();
				for (int32 Course = 0; Course < 4; ++Course)
				{
					const int32 Ring = Geo.Points.Num();
					for (int32 I = 0; I < N; ++I)
					{
						const double A = Turn * I / N;
						const double Chip = .041 * FMath::Cos(A * 3. + R.X) + .027 * FMath::Sin(A * 7. + R.Y);
						const double Spread[] = {1.07, 1.04, .96, .43};
						const double Z[] = {Bottom - .42, Plane - .18, Plane + .045, Plane + .143 * R.Z};
						const FVector D = Radial(A) * (R.Z * (Spread[Course] + Chip));
						Geo.Add({R.X+D.X, R.Y+D.Y, Z[Course] + .024 * FMath::Cos(5. * A + R.X)},
							Wet * float(.63 + .12 * Course + Chip));
					}
					if (Course) Geo.Band(Ring-N, Ring, N);
				}
				Geo.Cap(Foot + 3*N, N, Geo.Add({R.X,R.Y,Plane + .17*R.Z}, Wet), true);
			}
			for (int32 Side : {-1,1})
			{
				for (int32 I = 0; I < 72; ++I)
				{
					const double U = Range(0.,1.), S = Range(1., 2.9);
					const double X = Range(81., 85.7), Y = Side * Range(4.4, 8.);
					Geo.ReferenceZ = 12046.f;
					const int32 First = Geo.Points.Num();
					Stone(X,Y,S,.25);
					const double Shift = 100. * (U * 8. - Bed(X,Y));
					for (int32 J = First; J < Geo.Points.Num(); ++J) Geo.Points[J].Position.Z += float(Shift);
				}
			}
			Flush();

			for (int32 Block = -1; Block < 8; ++Block)
			{
				Geo.Layer = .66f;
				for (int32 I = 0; I < 880; ++I)
				{
					const double X = Block * 45. + Range(0.,45.);
					const double Y = X > 274. ? Range(20.,168.) : Range(-49.,49.);
					const double D = Shore(X,Y);
					if (D < -17. || D > 5. || (X > 161. && X < 171. && Y < -16.) || (Y > 81. && Y < 88. && X > 305.)) continue;
					const bool bRock = X > 278. && Y > 70. && Y < 111.;
					if (X >= 280. && !bRock && D > -7. && Range(0.,1.) > .16) continue;
					const double Size = .048 + FMath::Pow(Range(.0,1.),3.6) * (bRock ? 2.25 : D < -.74 ? 1.52 : .37);
					Geo.ReferenceZ = float(Origin.Z + 100. * Level(X));
					Stone(X,Y,Size,Range(-.2,.24));
				}
				Flush();
				Geo.Layer = .38f;
				for (int32 I = 0; I < 285; ++I)
				{
					const double X = Block * 45. + Range(0.,45.);
					const double Y = X > 254. ? Range(-60., 180.) : Range(-115.,112.);
					if (X > 312. || Shore(X,Y) > -2. || (FMath::Abs(X-213.) < 3.) || (X > 161. && X < 175. && Y > -29. && Y < -12.)) continue;
					if (X > 270. && Bed(X,Y) < 2.8) continue;
					if (X > 248. && Y > 105. && Y < 173. && Range(0.,1.) > .31) continue;
					if (X > 251. && X < 295. && Y > 30. && Y < 66. && Range(0.,1.) > .36) continue;
					Geo.ReferenceZ = float(Origin.Z + 100. * Level(X));
					const double H = Range(6.4, 16.8) * (1. + .44 * Noise(X, Y, 25.));
					GrowTree(X, Y, H, Shore(X,Y) > -17.);
				}
				Flush();
				if (Block == 7) continue;
				Geo.Layer = .36f;
				for (int32 I = 0; I < 3200; ++I)
				{
					const double X = Block * 45. + Range(0.,45.), Y = Range(-43.,45.);
					const double D = Shore(X,Y);
					if (D < -5. || D > .52 || X > 266. || (X > 165. && X < 171. && Y < -16.)) continue;
					const FVector Foot(X,Y,Bed(X,Y) - .044);
					Geo.ReferenceZ = float(Origin.Z + 100. * Level(X));
					const double H = Range(.16,.56) * (D > 0. ? 1.34 : 1.);
					const FLinearColor Leaf = FMath::Lerp(FLinearColor(.11f,.184f,.041f), FLinearColor(.461f,.44f,.127f), Random.FRand());
					for (int32 J = 0; J < 11; ++J)
					{
						const FVector Direction = Radial(Range(0.,Turn));
						const FVector Width = (Direction ^ FVector::UpVector) * Range(.007,.023);
						Blade(Foot + .09 * Direction, Width, FVector::UpVector * Range(.6,1.2) * H,
							(Direction * Range(.08,.61) + FVector(.14, .042, 0.)) * H, Leaf);
					}
				}
				Flush(false);
			}
		}

		void Pier(double X, double FromY, double ToY, double Height, int32 Bays, bool bBridge)
		{
			const double Width = bBridge ? 1.27 : 1.01;
			Geo.Layer = .18f;
			FVector Last[2];
			for (int32 I = 0; I <= Bays; ++I)
			{
				const double Y = FMath::Lerp(FromY, ToY, double(I) / Bays);
				for (int32 J = 0; J < 2; ++J)
				{
					const double Side = J ? 1. : -1.;
					const FVector P(X + Side * Width, Y, Height);
					const FVector Tip = P + FVector(0., 0., bBridge ? 1.08 : .52);
					Trunk(P - FVector(0.,0.,7.), Tip, .135, .092, Cedar, 11);
					Trunk(Tip - FVector(0.,0.,.078), Tip, .109, .112, Honey, 11);
					for (int32 K = 0; K < 3; ++K)
					{
						const double D = .129 + K * .022;
						Trunk(Tip - FVector(0.,0.,D), Tip - FVector(0.,0.,D-.017), .102, .102, Iron, 9);
					}
					if (I > 0)
					{
						const FVector Off(.22 * Side, 0., .21);
						Timber(Last[J] - Off, P - Off, .21, .24, Cedar);
						if (bBridge)
						{
							Trunk(Last[J] + FVector(0.,0.,.95), P + FVector(0.,0.,.95), .046, .046, Cedar);
							Timber(Last[J] - FVector(0.,0.,1.06), P - FVector(0., 0.,.19), .12, .16, Cedar * .75f);
							Timber(P - FVector(0.,0.,1.06), Last[J] - FVector(0., 0.,.19), .12, .16, Cedar * .88f);
						}
					}
					if ((bBridge && I % 2 == 0 && J == 0) || (!bBridge && I == Bays && J == 1))
						Lantern(Anchor, *this, Tip, bBridge ? 280.f : 384.f);
					Last[J] = P;
				}
			}
			const int32 Boards = int32(FMath::CeilToDouble(FMath::Abs(ToY-FromY) / .24));
			const double Pitch = FMath::Abs(FromY-ToY) / Boards;
			for (int32 I = 0; I < Boards; ++I)
			{
				const double Y = FMath::Lerp(FromY, ToY, (I + .5) / Boards);
				const double W = Width + Range(.04,.098);
				Timber({ X-W,Y,Height }, { X+W,Y,Height }, Pitch - .013, .091, Honey * float(Range(.55,.87)));
				for (double Side : {-1.,1.})
				{
					const FVector P(X + .8 * Side, Y, Height + .045);
					Trunk(P, P + .005 * FVector::UpVector, .014, .014, Iron, 6);
				}
			}
		}

		void Gallery()
		{
			// A dry stair recessed into quarried stone behind framed inspection panes. The
			// camera stays outside, underwater. The air volume must not remove the water in front.
			const FVector P(219., 6.95, 0.);
			VoidBox(Anchor, P, FVector(3.18, 1.87, 2.52), false);
			Geo.Layer = .68f;
			for (int32 J = 0; J < 7; ++J)
			{
				const FLinearColor Schist = FLinearColor(.143f, .162f, .151f) * float(Range(.74,1.08));
				const double Z = J * .76 - 2.73;
				Timber(P+FVector(-4.25,2.14,Z), P+FVector(4.25,2.14,Z), .84,.748,Schist);
				for (double Side : {-1.,1.})
					Timber(P+FVector(Side*3.57,-1.97,Z), P+FVector(Side*3.57,2.1,Z), .86,.751,Schist);
			}
			Timber(P+FVector(-4.,0.,1.87), P+FVector(4.,0.,1.87), 4.5, .79, Cedar * .72f);
			Timber(P+FVector(-4.,0.,-2.14), P+FVector(4.,0.,-2.14), 4.5, .82, Iron);
			for (int32 I = 0; I < 17; ++I)
			{
				const double X = -2.97 + .345 * I, Z = -1.71 + .15 * I;
				Timber(P+FVector(X,-1.61,Z), P+FVector(X,.89,Z), .359,.179, {.41f,.365f,.257f});
			}
			for (int32 J = 0; J < 7; ++J)
			{
				const FVector A = P+FVector(J*1.04-3.12,-1.87,0.);
				Trunk(A-FVector(0.,0.,1.93), A+FVector(0.,0.,1.51), .063,.064,Iron,8);
				if (J == 6) continue;
				for (double Z : { -1.68, -.03, 1.3 })
					Timber(A+FVector(0.,0.,Z), A+FVector(1.04,0.,Z), .112,.088,Iron);
			}
			FBatch Pane;
			Pane.ReferenceZ = 16.f;
			Pane.Panel(P+FVector(-3.17,-1.86,-1.72), P+FVector(3.17,-1.86,-1.72),
				P+FVector(3.17,-1.86,1.58), P+FVector(-3.17,-1.86,1.58), FLinearColor::White);
			auto* Glass = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Water/M_DreamWaterSpray.M_DreamWaterSpray"));
			if (!Glass || !Pane.Attach(Anchor, Glass, false)) bSuccess = false;
			Lantern(Anchor,*this,P+FVector(-1.96,-.48,-1.16), 2100.f);
			Lantern(Anchor,*this,P+FVector(1.71,-.57,.46), 1380.f);
			Geo.Layer = .65f;
			for (int32 I = 0; I < 82; ++I)
			{
				const double X = Range(211.,226.), Y = Range(6.,15.);
				if (Y < 9. && FMath::Abs(X - 219.) < 5.1) continue;
				// Taper the last few metres into the navigation channel under
				// the bridge. Keep caustics on the rocks beside the passing eye.
				Stone(X,Y,FMath::Min(Range(.81,3.9), .76 * (Y - 2.8)),Range(.19,1.18));
			}
			Flush();
		}

		void Scallop(FVector P, double Radius, double Angle)
		{
			const FVector Across = Radius * Radial(Angle);
			const FVector Along = Radius * Radial(Angle + .25 * Turn);
			Geo.Layer = .66f;
			const FLinearColor Lip(.817f,.693f,.483f);
			const FLinearColor Band(.495f,.233f,.127f);
			const double H = Bed(P.X,P.Y) + .016;
			P.Z = H;
			for (int32 I = 0; I < 45; ++I)
			{
				const double A = -1.22 + I * (2.44 / 44.);
				const FVector Dir = Along * FMath::Cos(A) + Across * FMath::Sin(A);
				for (int32 J = 0; J < 12; ++J)
				{
					const double R = .087 + .913 * J / 11.;
					const double Z = Radius * (.31 * FMath::Sin(R * UE_DOUBLE_PI) + .047 * (I % 2)) * FMath::Cos(.79*A);
					const FVector Q = P + R * Dir * (1. - .11 * A * A);
					const FLinearColor C = FMath::Lerp(Band, Lip, float((I % 2) * .57 + .39 * R));
					const int32 K = Geo.Add(Q + FVector(0.,0.,Z - .083 * (Q.X - P.X)), J == 11 ? Lip : C);
					if (I && J) Geo.Quad(K-13, K-1, K, K-12);
				}
			}
		}

		// A few scale references above the strand. Use ordinary opaque geometry and
		// a real light source so the shoreline and glass can pick them up in reflections.
		void Headland()
		{
			auto LampPost = [&](double X, double Y, double H)
			{
				const FVector P(X,Y,Bed(X,Y));
				Geo.Layer = .18f;
				Trunk(P - .51*FVector::UpVector,P + H*FVector::UpVector,.066,.052,Cedar,9);
				Lantern(Anchor,*this,P+H*FVector::UpVector,98.f);
			};
			const FVector Rise = FVector::UpVector;
			const FVector Station(291.,159.8,Bed(291.,159.8));
			const FLinearColor Chalk(.672f, .62f, .519f);
			const FLinearColor Red(.551f, .108f, .044f);
			Geo.ReferenceZ = float(Origin.Z);
			Geo.Layer = .655f;
			Trunk(Station-7.*Rise,Station+.43*Rise,3.05,2.68,Iron,22);
			Trunk(Station+.43*Rise, Station+3.26*Rise,1.78,1.5,Chalk,22);
			Trunk(Station+3.26*Rise,Station+4.83*Rise,1.5,1.39,Red,22);
			Trunk(Station+4.83*Rise,Station+6.3*Rise,1.39,1.19,Chalk,22);
			Trunk(Station+6.3*Rise,Station+6.55*Rise,1.33,1.56,Iron,22);
			Trunk(Station+6.55*Rise,Station+6.66*Rise,1.56,1.56,Red,22);
			Geo.Layer = .032f;
			Trunk(Station+6.66*Rise, Station+7.87*Rise, .755,.755,{.728f,.393f,.113f},16);
			Geo.Layer = .18f;
			for (int32 I=0; I<14; ++I)
			{
				const FVector Rim = Radial(Turn*I/14.);
				const FVector Next = Radial(Turn*(I+1)/14.);
				Trunk(Station+6.67*Rise+.77*Rim,Station+7.92*Rise+.77*Rim,.047,.047,Iron,6);
				Trunk(Station+6.64*Rise+1.47*Rim,Station+7.34*Rise+1.47*Rim,.027,.024,Iron,5);
				Trunk(Station+7.34*Rise+1.47*Rim,Station+7.34*Rise+1.47*Next,.024,.024,Iron,6);
			}
			Trunk(Station+7.88*Rise,Station+7.97*Rise,1.02,1.02,Iron,16);
			Trunk(Station+7.97*Rise,Station+8.68*Rise,1.12,.14,Red,16);
			Trunk(Station+8.68*Rise,Station+9.51*Rise,.055,.027,Iron,7);
			for (int32 I=0; I<6; ++I)
			{
				const double Y = 120.+6.2*I;
				const double X = 286. + .029*(Y-141.)*(Y-141.);
				if (Bed(X,Y) > .41) LampPost(X,Y,.79);
			}
			Flush();

			// Broad skylight on the east-facing cliff and the far bank. Both fade with
			// the time of day. Light geometry, never tint the image or its post process.
			auto Bounce = [&](FVector P, FLinearColor Tint, double Radius)
			{
				auto* Light = NewObject<UPointLightComponent>(Anchor,NAME_None,RF_Transient);
				Light->SetMobility(EComponentMobility::Movable);
				Light->SetupAttachment(Anchor->GetRootComponent());
				Light->SetRelativeLocation(P * 100.);
				Light->SetIntensityUnits(ELightUnits::Lumens);
				Light->SetIntensity(0.f);
				Light->SetSourceRadius(580.f);
				Light->SetAttenuationRadius(float(Radius * 100.));
				Light->SetLightColor(Tint);
				Light->SetCastShadows(false);
				Light->RegisterComponent();
				return Light;
			};
			Water.StoneLight = Bounce({327.,82.,23.},FLinearColor(.83f,.906f,1.f),57.);
			Water.NightLight = Bounce({302.,140.,21.},FLinearColor(.332f,.584f,1.f),66.);
		}

		bool Build()
		{
			const double Start = FPlatformTime::Seconds();
			Ground();
			Peaks();
			Banks();
			Geo.ReferenceZ = float(Origin.Z);
			Pier(173.2, -28., -14., .85, 4, false);
			Pier(213.1, -34., 34., 3.04, 10, true);
			Pier(229.2, -14., -2.1, .91, 4, false);
			Flush();
			Gallery();
			Headland();
			Geo.ReferenceZ = float(Origin.Z);
			Scallop({295.61,45.03,0.},.155,-.89);
			Scallop({295.43,45.38,0.},.067,.48);
			Scallop({295.97,44.41,0.},.052,.16);
			for (int32 I = 0; I < 55; ++I)
			{
				const double X = Range(294.6,296.6), Y = Range(42.5,47.5);
				if (FVector2D(X-295.6,Y-45.).Size() > .46) Stone(X,Y,Range(.014,.07),.04);
			}
			Geo.Layer = .75f;
			Stone(311.35, 82.65, .53, .15);
			Stone(311.78, 83.60, .36, .11);
			Stone(311.28, 84.43, .45, .14);
			Flush();
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Journey landscape built in %.2fs"), FPlatformTime::Seconds()-Start);
			return bSuccess;
		}
	};
}
