// Copyright DreamMoon. All Rights Reserved.
// Articulated performers, moving contact points and skiffs. The same sockets that
// carry the hands and blades drive water contacts. No timed splash events.
namespace Journey
{
	static const FVector UpAxis(0.,0.,1.);
	static const FVector BowAxis(1.,0.,0.);
	static const FVector SideAxis(0.,1.,0.);
	static const FLinearColor Neoprene(.018f, .034f, .049f);
	static const FLinearColor Marine(.026f, .146f, .176f);
	static const FLinearColor Saffron(.93f,.268f,.045f);
	static const FLinearColor Pale(.86f,.755f,.563f);

	static FVector Blend(FVector A, FVector B, double T) { return A + T * (B - A); }

	static UDreamWaterInteractionComponent* Contact(AActor* Owner, EDreamWaterContactMode Mode,
		float Radius, float Strength, float Distance)
	{
		auto* Rig = NewObject<UDreamWaterInteractionComponent>(Owner, NAME_None, RF_Transient);
		Rig->SetupAttachment(Owner->GetRootComponent());
		Rig->ContactMode = Mode;
		Rig->bBuoyancy = false;
		Rig->SplashStrength = Strength;
		Rig->WakeSpacing = Distance;
		Rig->Pontoons.SetNum(1);
		Rig->Pontoons[0].Radius = Radius;
		Rig->RegisterComponent();
		return Rig;
	}

	// Parts have a +Z long axis. Keep a stable radial tangent even when the limb points along X.
	struct FLink
	{
		UStaticMeshComponent* Part = nullptr;

		bool Mount(FLand& Artist, AActor* Actor, UMaterialInterface* Material)
		{
			return Artist.Geo.Attach(Actor,Material,true,&Part);
		}

		void Pose(FVector P, FQuat Rotation)
		{
			Part->SetRelativeLocationAndRotation(100. * P,Rotation);
		}

		void Fit(FVector A, FVector B, FVector Front = FVector::ForwardVector)
		{
			const FVector D = B - A;
			const FVector W = D.GetSafeNormal(1.e-6,UpAxis);
			if (FMath::Abs(Front | W) > .96) Front = SideAxis;
			const FQuat Aim = FRotationMatrix::MakeFromZX(W,Front).ToQuat();
			Part->SetRelativeTransform(FTransform(Aim,100.*A,FVector(1.,1.,FMath::Max(.01,D.Size()))));
		}
	};

	// A smooth, elliptical lathe, including tapers for cloth seams, wrist seals and boot soles.
	struct FSection { double Height, Width, Depth; };
	static void Form(FLand& M, FVector Centre, std::initializer_list<FSection> Rows, FLinearColor Colour, int32 N = 14)
	{
		int32 Last = -1;
		for (const auto& S : Rows)
		{
			const int32 Ring = M.Geo.Points.Num();
			for (int32 I = 0; I < N; ++I)
			{
				const FVector Rad = Radial(Turn * I / N);
				M.Geo.Add(Centre + FVector(S.Depth * Rad.X, S.Width * Rad.Y, S.Height), Colour);
			}
			if (Last != -1) M.Geo.Band(Last,Ring,N);
			else M.Geo.Cap(Ring,N,M.Geo.Add(Centre+S.Height*UpAxis,Colour),false);
			Last = Ring;
		}
		if (Last != -1) M.Geo.Cap(Last,N,M.Geo.Add(Centre+(Rows.end()-1)->Height*UpAxis,Colour),true);
	}

	static void Oval(FLand& M, FVector C, FVector R, FLinearColor Colour)
	{
		Form(M,C,{{-R.Z,.1*R.Y,.1*R.X},{-.81*R.Z,.58*R.Y,.58*R.X},
			{-.42*R.Z,.916*R.Y,.916*R.X},{0.,R.Y,R.X},{.42*R.Z,.916*R.Y,.916*R.X},
			{.81*R.Z,.58*R.Y,.58*R.X},{R.Z,.1*R.Y,.1*R.X}},Colour);
	}

	static FVector Joint(FVector A, FVector B, FVector Out, double First, double Second)
	{
		const FVector Unit = (B-A).GetSafeNormal(1.e-7, UpAxis);
		const double D = FMath::Clamp((B-A).Size(), .06, First+Second-.001);
		const FVector Pole = (Out - (Unit | Out) * Unit).GetSafeNormal(1.e-6, SideAxis);
		const double X = (D*D+First*First-Second*Second)/(2.*D);
		return A + X * Unit + Pole * FMath::Sqrt(FMath::Max(0.,First*First-X*X));
	}

	struct FBody
	{
		FLink Core, HeadPiece;
		struct FSide
		{
			FLink UpperArm, Sleeve, Mitt, Thigh, Shin, Shoe;
			UDreamWaterInteractionComponent *Foot = nullptr, *Hand = nullptr, *Calf = nullptr;
		} Limb[2];
		UDreamWaterInteractionComponent* Chest = nullptr;
		AActor* Actor = nullptr;
		bool bSwimmer = false;

		bool Dress(AActor* Owner, UMaterialInterface* Mat, bool bSwimming)
		{
			Actor = Owner;
			bSwimmer = bSwimming;
			FLand M(false);
			M.Geo.Layer = .077f;
			const FLinearColor Coat = bSwimmer ? Marine : FLinearColor(.108f,.151f,.118f);
			const FLinearColor Vest = bSwimmer ? Saffron : FLinearColor(.626f, .218f, .044f);
			const FLinearColor Skin(.528f,.279f,.169f);
			const FLinearColor Boot(.029f,.022f,.016f);
			Form(M,{},{{-.124,.091,.069},{-.062,.165,.115},{.027,.175,.112},
				{.15,.133,.101},{.322,.178,.142},{.472,.214,.125},{.535,.143,.091},{.584,.055,.066}},Coat);
			// Padded vest with pale binding and two webbing straps around the ribs.
			Form(M,{},{{.173,.145,.106},{.193,.167,.128},{.425,.208,.148},{.491,.204,.138},{.534,.133,.106}},Vest);
			for (double Z : {.233,.32})
				Form(M,{0,0,Z},{{-.014,.196,.147},{.013,.196,.147}},Neoprene);
			for (double S : {-1.,1.})
			{
				M.Trunk({-.129,S*.089,.199},{-.127,S*.094,.492},.017,.018,Neoprene);
				M.Trunk({-.134,S*.096,.357},{-.131,S*.093,.462},.019,.019,Pale);
				M.Trunk({.132,S*.078,.196},{.127,S*.084,.495},.016,.017,Neoprene);
				M.Trunk({.13,S*.082,.362},{.128,S*.083,.44},.018,.018,Pale);
				M.Trunk({.124,S*.08,.485},{-.123,S*.09,.49},.029,.029,Neoprene);
			}
			M.Trunk({.147,0.,.215},{.147,0.,.51},.008,.009,Iron);
			Form(M,{},{{.506,.111,.098},{.56,.085,.086},{.593,.066,.066}},Neoprene);
			if (!Core.Mount(M,Owner,Mat)) return false;
			M.Trunk({0,0,-.073},{0,0,.096},.058,.057,Skin,12);
			Form(M,{},{{.009,.044,.076},{.044,.074,.093},{.114,.094,.107},{.19,.09,.094},{.225,.061,.069}},Skin,20);
			Oval(M,{.101,0,.102},{.024,.019,.018},Skin);
			for (double S : {-1.,1.}) Oval(M,{-.013,.091*S,.105},{.023,.013,.031},Skin);
			Form(M,{},{{.118,.105,.115},{.192,.106,.118},{.238,.082,.092},{.257,.038,.044}},bSwimmer ? Saffron : Neoprene,20);
			Form(M,{},{{.138,.108,.119},{.155,.107,.119}},Neoprene,20);
			for (double S : {-1.,1.})
			{
				Oval(M,{.091,.046*S,.133},{.032,.051,.031},Iron);
				Oval(M,{.103,.047*S,.134},{.023,.042,.023},Marine);
				Oval(M,{.122,.046*S,.14},{.005,.023,.005},Pale);
			}
			if (!bSwimmer)
			{
				Oval(M,{.091,0.,.167},{.108,.11,.009},Neoprene);
				Oval(M,{-.096,0.,.108},{.049,.094,.081},Boot);
			}
			if (!HeadPiece.Mount(M,Owner,Mat)) return false;
			for (auto& Side : Limb)
			{
				Form(M,{},{{-.16,.021,.023},{-.07,.073,.085},{.124,.078,.083},{.51,.063,.067},{.951,.048,.052},{1.1,.033,.039}},Coat);
				Form(M,{},{{.23,.077,.085},{.32,.076,.083}},Vest);
				if (!Side.UpperArm.Mount(M,Owner,Mat)) return false;
				Form(M,{},{{-.106,.03,.034},{.015,.05,.051},{.254,.053,.057},{.84,.034,.035},{1.04,.028,.032}},Neoprene);
				Form(M,{},{{.769,.039,.041},{.832,.037,.04}},Pale);
				if (!Side.Sleeve.Mount(M,Owner,Mat)) return false;
				Oval(M,{0,0,.069},{.032,.047,.09},bSwimmer ? Neoprene : Skin);
				Oval(M,{.016,.034,.048},{.026,.026,.057},bSwimmer ? Neoprene : Skin);
				if (!Side.Mitt.Mount(M,Owner,Mat)) return false;
				Form(M,{},{{-.167,.057,.067},{.01,.091,.103},{.27,.086,.097},{.66,.069,.078},{1.,.06,.064},{1.08,.045,.044}},Neoprene);
				if (!Side.Thigh.Mount(M,Owner,Mat)) return false;
				Form(M,{},{{-.111,.039,.044},{.045,.057,.065},{.32,.062,.07},{.72,.048,.053},{.997,.048,.041}},Marine*.59f);
				Form(M,{},{{.15,.063,.071},{.245,.064,.073}},Neoprene);
				if (!Side.Shin.Mount(M,Owner,Mat)) return false;
				Form(M,{.049,0.,0.},{{-.078,.055,.131},{-.042,.059,.136},{.001,.054,.124},{.041,.044,.064}},Boot);
				Form(M,{.049,0.,0.},{{-.084,.058,.132},{-.064,.06,.137}},Neoprene);
				M.Trunk({0.,0.,-.015},{0.,0.,.08},.055,.05,Boot,10);
				if (!Side.Shoe.Mount(M,Owner,Mat)) return false;
				if (bSwimmer)
				{
					Side.Hand = Contact(Owner,EDreamWaterContactMode::Hand,8.5f,5.25f,12.f);
					Side.Foot = Contact(Owner,EDreamWaterContactMode::Foot,10.5f,5.25f,13.f);
					Side.Calf = Contact(Owner,EDreamWaterContactMode::Foot,8.5f,2.1f,22.f);
				}
			}
			if (bSwimmer) Chest = Contact(Owner,EDreamWaterContactMode::Torso,19.f,4.3f,20.f);
			return true;
		}

		void Arm(int32 I, FVector Shoulder, FVector Wrist, FVector Bend, FVector Digits)
		{
			FSide& S = Limb[I];
			const FVector Elbow = Joint(Shoulder,Wrist,Bend,.313,.27);
			S.UpperArm.Fit(Shoulder,Elbow);
			S.Sleeve.Fit(Elbow,Wrist);
			S.Mitt.Pose(Wrist,FRotationMatrix::MakeFromZ(Digits).ToQuat());
			if (S.Hand) S.Hand->SetRelativeLocation(100. * (Wrist + Digits.GetSafeNormal() * .077));
		}

		void Leg(int32 I, FVector Hip, FVector Ankle, FVector Bend, FQuat Boot)
		{
			FSide& S = Limb[I];
			const FVector Knee = Joint(Hip,Ankle,Bend,.444,.434);
			S.Thigh.Fit(Hip,Knee);
			S.Shin.Fit(Knee,Ankle);
			S.Shoe.Pose(Ankle,Boot);
			if (S.Foot)
			{
				S.Foot->SetRelativeLocation(100. * (Ankle + Boot.RotateVector({.056,0.,-.026})));
				S.Calf->SetRelativeLocation(100. * Blend(Ankle,Knee,.51));
			}
		}

		void Row(FVector Starboard, FVector Port, double Reach)
		{
			const FVector Centre(-.156, 0., .32);
			const FQuat Axis = FRotator(6. - Reach*12.,180.,0.).Quaternion();
			Core.Pose(Centre,Axis);
			HeadPiece.Pose(Centre + Axis.RotateVector(.551*UpAxis), FRotator(1.-2.*Reach,179.+Reach*12.,0.).Quaternion());
			for (int32 I=0; I<2; ++I)
			{
				const double S = I ? 1. : -1.;
				const FVector Aim = I ? Starboard : Port;
				const FVector Shoulder = Centre + Axis.RotateVector({0., -S*.209,.44});
				const FVector Toward = (Aim - Shoulder).GetSafeNormal();
				Arm(I,Shoulder,Aim - .071 * Toward,{.12,.62*S,-1.},Toward);
				Leg(I,Centre + FVector(0.,S*.095,0.),{-.796,S*.156,.176},UpAxis,FRotator(2.,180.,0.).Quaternion());
			}
		}

		// Interpolate the two foot plant curves in world space. The planted foot does not
		// advance with the pelvis. Its height follows the same beach profile as the BedGrid.
		void Cross(double T, ADreamWaterSurface* Lake)
		{
			const double A = FMath::Clamp(T - 56.65,0.,19.);
			const double U = FMath::Clamp(A,0.,6.9);
			const double Swim = Ease(5.22,7.14,A);
			const double Start = FMath::Min(1., U/.66);
			const double D = 1.053 * (U - .33 + .33 * FMath::Square(1.-Start));
			const double Elapsed = FMath::Max(A-6.9,0.);
			const double S = FMath::Min(Elapsed,6.25) + 1.75 * (1. - FMath::Exp(-FMath::Max(0.,Elapsed-6.25)/1.75));
			const FVector P(166.93 + .12 * D + .51 * S + .038 * S * S,-23.06 + D + .99 * S - .043 * S * S,0.);
			const double Heading = FMath::Lerp(83.16,FMath::RadiansToDegrees(FMath::Atan2(.99-.086*S,.51+.076*S)),Swim);
			const FQuat Frame = FRotator(0.,Heading,0.).Quaternion();
			Actor->SetActorLocationAndRotation(WorldPoint(P),Frame);
			const double Phase = (U - .47) / .62;
			const double Stroke = Turn * ((A-7.81)/2.22);
			const double Wave = Lake->BackgroundWave(WorldPoint(P)).X * .01;
			const double Step = FMath::Cos(Phase * UE_DOUBLE_PI);
			const double H = Valley(P.X,P.Y) + .889 + .031 * (1. - Step*Step);
			const double Z = FMath::Lerp(H,Wave - .162 + .035*FMath::Sin(2.*Stroke),Swim);
			const FVector Hip(0.,.026*Step*(1.-Swim),Z);
			const double Lean = 6. + Swim * (70. + 2. * FMath::Sin(Stroke));
			const FQuat Rotation = FRotator(-Lean,-5.3*Step*(1.-Swim),18.*FMath::Cos(Stroke)*Swim).Quaternion();
			const FVector Back = Rotation.GetAxisZ();
			Core.Pose(Hip,Rotation);
			HeadPiece.Pose(Hip + .553 * Back,FRotator(-8.-Swim*13.,Swim*23.*FMath::Sin(Stroke),-8.*Swim*FMath::Cos(Stroke)).Quaternion());
			Chest->SetRelativeLocation(100. * (Hip + .36 * Back));
			for (int32 I=0; I<2; ++I)
			{
				const double Side = I ? 1. : -1.;
				const double FootPhase = (Phase - I) * .5;
				const double F = FootPhase - FMath::FloorToDouble(FootPhase);
				const double Lift = FMath::Sin(UE_DOUBLE_PI * FMath::Clamp((F-.48)/.52,0.,1.));
				const double Planted = (.485 - 2.*F + 2.*Ease(.48,1.,F))*.652*Start;
				const FVector Root = Hip + FVector(0.,.1*Side,0.);
				FVector Ankle(Planted, Side*.113, 0.);
				const FVector AtFoot = P + Frame.RotateVector(Ankle);
				Ankle.Z = Valley(AtFoot.X,AtFoot.Y) + .084 + .212*Lift*Start;
				const double Kick = FMath::Cos(2. * Stroke + I * UE_DOUBLE_PI);
				const FVector Flipper = Root + FVector(-.819,.021*Side,.164*Kick-.037);
				Leg(I,Root,Blend(Ankle,Flipper,Swim),Blend(BowAxis,-UpAxis,Swim),
					FRotator(-16.*Lift*Start - Swim * (113. + 6.*Kick),0.,0.).Quaternion());
				const FVector Shoulder = Hip + Rotation.RotateVector({0.,.209*Side,.43});
				const double Reach = .23 * Side * Step;
				const double Punch = Stroke + I * UE_DOUBLE_PI;
				const double Pull = FMath::Cos(Punch), Curl = FMath::Sin(Punch);
				const FVector Swing(Reach+.074,.086*Side,-.532+.085*FMath::Abs(Step));
				const FVector Drive(.55*Pull,(.143-.08*Curl)*Side,-.387*Curl-.018);
				Arm(I,Shoulder,Shoulder+Blend(Swing,Drive,Swim),
					Blend(FVector(-1.,.45*Side,.05),FVector(-.19,.48*Side,.93),Swim),
					Blend(FVector(.32,.11*Side,-1.),FVector(Pull,.23*Side,-Curl-.22),Swim));
			}
		}
	};

	// A boat follows the main displacement but cannot drive its own pitch from the
	// tiny contact crests it emitted one step earlier.
	static const FMark Course[] = {
		{ 69.,171.6,-7.2,0.,0.,0.,0.,0. }, { 72.,175.2,-7.05,0.,0.,3.,0.,0. },
		{ 75.,180.54,-6.34,0.,0.,19.,0.,-1.6 }, { 78.,186.56,-3.48,0.,0.,33.,0.,-.7 },
		{ 81.,193.05, .31,0.,0.,24.,0.,2.1 }, { 84.,199.58,2.4,0.,0.,6.,0., 2.2 },
		{ 86.,203.14,2.31,0.,0.,-11.,0.,1.6 }, { 89.4,207.86,1.23,0.,0.,-18.,0.,.25 },
		{ 93.,209.84,.43,0.,0.,-31.,0.,0. }, { 101.,210.17,-1.01,0.,0.,-63.,0.,0. }
	};
	static const FMark LastStroke[] = {
		{ 161.,302.45,139.08,0.,0.,79.,0.,0. }, {164.,302.47,139.17,0.,0.,79.,0.,0.},
		{ 166.3,302.71,140.83,0.,0.,85.,0.,.91 }, {170.,302.42,143.8,0.,0.,102.,0.,0.},
		{ 178.,301.61,145.9,0.,0.,118.,0.,0. }, {180.,301.52,146.05,0.,0.,122.,0.,0.}
	};

	struct FSkiff
	{
		AActor* Actor = nullptr;
		FLink Oars[2];
		UDreamWaterInteractionComponent *Keel = nullptr, *Paddles[2] = {nullptr,nullptr};
		FBody Rower;
		bool bBay = false;

		bool Launch(UWorld& World, UMaterialInterface* Mat, bool bAtSea)
		{
			bBay = bAtSea;
			Actor = Group(World);
			if (!Actor) return false;
			FLand Model(false);
			Model.Skiff(false);
			Model.Geo.Layer = .18f;
			for (double S : {-1.,1.})
			{
				Model.Trunk({-.524,.697*S,.286},{-.524,.697*S,.426},.026,.031,Iron,9);
				Model.Trunk({-.524,.697*S,.416},{-.524,.697*S,.446},.042,.037,Honey,9);
			}
			if (bBay) Lantern(Actor,Model,{1.08,0.,.28},49.f);
			if (!Model.Geo.Attach(Actor,Mat)) return false;
			// Three inscribed volumes follow the taper of the open well. Never exclude
			// the displaced column from the vessel's own pontoon queries.
			VoidBox(Actor,{-.81,0.,.084},{.896,.404,.203},true);
			VoidBox(Actor,{.547,0.,.102},{.449,.331,.193},true);
			VoidBox(Actor,{1.255,0.,.13},{.252,.192,.188},true);
			Keel = Contact(Actor,EDreamWaterContactMode::Hull,30.f,bBay ? 3.8f : 7.15f,24.f);
			Keel->Pontoons.Reset();
			for (double Side : {-1.,1.})
			{
				for (int32 I=0; I<3; ++I)
				{
					auto& Probe = Keel->Pontoons.AddDefaulted_GetRef();
					Probe.Offset = FVector(I == 0 ? -145. : I == 1 ? -36. : 123., Side * (I == 2 ? 28. : 49.), 2.);
					Probe.Radius = I == 1 ? 34.f : 29.f;
				}
			}
			for (int32 I = 0; I < 2; ++I)
			{
				Model.Trunk({0.,0.,-.684},{0.,0.,1.04},.021,.025,Honey,11);
				Model.Trunk({0.,0.,-.72},{0.,0.,-.538},.023,.023,Cedar,10);
				Model.Trunk({0.,0.,-.064},{0.,0.,.084},.029,.029,Iron,9);
				Form(Model,{},{{.93,.03,.024},{1.04,.078,.018},{1.30,.092,.017},{1.41,.081,.014},{1.44,.066,.011}},Honey,10);
				Form(Model,{},{{1.309,.093,.019},{1.379,.093,.019}},Marine,10);
				if (!Oars[I].Mount(Model,Actor,Mat)) return false;
				Paddles[I] = Contact(Actor,EDreamWaterContactMode::Paddle,bBay ? 24.f : 13.f,bBay ? 7.7f : 5.2f,13.f);
			}
			return Rower.Dress(Actor,Mat,false);
		}

		void Sail(double T, ADreamWaterSurface* Surface)
		{
			const auto Read = [this,T](double FMark::*F)
			{
				return bBay ? Interpolate(T, LastStroke,UE_ARRAY_COUNT(LastStroke),F)
					: Interpolate(T, Course,UE_ARRAY_COUNT(Course),F);
			};
			FVector P = WorldPoint({Read(&FMark::X),Read(&FMark::Y),0.});
			const double Yaw = Read(&FMark::Yaw);
			const FVector Forward = Radial(FMath::DegreesToRadians(Yaw));
			const FVector Right = UpAxis ^ Forward;
			auto Height = [&](FVector At)
			{
				FDreamWaterSample H;
				return Surface->SampleHullWater(At,Actor,H) ? double(H.Height) : Origin.Z;
			};
			const double Bow = Height(P + 140.*Forward), Stern = Height(P - 140.*Forward);
			const double R = Height(P + 52.*Right), L = Height(P - 52.*Right);
			P.Z = (Bow + Stern + L + R)*.25;
			const double Period = bBay ? 2.8 : 1.8;
			// The blade reaches the mean waterline 0.060 cycles after the reach.
			const double Start = (bBay ? 164. : 73.) - .060 * Period;
			const double Cycle = FMath::Clamp((T-Start)/Period,-.25,bBay ? .75 : 6.75);
			const double Arc = Turn * Cycle;
			const double Pull = FMath::Sin(Arc);
			const double Catch = FMath::Cos(Arc);
			const double Roll = Read(&FMark::Bank) + FMath::RadiansToDegrees(FMath::Atan2(L-R,104.));
			Actor->SetActorLocationAndRotation(P,FRotator(FMath::RadiansToDegrees(FMath::Atan2(Bow-Stern,280.)),Yaw,Roll));
			FVector Handles[2];
			for (int32 I=0; I<2; ++I)
			{
				const double S = I ? 1. : -1.;
				const FVector Lock(-.524,S*.697,.41);
				const double Down = -.164 - .327*Pull;
				const double Along = (.49 + S*.011*Roll) * Catch;
				const FVector Blade(Along,S*FMath::Sqrt(FMath::Max(.1,1.-Down*Down-Along*Along)),Down);
				const FVector Grip = Lock - Blade*.594;
				Handles[I] = Grip;
				const FQuat Align = FRotationMatrix::MakeFromZY(Blade,UpAxis).ToQuat();
				Oars[I].Pose(Lock,Align * FQuat(UpAxis, FMath::DegreesToRadians(74. * Ease(.0,.5,-Pull))));
				// Let the bottom of the contact volume ride on the blade tip. The
				// radius controls the lateral spread, not the time of first contact.
				Paddles[I]->SetRelativeLocation(100. * (Lock + 1.418 * Blade) + (bBay ? 21. : 10.) * UpAxis);
			}
			Rower.Row(Handles[1],Handles[0],Catch);
		}
	};

	struct FJourneyCast
	{
		FBody Diver;
		FSkiff Boat, Dory;
		AActor* Twig = nullptr;
		FVector Drift = FVector::ZeroVector;
		double Azimuth = 0.;

		bool Setup(UWorld& World, UMaterialInterface* Mat)
		{
			AActor* Runner = Group(World);
			Twig = Group(World);
			if (!Runner || !Twig || !Diver.Dress(Runner,Mat,true)
				|| !Boat.Launch(World,Mat,false) || !Dory.Launch(World,Mat,true)) return false;

			FLand Wood(false);
			Wood.Geo.Layer = .18f;
			Wood.Trunk({-.272,-.029,.014},{.243,.007,.026},.018,.011,Honey,8);
			for (int32 I = 0; I < 5; ++I)
			{
				const double S = I % 2 == 0 ? 1. : -1.;
				const FVector Stem(.07 * I - .16, .001, .021);
				const FVector End = Stem + FVector(.082,.121*S,.014+.009*I);
				Wood.Geo.Layer = .18f;
				Wood.Trunk(Stem,End,.006,.003,Cedar);
				Wood.Geo.Layer = .386f;
				const FVector Tip = End + FVector(.077,.08*S,.014);
				const FVector L = End - FVector(.032,-.027*S,-.015), R = End + FVector(.046,-.044*S,.018);
				const FLinearColor Leaf(.906f,.132f+.052f*I,.016f);
				Wood.Geo.Panel(Stem,L,Tip,End,Leaf);
				Wood.Geo.Panel(Stem,End,Tip,R,Leaf*.79f);
			}
			return Wood.Geo.Attach(Twig,Mat);
		}

		void FloatFrom(double T, double Dt, const FBasin& Water, bool bSeek)
		{
			const double Until = FMath::Min(T,29.);
			// The launch current carries the branch out of the thawing lake and overlaps the first
			// section. From the first bend onwards both float and foam sample QueryHydro.
			auto Launch = [](double At){ return WorldPoint({-15.48 + 2.053*At, .26 + .13*FMath::Sin(At*.51),11.}); };
			const double Release = 10.81;
			if (bSeek || T <= Release)
			{
				Drift = Launch(FMath::Min(Release,T));
				Azimuth = 18. + 7.8 * FMath::Min(Release,T);
			}
			if (T > Release && (bSeek || T < 29.))
			{
				double Left = bSeek ? Until - Release : FMath::Min(T-Release,Dt);
				while (Left > 1.e-6)
				{
					const float Step = float(FMath::Min(Left, .05));
					const FVector Before = Drift;
					if (!Water.Brook->DriftWithWater(Drift,Step)) break;
					const double Facing = (Drift-Before).Rotation().Yaw + 15.;
					Azimuth += FMath::FindDeltaAngleDegrees(Azimuth,Facing) * (1. - FMath::Exp(-Step*2.5));
					Left -= Step;
				}
			}
			FVector P = Drift;
			// Drift is a streamline for a point. The branch has finite width. Let it
			// graze the bank of the cylinder without driving its outer leaves through it.
			for (const FVector& Rock : Boulders)
			{
				const FVector2D Delta(P - WorldPoint(Rock));
				const double Reach = Rock.Z * 104. + 34.;
				const double R = Delta.Size();
				if (R < Reach + 20. && R > .01)
				{
					const double Push = R <= Reach - 20. ? Reach - R : FMath::Square(Reach + 20. - R) / 80.;
					P += FVector(Delta * (Push / R), 0.);
				}
			}
			FDreamWaterSample Wave;
			if (Water.Brook->SampleWater(P,Wave) || Water.Ice->SampleWater(P,Wave)) P.Z = Wave.Height;
			P.Z += .8;
			Twig->SetActorLocationAndRotation(P,FRotator(4.*Wave.Normal.X,Azimuth,5.*Wave.Normal.Y));
		}

		void Animate(double T, double Dt, const FBasin& Water, bool bSeek)
		{
			if (T < 29. || bSeek) FloatFrom(T,Dt,Water,bSeek);
			if ((T >= 55. && T < 77.) || bSeek) Diver.Cross(T,Water.Lake);
			if ((T >= 66. && T < 104.) || bSeek) Boat.Sail(T,Water.Lake);
			if (T > 146. || bSeek) Dory.Sail(T,Water.Ocean);
		}

		void Report(double T) const
		{
			const FVector P = T < 35. ? Twig->GetActorLocation() : T < 71. ? Diver.Actor->GetActorLocation()
				: T < 135. ? Boat.Actor->GetActorLocation() : Dory.Actor->GetActorLocation();
			const auto& S = T < 135. ? Boat : Dory;
			const auto Count = [this](int32 I) { return Diver.Limb[I].Hand->GetSplashCount() + Diver.Limb[I].Foot->GetSplashCount(); };
			UE_LOG(LogDreamWaterStudy,Display,TEXT("Journey performer t=%.3f x=%.1f y=%.1f z=%.1f hand-foot=%d hull=%d oars=%d"),
				T,P.X,P.Y,P.Z,Count(0)+Count(1),S.Keel->GetSplashCount(),S.Paddles[0]->GetSplashCount()+S.Paddles[1]->GetSplashCount());
		}
	};
}
