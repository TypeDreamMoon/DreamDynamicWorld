// Copyright DreamMoon. All Rights Reserved.
// Included in DreamWater::Study::Journey, after FTake. Diagnostic takes own
// their transient set. No changes to the route, persistent assets or map.
#include "DreamWaterJourneyWade.inl"

struct FCycle
{
	enum class EKind : uint8 { Ice, Tide, Flood, Bay, Wade };
	FWadeShot Wade;
	EKind Kind = EKind::Ice;
	FVector Probe = FVector::ZeroVector;
	double Time = 0., ClimateHours = 0., PrimeEnd = 0.;
	float Air = 10.f;
	int32 Prime = 0;
	bool bGo = false, bStarted = false, bDone = false;

	static void Frame(FTake& A, FVector Eye, FVector Aim, float Angle)
	{
		A.Camera->SetActorLocationAndRotation(WorldPoint(Eye), (Aim - Eye).Rotation());
		A.Camera->GetCameraComponent()->SetFieldOfView(Angle);
	}

	bool Setup(FTake& A)
	{
		auto* Clock = A.World->GetSubsystem<UDreamWorldSubsystem>();
		if (!Clock || !A.ClearSky.IsValid()) return false;
		if (Kind == EKind::Ice)
		{
			A.SetTime(22.,false);
			auto& Coast = *A.Basin.Ice->Coast;
			// The paused world clock supplies no additional hours. Melt the
			// opening film's thin sheet thermally before the first exposure.
			Coast.ClimateHoursPerSecond = 0.f;
			Coast.AdvanceClimate(16.f, Air);
			Probe = WorldPoint({-17.8,4.2,11.});
			Frame(A,{-23.1,.45,12.86},{-17.8,4.2,11.},68.f);
		}
		else if (Kind == EKind::Tide)
		{
			A.SetTime(143.,false);
			auto& Sea = *A.Basin.Ocean;
			Sea.Coast->TidePeriod = 16.f;
			Sea.Coast->TidePhase = -90.f;
			Sea.Coast->SwellHeight = 7.f;
			Sea.SetWaveTime(0.f,true);
			// Hold both the seaward notch and the surrounding sea in one frame.
			Frame(A,{312.06,91.35,6.52},{310.96,84.4,0.},68.f);
			// Open water outside the pool's radius, at the same cross-section.
			Probe = WorldPoint({314.6,84.4,0.});
		}
		else if (Kind == EKind::Flood)
		{
			A.SetTime(80.,false);
			A.Shower.Reset(LoadObject<UDreamWeatherPreset>(nullptr,TEXT("/DreamDynamicWorld/Weather/Presets/WP_Rain.WP_Rain")));
			if (!A.Shower.IsValid() || !A.World->GetSubsystem<UDreamWeatherSubsystem>()) return false;
			// Pick one actual vertex of the upper beach. Its fixed world height
			// is used both by the camera and DreamSurface's independent history.
			const auto Ys = FScenery::Steps(true);
			double Best = 1.e6;
			FVector Aim = FVector::ZeroVector;
			for (double X : FScenery::Steps(false))
			{
				if (X < 165. || X > 171.) continue;
				for (double Y : Ys)
				{
					if (Y < -26. || Y > -22.) continue;
					const double H = A.Basin.Ground(X,Y);
					if (H < .16 || H > .28 || Edge(X,Y) >= 0.) continue;
					const double Cost = FMath::Abs(H - .22) + .014 * FMath::Abs(X - 167.);
					if (Cost < Best) { Best = Cost; Aim = FVector(X,Y,H); }
				}
			}
			if (Best >= 1.e6) return false;
			Probe = WorldPoint(Aim);
			// Paint a decimetre staff in place, aligned to mean water level.
			// It shares the bank material and casts a shadow. It has no collision
			// and never feeds depth back to the solver.
			FScenery Gauge(A.Basin,A.Set.Get());
			Gauge.Geo.Layer = .18f;
			const FVector OriginMark(Aim.X,Aim.Y,0.);
			const auto At = [OriginMark](double H){ return OriginMark + FVector(0.,0.,H); };
			const FLinearColor Bone(.78f,.72f,.52f), Ochre(.52f,.066f,.019f);
			Gauge.Trunk(At(.05),At(1.02),.061,.059,Cedar,12);
			for (int32 Mark=2; Mark<10; ++Mark)
			{
				const double Z=.1 * Mark;
				Gauge.Trunk(At(Z),At(Z+.10),.064,.064,Mark%2?Ochre:Bone,12);
				Gauge.Trunk(At(Z+.048),At(Z+.052),.065,.065,Iron,12);
			}
			Gauge.Trunk(At(1.),At(1.038),.078,.078,Iron,12);
			Gauge.Trunk(At(1.038),At(1.082),.078,.002,Honey,12);
			Gauge.Flush(true,A.Basin.LakeBank);
			if (!Gauge.bSuccess) return false;
			Frame(A,Aim + FVector(-3.32,4.45,1.62),Aim + FVector(.38,.51,.08),63.f);
			auto& Rules = A.Basin.Lake->WaterBody->Rules;
			Rules.CatchmentRatio = 80.f;
			Rules.RainAtFull = 17.f;
			Rules.DrainHours = .85f;
			Rules.MaxRise = 68.f;
			// SampleSurfaceAt falls back to today's level for unobserved past
			// steps. Fill the 48 h history at normal stage, while held. Each
			// 16.5 h ease takes 4.5 s (< 12 minutes/frame at 30 fps).
			Clock->SetTimeOfDay(6.5f);
			PrimeEnd = Clock->GetWorldSeconds() + 16.5 * 3600.;
			Prime = 3;
			Clock->TransitionToTimeOfDay(23.f,4.5f);
		}
		else if (Kind == EKind::Wade)
		{
			if (!Wade.Prepare(A)) return false;
		}
		else
		{
			A.SetTime(161.,false);
			Frame(A,{305.55,137.78,-.818},{304.22,138.69,-.298},78.f);
			auto& Lens = A.Camera->GetCameraComponent()->PostProcessSettings;
			Lens.bOverride_AutoExposureBias = true;
			Lens.AutoExposureBias += .72f;
		}
		A.Basin.Paint(A.T);
		return true;
	}

	void Report(const FTake& A) const
	{
		const FBasin& B = A.Basin;
		if (Kind == EKind::Ice)
		{
			const auto Lee = B.Ice->Coast->SampleCoast(Probe);
			const auto Deep = B.Ice->Coast->SampleCoast(WorldPoint({-24.,0.,11.}));
			UE_LOG(LogDreamWaterStudy,Display,TEXT("Cycle ice t=%.3f h=%.3f airC=%.2f leeCm=%.3f deepCm=%.3f snow=%.3f bearing=%d wave=%.3f"),
				Time,ClimateHours,Air,Lee.IceThickness,Deep.IceThickness,Lee.Snow,int32(Lee.bLoadBearing),Lee.WaveFactor);
		}
		else if (Kind == EKind::Tide)
		{
			const auto Open = B.Ocean->Coast->SampleCoast(Probe);
			const auto& Coast = *B.Ocean->Coast;
			if (Coast.Pools.IsEmpty()) return;
			const auto& Pool = Coast.Pools[0];
			const FVector Axis = Radial(FMath::DegreesToRadians(double(Pool.MouthHeading)));
			const FTransform& FrameToWorld = B.Ocean->GetActorTransform();
			const FVector Point = FrameToWorld.TransformPosition(FVector(Pool.Center,0.) + Axis * Pool.Radius);
			const auto Rim = Coast.SampleCoast(Point);
			const FVector2D Forward(FrameToWorld.TransformVectorNoScale(Axis));
			const double Across = Forward | Coast.ReturnFlow(Point);
			// Use the same signed column as the gameplay query. Include sand
			// displacement and short waves also on the dry side of the notch.
			FDreamWaterHydroSample Column;
			B.Ocean->QueryHydro(Point,Column);
			const double Above = Column.RestHeight - Column.BottomHeight + B.Ocean->BackgroundWave(Point).X;
			UE_LOG(LogDreamWaterStudy,Display,TEXT("Cycle tide t=%.3f phaseSec=%.3f seaCm=%.3f poolCm=%.3f rimWet=%.3f rimHighCm=%.3f headCm=%.3f outward=%.3f foam=%.4f"),
				Time,B.Ocean->GetWaveTime(),Open.LevelOffset,Coast.GetPoolLevel(0),Rim.Wetness,Rim.HighWater,Above,Across,Rim.Foam);
		}
		else if (Kind == EKind::Flood)
		{
			const auto& Lake = *B.Lake->WaterBody;
			const auto* Weather = A.World->GetSubsystem<UDreamWeatherSubsystem>();
			const auto* Clock = A.World->GetSubsystem<UDreamWorldSubsystem>();
			const float Rain = Weather ? Weather->SampleWeather(Lake.GetComponentLocation()).Rain : -1.f;
			UE_LOG(LogDreamWaterStudy,Display,TEXT("Cycle flood t=%.3f prime=%d hour=%.3f rain=%.3f riseCm=%.3f band=%d turbidity=%.3f probeCm=%.3f depthCm=%.3f"),
				Time,Prime,Clock ? Clock->GetTimeOfDay() : -1.f,Rain,Lake.GetLevelOffset(),int32(Lake.GetBand()),
				Lake.GetTurbidity(),Probe.Z - Origin.Z,Lake.GetDepthBelowSurface(Probe));
			// No reverse module dependency. The next log line is the real
			// DreamSurface sample, including flooded and silt, not coast wetness.
			UKismetSystemLibrary::ExecuteConsoleCommand(A.World.Get(),FString::Printf(
				TEXT("DreamSurface.At %.4f %.4f %.4f"),Probe.X,Probe.Y,Probe.Z));
		}
		else if (Kind == EKind::Wade)
		{
			Wade.Report();
		}
		else
		{
			const auto& Dory = A.Cast.Dory;
			const auto& Coast = *B.Ocean->Coast;
			const FVector Tip = Dory.Paddles[0]->GetComponentLocation();
			FDreamWaterSample Sample;
			const FVector Eye = A.Camera->GetActorLocation();
			const bool bWater = B.Ocean->SampleWater(Eye,Sample);
			UE_LOG(LogDreamWaterStudy,Display,TEXT("Cycle bay t=%.3f route=%.3f eyeDepthCm=%.3f clearanceCm=%.3f paddleGlow=%.5f splashes=%d"),
				Time,A.T,bWater ? double(Sample.Height)-Eye.Z : -1.,bWater ? Eye.Z-double(Sample.BottomHeight) : -1.,Coast.SampleCoast(Tip).Glow,Dory.Paddles[0]->GetSplashCount());
		}
	}

	void Tick(FTake& A, float Dt)
	{
		A.Basin.Paint(A.T);
		if (bDone) return;
		auto* Clock = A.World->GetSubsystem<UDreamWorldSubsystem>();
		if (!Clock) return;
		if (Prime)
		{
			if (Clock->GetWorldSeconds() + .001 < PrimeEnd) return;
			if (--Prime)
			{
				PrimeEnd += 16.5 * 3600.;
				Clock->TransitionToTimeOfDay(Prime == 2 ? 15.5f : 8.f,4.5f);
				return;
			}
			UE_LOG(LogDreamWaterStudy,Display,TEXT("Cycle flood history ready at hour %.3f"),Clock->GetTimeOfDay());
		}
		if (!bGo) return;
		if (!bStarted)
		{
			bStarted = true;
			if (Kind == EKind::Tide) A.Basin.Ocean->SetWaveTime(0.f,false);
			if (Kind == EKind::Flood)
			{
				A.Basin.Lake->WaterBody->bHold = false;
				Clock->TransitionToTimeOfDay(16.f,16.f);
			}
			Report(A);
			return;
		}
		if (Kind == EKind::Wade)
		{
			bDone = Wade.Advance(A,Time,Dt);
			return;
		}
		const double Prev = Time;
		const double End = Kind == EKind::Bay ? 10. : 16.;
		Time = FMath::Min(End,Time + double(Dt));
		if (Kind == EKind::Ice)
		{
			const double Mid = .5 * (Time + Prev);
			Air = float(10. - 32. * Ease(.35,1.8,Mid) + 34. * Ease(7.,9.2,Mid));
			const float H = float((Time-Prev) * (9. - 5. * Ease(7.,9.2,Mid)));
			const float Snow = float(.18 * Ease(4.5,5.5,Mid) * (1. - Ease(6.5,7.5,Mid)));
			A.Basin.Ice->Coast->AdvanceClimate(H,Air,Snow);
			ClimateHours += H;
		}
		else if (Kind == EKind::Flood)
		{
			const bool bRain = Time >= 1. && Time < 6.25;
			if (A.bRain != bRain)
			{
				if (auto* Weather = A.World->GetSubsystem<UDreamWeatherSubsystem>())
					Weather->ForceWeather(bRain ? A.Shower.Get() : A.ClearSky.Get(),.7f);
				A.bRain = bRain;
			}
		}
		else if (Kind == EKind::Bay)
		{
			A.T = 161. + Time;
			A.Cast.Animate(A.T,Time-Prev,A.Basin,false);
		}
		bDone = Time >= End;
		if (bDone && Kind == EKind::Tide) A.Basin.Ocean->SetWaveTime(16.f,true);
		if (bDone || int32(Time) != int32(Prev)
			|| (Kind == EKind::Tide && int32(Time * 6.) != int32(Prev * 6.))
			|| (Kind == EKind::Bay && Time >= 2.5 && Time < 5.)) Report(A);
	}

	static void TickTake(FTake& A, float Dt)
	{
		if (A.Cycle) A.Cycle->Tick(A,Dt);
		else A.Step(Dt);
	}

	template<typename TReel>
	static bool Command(const FString& Mode, const TArray<FString>& Args, UWorld& W, TReel& Rig, FTake*& Active)
	{
		if (Mode != TEXT("cycle"))
		{
			if (!Active || !Active->Cycle) return false;
			if (Mode == TEXT("status"))
			{
				if (Active->Intact()) Active->Cycle->Report(*Active);
				return true;
			}
			if (Mode == TEXT("glow") || Mode == TEXT("flow")) return false;
			if (Mode == TEXT("split") || Mode == TEXT("solo")) return true;
			// Route playback creates its usual fresh set and restores the previous
			// environment through FReel::Start. Do not inherit accelerated rules.
			Active = nullptr;
			return false;
		}
		const FString Name = Args.Num() > 1 ? Args[1].ToLower() : FString();
		if (Name == TEXT("go"))
		{
			if (Active && Active->Intact() && Active->Cycle) Active->Cycle->bGo = true;
			return true;
		}
		EKind KindToRun;
		if (Name == TEXT("ice")) KindToRun = EKind::Ice;
		else if (Name == TEXT("tide")) KindToRun = EKind::Tide;
		else if (Name == TEXT("flood")) KindToRun = EKind::Flood;
		else if (Name == TEXT("bay")) KindToRun = EKind::Bay;
		else if (Name == TEXT("wade")) KindToRun = EKind::Wade;
		else
		{
			UE_LOG(LogDreamWaterStudy,Warning,TEXT("DreamWater.Journey cycle ice|tide|flood|bay|wade [hold] or cycle go"));
			return true;
		}
		if (W.GetNetMode() != NM_Standalone || Args.Num() > 3 ||
			(Args.Num() == 3 && !Args[2].Equals(TEXT("hold"),ESearchCase::IgnoreCase))) return true;
		Active = Rig.Start(W);
		if (!Active) return true;
		Active->Cycle = MakeShared<FCycle>();
		Active->Cycle->Kind = KindToRun;
		Active->Cycle->bGo = Args.Num() < 3;
		if (!Active->Cycle->Setup(*Active))
		{
			UE_LOG(LogDreamWaterStudy,Error,TEXT("Could not initialise Journey cycle %s"),*Name);
			Clear(&W);
			Active = nullptr;
		}
		return true;
	}
};
