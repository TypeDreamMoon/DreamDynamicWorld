// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyLensSplash.h"

#include "DreamSky.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamSkyLensSplash)

static TAutoConsoleVariable<int32> CVarDreamSkyLensSplash(
	TEXT("DreamSky.LensSplash"), 1,
	TEXT("0: splashes on the lens are not taken (UDreamLensSplashSubsystem::Splash does nothing; those on it stay until they go)."),
	ECVF_Default);

namespace DreamSkyLensSplash
{
	/** A splat's size at Size 1: its radius, a share of the view's height. */
	constexpr float BaseRadius = 0.045f;
	/** How far (a share of the view's height, a second) water runs down a splat of the base size. */
	constexpr float RunSpeed = 0.025f;
	/** Of a splat's life, how much it holds before it starts to fade (water dries all along). */
	constexpr float HoldShare = 0.6f;
	constexpr float WaterHoldShare = 0.2f;

	const FDreamSkyLensSplash& Defaults()
	{
		static const FDreamSkyLensSplash Default;
		return Default;
	}

	float LifeOf(const FDreamSkyLensSplash& Style, EDreamLensSplash Kind)
	{
		switch (Kind)
		{
		case EDreamLensSplash::Mud: return FMath::Max(Style.MudSeconds, 0.1f);
		case EDreamLensSplash::Snow: return FMath::Max(Style.SnowSeconds, 0.1f);
		default: return FMath::Max(Style.WaterSeconds, 0.1f);
		}
	}
}

float FDreamLensSplat::GetShown() const
{
	if (Age >= Life)
	{
		return 0.0f;
	}
	const float Fade = Life > FadeFrom ? FMath::Clamp((Age - FadeFrom) / (Life - FadeFrom), 0.0f, 1.0f) : 1.0f;
	// (A drop's first instant: it lands, it does not grow.)
	return FMath::Clamp(Amount, 0.0f, 1.0f) * (1.0f - Fade * Fade * (3.0f - 2.0f * Fade));
}

UDreamLensSplashSubsystem* UDreamLensSplashSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDreamLensSplashSubsystem>() : nullptr;
}

void UDreamLensSplashSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UDreamSkySubsystem>();
	if (UDreamWorldSubsystem* Clock = Collection.InitializeDependency<UDreamWorldSubsystem>())
	{
		ClockSubsystem = Clock;
		TickHandle = Clock->OnWorldTick.AddUObject(this, &UDreamLensSplashSubsystem::Update);
	}
}

void UDreamLensSplashSubsystem::Deinitialize()
{
	if (UDreamWorldSubsystem* Clock = ClockSubsystem.Get())
	{
		Clock->OnWorldTick.Remove(TickHandle);
	}
	Splats.Reset();
	Super::Deinitialize();
}

const FDreamSkyLensSplash* UDreamLensSplashSubsystem::GetStyle() const
{
	const UDreamSkySubsystem* Sky = GetWorld() ? GetWorld()->GetSubsystem<UDreamSkySubsystem>() : nullptr;
	const ADreamSky* Actor = Sky ? Sky->GetSky() : nullptr;
	const UDreamSkyStyle* Style = Actor ? Actor->GetEffectiveStyle() : nullptr;
	return Style ? &Style->LensSplash : &DreamSkyLensSplash::Defaults();
}

void UDreamLensSplashSubsystem::Add(EDreamLensSplash Kind, const FVector2f& Where, float Radius, float Amount)
{
	if (Splats.Num() >= MaxSplats)
	{
		Splats.RemoveAt(0);
	}
	const FDreamSkyLensSplash& Style = *GetStyle();
	FDreamLensSplat& S = Splats.AddDefaulted_GetRef();
	S.Kind = Kind;
	S.Where = Where;
	S.Radius = FMath::Max(Radius, 0.002f);
	S.Amount = FMath::Clamp(Amount, 0.0f, 1.0f);
	S.Life = DreamSkyLensSplash::LifeOf(Style, Kind) * Random.FRandRange(0.7f, 1.3f);
	S.FadeFrom = S.Life * (Kind == EDreamLensSplash::Water ? DreamSkyLensSplash::WaterHoldShare : DreamSkyLensSplash::HoldShare);
	S.Seed = Random.FRandRange(0.0f, 100.0f);
}

void UDreamLensSplashSubsystem::Splash(EDreamLensSplash Kind, FVector2D Where, float Size, int32 Count, float Spread, float Amount)
{
	if (CVarDreamSkyLensSplash.GetValueOnGameThread() == 0 || !GetStyle()->bEnabled || Amount <= 0.0f || Size <= 0.0f)
	{
		return;
	}
	// (Spread is in the view's height: across it is narrower in UV by the view's aspect.)
	float Aspect = 16.0f / 9.0f;
	if (const APlayerController* Player = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		int32 X = 0, Y = 0;
		Player->GetViewportSize(X, Y);
		if (X > 0 && Y > 0)
		{
			Aspect = float(X) / float(Y);
		}
	}
	const int32 N = FMath::Clamp(Count, 1, 16);
	for (int32 Index = 0; Index < N; ++Index)
	{
		// The first lands where it was thrown, the biggest; the rest round it, smaller further out.
		const float Angle = Random.FRand() * 2.0f * PI;
		const FVector2f Offset = Index == 0 ? FVector2f::ZeroVector : FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * FMath::Sqrt(Random.FRand()) * Spread;
		const FVector2f At(float(Where.X) + Offset.X / Aspect, float(Where.Y) + Offset.Y);
		const float Scale = Index == 0 ? 1.3f : Random.FRandRange(0.35f, 1.0f) * (1.0f - 0.4f * Offset.Size() / FMath::Max(Spread, 1.0e-3f));
		Add(Kind, At, DreamSkyLensSplash::BaseRadius * Size * Scale, Amount * (Index == 0 ? 1.0f : Random.FRandRange(0.6f, 1.0f)));
	}
}

void UDreamLensSplashSubsystem::SplashFrom(EDreamLensSplash Kind, FVector WorldLocation, float Reach, float Strength)
{
	const UDreamWorldSubsystem* Clock = ClockSubsystem.Get();
	const APlayerController* Player = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	FVector View = Clock && Clock->HasViewLocation() ? Clock->GetViewLocation() : FVector::ZeroVector;
	if (Player && Player->PlayerCameraManager)
	{
		View = Player->PlayerCameraManager->GetCameraLocation();
	}
	const float Hard = FMath::Max(Strength, 0.0f) * (1.0f - float(FVector::Dist(View, WorldLocation)) / FMath::Max(Reach, 1.0f));
	if (Hard <= 0.05f)
	{
		return;
	}
	// Where it stands on the view, toward the edge it stands past; nothing from behind.
	FVector2D Where(0.5, 0.65);
	if (Player)
	{
		FVector2D Screen;
		if (!Player->ProjectWorldLocationToScreen(WorldLocation, Screen, false))
		{
			return;
		}
		int32 X = 0, Y = 0;
		Player->GetViewportSize(X, Y);
		if (X > 0 && Y > 0)
		{
			Where = FVector2D(FMath::Clamp(Screen.X / X, 0.05, 0.95), FMath::Clamp(Screen.Y / Y, 0.05, 0.95));
		}
	}
	const float H = FMath::Min(Hard, 1.0f);
	Splash(Kind, Where, 0.6f + 0.8f * H, FMath::RoundToInt(2.0f + 8.0f * H), 0.08f + 0.2f * H, FMath::Min(0.6f + 0.6f * H, 1.0f));
}

void UDreamLensSplashSubsystem::ClearLens(float Seconds)
{
	if (Seconds <= 0.0f)
	{
		Splats.Reset();
		return;
	}
	for (FDreamLensSplat& S : Splats)
	{
		const float Shown = S.GetShown();
		// (From what shows now: the fade starts over from here, as thick as it was.)
		S.Amount = Shown;
		S.FadeFrom = S.Age;
		S.Life = FMath::Min(S.Life, S.Age + Seconds);
	}
}

void UDreamLensSplashSubsystem::Advance(float DeltaTime, float Temperature, float Wetness)
{
	const FDreamSkyLensSplash& Style = *GetStyle();
	const float Step = FMath::Max(DeltaTime, 0.0f);
	const float Washing = 1.0f + FMath::Max(Style.RainWashes, 0.0f) * FMath::Clamp(Wetness, 0.0f, 1.0f);
	for (FDreamLensSplat& S : Splats)
	{
		if (S.Kind == EDreamLensSplash::Water)
		{
			S.Age += Step;
			// (Running down, slower as it dries and thins.)
			S.Where.Y += Step * DreamSkyLensSplash::RunSpeed * (S.Radius / DreamSkyLensSplash::BaseRadius) * (1.0f - FMath::Clamp(S.Age / S.Life, 0.0f, 1.0f));
			continue;
		}
		S.Age += Step * Washing;
		if (S.Kind == EDreamLensSplash::Snow && Temperature > Style.MeltsAbove)
		{
			S.Melting += Step;
			if (S.Melting >= FMath::Max(Style.SnowMeltSeconds, 0.1f))
			{
				// Melted: water where the snow was, as thick as it still showed.
				S.Amount = 0.8f * S.GetShown();
				S.Kind = EDreamLensSplash::Water;
				S.Age = 0.0f;
				S.Life = DreamSkyLensSplash::LifeOf(Style, EDreamLensSplash::Water) * Random.FRandRange(0.7f, 1.3f);
				S.FadeFrom = S.Life * DreamSkyLensSplash::WaterHoldShare;
			}
		}
	}
	Splats.RemoveAll([](const FDreamLensSplat& S) { return S.Age >= S.Life || S.Where.Y > 1.3f; });
}

void UDreamLensSplashSubsystem::Update(UDreamWorldSubsystem& Clock, float DeltaTime)
{
	if (Splats.Num() == 0)
	{
		return;
	}
	const FDreamWorldEnvironment& Env = Clock.GetEnvironment();
	const UDreamSkySubsystem* Sky = GetWorld() ? GetWorld()->GetSubsystem<UDreamSkySubsystem>() : nullptr;
	Advance(DeltaTime, Env.bActive ? Env.Temperature : 15.0f, Sky ? Sky->GetScreenWetness() : 0.0f);
}

static FAutoConsoleCommandWithWorldAndArgs GDreamSkySplashCommand(
	TEXT("DreamSky.Splash"),
	TEXT("Splashes the lens: DreamSky.Splash water|mud|snow [x 0..1] [y 0..1] [size] [count] (by default round the middle, size 1, 6 splats)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDreamLensSplashSubsystem* Splashes = World ? World->GetSubsystem<UDreamLensSplashSubsystem>() : nullptr;
		if (!Splashes || Args.Num() < 1)
		{
			return;
		}
		const FString Kind = Args[0].ToLower();
		const EDreamLensSplash What = Kind == TEXT("mud") ? EDreamLensSplash::Mud : (Kind == TEXT("snow") ? EDreamLensSplash::Snow : EDreamLensSplash::Water);
		auto Num = [&Args](int32 Index, float Default) { return Args.IsValidIndex(Index) ? FCString::Atof(*Args[Index]) : Default; };
		Splashes->Splash(What, FVector2D(Num(1, 0.5f), Num(2, 0.5f)), Num(3, 1.0f), FMath::RoundToInt(Num(4, 6.0f)));
	}));

static FAutoConsoleCommandWithWorldAndArgs GDreamSkySplashClearCommand(
	TEXT("DreamSky.Splash.Clear"),
	TEXT("Wipes the lens: DreamSky.Splash.Clear [seconds] (0 = at once)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDreamLensSplashSubsystem* Splashes = World ? World->GetSubsystem<UDreamLensSplashSubsystem>() : nullptr)
		{
			Splashes->ClearLens(Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.0f);
		}
	}));
