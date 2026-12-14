// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterSpindrift.h"
#include "DreamWaterBody.h"
#include "DreamWaterLanding.h"
#include "DreamWaterSurface.h"
#include "DreamWorldSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace DreamWater::Spindrift
{
	static TAutoConsoleVariable<int32> Enabled(TEXT("DreamWater.Spindrift"), 1,
		TEXT("Wind-stripped crest spray. Requires DreamWater.Spray and local wind on the water surface."));

	FFlight Flight(FVector2f Air, FVector3f Launch, float Seconds, float Response)
	{
		const FVector3f Terminal(Air, -980.f * Response);
		const float Decay = FMath::Exp(-Seconds / Response);
		const FVector3f Relative = Launch - Terminal;
		return { Terminal * Seconds + Relative * (Response * (1.f - Decay)), Terminal + Relative * Decay };
	}

	float Envelope(float Age)
	{
		return FMath::SmoothStep(0.f, .053f, Age) * (1.f - FMath::SmoothStep(.23f, Lifetime, Age));
	}

	// Cameras only bound the search. Birth positions live on a jittered, water-relative
	// lattice, so moving or rotating a view never drags existing plumes with it.
	using FWindows = TArray<FVector2D, TInlineAllocator<4>>;
	static void Gather(const ADreamWaterSurface& Water, FWindows& Windows)
	{
		auto Add = [&](FVector Eye, FRotator Rotation)
		{
			if (Eye.ContainsNaN() || Rotation.ContainsNaN()
				|| Water.SurfaceMesh->GetBounds().GetBox().ComputeSquaredDistanceToPoint(Eye) > FMath::Square(5600.)) { return; }
			const FVector2D At(Eye - Water.GetActorLocation() + Rotation.Vector() * 1330.);
			Windows.AddUnique(FVector2D(FMath::GridSnap(At.X, 610.), FMath::GridSnap(At.Y, 610.)));
		};
		const UWorld* World = Water.GetWorld();
		const UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
		if (Game)
		{
			for (const ULocalPlayer* Player : Game->GetLocalPlayers())
			{
				const APlayerController* Controller = Player ? Player->GetPlayerController(World) : nullptr;
				if (!Controller) { continue; }
				FVector Eye;
				FRotator Rotation;
				Controller->GetPlayerViewPoint(Eye, Rotation);
				Add(Eye, Rotation);
				if (Windows.Num() >= 4) { break; }
			}
		}
		if (Windows.IsEmpty())
		{
			const auto* Clock = UDreamWorldSubsystem::Get(&Water);
			if (Clock && Clock->HasViewLocation()) { Add(Clock->GetViewLocation(), Clock->GetViewRotation()); }
		}
	}
}

void FDreamWaterSpindrift::Reset()
{
	Jets.Reset();
	Previous.Reset();
	Residual = 0.;
	Batch = LaunchCount = 0;
}

bool FDreamWaterSpindrift::Advance(double Now)
{
	const double Dt = Previous.IsSet() ? Now - Previous.GetValue() : 0.;
	Previous = Now;
	if (Dt == 0.) { return false; }
	if (Dt < 0. || Dt >= DreamWater::Spindrift::Lifetime)
	{
		Reset();
		Previous = Now;
		return false;
	}
	for (FDreamWaterSheet& Jet : Jets) { Jet.Crest.Age += float(Dt); }
	Jets.RemoveAll([](const FDreamWaterSheet& Jet) { return Jet.Crest.Age >= DreamWater::Spindrift::Lifetime; });
	// Never replay missed emissions at a single crest after a hitch.
	Residual += Dt * 12.;
	if (Residual < 1.) { return false; }
	const uint32 Steps = uint32(Residual);
	Residual -= Steps;
	Batch += Steps;
	return Jets.Num() < Limit;
}

bool FDreamWaterSpindrift::Launch(const ADreamWaterSurface& Water, FVector At, FVector2f Air, float Seed)
{
	using DreamWater::Landing::Variate;
	if (Jets.Num() >= Limit || Air.ContainsNaN()) { return false; }
	const float Speed = Air.Size();
	const float Power = FMath::SmoothStep(810.f, 1520.f, Speed);
	if (Power < .09f + .58f * Variate(Seed, 9)) { return false; }

	// A rising water level or a fast gust over a flat patch cannot eject spray.
	// Bracket a local high point across the wind, then align with its rendered triangle.
	const FVector2f Direction = Air / Speed;
	const FVector Step = FVector(FVector2D(Direction), 0.) * 116.;
	const float Centre = Water.BackgroundWave(At).X;
	if (Centre < 2.4f) { return false; }
	const float A = Water.BackgroundWave(At - Step).X, B = Water.BackgroundWave(At + Step).X;
	const float Relief = Centre - .5f * (A + B);
	if (Relief < 1.05f || Centre < FMath::Max(A, B)) { return false; }
	At += Step * (.25f * (B - A) / Relief);
	const FVector Anchor = Water.GetActorLocation();
	const FVector3f Local(At - Anchor);
	for (const FDreamWaterSheet& Jet : Jets)
	{
		if (Jet.Crest.Age < .43f && FVector3f::DistSquared2D(Jet.Foot, Local) < FMath::Square(335.f)) { return false; }
	}
	FVector2D Flow;
	double Base, Edge;
	if (!Water.QueryRestSurface(At, Base, Flow, Edge) || Edge < 190.) { return false; }
	const double Level = Base + Water.WaterBody->GetLevelOffset();
	At.Z = Water.WaterBody->bMoveOwner ? Level : Base;
	At.Z = Level + Water.RenderedOffset(At);
	FDreamWaterHydroSample H;
	FDreamWaterSample Surface;
	if (!Water.QueryHydro(At, H) || H.DistanceToBank < 190.f || At.Z - H.BottomHeight < 40.
		|| At.Z < H.RestHeight + 1. || !Water.SampleHullWater(At, nullptr, Surface)
		|| Surface.bLoadBearing || Surface.IceThickness > .05f) { return false; }

	const float Curl = FMath::SmoothStep(.8f, 8.4f, Relief);
	FDreamWaterSheet& Jet = Jets.AddDefaulted_GetRef();
	Jet.Foot = FVector3f(At - Anchor);
	Jet.Air = Direction * FMath::Min(2400.f, Speed);
	Jet.Crest.Out = Direction;
	Jet.Crest.Forward = FVector2f(-Direction.Y, Direction.X);
	Jet.Crest.Seed = Seed;
	Jet.Crest.Speed = 201.f + 96.f * Power + 96.f * Curl;
	Jet.Crest.Size = 21.f + 22.f * Curl + 20.f * Variate(Seed, 2);
	Jet.Intensity = Power * (.48f + .52f * Curl);
	Jet.DistanceToBank = H.DistanceToBank;
	++LaunchCount;
	return true;
}

void FDreamWaterSpindrift::Append(const ADreamWaterSurface& Water, TArray<FDreamWaterSheet>& Sheets, float Gain)
{
	using namespace DreamWater::Spindrift;
	using DreamWater::Landing::Variate;
	if (Enabled.GetValueOnGameThread() == 0) { Reset(); return; }
	if (Advance(Water.GetWaveTime()))
	{
		FWindows Windows;
		Gather(Water, Windows);
		int32 Born = 0;
		// Round-robin the same search budget across split-screen players. With a single
		// view the coprime stride traverses all 49 cells once, in a different order each batch.
		const uint32 Views = uint32(Windows.Num());
		for (uint32 I = 0; Views && I < 49u && Born < 3 && Jets.Num() < Limit; ++I)
		{
			const int32 View = int32((Batch + I) % Views);
			const uint32 Cell = (Batch * 29u + (I / Views) * 17u) % 49u;
			const FVector2D P = Windows[View] + FVector2D(double(Cell % 7u) - 3., double(Cell / 7u) - 3.) * 610.;
			const float Seed = Variate(float(Batch & 65535u) / 65536.f, int32(GetTypeHash(P) & 0x7fffffffu));
			const FVector2D Jitter = FVector2D(Variate(Seed, 0) - .5f, Variate(Seed, 1) - .5f) * 605.;
			const FVector At = Water.GetActorLocation() + FVector(P + Jitter, 0.);
			const FVector Air = Water.SampleSurfaceWind(At);
			if (Launch(Water, At, FVector2f(float(Air.X), float(Air.Y)), Seed)) { ++Born; }
		}
	}
	// Keep the existing 64 wake / shore slots intact. The flight budget is independent.
	Sheets.Reserve(Sheets.Num() + Jets.Num());
	for (const FDreamWaterSheet& Jet : Jets)
	{
		FDreamWaterSheet& Out = Sheets.Add_GetRef(Jet);
		Out.Intensity = FMath::Min(1.12f, Gain * Out.Intensity) * Envelope(Out.Crest.Age);
	}
}
