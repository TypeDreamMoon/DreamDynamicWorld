// Copyright DreamMoon. All Rights Reserved.
// Included in DreamWater::Study::Journey, after FTake. Only the optional
// "cycle wade" take drives these poses. The feature route still uses FBody::Cross.
// 仅用于独立涉水附片。坐标和距离用米，速度用米每秒，时间用游戏秒。
struct FWadeShot
{
	static constexpr double End = 25., Stop = 4.2, Resume = 6.6, TurnIn = 12.7, TurnOut = 15.5, Arrive = 24.1;
	static constexpr double LaunchX = 168.7, LaunchY = -24.84, Width = 1.64, Reach = 10.29, Rate = 1.08;
	static constexpr double Step = .54, Rest = 7. * Step;
	struct FSupportPoint
	{
		int32 Current = MAX_int32, Previous = MAX_int32;
		FVector Anchor = FVector::ZeroVector;
	} Support[2];
	double MaxDriftCm = 0.;
	struct FStride
	{
		double T, Distance, Velocity;
	};
	struct FPath
	{
		FVector P;
		double Heading, Speed, Travel;
		bool bOut;
	};
	// The sole of each planted foot stays fixed in world space until toe-off.
	// Distance and velocity meet continuously at both ends of the pause.
	static FPath Path(double T)
	{
		if (T >= TurnIn && T < TurnOut)
		{
			// A smooth turn towards the lens. Lateral velocity and yaw rate
			// meet the straight legs at zero, without stopping the swim.
			const double Span = TurnOut - TurnIn, U = (T - TurnIn) / Span;
			const double V = U * (1. - U);
			const double X = LaunchX - Width * U*U*U * (10. + U * (6.*U - 15.));
			const double Y = LaunchY + Reach + Rate * Span * V;
			const double DX = -Width * 30. * V*V / Span, DY = Rate * (1. - 2.*U);
			return { FVector(X,Y,0.), FMath::RadiansToDegrees(FMath::Atan2(DY,DX)) + (DY < 0. ? 360. : 0.),
				FMath::Sqrt(DX*DX + DY*DY), Reach, true };
		}
		static constexpr FStride Keys[] = {
			{ 0.,0.,0. }, { 1.,0.,0. }, { 2.2,.86,1.04 }, { 2.93,1.91,2.04 },
			{ 3.55,3.16,1.84 }, { Stop,Rest,0. }, { Resume,Rest,0. },
			{ 7.55,4.44,1.05 }, { TurnIn,Reach,Rate },
			{ TurnOut,Reach,-Rate }, { 17.5,7.91,-1.23 }, { 19.65,5.32,-1.22 },
			{ 22.1,2.24,-1.32 }, { 23.4,.42,-1.06 }, { Arrive,0.,0. }, { End,0.,0. }
		};
		int32 I = 1;
		while (I+1 < int32(UE_ARRAY_COUNT(Keys)) && T >= Keys[I].T) ++I;
		const auto& A = Keys[I-1];
		const auto& B = Keys[I];
		const double Dt = B.T - A.T;
		const double U = FMath::Clamp((T - A.T) / Dt,0.,1.);
		const double S = FMath::CubicInterp(A.Distance,Dt*A.Velocity,B.Distance,Dt*B.Velocity,U);
		const double V = 6.*U*(1.-U)*(B.Distance-A.Distance)/Dt + (1.-4.*U+3.*U*U)*A.Velocity + U*(3.*U-2.)*B.Velocity;
		const bool bOut = T < TurnIn;
		return { FVector(LaunchX - (bOut ? 0. : Width),LaunchY + S,0.), bOut ? 90. : 270.,
			FMath::Abs(V), bOut ? S : -S, bOut };
	}

	// Sample the exact two triangles emitted by FScenery::Build for this beach.
	// The landscape and the water's coarser BedGrid agree on the profile, but
	// using the interpolated visible surface keeps a planted sole on the sand.
	// 只缓存本段沙滩的顶点高程，按场景网格原对角线插值，避免在坡面悬脚。
	TArray<double> Xs, Ys, Heights;
	double AspectScale = 1.;
	bool Prepare(FTake& A)
	{
		Xs = FScenery::Steps(false);
		Ys = FScenery::Steps(true);
		Xs.RemoveAll([](double X){ return X < 164. || X > 171.; });
		Ys.RemoveAll([](double Y){ return Y < -27. || Y > -11.; });
		if (Xs.Num() < 2 || Ys.Num() < 2) return false;
		Heights.Reserve(Xs.Num() * Ys.Num());
		for (double X : Xs)
			for (double Y : Ys) Heights.Add(A.Basin.Ground(X,Y));
		if (auto* Viewport = A.World->GetGameViewport())
		{
			FVector2D Size = FVector2D::ZeroVector;
			Viewport->GetViewportSize(Size);
			if (Size.Y > 1.) AspectScale = FMath::Clamp(Size.X / Size.Y * (9./16.),1.,1.6);
		}
		A.SetTime(56.65,false);
		Pose(A,0.);
		// The transient set is new. Clear the initial reposition once only.
		// 后续停步、转游、掉头和上岸都保留原有触点轨迹和真实计数。
		auto& Diver = A.Cast.Diver;
		for (auto& Limb : Diver.Limb)
		{
			Limb.Foot->ResetInteraction();
			Limb.Calf->ResetInteraction();
			Limb.Hand->ResetInteraction();
		}
		Diver.Chest->ResetInteraction();
		return true;
	}

	double Sand(double X, double Y) const
	{
		auto Lower = [](const TArray<double>& Grid, double At)
		{
			int32 I = 0;
			while (I+2 < Grid.Num() && Grid[I+1] < At) ++I;
			return I;
		};
		const int32 I = Lower(Xs,X), J = Lower(Ys,Y), N = Ys.Num(), K = I*N + J;
		const double U = FMath::Clamp((X - Xs[I]) / (Xs[I+1] - Xs[I]),0.,1.);
		const double V = FMath::Clamp((Y - Ys[J]) / (Ys[J+1] - Ys[J]),0.,1.);
		return Heights[K] * (1.-FMath::Max(U,V)) + Heights[K+N+1] * FMath::Min(U,V)
			+ (U > V ? Heights[K+N] * (U-V) : Heights[K+1] * (V-U));
	}

	struct FBoot
	{
		FVector Ankle;
		double Pitch;
		int32 Stance;
	};
	FBoot Plant(const FPath& R, int32 I, double Jog, const FQuat& Facing) const
	{
		const double Side = I ? 1. : -1.;
		const double BootCycle = R.Travel / (2.*Step) - .5 * I;
		const double F = BootCycle - FMath::FloorToDouble(BootCycle);
		const double First = R.Travel + Step * (.5 - 2.*F);
		auto Anchor = [&](double D) -> FBoot
		{
			// Shorten the last and first half-steps around each two-foot stance.
			const double Near = R.bOut && D > Rest * .5 ? Rest : 0.;
			if (FMath::Abs(D-Near) < .51 * Step) D = Near + .19 * FMath::Sign(D-Near);
			FVector Foot(D-R.Travel,Side*.112,0.);
			const FVector At = R.P + Facing.RotateVector(Foot);
			const FVector Axis = Facing.GetAxisX();
			const double Heel = Sand(At.X - .062*Axis.X, At.Y - .062*Axis.Y);
			const double Toe = Sand(At.X + .16*Axis.X, At.Y + .16*Axis.Y);
			const double Slope = (Toe - Heel) / .222;
			Foot.Z = Heel + .062 * Slope + .083 * FMath::Sqrt(1. + Slope*Slope);
			return {Foot,FMath::RadiansToDegrees(FMath::Atan(Slope)),FMath::FloorToInt32(BootCycle)};
		};
		const FBoot Old = Anchor(First);
		const double Off = .5 - .117 * Jog;
		if (F <= Off) return Old;
		const FBoot Next = Anchor(First + 2.*Step);
		const double U = (F-Off) / (1.-Off);
		const double Lift = FMath::Square(4.*U*(1.-U));
		const double Slide = Ease(0.,1.,U);
		FVector Ankle = Blend(Old.Ankle,Next.Ankle,Slide);
		Ankle.Z += (.163 + .10 * Jog) * Lift;
		return { Ankle, FMath::Lerp(Old.Pitch,Next.Pitch,Slide) + (38.*U - 28. - 10.*Jog) * Lift, MAX_int32 };
	}

	double PoseSpeed = 0., PoseDepth = 0., Swim = 0., PoseHeading = 90.;
	FVector Here = FVector::ZeroVector;
	void Pose(FTake& A, double T)
	{
		const FPath R = Path(T);
		Here = R.P;
		PoseSpeed = R.Speed;
		PoseHeading = R.Heading;
		const FQuat Facing = FRotator(0.,PoseHeading,0.).Quaternion();
		auto& Diver = A.Cast.Diver;
		const FVector At = WorldPoint(Here);
		Diver.Actor->SetActorLocationAndRotation(At,Facing);
		// Mean depth selects the gait. The head rides the background wave,
		// never the ripple produced by a hand in the preceding frame.
		FDreamWaterHydroSample Column;
		const bool bWet = A.Basin.Lake->QueryHydro(At,Column);
		PoseDepth = bWet ? .01 * double(Column.RestHeight - Column.BottomHeight) : 0.;
		Swim = Ease(.805,1.36,PoseDepth);
		const double Wave = bWet ? .01 * (double(Column.RestHeight)-Origin.Z + A.Basin.Lake->BackgroundWave(At).X) : 0.;
		const double Jog = Ease(1.02,1.93,PoseSpeed);
		const double Moving = Ease(.025,.78,PoseSpeed);
		const double Gait = UE_DOUBLE_PI * R.Travel / Step;
		const double Swing = FMath::Cos(Gait) * Moving;
		const double Weight = FMath::Sin(Gait) * Moving;
		const double Stroke = (T - 10.3) * (Turn / 2.08);
		const double Roll = FMath::Cos(Stroke);
		const double SideShift = -.021 * Weight;
		// Anticipate the slope over a shoe length instead of following every
		// triangle edge with the pelvis. Compress slightly on the downhill jog.
		const double Grade = .25 * (Sand(Here.X,Here.Y-.22) + 2.*Sand(Here.X,Here.Y) + Sand(Here.X,Here.Y+.22));
		double Height = Grade + .803 + .021*Weight*Weight - .022*Swing*Swing + .057*(1.-Moving);
		FBoot Feet[2];
		for (int32 I=0; I<2; ++I)
		{
			Feet[I] = Plant(R,I,Jog,Facing);
			Support[I].Current = Swim <= 0. ? Feet[I].Stance : MAX_int32;
			const FVector Root(0.,SideShift + (I ? .097 : -.097),0.);
			const double Offset = (Feet[I].Ankle - Root).SizeSquared2D();
			// A slope can leave the trailing heel lower than the hips expect.
			Height = FMath::Min(Height, Feet[I].Ankle.Z + FMath::Sqrt(FMath::Max(.01,.872*.872 - Offset)));
		}
		const FVector WalkingHip(0.,SideShift,Height);
		const FVector Hip = Blend(WalkingHip,FVector(0.,0.,Wave - .142 + .018*FMath::Sin(2.*Stroke)),Swim);
		// The runner checks the passing crests while both soles remain planted.
		const double Glance = Ease(3.85,4.84,T) * (1. - Ease(5.72,6.56,T));
		const double Breath = (1.-Moving) * FMath::Sin(T * (Turn / 3.9));
		const double Lean = FMath::Lerp(3. + 4.1*Moving + 5.8*Jog + 2.2*Glance + .58*Breath,75. + 1.6*FMath::Sin(Stroke),Swim);
		const FQuat Body = FRotator(-Lean,-5.6*Swing*(1.-Swim),11.*Roll*Swim).Quaternion();
		const FVector Back = Body.GetAxisZ();
		Diver.Core.Pose(Hip,Body);
		Diver.HeadPiece.Pose(Hip + .553*Back,FRotator(-6.-16.*Swim-13.*Glance,23.*Swim*FMath::Sin(Stroke)+4.*Glance,-7.*Swim*Roll).Quaternion());
		Diver.Chest->SetRelativeLocation(100. * (Hip + .36*Back));

		for (int32 I=0; I<2; ++I)
		{
			const double Side = I ? 1. : -1.;
			const FVector Socket(0.,Side*.097,0.), Root = Hip + Socket;
			const double Kick = Side*FMath::Cos(2.*Stroke);
			FVector Ankle = Feet[I].Ankle;
			const double Pitch = FMath::Lerp(Feet[I].Pitch,-107. + 8.*Kick,Swim);
			const FQuat Boot = FRotator(Pitch,0.,0.).Quaternion();
			if (Swim > 0.)
			{
				// Rotate the leg through the transition; interpolating ankle positions
				// alone would collapse the knee through the vest.
				const FVector Leg = Ankle - (WalkingHip + Socket);
				const FVector KickTarget(-.819,Side*.019,-.039+.116*Kick);
				const FVector Direction = Blend(Leg,KickTarget,Swim).GetSafeNormal(1.e-7,-BowAxis);
				Ankle = Root + Direction * FMath::Lerp(Leg.Size(),KickTarget.Size(),Swim);
				// Check both ends of the boot on the uphill side, where a
				// toe can otherwise cut a corner of the sloping bed.
				for (double X : {-.062,.049,.16})
				{
					const FVector Sole = Boot.RotateVector(FVector(X,0.,-.084));
					const FVector Point = Here + Facing.RotateVector(Ankle + Sole);
					const double Lift = .264 * Swim * (1.-Swim);
					Ankle.Z = FMath::Max(Ankle.Z,Sand(Point.X,Point.Y) - Sole.Z + Lift - .001);
				}
			}
			const FVector Shin = Ankle - Root;
			Diver.Leg(I,Root,Ankle,FVector(-Shin.Z,0.,Shin.X),Boot);

			// Keep the entire stroke outboard of the vest, including elbow and
			// fingertip contact during the transition from a bent running arm.
			const FVector Shoulder = Hip + Body.RotateVector({0.,Side*.211,.43});
			const FVector Pump(.076 + .10*Jog + Side*(.212+.047*Jog)*Swing,Side*.105,
				-.516 + .188*Jog + .070*FMath::Abs(Swing));
			const double Pull = Stroke + I*UE_DOUBLE_PI;
			const double ReachArm = FMath::Cos(Pull), Catch = FMath::Sin(Pull);
			const FVector Crawl(.514*ReachArm,Side*(.165-.058*Catch),-.354*Catch-.024);
			const FVector Elbow = Blend(FVector(-1.,.65*Side,.03),FVector(-.22,.87*Side,.86),Swim);
			const FVector Palm = Blend(FVector(.32+.56*Jog,.12*Side,-1.),FVector(ReachArm,.23*Side,-Catch-.23),Swim);
			Diver.Arm(I,Shoulder,Shoulder + Blend(Pump,Crawl,Swim),Elbow,Palm);
		}
		Camera(A,T);
	}

	void Camera(FTake& A, double T) const
	{
		// Follow the beach, not the alternating boots. A broadside dolly opens
		// into a high three-quarter view of the turn and follows the return.
		// 侧向跟拍不继承骨盆起伏或转身偏航，掉头时稍升高观察两臂推水。
		const double Y = Here.Y;
		const double Bank = 1. - Ease(-25.4,-22.56,Y);
		const double Deep = Ease(-21.2,-16.8,Y);
		const double High = Ease(10.95,13.68,T) * (1. - Ease(14.48,17.35,T));
		const double Look = 1. - 2.*Ease(TurnIn,TurnOut,T);
		const double Distance = 3.37 - .86*Deep + .8*High;
		const double Target = .86 + .80*Bank - .79*Ease(-22.87,-17.65,Y)
			- .188*Ease(-22.9,-18.95,Y)*(1.-Ease(-17.35,-16.05,Y));
		const FVector Eye(Here.X-Distance,Y-.45*Look,1.02 + .8*Bank - .32*Deep + .87*High);
		const FVector Aim(Here.X,Y+.25*Look,Target);
		const double HalfFov = FMath::DegreesToRadians(31.5 - 2.*Deep + High);
		const double Angle = 2.*FMath::RadiansToDegrees(FMath::Atan(FMath::Tan(HalfFov)*AspectScale));
		A.Camera->SetActorLocationAndRotation(WorldPoint(Eye),(Aim-Eye).Rotation());
		A.Camera->GetCameraComponent()->SetFieldOfView(float(Angle));
	}

	// OnWorldPreActorTick sees the completed contact data for the PREVIOUS
	// pose. Read it before moving the actor; no manual component ticks, fake
	// splashes or extra pressure writes. Status repeats the last paired sample.
	// 在下一帧摆姿势前读取上帧已结算的七个触点，计数与姿势同一时刻。
	struct FObservation
	{
		double T = -1., X = 0., Y = 0., Yaw = 0., Velocity = 0., WaterCm = 0., Crawl = 0.;
		int32 Feet = 0, Shins = 0, Hands = 0, Chest = 0, Wet = 0;
		bool bTorsoWet = false;
		int32 Total() const { return Feet + Shins + Hands + Chest; }
	};
	FObservation Last;
	double FirstWet = -1., FirstStroke = -1., FirstChest = -1., OutOfWater = -1.;
	int32 AtRest = INDEX_NONE, SinceRest = 0, AtExit = INDEX_NONE, SinceExit = 0;
	int32 AtTurn = INDEX_NONE, InTurn = 0, StillSamples = 0, DrySamples = 0;

	static const TCHAR* Phase(const FObservation& M)
	{
		if (M.T < 1.) return TEXT("warm");
		if (M.T < 2.2) return TEXT("walk");
		if (M.T < Stop) return TEXT("jog");
		if (M.T < Resume) return TEXT("still");
		if (M.T < TurnIn) return M.Crawl >= .999 ? TEXT("swim") : M.Crawl > .001 ? TEXT("pushOff") : TEXT("wade");
		if (M.T < TurnOut) return TEXT("turn");
		if (M.Crawl >= .999) return TEXT("return");
		if (M.Crawl > .001) return TEXT("stand");
		if (M.T < Arrive) return M.Wet ? TEXT("exit") : TEXT("shore");
		return M.Wet ? TEXT("settle") : TEXT("dry");
	}

	void Report() const
	{
		if (Last.T < 0.)
		{
			UE_LOG(LogDreamWaterStudy,Display,TEXT("Cycle wade ready, waiting for the first completed contact step"));
			return;
		}
		UE_LOG(LogDreamWaterStudy,Display,
			TEXT("Cycle wade t=%.3f phase=%s xM=%.3f yM=%.3f heading=%.2f speedMps=%.3f depthCm=%.2f swim=%.3f wet=%d torsoWet=%d foot=%d calf=%d hand=%d chest=%d total=%d stopAdded=%d turnAdded=%d dryAdded=%d firstWet=%.3f firstHand=%.3f firstChest=%.3f exit=%.3f stillSamples=%d drySamples=%d plantDriftCm=%.5f"),
			Last.T,Phase(Last),Last.X,Last.Y,Last.Yaw,Last.Velocity,Last.WaterCm,Last.Crawl,Last.Wet,int32(Last.bTorsoWet),
			Last.Feet,Last.Shins,Last.Hands,Last.Chest,Last.Total(),SinceRest,InTurn,SinceExit,
			FirstWet,FirstStroke,FirstChest,OutOfWater,StillSamples,DrySamples,MaxDriftCm);
	}

	bool Advance(FTake& A, double& T, float Dt)
	{
		const auto& Diver = A.Cast.Diver;
		FObservation Now;
		const FVector P = (Diver.Actor->GetActorLocation() - Origin) * .01;
		Now.T = T;
		Now.X = P.X;
		Now.Y = P.Y;
		Now.Yaw = PoseHeading;
		Now.Velocity = PoseSpeed;
		Now.WaterCm = 100. * PoseDepth;
		Now.Crawl = Swim;
		for (int32 I=0; I<2; ++I)
		{
			const auto& Limb = Diver.Limb[I];
			// Measure the actual socket, not the analytic path. Each stance
			// starts its own baseline, so an airborne stride is never counted.
			auto& Point = Support[I];
			if (Point.Current != MAX_int32)
			{
				const FVector Foot = Limb.Foot->GetComponentLocation();
				if (Point.Current != Point.Previous) Point.Anchor = Foot;
				MaxDriftCm = FMath::Max(MaxDriftCm,FVector::Dist(Point.Anchor,Foot));
			}
			Point.Previous = Point.Current;
			Now.Feet += Limb.Foot->GetSplashCount();
			Now.Shins += Limb.Calf->GetSplashCount();
			Now.Hands += Limb.Hand->GetSplashCount();
			Now.Wet += int32(Limb.Foot->IsInWater()) + int32(Limb.Calf->IsInWater()) + int32(Limb.Hand->IsInWater());
		}
		Now.Chest = Diver.Chest->GetSplashCount();
		Now.bTorsoWet = Diver.Chest->IsInWater();
		Now.Wet += int32(Now.bTorsoWet);
		if (Now.Wet && FirstWet < 0.) FirstWet = T;
		if (Now.Hands && FirstStroke < 0.) FirstStroke = T;
		if (Now.bTorsoWet && FirstChest < 0.) FirstChest = T;
		if (T >= Stop && T <= Resume)
		{
			++StillSamples;
			if (AtRest == INDEX_NONE) AtRest = Now.Total();
			SinceRest = Now.Total() - AtRest;
		}
		if (T >= TurnIn && T <= TurnOut)
		{
			if (AtTurn == INDEX_NONE) AtTurn = Now.Total();
			InTurn = Now.Total() - AtTurn;
		}
		if (T >= TurnOut && FirstWet >= 0.)
		{
			// A stride can briefly lift all probes. Only the last dry interval
			// counts towards the final shore reading.
			if (Now.Wet)
			{
				AtExit = INDEX_NONE;
				DrySamples = 0;
				OutOfWater = -1.;
				SinceExit = 0;
			}
			else
			{
				if (AtExit == INDEX_NONE) { AtExit = Now.Total(); OutOfWater = T; }
				++DrySamples;
				SinceExit = Now.Total() - AtExit;
			}
		}
		const bool bLog = T >= End || Last.T < 0. || int32(4.*T) != int32(4.*Last.T)
			|| FCString::Strcmp(Phase(Now),Phase(Last)) != 0 || ((Now.Wet == 0) != (Last.Wet == 0))
			|| (Now.Hands && !Last.Hands) || Now.bTorsoWet != Last.bTorsoWet;
		Last = Now;
		if (bLog) Report();
		if (T >= End) return true;
		T = FMath::Min(End,T + double(Dt));
		Pose(A,T);
		return false;
	}
};
