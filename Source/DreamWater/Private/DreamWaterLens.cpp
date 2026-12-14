// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterLens.h"

#include "DreamWaterLensPass.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSurface.h"
#include "DreamWorldQuality.h"
#include "DreamWorldViews.h"
#include "BlendableManager.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RHI.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "ScreenPass.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamWaterLens)

DEFINE_LOG_CATEGORY_STATIC(LogDreamWaterLens, Log, All);

namespace DreamWater::Lens
{
	static TAutoConsoleVariable<int32> CVarExitLens(TEXT("DreamWater.ExitLens"), -1,
		TEXT("Lens drainage on opted-in water surfaces. -1 follows effects quality, 0 off, 1 light, 2 full."));

	// A serialised object index is resolved only on the game thread. No material, actor
	// pointer or view-family-wide wetness value participates in the post-process pass.
	struct FSource
	{
		static FName GetFName()
		{
			static const FName Name(TEXT("DreamWater.ExitSource"));
			return Name;
		}
		FObjectKey Key;
	};

	void Mark(FSceneView& View, const ADreamWaterSurface& Water)
	{
		if (Water.bExitLens && IsInGameThread() && CVarExitLens.GetValueOnGameThread() != 0 && DreamWorld::IsWatchingView(View))
		{
			View.FinalPostProcessSettings.BlendableManager.PushBlendableData(1.f, FSource{ FObjectKey(&Water) });
		}
	}

	bool FHistory::Advance(const FObservation& At)
	{
		double Step = bHasLast ? At.Now - Last.Now : 0.;
		const double MaxTravel = 110. + 2400. * FMath::Clamp(Step, 0., .5);
		if (At.bCut || Step < 0. || Step > .5 || (bHasLast && (At.Camera != Last.Camera
			|| FVector::DistSquared(At.Position, Last.Position) > FMath::Square(MaxTravel))))
		{
			*this = FHistory();
			Step = 0.;
		}
		if (!FMath::IsFinite(At.Now) || !FMath::IsFinite(At.Head) || At.Position.ContainsNaN()
			|| !FMath::IsFinite(At.Strength) || At.Strength <= 0.f || !FMath::IsFinite(At.Duration)
			|| !FMath::IsFinite(At.Pitch) || !FMath::IsFinite(At.Roll))
		{
			*this = FHistory();
			return false;
		}

		if (bHasLast && Step == 0.) { return Film.Y > 0.f; }
		const bool bColumn = At.bHasColumn && !At.bDry;
		const bool bContinuous = bHasLast && Last.bHasColumn && !Last.bDry && !At.bChangedColumn;
		if (!bColumn || (At.bChangedColumn && At.Head <= 0.f))
		{
			// The edge of a cave, a hull or a different body is not an air/water interface.
			bWet = false;
		}
		else if (At.Head >= Enter)
		{
			Film = FVector4f(0.f, 0.f, 0.f, 0.f);
			if (!bWet)
			{
				Entered = At.Now;
				if (bContinuous && Last.Head < Enter)
				{
					Entered -= Step * (At.Head - Enter) / (At.Head - Last.Head);
				}
				Peak = At.Head;
				bWet = true;
			}
			Peak = FMath::Max(Peak, At.Head);
		}
		else if (bWet && At.Head <= Leave)
		{
			bWet = false;
			if (bContinuous && Step > 0. && Last.Head > Leave)
			{
				const double Crossing = At.Now - Step * (Leave - At.Head) / (Last.Head - At.Head);
				if (Crossing - Entered >= SoakSeconds)
				{
					Exited = Crossing;
					Life = FMath::Clamp(At.Duration, .25f, 10.f);
					const float Speed = float((Last.Head - At.Head) / Step);
					const float Load = (.52f + .28f * FMath::SmoothStep(Enter, 17.f, Peak)
						+ .2f * FMath::SmoothStep(5.f, 260.f, Speed)) * (1.f - .18f * FMath::Abs(At.Pitch));
					++Exits;
					Film = FVector4f(0.f, FMath::Clamp(At.Strength * Load, 0.f, 2.f),
						FMath::Clamp(At.Roll, -.65f, .65f), float(Exits % 251) * 17.23f);
				}
			}
		}
		Last = At;
		bHasLast = true;
		if (Film.Y <= 0.f) { return false; }
		Film.X = float(4. * (At.Now - Exited) / Life);
		if (Film.X >= 4.f)
		{
			Film = FVector4f(0.f, 0.f, 0.f, 0.f);
			return false;
		}
		return true;
	}

	struct FEye
	{
		uint32 ViewKey = 0;
		int32 Player = INDEX_NONE;
		int32 Stereo = INDEX_NONE;
		FIntPoint RectMin = FIntPoint::ZeroValue;
		UPTRINT Viewport = 0;
		uint64 Frame = 0;
		FObjectKey Water;
		FHistory History;

		bool Matches(const FSceneView& View, const FSceneViewFamily& Family) const
		{
			return ViewKey == View.GetViewKey() && Player == View.PlayerIndex && Stereo == View.StereoViewIndex
				&& (ViewKey != 0 || (Viewport == reinterpret_cast<UPTRINT>(Family.RenderTarget)
					&& RectMin == View.UnconstrainedViewRect.Min));
		}
	};
}

class FDreamWaterLensExtension final : public FWorldSceneViewExtension
{
public:
	FDreamWaterLensExtension(const FAutoRegister& AutoRegister, UWorld* InWorld)
		: FWorldSceneViewExtension(AutoRegister, InWorld) {}

	void SetupView(FSceneViewFamily& Family, FSceneView& View) override
	{
		using namespace DreamWater::Lens;
		UWorld* ViewWorld = GetWorld();
		if (!ViewWorld || !DreamWorld::IsWatchingView(View) || View.GetFeatureLevel() < ERHIFeatureLevel::SM5) { return; }
		if (UDreamWaterLensSubsystem* Manager = ViewWorld->GetSubsystem<UDreamWaterLensSubsystem>())
		{
			Manager->Reflections.Observe(*ViewWorld, View);
		}
		const int32 Requested = CVarExitLens.GetValueOnGameThread();
		if (Requested == 0)
		{
			Eyes.Reset();
			return;
		}
		Eyes.RemoveAll([](const FEye& Eye) { return GFrameCounter - Eye.Frame > 8; });
		int32 Index = Eyes.IndexOfByPredicate([&](const FEye& Eye) { return Eye.Matches(View, Family); });
		if (!Family.EngineShowFlags.PostProcessing)
		{
			// A second editor viewport can disable post processing without wiping the first lens.
			if (Index != INDEX_NONE) { Eyes.RemoveAtSwap(Index); }
			return;
		}
		FBlendableEntry* It = nullptr;
		auto& Blendables = View.FinalPostProcessSettings.BlendableManager;
		const FSource* Marked = Blendables.IterateBlendables<FSource>(It);
		if (!Marked && Index == INDEX_NONE) { return; }

		It = nullptr;
		const auto* Lens = Blendables.IterateBlendables<DreamWorld::FWaterLens>(It);
		const FObjectKey Key = Marked ? Marked->Key : Eyes[Index].Water;
		const auto* Water = Cast<ADreamWaterSurface>(Key.ResolveObjectPtr());
		if (!IsValid(Water) || !Water->bExitLens || !Water->bUnderwater || Water->GetWorld() != ViewWorld
			|| !Water->GetProperties().bIsEnabled || (Lens && !Marked && Lens->Plane.Z >= FHistory::Enter))
		{
			if (Index != INDEX_NONE) { Eyes.RemoveAtSwap(Index); }
			return;
		}
		if (Index == INDEX_NONE)
		{
			Index = Eyes.AddDefaulted();
			FEye& NewEye = Eyes[Index];
			NewEye.ViewKey = View.GetViewKey();
			NewEye.Player = View.PlayerIndex;
			NewEye.Stereo = View.StereoViewIndex;
			NewEye.RectMin = View.UnconstrainedViewRect.Min;
			NewEye.Viewport = reinterpret_cast<UPTRINT>(Family.RenderTarget);
		}
		FEye& Eye = Eyes[Index];
		FHistory& State = Eye.History;
		FObservation At;
		At.Position = View.ViewMatrices.GetViewOrigin();
		At.Now = ViewWorld->GetTimeSeconds();
		At.Camera = View.ViewActor.ActorUniqueId;
		At.bCut = View.bCameraCut;
		At.Strength = Water->ExitLensStrength;
		At.Duration = Water->ExitLensSeconds;
		At.Roll = -float(View.GetViewRight().Z);
		At.Pitch = float(View.GetViewDirection().Z);
		At.bChangedColumn = State.bHasLast && Eye.Water != Key;
		At.bHasColumn = Lens && Marked;
		At.Head = At.bHasColumn ? Lens->Plane.Z : 0.f;
		if (!Lens && State.bWet)
		{
			// A fast ascent can skip the volume's entire margin in a single frame.
			// Require a real column at the new XY. A sideways escape cannot fire.
			FDreamWaterSample Column;
			At.bHasColumn = Water->SampleWater(At.Position, Column);
			if (At.bHasColumn) { At.Head = Column.Submersion; }
		}
		if (const auto* System = ViewWorld->GetSubsystem<UDreamWaterSubsystem>(); System && At.bHasColumn)
		{
			At.bDry = System->IsDryAt(At.Position);
			if (!At.bDry && State.bWet && At.Head < 0.f && State.Last.Head > 0.f)
			{
				const float Ratio = State.Last.Head / (State.Last.Head - At.Head);
				At.bDry = System->IsDryAt(FMath::Lerp(State.Last.Position, At.Position, double(Ratio)));
			}
		}
		Eye.Frame = GFrameCounter;
		Eye.Water = Key;
		const int32 Previous = State.Exits;
		if (!State.Advance(At))
		{
			if (!At.bHasColumn && !State.bWet) { Eyes.RemoveAtSwap(Index); }
			return;
		}
		if (State.Exits > Previous)
		{
			UE_LOG(LogDreamWaterLens, Verbose, TEXT("Exit view=%u player=%d eye=%d world=%.3f load=%.2f life=%.2f"),
				Eye.ViewKey, Eye.Player, Eye.Stereo, At.Now, State.Film.Y, At.Duration);
		}
		const int32 Quality = Requested < 0 ? (UDreamWorldQuality::GetLevel(EDreamWorldQualityGroup::Sky) < 2 ? 1 : 2)
			: FMath::Clamp(Requested, 1, 2);
		// TVector4's one-argument constructor leaves W = 1 (an active plane).
		const FVector4f Plane = Lens ? Lens->Plane : FVector4f(0.f, 0.f, 0.f, 0.f);
		Blendables.PushBlendableData(1.f, DreamSky::WaterLens::FFilm{ State.Film, Plane, Quality });
	}

	void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View,
		FPostProcessingPassDelegateArray& Callbacks, bool bEnabled) override
	{
		if (Pass != EPostProcessingPass::MotionBlur || !DreamWorld::IsWatchingView(View)) { return; }
		FBlendableEntry* It = nullptr;
		const auto* Film = View.FinalPostProcessSettings.BlendableManager.IterateBlendables<DreamSky::WaterLens::FFilm>(It);
		if (Film) { Callbacks.Add(FPostProcessingPassDelegate::CreateStatic(&DreamSky::WaterLens::Draw, *Film)); }
	}

private:
	TArray<DreamWater::Lens::FEye, TInlineAllocator<4>> Eyes;
};

bool UDreamWaterLensSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && FApp::CanEverRender() && !GUsingNullRHI && World
		&& (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Editor);
}

void UDreamWaterLensSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Extension = FSceneViewExtensions::NewExtension<FDreamWaterLensExtension>(GetWorld());
}

void UDreamWaterLensSubsystem::Deinitialize()
{
	Extension.Reset();
	Super::Deinitialize();
}
