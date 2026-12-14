// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterCoast.h"
#include "DreamWaterStats.h"
#include "Async/ParallelFor.h"
#include "DreamWaterBody.h"
#include "DreamWaterCoastRuntime.h"
#include "DreamWaterSurface.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "PixelFormat.h"
#include "RHI.h"
#include "TextureResource.h"
#include "UObject/Package.h"

namespace DreamWater::Coast
{
	static bool Enabled(const UDreamWaterCoastComponent& S)
	{
		return S.bOcean || S.bLakeIce || S.bLocalWind || !S.Shore.IsEmpty() || !S.Pools.IsEmpty();
	}

	static FProfile ProfileAt(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface, FVector Position)
	{
		const FTransform& Transform = Surface.GetActorTransform();
		const FVector2D Local(Transform.InverseTransformPosition(Position));
		float Depth = Safe(Surface.WaterBody->Depth, 0.f, 50000.f);
		if (S.Shore.IsEmpty() && !Surface.BedGrid.Depths.IsEmpty()) { Surface.BedGrid.Sample(Local, Depth); }
		return Profile(S, Transform, Local, Depth);
	}

	// The authored bed is stationary in receiver space. Tides, displaced sand
	// and the short breaking waves remain per-frame inputs at a confluence.
	float ProfileOffset(const UDreamWaterCoastComponent& S, const ADreamWaterSurface& Surface, FVector Position)
	{
		if (S.Shore.IsEmpty() && S.Pools.IsEmpty()) { return 0.f; }
		float BaseDepth = Surface.WaterBody->Depth;
		if (!Surface.BedGrid.Depths.IsEmpty())
		{
			const FVector2D Local(Surface.GetActorTransform().InverseTransformPosition(Position));
			Surface.BedGrid.Sample(Local, BaseDepth);
		}
		return BaseDepth + ProfileAt(S, Surface, Position).Height;
	}

	static FFloat16Color Half(const FLinearColor& V)
	{
		return FFloat16Color(FLinearColor(Safe(V.R, -65000.f, 65000.f), Safe(V.G, -65000.f, 65000.f),
			Safe(V.B, -65000.f, 65000.f), Safe(V.A, -65000.f, 65000.f)));
	}
}

void FDreamWaterCoastRuntime::Pack(const UDreamWaterCoastComponent& S)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, CoastPack);
	using namespace DreamWater::Coast;
	const ADreamWaterSurface* Surface = Cast<ADreamWaterSurface>(S.GetOwner());
	const float FilmGain = Surface ? Safe(Surface->Foam, 0.f, 3.f) : 1.f;
	// Disjoint ranges write the bed, response, skin, film, wind and wave bands.
	// No worker touches the owner or the resource. Publish runs after the join.
	const auto PackCell = [this, FilmGain](int32 I)
	{
		const FCell& C = Cells[I];
		Pixel(0, I) = Half(BedAt(C));
		Pixel(1, I) = Half(ResponseAt(C));
		// A negative foam channel disables the optical film without suppressing a physical impact.
		Pixel(2, I) = Half(FLinearColor(C.Ice, C.Snow, FilmGain > 0.f ? C.Foam : -1.f, Unit(C.Sediment)));
		// The sheet already carries the aerated film. Only the exposed bed holds
		// deposited bubbles. Painting foam under water doubles its visibility.
		const float Exposed = 1.f - Ease(-2.1f, 3.6f, C.Previous + C.Depth - C.Sand);
		Pixel(3, I) = Half(FLinearColor(C.Wet, Unit(C.Foam * FilmGain) * Exposed, C.Sand, C.Puddle));
		Pixel(4, I) = Half(WindAt(C));
		if (Ocean.A > 0.f) { Pixel(6, I) = Half(C.Sea.Gains() * WindSeaGain); }
	};
	const int32 Batches = FMath::Clamp(Count / 2048, 1, 12);
	auto PackBatch = [this, Batches, &PackCell](int32 Batch)
	{
		const int32 End = (Batch + 1) * Count / Batches;
		for (int32 I = Batch * Count / Batches; I < End; ++I) { PackCell(I); }
	};
	if (Batches == 1) { PackBatch(0); }
	else { ParallelFor(TEXT("DreamWater.Coast.Pack"), Batches, 1, PackBatch); }
	bDirty = false;
	bNew = false;
}

void UDreamWaterCoastComponent::Advance(float DeltaSeconds, float WaveSeconds, float Amplitude, FVector2D Heading, bool bFrozen)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, CoastAdvance);
	using namespace DreamWater::Coast;
	ADreamWaterSurface* Surface = Cast<ADreamWaterSurface>(GetOwner());
	// A signed lake bed owns its own swash history even in still weather.
	if (!Enabled(*this) && (!Surface || Surface->BedGrid.Depths.IsEmpty()))
	{
		if (Runtime)
		{
			Runtime.Reset();
			Field = nullptr;
		}
		return;
	}

	if (!Surface || !Surface->WaterBody || !Surface->GetRestGeometry() || !FMath::IsFinite(WaveSeconds)) { return; }
	if (!Runtime) { Runtime = MakeShared<FDreamWaterCoastRuntime>(); }
	FDreamWaterCoastRuntime& R = *Runtime;
	if (!Clock.IsValid())
	{
		if (UDreamWorldSubsystem* WorldClock = UDreamWorldSubsystem::Get(GetWorld()))
		{
			Clock = WorldClock;
			CaptureHandle = WorldClock->OnCaptureSnapshot.AddUObject(this, &UDreamWaterCoastComponent::CaptureHistory);
			RestoreHandle = WorldClock->OnApplySnapshot.AddUObject(this, &UDreamWaterCoastComponent::RestoreHistory);
		}
	}

	const float Dt = bFrozen ? 0.f : Safe(DeltaSeconds, 0.f, .5f);
	const float LastSea = R.SeaLevel + R.Ocean.B;
	const float PreviousTime = R.Seconds;
	R.Seconds = WaveSeconds;
	R.Amplitude = Safe(Amplitude, 0.f, 450.f);
	R.Heading = Heading.ContainsNaN() || Heading.IsNearlyZero() ? FVector2D(1., 0.) : Heading.GetSafeNormal();
	R.SetSea(*this, *Surface);
	const bool bChanged = R.Prepare(*this, *Surface);
	const float Solar = Clock.IsValid() ? Clock->GetCelestial().SunElevation : 90.f;
	R.Night = NightOverride >= 0.f ? Unit(NightOverride) : 1.f - Ease(-10.f, -.5f, Solar);
	const bool bLit = bOcean && bBioluminescence && R.Night > .0001f && GlowGain > 0.f;
	R.bDirty |= bChanged || bLit != R.bBayActive || (Dt == 0.f &&
		(!FMath::IsNearlyEqual(LastSea, R.SeaLevel + R.Ocean.B) || !FMath::IsNearlyEqual(PreviousTime, WaveSeconds)));
	R.bBayActive = bLit;

	double Elapsed = 0.;
	if (Clock.IsValid())
	{
		const double Now = Clock->GetWorldSeconds();
		if (R.LastClock >= 0. && Now >= R.LastClock) { Elapsed = FMath::Min(48., (Now - R.LastClock) / 3600.); }
		R.LastClock = Now;
	}
	if (bLakeIce && !bFrozen)
	{
		R.PendingHours += ClimateHoursPerSecond > 0.f ? Dt * Safe(ClimateHoursPerSecond, 0.f, 96.f) : float(Elapsed);
		if (R.PendingHours >= .01f)
		{
			float Air = 15.f, Snow = 0.f;
			if (const UDreamWeatherSubsystem* Weather = UDreamWeatherSubsystem::Get(GetWorld()); Weather && Weather->IsActive())
			{
				const FDreamWeatherSample W = Weather->SampleWeather(Surface->GetActorLocation() + FVector(R.Centre, 0.));
				Air = W.Temperature;
				Snow = W.Snow;
			}
			R.GrowIce(R.PendingHours, TemperatureOverride >= -100.f ? TemperatureOverride : Air, Snow);
			R.PendingHours = 0.f;
		}
	}

	R.UpdateWind(*this, *Surface, Dt);
	// Run the beach clock at a bounded fixed step. The continuous surface waves are still
	// evaluated at the exact frame time both by the material and by gameplay queries.
	R.Remainder += Dt;
	const int32 Steps = FMath::Min(8, int32(FMath::FloorToInt((R.Remainder + 1.e-7) / R.Step)));
	R.Remainder = FMath::Max(0., R.Remainder - Steps * double(R.Step));
	if (Steps == 0 && !R.bDirty) { return; }
	if (Steps == 0)
	{
		R.UpdateShore(*this, 0.f, WaveSeconds);
	}
	else
	{
		for (int32 I = 0; I < Steps; ++I)
		{
			const float T = WaveSeconds - float(R.Remainder) - (Steps - I - 1) * R.Step;
			R.UpdateShore(*this, R.Step, T);
			R.bNew = false;
		}
	}
	R.UpdateBay(*this, Steps * R.Step);
	if (!R.bDirty && !R.bBayActive && R.Foreshore.IsEmpty() && R.Pools.IsEmpty()) { return; }
	R.Pack(*this);
	Publish();
}

void UDreamWaterCoastComponent::AdvanceClimate(float Hours, float TemperatureC, float Snowfall)
{
	if (!bLakeIce || !FMath::IsFinite(Hours) || !FMath::IsFinite(TemperatureC) || Hours <= 0.f) { return; }
	if (!Runtime)
	{
		if (const ADreamWaterSurface* OwnerSurface = Cast<ADreamWaterSurface>(GetOwner()))
		{
			Advance(0.f, OwnerSurface->GetWaveTime(), OwnerSurface->WaveHeight, FVector2D(1., 0.), true);
		}
	}
	if (Runtime)
	{
		for (float Left = FMath::Min(Hours, 720.f); Left > .00001f; Left -= 48.f)
		{
			Runtime->GrowIce(FMath::Min(48.f, Left), TemperatureC, Snowfall);
		}
		Runtime->Pack(*this);
		Publish();
	}
}

void UDreamWaterCoastComponent::ResetHistory()
{
	if (!Runtime) { return; }
	const float Seconds = Runtime->Seconds;
	const float Amplitude = Runtime->Amplitude;
	const FVector2D Heading = Runtime->Heading;
	Runtime.Reset();
	Advance(0.f, Seconds, Amplitude, Heading, true);
}

void UDreamWaterCoastComponent::OnUnregister()
{
	if (Clock.IsValid())
	{
		Clock->OnCaptureSnapshot.Remove(CaptureHandle);
		Clock->OnApplySnapshot.Remove(RestoreHandle);
	}
	Clock.Reset();
	CaptureHandle.Reset();
	RestoreHandle.Reset();
	Super::OnUnregister();
}

float UDreamWaterCoastComponent::GetPoolLevel(int32 PoolIndex) const
{
	if (Runtime && Runtime->Pools.IsValidIndex(PoolIndex)) { return Runtime->Pools[PoolIndex].Level; }
	return Pools.IsValidIndex(PoolIndex) ? Pools[PoolIndex].InitialLevel : 0.f;
}

float UDreamWaterCoastComponent::ShoreHeight(FVector Position) const
{
	const ADreamWaterSurface* Surface = Cast<ADreamWaterSurface>(GetOwner());
	if (!Surface || !Surface->WaterBody || Position.ContainsNaN()) { return 0.f; }
	const double At = Surface->GetActorLocation().Z - (Surface->WaterBody->bMoveOwner ? Surface->WaterBody->GetLevelOffset() : 0.f);
	return float(At) + DreamWater::Coast::ProfileAt(*this, *Surface, Position).Height;
}

float UDreamWaterCoastComponent::ShoreReflection(FVector Position) const
{
	const ADreamWaterSurface* Surface = Cast<ADreamWaterSurface>(GetOwner());
	if (!Surface || !Surface->WaterBody || Shore.IsEmpty() || Position.ContainsNaN()) { return .32f; }
	return DreamWater::Coast::ProfileAt(*this, *Surface, Position).Hardness;
}

float UDreamWaterCoastComponent::WaterLevelOffset(FVector Position) const
{
	if (!Runtime || !GetOwner() || Position.ContainsNaN()) { return 0.f; }
	if (Runtime->Pools.IsEmpty()) { return Runtime->Ocean.B; }
	const auto F = Runtime->Foot(FVector2D(Position - GetOwner()->GetActorLocation()));
	return Runtime->Ocean.B + F.Edge * Runtime->Read(F, 1).B;
}

float UDreamWaterCoastComponent::BedOffset(FVector Position) const
{
	const bool bProfile = !Shore.IsEmpty() || !Pools.IsEmpty();
	if ((!bProfile && (!Runtime || !Runtime->bGrid)) || Position.ContainsNaN()) { return 0.f; }
	const ADreamWaterSurface* Surface = Cast<ADreamWaterSurface>(GetOwner());
	if (!Surface || !Surface->WaterBody) { return 0.f; }
	float Offset = DreamWater::Coast::ProfileOffset(*this, *Surface, Position);
	if (Runtime)
	{
		const auto F = Runtime->Foot(FVector2D(Position - Surface->GetActorLocation()));
		if (F.Edge > 0.f) { Offset += F.Edge * Runtime->Read(F, 3).B; }
	}
	return Offset;
}

FVector2D UDreamWaterCoastComponent::ReturnFlow(FVector Position) const
{
	if (!Runtime || !GetOwner() || (Shore.IsEmpty() && Pools.IsEmpty() && !Runtime->bGrid) || Position.ContainsNaN()) { return FVector2D::ZeroVector; }
	const auto F = Runtime->Foot(FVector2D(Position - GetOwner()->GetActorLocation()));
	if (F.Edge <= 0.f) { return FVector2D::ZeroVector; }
	const FLinearColor V = Runtime->Read(F, 4);
	return FVector2D(V.B * F.Edge, V.A * F.Edge);
}

FVector2D UDreamWaterCoastComponent::SurfaceAir(FVector Position, float& OutWeight) const
{
	OutWeight = 0.f;
	if (!bLocalWind || !Runtime || !Runtime->bHasWind || !GetOwner() || Position.ContainsNaN()) { return FVector2D::ZeroVector; }
	const auto F = Runtime->Foot(FVector2D(Position - GetOwner()->GetActorLocation()));
	OutWeight = F.Edge;
	return FVector2D(Runtime->AirAt(F));
}

FDreamWaterCoastSample UDreamWaterCoastComponent::SampleCoast(FVector Position) const
{
	return SampleAt(Position, Runtime ? Runtime->Seconds : 0.f);
}

FDreamWaterCoastSample UDreamWaterCoastComponent::SampleAt(FVector Position, float WaveSeconds) const
{
	using namespace DreamWater::Coast;
	FDreamWaterCoastSample Out;
	if (!Runtime || !GetOwner() || Position.ContainsNaN() || !FMath::IsFinite(WaveSeconds)) { return Out; }
	const FDreamWaterCoastRuntime& R = *Runtime;
	const FVector2D P(Position - GetOwner()->GetActorLocation());
	const FFootprint F = R.Foot(P);
	const auto C = R.Evaluate(P, WaveSeconds, F);
	Out.LevelOffset = C.Level;
	Out.Swell = DreamWind::Hlsl::ToVector3f(C.Swell);
	Out.WaveFactor = C.WaveFactor;
	Out.IceThickness = C.Ice;
	Out.bLoadBearing = bLakeIce && C.Ice >= Safe(BearingThickness, 1.f, 1000.f);
	Out.Snow = C.Snow;
	Out.Foam = C.Foam;
	Out.SuspendedSand = C.SuspendedSand;
	if (F.Edge > 0.f)
	{
		const FLinearColor Bed = R.Read(F, 3) * F.Edge;
		Out.Wetness = Bed.R;
		Out.SandOffset = Bed.B;
		Out.Puddle = Bed.A;
		if (bLocalWind)
		{
			Out.Wind = FVector2D(R.AirAt(F));
			const FLinearColor Bands = R.Read(F, 6) * F.Edge;
			Out.WindSea = FVector4(Bands.R, Bands.G, Bands.B, Bands.A);
		}
		const int32 I = R.Closest(P);
		if (I != INDEX_NONE) { Out.HighWater = R.Cells[I].High; }
	}
	if (R.bBayActive)
	{
		const FVector2D UV = R.BayUV(P);
		const float Mask = DreamWind::Hlsl::DWW_BayMask(DreamWind::Hlsl::float2(float(UV.X), float(UV.Y)));
		if (Mask > 0.f)
		{
			const FLinearColor G = R.Read(FFootprint(UV, R.N), 5);
			const float Wave = DreamWind::Hlsl::DWW_LipMemory(C.Flash, G.B, C.WaterDepth, R.Read(F, 0).G);
			Out.Glow = R.Night * Mask * DreamWind::Hlsl::DWW_Activation(G.R, G.G, Wave);
		}
	}
	return Out;
}

void UDreamWaterCoastComponent::Publish()
{
	CSV_SCOPED_TIMING_STAT(DreamWater, CoastPublish);
	if (!Runtime || !FApp::CanEverRender() || GUsingNullRHI || !GetWorld() || GetWorld()->IsNetMode(NM_DedicatedServer)
		|| !UE::PixelFormat::HasCapabilities(PF_FloatRGBA, EPixelFormatCapabilities::Texture2D | EPixelFormatCapabilities::TextureSample))
	{
		return;
	}
	const int32 Width = Runtime->N;
	const int32 Height = Width * FDreamWaterCoastRuntime::PlaneCount;
	const uint32 Stride = Width * sizeof(FFloat16Color);
	if (!Field || Field->GetSizeX() != Width || Field->GetSizeY() != Height)
	{
		Field = UTexture2D::CreateTransient(Width, Height, PF_FloatRGBA,
			MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), TEXT("DreamWaterCoastAtlas")));
		if (!Field) { return; }
		Field->SRGB = false;
		Field->NeverStream = true;
		Field->AddressX = TA_Clamp;
		Field->AddressY = TA_Clamp;
		Field->Filter = TF_Bilinear;
		FTexture2DMipMap& Mip = Field->GetPlatformData()->Mips[0];
		void* Dest = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Dest, Runtime->Pixels.GetData(), Height * Stride);
		Mip.BulkData.Unlock();
		Field->UpdateResource();
	}
	else if (Field->GetResource())
	{
		// Planes 5 (bay) and 6 (directional wind waves) can be skipped only at the end of an upload.
		struct FCoastUpload
		{
			FUpdateTextureRegion2D Area;
			TArray<uint8> Bytes;
			FCoastUpload(int32 W, int32 H) : Area(0, 0, 0, 0, W, H) {}
		};
		const int32 Rows = Width * FDreamWaterCoastRuntime::UploadPlanes(bLocalWind, Runtime->bBayActive);
		FCoastUpload* Job = new FCoastUpload(Width, Rows);
		Job->Bytes.SetNumUninitialized(Rows * Stride);
		FMemory::Memcpy(Job->Bytes.GetData(), Runtime->Pixels.GetData(), Rows * Stride);
		Field->UpdateTextureRegions(0, 1, &Job->Area, Stride, sizeof(FFloat16Color), Job->Bytes.GetData(),
			[Job](uint8*, const FUpdateTextureRegion2D*) { delete Job; });
	}
	else { Runtime->bDirty = true; }
}

void UDreamWaterCoastComponent::Bind(UMaterialInstanceDynamic* Material) const
{
	if (!Material) { return; }
	const FName Mapping(TEXT("CoastMap"));
	if (!Field || !Runtime || !GetOwner())
	{
		Material->SetVectorParameterValue(Mapping, FLinearColor::Transparent);
		return;
	}
	const FDreamWaterCoastRuntime& R = *Runtime;
	const FVector2D Origin(GetOwner()->GetActorLocation());
	const FVector2D Centre = Origin + R.Centre;
	const FVector2D Bay = Origin + R.Bay;
	const float Gain = R.bBayActive ? R.Night * DreamWater::Coast::Safe(GlowGain, 0.f, 16.f) : 0.f;
	Material->SetTextureParameterValue(TEXT("CoastField"), Field);
	if (Material->K2_GetTextureParameterValue(TEXT("CoastField")) != Field)
	{
		Material->SetVectorParameterValue(Mapping, FLinearColor::Transparent);
		return;
	}
	Material->SetVectorParameterValue(Mapping, FLinearColor(float(Centre.X), float(Centre.Y), float(1. / R.Span.X), float(1. / R.Span.Y)));
	Material->SetVectorParameterValue(TEXT("Ocean"), R.Ocean);
	Material->SetVectorParameterValue(TEXT("CoastLook"), FLinearColor(float(Bay.X), float(Bay.Y), float(1. / R.BaySpan), Gain));
}
