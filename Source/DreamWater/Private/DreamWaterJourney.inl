// Copyright DreamMoon. All Rights Reserved.
// Included in DreamWater::Study. No map edits or package saves.
#include "DreamWaterJourneyBasin.inl"
#include "DreamWaterJourneyLand.inl"
#include "DreamWaterJourneyPath.inl"
#include "DreamWaterJourneyCast.inl"

namespace Journey
{
	struct FCycle;
	struct FTake
	{
		TSharedPtr<FCycle> Cycle;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AActor> Set, OldView;
		TWeakObjectPtr<ACameraActor> Camera;
		TStrongObjectPtr<UDreamWeatherPreset> OldWeather;
		TArray<TWeakObjectPtr<AActor>> Required;
		TStrongObjectPtr<UDreamWeatherPreset> ClearSky, Shower;
		FBasin Basin;
		FJourneyCast Cast;
		FDreamMoonPin PreviousMoon;
		double OldTime = 0., T = 0., Speed = 1.;
		int32 Season = -1;
		bool bRunning = false, bFirst = false, bRain = false, bEnvironment = false;

		// This is an opt-in diagnostic for two independent wet lenses in one
		// viewport. The normal take never creates another view or local player.
		TWeakObjectPtr<APlayerController> SecondPlayer;
		TWeakObjectPtr<ACameraActor> SecondView;
		double ViewOffset = 0.;
		bool bHadSplitOverride = false;

		void Single()
		{
			if (SecondPlayer.IsValid())
				UGameplayStatics::RemovePlayer(SecondPlayer.Get(),true);
			if (SecondView.IsValid()) SecondView->Destroy();
			if (World.IsValid() && bHadSplitOverride)
			{
				if (auto* Viewport = World->GetGameViewport()) Viewport->SetForceDisableSplitscreen(true);
			}
			bHadSplitOverride = false;
			SecondPlayer.Reset();
			SecondView.Reset();
		}

		void MoveViews()
		{
			Move(*Camera.Get(),T);
			if (SecondView.IsValid()) Move(*SecondView.Get(), FMath::Clamp(T + ViewOffset, 0., 180.));
		}

		bool Pair(double Offset)
		{
			UWorld* W = World.Get();
			if (!W || W->GetNetMode() != NM_Standalone || !W->GetGameViewport() || !W->GetGameInstance()) return false;
			if (!SecondPlayer.IsValid() || !SecondView.IsValid())
			{
				Single();
				// Do not reassign an existing player's viewport or pawn.
				if (W->GetGameInstance()->GetNumLocalPlayers() != 1) return false;
				SecondView = W->SpawnActor<ACameraActor>(Camera->GetActorLocation(), Camera->GetActorRotation(), SpawnParams());
				if (!SecondView.IsValid()) return false;
				SecondView->Tags.Add(StudyTag);
				SecondView->GetCameraComponent()->bConstrainAspectRatio = false;
				SecondView->GetCameraComponent()->bUsePawnControlRotation = false;
				bHadSplitOverride = W->GetGameViewport()->IsSplitscreenForceDisabled();
				if (bHadSplitOverride) W->GetGameViewport()->SetForceDisableSplitscreen(false);
				SecondPlayer = UGameplayStatics::CreatePlayer(W,-1,true);
				if (!SecondPlayer.IsValid()) { Single(); return false; }
				SecondPlayer->SetViewTarget(SecondView.Get());
			}
			ViewOffset = FMath::Clamp(Offset,-180.,180.);
			MoveViews();
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Journey split diagnostic offset=%.3f local=%d"),
				ViewOffset,W->GetGameInstance()->GetNumLocalPlayers());
			return true;
		}

		void Restore()
		{
			Single();
			UWorld* W = World.Get();
			if (!W) return;
			if (APlayerController* PC = W->GetFirstPlayerController())
			{
				if (PC->GetViewTarget() == Camera.Get() && OldView.IsValid()) PC->SetViewTarget(OldView.Get());
			}
			if (bEnvironment)
			{
				if (auto* Clock = W->GetSubsystem<UDreamWorldSubsystem>())
				{
					Clock->RemovePauseSource(StudyTag);
					Clock->SetMoonPin(PreviousMoon);
					Clock->SetWorldSeconds(OldTime);
				}
				if (auto* Weather = W->GetSubsystem<UDreamWeatherSubsystem>())
				{
					if (OldWeather.IsValid()) Weather->ForceWeather(OldWeather.Get(), 0.f);
					else Weather->ClearForcedWeather(0.f);
				}
			}
		}

		void Light(bool bSeek)
		{
			// A deliberately shortened day, with a real-time simulation step. Never jump the
			// project clock on every frame or local waves, lens and weather histories will reset.
			struct FPhase { double Start, End; float From, To; };
			static constexpr FPhase Sky[] = {
				{ 0., 50., 8.78f, 12.45f }, { 50., 108., 12.45f, 14.18f },
				{ 108., 142., 14.18f, 15.53f }, { 142., 162., 15.53f, 19.37f }, { 162., 180., 19.37f, 19.5f }
			};
			int32 Id = 0;
			while (Id + 1 < int32(UE_ARRAY_COUNT(Sky)) && T >= Sky[Id].End) ++Id;
			const FPhase& P = Sky[Id];
			if (auto* Clock = World->GetSubsystem<UDreamWorldSubsystem>())
			{
				if (bSeek) Clock->SetTimeOfDay(FMath::Lerp(P.From, P.To, float(Ease(P.Start, P.End, T))));
				if (bRunning && (bSeek || Season != Id))
					Clock->TransitionToTimeOfDay(P.To, float((P.End - T) / Speed), false);
			}
			Season = Id;
			const bool bWet = T >= 43. && T < 56.;
			if (bSeek || bWet != bRain)
			{
				bRain = bWet;
				auto* Preset = bRain ? Shower.Get() : ClearSky.Get();
				if (auto* Weather = World->GetSubsystem<UDreamWeatherSubsystem>(); Preset && Weather)
					Weather->ForceWeather(Preset, bSeek ? 0.f : float((bRain ? 8. : 6.) / Speed));
			}
		}

		void SetTime(double At, bool bPlay, double Rate = 1.)
		{
			T = FMath::Clamp(At, 0., 180.);
			Speed = FMath::Clamp(Rate, .05, 8.);
			bRunning = bPlay;
			bFirst = true;
			Light(true);
			Cast.Animate(T,0.,Basin,true);
			MoveViews();
			Report();
		}

		void Report() const
		{
			Cast.Report(T);
			const FVector P = Camera->GetActorLocation();
			const FVector Impact = Basin.Fall->GetLandingPoint();
			const auto* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Journey t=%.4f eye=(%.2f,%.2f,%.2f) hour=%.3f fall=(%.1f,%.1f,%.1f) wet=%.3f pool=%.2f"),
				T,P.X,P.Y,P.Z,Clock ? Clock->GetTimeOfDay() : -1.f,Impact.X,Impact.Y,Impact.Z,
				Basin.Fall->GetRockWetness(),Basin.Ocean->Coast->GetPoolLevel(0));
		}

		bool Intact() const
		{
			for (const auto& A : Required) if (!A.IsValid()) return false;
			return Set.IsValid() && Camera.IsValid() && World.IsValid();
		}

		void Step(float Dt)
		{
			const double Prev = T;
			if (bRunning && !bFirst) T = FMath::Min(180., T + double(Dt) * Speed);
			Light(false);
			MoveViews();
			Basin.Paint(T);
			Cast.Animate(T,T-Prev,Basin,false);
			if (UE_LOG_ACTIVE(LogDreamWaterStudy, VeryVerbose))
			{
				const auto* Lens = Camera->GetCameraComponent();
				const auto& Boat = T < 135. ? Cast.Boat : Cast.Dory;
				const auto Contacts = [this](int32 I)
				{
					return Cast.Diver.Limb[I].Foot->GetSplashCount() + Cast.Diver.Limb[I].Hand->GetSplashCount();
				};
				UE_LOG(LogDreamWaterStudy, VeryVerbose, TEXT("Journey frame=%llu t=%.6f roll=%.5f bias=%.3f override=%d hull=%d oarL=%d oarR=%d handFoot=%d"),
					GFrameCounter, T, Lens->GetComponentRotation().Roll, Lens->PostProcessSettings.AutoExposureBias,
					int32(Lens->PostProcessSettings.bOverride_AutoExposureBias), Boat.Keel->GetSplashCount(),
					Boat.Paddles[0]->GetSplashCount(), Boat.Paddles[1]->GetSplashCount(), Contacts(0)+Contacts(1));
			}
			if (bRunning && int32(Prev) != int32(T)) Report();
			bFirst = false;
			if (T >= 180.) bRunning = false;
		}

		bool Setup(UWorld& W)
		{
			World = &W;
			APlayerController* PC = W.GetFirstPlayerController();
			UMaterialInterface* Base = Riverbed();
			if (!PC || !Base) return false;
			OldView = PC->GetViewTarget();
			Set = Group(W);
			if (!Set.IsValid() || !Basin.Create(W,Set.Get(),Base) || !FScenery(Basin,Set.Get()).Build() || !Cast.Setup(W,Base)) return false;

			Camera = W.SpawnActor<ACameraActor>(WorldPoint({-19.5,-1.36,11.24}),FRotator::ZeroRotator,SpawnParams());
			if (!Camera.IsValid()) return false;
			Camera->Tags.Add(StudyTag);
			Camera->GetCameraComponent()->bConstrainAspectRatio = false;
			Camera->GetCameraComponent()->bUsePawnControlRotation = false;
			Move(*Camera.Get(), 0.);
			PC->SetViewTarget(Camera.Get());
			for (TActorIterator<AActor> It(&W); It; ++It)
				if (It->HasAnyFlags(RF_Transient) && It->ActorHasTag(StudyTag)) Required.Add(*It);
			ClearSky.Reset(LoadObject<UDreamWeatherPreset>(nullptr, TEXT("/DreamDynamicWorld/Weather/Presets/WP_Clear.WP_Clear")));
			Shower.Reset(LoadObject<UDreamWeatherPreset>(nullptr, TEXT("/DreamDynamicWorld/Weather/Presets/WP_Sunshower.WP_Sunshower")));
			if (auto* Weather = W.GetSubsystem<UDreamWeatherSubsystem>()) OldWeather.Reset(Weather->GetForcedWeather());
			if (auto* Clock = W.GetSubsystem<UDreamWorldSubsystem>())
			{
				OldTime = Clock->GetWorldSeconds();
				PreviousMoon = Clock->GetMoonPin();
				FDreamMoonPin Full;
				Full.Frame = FDreamMoonPin::EFrame::FromSun;
				Full.Azimuth = 179.f;
				Full.Elevation = 23.f;
				Clock->SetMoonPin(Full);
				Clock->AddPauseSource(StudyTag);
			}
			bEnvironment = true;
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Journey ready, %d transient actors, one camera"),Required.Num());
			return true;
		}
	};

#include "DreamWaterJourneyCycles.inl"

	class FReel
	{
	public:
		TMap<UWorld*,TUniquePtr<FTake>> Takes;
		FDelegateHandle Before, Cleanup;

		void Tick(UWorld* W, ELevelTick Mode, float Dt)
		{
			if (Mode == LEVELTICK_PauseTick || Dt <= 0.f) return;
			if (auto* Entry = Takes.Find(W))
			{
				if (FTake* A = Entry->Get(); A->Intact()) FCycle::TickTake(*A, Dt);
				else Stop(W,true);
			}
		}
		void Stop(UWorld* W, bool bRestore)
		{
			if (auto* Active = Takes.Find(W); Active && bRestore) Active->Get()->Restore();
			Takes.Remove(W);
			if (!Takes.Num() && Before.IsValid())
			{
				FWorldDelegates::OnWorldPreActorTick.Remove(Before);
				FWorldDelegates::OnWorldCleanup.Remove(Cleanup);
				Before.Reset();
				Cleanup.Reset();
			}
		}
		void Clean(UWorld* W, bool, bool) { Stop(W,false); }

		FTake* Start(UWorld& W)
		{
			Clear(&W);
			auto Take = MakeUnique<FTake>();
			if (!Take->Setup(W))
			{
				Take->Restore();
				Clear(&W);
				UE_LOG(LogDreamWaterStudy, Error, TEXT("Could not build the transient water journey"));
				return nullptr;
			}
			if (!Before.IsValid())
			{
				Before = FWorldDelegates::OnWorldPreActorTick.AddRaw(this,&FReel::Tick);
				Cleanup = FWorldDelegates::OnWorldCleanup.AddRaw(this,&FReel::Clean);
			}
			return Takes.Add(&W,MoveTemp(Take)).Get();
		}
	};

	static FReel Reel;

	static void RunJourney(const TArray<FString>& Args, UWorld* World)
	{
		if (!World || !World->IsGameWorld() || World->GetNetMode() == NM_DedicatedServer) return;
		const FString Mode = Args.Num() ? Args[0].ToLower() : TEXT("play");
		if (Mode == TEXT("clear")) { Clear(World); return; }
		FTake* Active = Reel.Takes.Contains(World) ? Reel.Takes.FindChecked(World).Get() : nullptr;
		if (FCycle::Command(Mode, Args, *World, Reel, Active)) return;
		if (Mode == TEXT("split") || Mode == TEXT("solo"))
		{
			if (!Active || !Active->Intact()) return;
			if (Mode == TEXT("solo"))
			{
				Active->Single();
				UE_LOG(LogDreamWaterStudy, Display, TEXT("Journey single view local=%d"),
					World->GetGameInstance() ? World->GetGameInstance()->GetNumLocalPlayers() : 0);
				return;
			}
			float Offset = -5.f;
			if (Args.Num() > 1 && !ReadNumber(Args[1],Offset)) return;
			if (!Active->Pair(Offset)) UE_LOG(LogDreamWaterStudy, Warning, TEXT("Split diagnostic needs one standalone local player."));
			return;
		}
		if (Mode == TEXT("glow") || Mode == TEXT("flow"))
		{
			float Value;
			if (!Active || !Active->Intact() || Args.Num() != 2 || !ReadNumber(Args[1], Value)) return;
			if (Mode == TEXT("glow")) Active->Basin.Ocean->Coast->bBioluminescence = Value >= .5f;
			else Active->Basin.Fall->Flow = FMath::Clamp(Value, 0.f, 2.f);
			UE_LOG(LogDreamWaterStudy, Display, TEXT("Journey glow=%d flow=%.3f"),
				Active->Basin.Ocean->Coast->bBioluminescence, Active->Basin.Fall->Flow);
			return;
		}
		if (Mode == TEXT("status"))
		{
			if (Active && Active->Intact()) Active->Report();
			return;
		}
		if (Mode != TEXT("play") && Mode != TEXT("hold") && Mode != TEXT("build")) return;
		float At = Active && Mode != TEXT("build") ? float(Active->T) : 0.f, Rate = 1.f;
		if ((Args.Num() > 1 && !ReadNumber(Args[1],At)) || (Args.Num() > 2 && !ReadNumber(Args[2],Rate))) return;
		if (!Active || !Active->Intact() || Mode == TEXT("build")) Active = Reel.Start(*World);
		if (Active) Active->SetTime(At, Mode == TEXT("play"), Rate);
	}

	static FAutoConsoleCommandWithWorldAndArgs JourneyCommand(
		TEXT("DreamWater.Journey"),
		TEXT("DreamWater.Journey build [seconds] | play [seconds] [speed] | hold [seconds] | status | glow 0/1 | flow 0..2 | cycle ice/tide/flood/bay/wade [hold] | cycle go | split [offset] | solo | clear. One 180 s camera path in a transient game or PIE scene. Hold keeps water simulation live."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunJourney));
}

static void StopJourney(UWorld* World) { Journey::Reel.Stop(World,true); }
