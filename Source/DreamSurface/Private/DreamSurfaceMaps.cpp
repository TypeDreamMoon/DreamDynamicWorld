// Copyright DreamMoon. All Rights Reserved.

#include "DreamSurfaceMaps.h"
#include "DreamWorldQuality.h"
#include "DreamSurfaceMapRenderer.h"
#include "DreamSurfaceMask.h"
#include "DreamSurfaceRoofCapture.h"
#include "DreamSurfaceModule.h"
#include "DreamSurfaceSettings.h"
#include "DreamSurfaceSubsystem.h"

#include "DreamWeatherChannels.h"
#include "DreamWeatherSettings.h"
#include "DreamWeatherShelter.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWeatherZone.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldSubsystem.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "RHI.h"
#include "UObject/UObjectIterator.h"

namespace DreamSurface::Maps
{
	static TAutoConsoleVariable<int32> CVarIntegrateEveryFrame(
		TEXT("DreamSurface.IntegrateEveryFrame"), 0,
		TEXT("1: integrate the surface maps' whole memory on every update, all at once (to measure what an integration costs);")
		TEXT(" 2: integrate again and again, a slice a frame as an integration goes (to measure a frame's share of it)."),
		ECVF_Default);

	static TAutoConsoleVariable<int32> CVarDispersionSamples(
		TEXT("DreamSurface.Dispersion.Samples"), 7,
		TEXT("How many samples of the spectrum ice and glass with dispersion read where the view through them is split (MF_DreamDispersion, MF_DreamGlassRain's Glass Dispersion): 3 (red, green, blue), 5 or 7 (a rainbow). Set by the quality level (r.DreamWorld.Quality: 3, 3, 5, 7, 7)."),
		ECVF_Scalability);

	static TAutoConsoleVariable<int32> CVarZoneCache(
		TEXT("DreamSurface.ZoneCache"), 1,
		TEXT("1: the integral works the shape of a zone that stands still out once per texel; 0: at every step (the same result, to measure)."),
		ECVF_Default);

	/** Float4s per zone record (DreamSurfaceMap.usf's DSM_ZONE_FLOAT4S). */
	constexpr int32 ZoneFloat4s = 5;

	/** Whether hail falls in some whole step, or a zone pulls the hail up (its record's fifth float4, z: the hail it sets). */
	bool AnyHail(const FDreamSurfaceMapSteps& Steps, const TArray<FVector4f>& Zones, int32 NumZones)
	{
		for (int32 i = 3; i < Steps.Steps.Num(); i += FDreamSurfaceMapSteps::FloatsPerStep)
		{
			if (Steps.Steps[i].X > 0.0f)
			{
				return true;
			}
		}
		for (int32 z = 0; z < NumZones; ++z)
		{
			const int32 Record = z * ZoneFloat4s + 4;
			if (Zones.IsValidIndex(Record) && Zones[Record].Z > 0.0f)
			{
				return true;
			}
		}
		return false;
	}

	/** The box (min x, y, max x, y) every water body's area lies in over the blocks of the floods (two float4 a body). */
	FVector4f FloodBounds(const TArray<FVector4f>& Floods)
	{
		FVector4f Box(1.0e30f, 1.0e30f, -1.0e30f, -1.0e30f);
		for (int32 i = 0; i + 1 < Floods.Num(); i += 2)
		{
			const FVector4f& A = Floods[i];
			const FVector4f& B = Floods[i + 1];
			if (B.X == -2.f && i + 3 < Floods.Num()) { i += 2; continue; } // A drain never enlarges the wet bounds.
			if (B.X < 0.f) { continue; } // Padding in a shorter step.
			const float EX = FMath::Abs(A.Z) * B.X + FMath::Abs(A.W) * B.Y;
			const float EY = FMath::Abs(A.W) * B.X + FMath::Abs(A.Z) * B.Y;
			Box = FVector4f(FMath::Min(Box.X, A.X - EX), FMath::Min(Box.Y, A.Y - EY), FMath::Max(Box.Z, A.X + EX), FMath::Max(Box.W, A.Y + EY));
		}
		return Box;
	}

	/**
	 * The zones (of the first eight) whose footprint stands where it does now at every whole step -- the integral works
	 * their shape at a texel out once (DreamSurfaceMap.usf's StaticZones): bit i for zone i.
	 */
	uint32 StaticZones(const TArray<FVector4f>& Zones, int32 NumZones, const TArray<FVector4f>& Tracks, int32 NumSteps)
	{
		uint32 Bits = 0;
		for (int32 z = 0; z < FMath::Min(NumZones, 8); ++z)
		{
			const int32 Record = z * ZoneFloat4s;
			if (!Zones.IsValidIndex(Record) || Tracks.Num() < (z + 1) * NumSteps)
			{
				continue;
			}
			bool bStill = true;
			for (int32 k = 0; k < NumSteps && bStill; ++k)
			{
				const FVector4f& Track = Tracks[z * NumSteps + k];
				bStill = Track.X == Zones[Record].X && Track.Y == Zones[Record].Y;
			}
			Bits |= bStill ? (1u << z) : 0u;
		}
		return Bits;
	}

	/**
	 * Where the integral steps the hail's part (DreamSurfaceMap.usf's HailWork): bit 31 everywhere -- hail in a whole step,
	 * or a hail zone that moves (StillBits does not have it) or is past the first eight --; bit z where still hail zone z
	 * reaches. 0: no hail anywhere.
	 */
	uint32 HailWork(const FDreamSurfaceMapSteps& Steps, const TArray<FVector4f>& Zones, int32 NumZones, uint32 StillBits)
	{
		uint32 Bits = 0;
		for (int32 i = 3; i < Steps.Steps.Num(); i += FDreamSurfaceMapSteps::FloatsPerStep)
		{
			if (Steps.Steps[i].X > 0.0f)
			{
				Bits |= 0x80000000u;
				break;
			}
		}
		for (int32 z = 0; z < NumZones; ++z)
		{
			const int32 Record = z * ZoneFloat4s + 4;
			if (Zones.IsValidIndex(Record) && Zones[Record].Z > 0.0f)
			{
				Bits |= (z < 8 && (StillBits & (1u << z)) != 0u) ? (1u << z) : 0x80000000u;
			}
		}
		return Bits;
	}

	/** Whether a water body is muddy in some block of the floods (only a muddy flood leaves silt). */
	bool AnyMuddyFlood(const TArray<FVector4f>& Floods)
	{
		for (int32 i = 1; i < Floods.Num(); i += 2)
		{
			if (Floods[i].W > 0.0f)
			{
				return true;
			}
		}
		return false;
	}

	/** Loads a map's render target and makes it something a compute pass can write. */
	/**
	 * The state maps sized for the surfaces' quality level (UDreamWorldQuality, r.DreamSurface.Quality) as the world
	 * starts: half their authored size at low and medium, three quarters at high, as authored above. Only then -- a level
	 * changed while the game runs takes effect at the next load: resizing would drop what the maps have gathered (the
	 * wetness, the snow) and show as a jump. A game's world only (the editor's assets are left as authored).
	 */
	void SizeForQuality(UTextureRenderTarget2D* RT, EPixelFormat Format)
	{
		static TMap<TWeakObjectPtr<UTextureRenderTarget2D>, FIntPoint> Authored;
		if (!RT)
		{
			return;
		}
		const FIntPoint* Known = Authored.Find(RT);
		const FIntPoint Size = Known ? *Known : Authored.Add(RT, FIntPoint(RT->SizeX, RT->SizeY));
		const int32 Level = UDreamWorldQuality::GetLevel(EDreamWorldQualityGroup::Surface);
		const float Scale = Level <= 1 ? 0.5f : (Level == 2 ? 0.75f : 1.0f);
		const FIntPoint Want(FMath::Max(16, FMath::RoundToInt(Size.X * Scale)), FMath::Max(16, FMath::RoundToInt(Size.Y * Scale)));
		if (RT->SizeX != Want.X || RT->SizeY != Want.Y)
		{
			UE_LOG(LogDreamSurface, Display, TEXT("Surface map %s: %dx%d for quality level %d"), *RT->GetName(), Want.X, Want.Y, Level);
			RT->InitCustomFormat(Want.X, Want.Y, Format, true);
			RT->UpdateResourceImmediate(false);
		}
	}

	UTextureRenderTarget2D* LoadTarget(const FSoftObjectPath& Path, EPixelFormat Format)
	{
		UTextureRenderTarget2D* RT = Cast<UTextureRenderTarget2D>(Path.TryLoad());
		if (RT && (!RT->bSupportsUAV || RT->GetFormat() != Format))
		{
			RT->bSupportsUAV = true;
			RT->InitCustomFormat(FMath::Max(16, RT->SizeX), FMath::Max(16, RT->SizeY), Format, true);
			RT->UpdateResourceImmediate(false);
		}
		return RT;
	}

	/**
	 * The zones of a world as the surface map reads them (DreamSurfaceMap.usf), in the order the weather applies them.
	 * Override zones only, as the weather map takes them.
	 *   Records  five float4 each: the weather map's three (footprint and coverage, darkness, precipitation, strength),
	 *            then the snow ratio, temperature offset, dust and wind, then the fog, the freezing rain, the hail and the
	 *            sleet (below -9999: not set); then the polygons' points.
	 *            The footprint and strength are those at the start of the step in progress, as a query takes them.
	 *   Tracks   NumSteps float4 per zone, oldest step first: where its footprint's centre stood (xy) and how strong it
	 *            was (z) at the start of each whole step. A zone that moves (a storm drifting across) or fades has its
	 *            weather where it was then, as a query does (UDreamWeatherZoneComponent::GetWeightAtTime): taking it
	 *            where it is now for every step laid a storm's whole memory of snow under wherever it had just got to.
	 * Both depend on the steps only, not on the moment within one: a zone moving along changes nothing until a step goes by.
	 */
	struct FZoneSet
	{
		TArray<FVector4f> Records;
		TArray<FVector4f> Tracks;
		int32 Num = 0;
	};

	FZoneSet GatherZones(const UWorld* World, int32 MaxZones, int64 FirstStep, int32 NumSteps, double StepSeconds)
	{
		using C = FDreamWeatherChannels;
		TArray<const UDreamWeatherZoneComponent*> Zones;
		for (TObjectIterator<UDreamWeatherZoneComponent> It; It; ++It)
		{
			const UDreamWeatherZoneComponent* Zone = *It;
			if (Zone && Zone->GetWorld() == World && Zone->IsRegistered() && Zone->bDrawIntoWeatherMap && Zone->Blend == EDreamWeatherBlend::Override && Zone->Weight > 0.0f)
			{
				Zones.Add(Zone);
			}
		}
		Zones.StableSort([](const UDreamWeatherZoneComponent& A, const UDreamWeatherZoneComponent& B)
		{
			const int32 PA = A.GetWeatherInfluencePriority();
			const int32 PB = B.GetWeatherInfluencePriority();
			return PA != PB ? PA < PB : A.GetWeatherInfluenceStableId() < B.GetWeatherInfluenceStableId();
		});
		// Too many: keep the highest priorities, which are last.
		if (Zones.Num() > MaxZones)
		{
			Zones.RemoveAt(0, Zones.Num() - MaxZones);
		}
		FZoneSet Set;
		Set.Num = Zones.Num();
		const double Current = double(FirstStep + NumSteps) * StepSeconds;   // the start of the step in progress
		TArray<FVector4f> PolygonPoints;
		for (const UDreamWeatherZoneComponent* Zone : Zones)
		{
			auto Value = [Zone](int32 Channel, float Unset)
			{
				float V;
				return Zone->GetChannelValue(Channel, V) ? V : Unset;
			};
			FVector4f Z0, Z1;
			Zone->MakeFootprintRecord(Current, Z0, Z1, PolygonPoints);
			Set.Records.Add(Z0);
			Set.Records.Add(Z1);
			Set.Records.Add(FVector4f(Value(C::CloudCoverage, -1.0f), Value(C::CloudDarkness, -1.0f), Value(C::Precipitation, -1.0f), Zone->GetStrengthAt(Current)));
			Set.Records.Add(FVector4f(Value(C::SnowRatio, -1.0e4f), Value(C::Temperature, -1.0e4f), Value(C::Dust, -1.0e4f), Value(C::Wind, -1.0e4f)));
			Set.Records.Add(FVector4f(Value(C::Fog, -1.0e4f), Value(C::FreezingRain, -1.0e4f), Value(C::Hail, -1.0e4f), Value(C::Sleet, -1.0e4f)));
			for (int32 k = 0; k < NumSteps; ++k)
			{
				const double At = double(FirstStep + k) * StepSeconds;
				const FVector Center = Zone->GetFootprintCenterAt(At);
				Set.Tracks.Add(FVector4f(float(Center.X), float(Center.Y), Zone->GetStrengthAt(At), 0.0f));
			}
		}
		UDreamWeatherZoneComponent::AppendPolygonPoints(Set.Records, DreamSurface::Maps::ZoneFloat4s, PolygonPoints);
		return Set;
	}

	/** Minus the centre (add a world position), 1 / extent, 1 when live: what a material needs to find its texel. */
	FLinearColor Placement(const FVector2D& Center, float Extent, bool bLive)
	{
		return bLive ? FLinearColor(float(-Center.X), float(-Center.Y), 1.0f / FMath::Max(Extent, 1.0f), 1.0f) : FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	}
}

FDreamSurfaceMaps::FDreamSurfaceMaps()
	: Renderer(MakeShared<FDreamSurfaceMapRenderer, ESPMode::ThreadSafe>())
{
}

FDreamSurfaceMaps::~FDreamSurfaceMaps() = default;

bool FDreamSurfaceMaps::RememberSnowPrint(const FVector& Location, float Radius, float Strength, const FVector2f& Sole,
	const FDreamSurfaceState& State, double WorldSeconds, bool bDeferred)
{
	SnowPrints.AdvanceTo(WorldSeconds, UDreamSurfaceSettings::Get()->SnowPrintBudget);
	const bool bStored = SnowPrints.Remember(Location, Radius, Strength, Sole, State.Snow);
	// Even a frame full of ripples cannot consume the snow archive's capacity for new contacts.
	bDeferredSnow |= bDeferred && bStored;
	return bStored;
}

void FDreamSurfaceMaps::ShiftSnowPrints(const FVector& Delta)
{
	if (Delta.ContainsNaN() || Delta.IsZero())
	{
		return;
	}
	SnowPrints.ShiftSnowPrints(Delta);
	// All texels are map-relative. Translating both centres and the snap origin keeps the same physical
	// texels underfoot, even for sub-texel offsets, with no new disturbances or loss of transient water.
	TrailGridOrigin += FVector2D(Delta);
	if (TrailCenter.X < 1.0e29)
	{
		TrailCenter += FVector2D(Delta);
	}
}

void FDreamSurfaceMaps::ClearSnowPrints()
{
	SnowPrints.Clear();
	bDeferredSnow = false;
	bHadSnowPrints = false;
	LastSnowSync = -1.0e30;
	// The next pass clears just R before pressing any new steps. Settling water and its waves keep running.
	bClearPrints = true;
}

void FDreamSurfaceMaps::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(Near.Target);
	Collector.AddReferencedObject(Far.Target);
	Collector.AddReferencedObject(Near.IceTarget);
	Collector.AddReferencedObject(Far.IceTarget);
	Collector.AddReferencedObject(Near.HailTarget);
	Collector.AddReferencedObject(Far.HailTarget);
	Collector.AddReferencedObject(Cover);
	Collector.AddReferencedObject(Mask);
	Collector.AddReferencedObject(Trails);
}

uint32 FDreamSurfaceMaps::GetDrawCount() const
{
	return Renderer ? Renderer->GetDrawCount() : 0;
}

uint32 FDreamSurfaceMaps::GetIntegrateCount() const
{
	return Renderer ? Renderer->GetIntegrateCount() : 0;
}

bool FDreamSurfaceMaps::Resolve(bool bGameWorld)
{
	if (Near.Target && Far.Target && Near.IceTarget && Far.IceTarget && Near.HailTarget && Far.HailTarget && Cover && Mask && Trails)
	{
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (Now - LastResolve < 5.0)
	{
		return false;
	}
	LastResolve = Now;
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	using namespace DreamSurface::Maps;
	Near.Target = LoadTarget(S->NearMapTexture, PF_FloatRGBA);
	Far.Target = LoadTarget(S->FarMapTexture, PF_FloatRGBA);
	Near.IceTarget = LoadTarget(S->NearIceMapTexture, PF_FloatRGBA);
	Far.IceTarget = LoadTarget(S->FarIceMapTexture, PF_FloatRGBA);
	Near.HailTarget = LoadTarget(S->NearHailMapTexture, PF_FloatRGBA);
	Far.HailTarget = LoadTarget(S->FarHailMapTexture, PF_FloatRGBA);
	Cover = LoadTarget(S->CoverMapTexture, PF_A32B32G32R32F);
	Mask = LoadTarget(S->MaskMapTexture, PF_FloatRGBA);
	Trails = LoadTarget(S->TrailMapTexture, PF_FloatRGBA);
	if (bGameWorld)
	{
		SizeForQuality(Near.Target, PF_FloatRGBA);
		SizeForQuality(Far.Target, PF_FloatRGBA);
		SizeForQuality(Near.IceTarget, PF_FloatRGBA);
		SizeForQuality(Far.IceTarget, PF_FloatRGBA);
		SizeForQuality(Near.HailTarget, PF_FloatRGBA);
		SizeForQuality(Far.HailTarget, PF_FloatRGBA);
	}
	if (!Near.Target || !Far.Target || !Near.IceTarget || !Far.IceTarget || !Near.HailTarget || !Far.HailTarget || !Cover)
	{
		UE_LOG(LogDreamSurface, Warning, TEXT("Surface maps missing (run the DreamDynamicWorld Setup): near %s, far %s, ice %s, hail %s, cover %s"),
			Near.Target ? TEXT("ok") : TEXT("missing"), Far.Target ? TEXT("ok") : TEXT("missing"),
			Near.IceTarget && Far.IceTarget ? TEXT("ok") : TEXT("missing"), Near.HailTarget && Far.HailTarget ? TEXT("ok") : TEXT("missing"),
			Cover ? TEXT("ok") : TEXT("missing"));
	}
	return Near.Target && Far.Target && Near.IceTarget && Far.IceTarget && Near.HailTarget && Far.HailTarget && Cover && Mask && Trails;
}

void FDreamSurfaceMaps::ForgetDrawn()
{
	Near.bLive = false;
	Far.bLive = false;
	Near.SliceCount = 0;
	Far.SliceCount = 0;
	CoverCenter = FVector2D(1.0e30, 1.0e30);
	CoverExtent = 0.0f;
	LastCoverDraw = -1.0e30;
	TrailCenter = FVector2D(1.0e30, 1.0e30);
	LastTrailDraw = -1.0e30;
}

void FDreamSurfaceMaps::Stop(UDreamWorldSubsystem* Clock)
{
	Near.bLive = false;
	Far.bLive = false;
	Near.Step = TNumericLimits<int64>::Min();
	Far.Step = TNumericLimits<int64>::Min();
	Near.SliceCount = 0;
	Far.SliceCount = 0;
	if (Clock)
	{
		using namespace DreamSurface::Names;
		const FLinearColor Off(0.0f, 0.0f, 0.0f, 0.0f);
		Clock->SetVectorParameter(MPC_SurfaceNear, Off);
		Clock->SetVectorParameter(MPC_SurfaceFar, Off);
		Clock->SetVectorParameter(MPC_SurfaceView, Off);
		Clock->SetVectorParameter(MPC_SurfaceViewIce, Off);
		Clock->SetVectorParameter(MPC_SurfaceViewHail, Off);
		Clock->SetVectorParameter(MPC_SurfaceTrails, Off);
	}
}

void FDreamSurfaceMaps::Update(UDreamSurfaceSubsystem& Surface, UDreamWorldSubsystem& Clock, UDreamWeatherSubsystem& Weather)
{
	using namespace DreamSurface::Names;
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	SnowPrints.AdvanceTo(Clock.GetWorldSeconds(), S->SnowPrintBudget);
	SnowPrints.UpdateWeather(Surface);
	// Beyond both maps the land takes the region's state: the weather with no zone, no lee and no water body over it, as
	// the far map has it away from the zones (the view's own state would carry a zone or a flood at the camera out to
	// the horizon).
	const FDreamSurfaceState& Region = Surface.GetRegionState();
	Clock.SetVectorParameter(MPC_SurfaceView, FLinearColor(Region.ToVector()));
	Clock.SetVectorParameter(MPC_SurfaceViewIce, FLinearColor(Region.ToIceVector()));
	// (w: whether the maps may hold hail or silt -- 1 until the steps and the zones below say otherwise.)
	FVector4f RegionHail = Region.ToHailVector();
	RegionHail.W = 1.0f;
	Clock.SetVectorParameter(MPC_SurfaceViewHail, FLinearColor(RegionHail));
	Clock.SetVectorParameter(MPC_SurfaceParams, FLinearColor(S->MaxSnowDepth, UDreamWeatherSettings::Get()->RoofClearance, S->CoverSoftness, S->PuddleScale));
	// The samples of the spectrum dispersion reads (3, 5 or 7).
	const int32 Wanted = DreamSurface::Maps::CVarDispersionSamples.GetValueOnGameThread();
	const int32 Samples = Wanted >= 7 ? 7 : (Wanted >= 5 ? 5 : 3);
	Clock.SetVectorParameter(MPC_SurfaceOptics, FLinearColor(float(Samples), 0.0f, 0.0f, 0.0f));

	UWorld* World = Surface.GetWorld();
	// The state, cover and trail maps all use SM5 compute shaders.
	// Lower feature levels still have the per-view values set above.
	const bool bCanRender = S->bSurfaceMaps && FApp::CanEverRender() && !GUsingNullRHI && !IsRunningDedicatedServer()
		&& World && World->Scene && World->GetFeatureLevel() >= ERHIFeatureLevel::SM5 && GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM5;
	bool bRedrawAll = false;
	if (bCanRender && !Writer.Acquire(World, bRedrawAll))
	{
		// Another world has the shared maps (play in editor): leave them, and where this world's materials look, alone.
		return;
	}
	if (bRedrawAll)
	{
		ForgetDrawn();
	}
	if (!bCanRender || !Resolve(Surface.GetWorld() && Surface.GetWorld()->IsGameWorld()))
	{
		Clock.SetVectorParameter(MPC_SurfaceNear, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
		Clock.SetVectorParameter(MPC_SurfaceFar, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
		return;
	}

	const double Now = FPlatformTime::Seconds();
	// The zones at the starts of the steps the maps integrate: they change when a step goes by (which integrates anyway)
	// or a zone is changed, not as a zone moves along within a step.
	const FDreamSurfaceMapSteps& Steps = Surface.GetMapSteps();
	const int32 NumSteps = Steps.Steps.Num() / FDreamSurfaceMapSteps::FloatsPerStep;
	DreamSurface::Maps::FZoneSet Zones = DreamSurface::Maps::GatherZones(World, FMath::Max(1, UDreamWeatherSettings::Get()->MaxMapZones),
		Steps.Step - NumSteps, NumSteps, UDreamSurfaceSubsystem::StepSeconds());
	const bool bZonesChanged = Zones.Records != LastZones || Zones.Tracks != LastZoneTracks || bIntegrateRequested
		|| DreamSurface::Maps::CVarIntegrateEveryFrame.GetValueOnGameThread() == 1;
	LastZones = MoveTemp(Zones.Records);
	LastZoneTracks = MoveTemp(Zones.Tracks);
	LastNumZones = Zones.Num;
	bIntegrateRequested = false;
	// No hail in any step of the memory or zone and no muddy water body in any: the maps hold no hail and no silt, and the
	// materials need not read them (DSM_HailLikely).
	const bool bHailOrSilt = Steps.PartialKinds.X > 0.0f || DreamSurface::Maps::AnyHail(Steps, LastZones, LastNumZones)
		|| DreamSurface::Maps::AnyMuddyFlood(Steps.Floods);
	RegionHail.W = bHailOrSilt ? 1.0f : 0.0f;
	Clock.SetVectorParameter(MPC_SurfaceViewHail, FLinearColor(RegionHail));

	// The near map moves in eighths of its size (each move integrates it afresh), the far one with the weather map.
	const FVector View2D = Clock.HasFocusLocation() ? Clock.GetFocusLocation() : FVector::ZeroVector;
	const float NearExtent = FMath::Max(1000.0f, S->NearMapExtent);
	const double Snap = NearExtent / 8.0;
	const FVector2D NearCenter(FMath::GridSnap(View2D.X, Snap), FMath::GridSnap(View2D.Y, Snap));
	const float FarExtent = FMath::Max(NearExtent, UDreamWeatherSettings::Get()->WeatherMapExtent);
	const double FarTexel = FarExtent / FMath::Max(1, Far.Target->SizeX);
	const FVector2D FarCenter(FMath::GridSnap(View2D.X, FarTexel * 8.0), FMath::GridSnap(View2D.Y, FarTexel * 8.0));

	// A draw of a state map the render thread could not do (it says so a frame or so later, nothing waits on it) left the
	// map, and the step start its slices and updates go on from, holding what was drawn before, wherever that was: it
	// integrates afresh at once (whole, not a slice a frame), and until a draw of it is done the materials do not read it.
	auto StateFailed = [this](int32 Slot, FMap& Map)
	{
		const uint32 Drawn = Renderer->GetStateDrawnSerial(Slot);
		const uint32 Failed = Renderer->GetStateFailedSerial(Slot);
		if (Failed > Drawn && Failed != Map.FailureSeen)
		{
			Map.FailureSeen = Failed;
			Map.bLive = false;
			Map.SliceCount = 0;
			Map.bOwesIntegrate = false;
		}
		return Failed > Drawn;
	};
	const bool bNearFailed = StateFailed(0, Near);
	const bool bFarFailed = StateFailed(1, Far);

	// A step going by integrates both maps: the far one a frame after the near one, so no frame pays for both (unless
	// every update integrates, to measure what that costs).
	const bool bNearIntegrated = DrawState(0, Near, NearCenter, NearExtent, bZonesChanged, true, Surface, Weather, Now);
	DrawState(1, Far, FarCenter, FarExtent, bZonesChanged, !bNearIntegrated || DreamSurface::Maps::CVarIntegrateEveryFrame.GetValueOnGameThread() == 1,
		Surface, Weather, Now);
	// The materials read the cover and the mask where the near map lies, so they are drawn there, not where it is going:
	// it moves (and takes a new width) only with the last slice of its integration, and these in the same frame.
	// A draw the render thread could not do (it says so a frame or so later, nothing waits on it) left them holding what
	// was drawn before, wherever that was: they are drawn again at once, and until one is drawn the materials do not read
	// the near maps (the far map and the view's state stand in), rather than read the cover and the mask in the wrong place.
	const uint32 CoverDrawn = Renderer->GetCoverDrawnSerial();
	const uint32 CoverFailed = Renderer->GetCoverFailedSerial();
	const bool bCoverFailed = CoverFailed > CoverDrawn;
	if (bCoverFailed && CoverFailed != CoverFailureSeen)
	{
		CoverFailureSeen = CoverFailed;
		CoverCenter = FVector2D(1.0e30, 1.0e30);
		CoverExtent = 0.0f;
		LastCoverDraw = -1.0e30;
	}
	if (Near.bLive)
	{
		DrawCover(Clock, Near.Center, Near.Extent, Now);
	}
	// (Drawn, or being drawn, where the near map lies: a draw the game thread could not hand over leaves it elsewhere.)
	const bool bCoverHere = !bCoverFailed && CoverCenter == Near.Center && CoverExtent == Near.Extent;

	using namespace DreamSurface::Maps;
	DrawTrails(Surface, Clock, Weather.GetViewSample(), Now, Near.bLive && Near.SliceCount == 0 && !bNearFailed);
	Clock.SetVectorParameter(MPC_SurfaceTrails, Placement(TrailCenter, UDreamSurfaceSettings::Get()->TrailExtent, TrailCenter.X < 1.0e29));
	Clock.SetVectorParameter(MPC_SurfaceNear, Placement(Near.Center, Near.Extent, Near.bLive && bCoverHere && !bNearFailed));
	Clock.SetVectorParameter(MPC_SurfaceFar, Placement(Far.Center, Far.Extent, Far.bLive && !bFarFailed));
}

bool FDreamSurfaceMaps::DrawState(int32 Slot, FMap& Map, const FVector2D& Center, float Extent, bool bForce, bool bMayIntegrate, UDreamSurfaceSubsystem& Surface,
	UDreamWeatherSubsystem& Weather, double Now)
{
	const FDreamSurfaceMapSteps& Steps = Surface.GetMapSteps();
	const int32 Every = DreamSurface::Maps::CVarIntegrateEveryFrame.GetValueOnGameThread();
	const bool bIntegrate = bForce || Map.bOwesIntegrate || !Map.bLive || Steps.Step != Map.Step || Center != Map.Center || Extent != Map.Extent;

	// An integration goes over the whole memory at every texel (some two hundred steps): done in one frame, that frame
	// stands out. So a live map integrates a slice of the steps a frame (IntegrateSlices), every texel going on from
	// where the slice before left it in the step start, while the map goes on showing what it showed; the last slice
	// writes the map, and the map moves (if it moved) with it. A step going by, the map moving on or the zones changing
	// midway starts it over.
	const int32 Slices = FMath::Clamp(UDreamSurfaceSettings::Get()->IntegrateSlices, 1, 16);
	const int32 WholeSteps = Steps.Steps.Num() / FDreamSurfaceMapSteps::FloatsPerStep;
	if (Slices > 1 && Map.bLive && Every != 1 && WholeSteps >= Slices && (bIntegrate || Map.SliceCount > 0))
	{
		const bool bStale = Map.SliceCount > 0 && (Map.SliceStep != Steps.Step || Map.SliceCenter != Center || Map.SliceExtent != Extent || bForce);
		if (Map.SliceCount == 0 || bStale)
		{
			if (!bMayIntegrate)
			{
				// (Another map slices in this frame: start on the next.)
				Map.bOwesIntegrate = true;
				return false;
			}
			Map.SliceCount = Slices;
			Map.SliceNext = 0;
			Map.SliceStep = Steps.Step;
			Map.SliceCenter = Center;
			Map.SliceExtent = Extent;
		}
		if (!bMayIntegrate)
		{
			return false;
		}
		const int32 Begin = WholeSteps * Map.SliceNext / Map.SliceCount;
		const int32 End = WholeSteps * (Map.SliceNext + 1) / Map.SliceCount;
		if (!EnqueueState(Slot, Map, Map.SliceCenter, Map.SliceExtent, true, Begin, End, Surface))
		{
			return false;
		}
		if (++Map.SliceNext == Map.SliceCount)
		{
			// The last slice wrote the map: it shows the new integral (where the map now stands).
			Map.SliceCount = 0;
			Map.bOwesIntegrate = Every == 2;
			Map.Center = Map.SliceCenter;
			Map.Extent = Map.SliceExtent;
			Map.Step = Map.SliceStep;
			Map.LastDraw = Now;
		}
		return true;
	}

	if (!bIntegrate && Now - Map.LastDraw < UDreamSurfaceSettings::Get()->MapInterval)
	{
		return false;
	}
	// Not this frame (another map integrates in it): a map that stays where it is keeps what it shows a frame longer --
	// the step in progress over the last step's start would be a step out -- and integrates on the next.
	if (bIntegrate && !bMayIntegrate && Map.bLive && Center == Map.Center && Extent == Map.Extent)
	{
		Map.bOwesIntegrate = true;
		return false;
	}
	if (!EnqueueState(Slot, Map, Center, Extent, bIntegrate, 0, 0, Surface))
	{
		return false;
	}
	if (bIntegrate)
	{
		// A whole integration wrote the step start: an integration spread over frames that was under way is done with
		// (its slices left would go on from that, counting their steps twice).
		Map.SliceCount = 0;
	}
	Map.bOwesIntegrate = false;
	Map.Center = Center;
	Map.Extent = Extent;
	Map.Step = Steps.Step;
	Map.LastDraw = Now;
	Map.bLive = true;
	return bIntegrate;
}

bool FDreamSurfaceMaps::EnqueueState(int32 Slot, FMap& Map, const FVector2D& Center, float Extent, bool bIntegrate, int32 StepBegin, int32 StepEnd,
	UDreamSurfaceSubsystem& Surface)
{
	const FDreamSurfaceMapSteps& Steps = Surface.GetMapSteps();
	FDreamSurfaceMapRenderer::FStateArgs Args;
	Args.Target = Map.Target->GameThread_GetRenderTargetResource();
	Args.IceTarget = Map.IceTarget ? Map.IceTarget->GameThread_GetRenderTargetResource() : nullptr;
	Args.HailTarget = Map.HailTarget ? Map.HailTarget->GameThread_GetRenderTargetResource() : nullptr;
	if (!Args.Target || !Args.IceTarget || !Args.HailTarget)
	{
		return false;
	}
	Args.Center = FVector2f(Center);
	Args.Extent = Extent;
	Args.bIntegrate = bIntegrate;
	// (A slice of the whole steps: the map written only by the one that reaches the last.)
	Args.StepBegin = StepBegin;
	Args.StepEnd = StepEnd;
	if (bIntegrate)
	{
		Args.Steps = Steps.Steps;
	}
	Args.StepHours = float(UDreamSurfaceSubsystem::StepSeconds() / 3600.0);
	Args.PartialWeather = Steps.PartialWeather;
	Args.PartialChannels = Steps.PartialChannels;
	Args.PartialAir = Steps.PartialAir;
	Args.PartialKinds = Steps.PartialKinds;
	Args.AirLapse = Steps.AirLapse;
	Args.PartialHours = Steps.PartialHours;
	const FDreamSurfaceRates& Rates = UDreamSurfaceSettings::Get()->Rates;
	Args.Rates[0] = Rates.R0();
	Args.Rates[1] = Rates.R1();
	Args.Rates[2] = Rates.R2();
	Args.Rates[3] = Rates.R3();
	Args.Rates[4] = Rates.R4();
	Args.Rates[5] = Rates.R5();
	Args.PrecipitationGate = FVector2f(UDreamWeatherSettings::Get()->PrecipitationCloudCover);
	// The wind where the surface lies, from the wind's runtime terrain map (UDreamSurfaceSubsystem::DriveAt asks the CPU's).
	UWorld* World = Surface.GetWorld();
	const UDreamWindSubsystem* Wind = World && UDreamSurfaceSettings::Get()->bWindDrift ? World->GetSubsystem<UDreamWindSubsystem>() : nullptr;
	if (Wind)
	{
		const FDreamWindFrameData& Frame = Wind->GetFrameData();
		auto Resource = [](const TWeakObjectPtr<UTextureRenderTarget2D>& Texture) { return Texture.IsValid() ? Texture->GameThread_GetRenderTargetResource() : nullptr; };
		Args.WindL1Near = Frame.L1Near;
		Args.WindL1Far = Frame.L1Far;
		Args.WindL1Params = Frame.L1Params;
		Args.WindL1NearDerived = Resource(Frame.L1NearDerived);
		Args.WindL1FarDerived = Resource(Frame.L1FarDerived);
		Args.WindL1NearHeight = Resource(Frame.L1NearHeight);
		Args.WindL1FarHeight = Resource(Frame.L1FarHeight);
	}
	Args.Zones = LastZones;
	Args.NumZones = LastNumZones;
	// The floods over the steps (the whole steps' only when integrating: the shader reads the last block either way).
	const int32 BlockFloats = Steps.NumFloodBodies * 2;
	const int32 WholeSteps = Steps.Steps.Num() / FDreamSurfaceMapSteps::FloatsPerStep;
	if (BlockFloats > 0 && Steps.Floods.Num() == (WholeSteps + 1) * BlockFloats)
	{
		Args.NumFloodBodies = Steps.NumFloodBodies;
		if (bIntegrate)
		{
			Args.Floods = Steps.Floods;
		}
		else
		{
			// Only the step in progress counts: put it where the shader looks for it (block NumSteps = 0).
			Args.Floods.Append(Steps.Floods.GetData() + WholeSteps * BlockFloats, BlockFloats);
		}
		// (Every block, so the integral and the step in progress see the same box; a texel's margin round it.)
		const float Margin = 2.0f * Extent / FMath::Max(1, Map.Target ? Map.Target->SizeX : 1);
		const FVector4f Box = DreamSurface::Maps::FloodBounds(Steps.Floods);
		Args.FloodBounds = FVector4f(Box.X - Margin, Box.Y - Margin, Box.Z + Margin, Box.W + Margin);
	}
	Args.StaticZones = DreamSurface::Maps::CVarZoneCache.GetValueOnGameThread() != 0
		? DreamSurface::Maps::StaticZones(LastZones, LastNumZones, LastZoneTracks, WholeSteps) : 0u;
	Args.HailWork = DreamSurface::Maps::HailWork(Steps, LastZones, LastNumZones, Args.StaticZones);
	if (bIntegrate)
	{
		Args.ZoneTracks = LastZoneTracks;
	}
	Args.Serial = ++Map.Serial;
	Args.bFailForTest = Map.FailsForTest > 0;
	Map.FailsForTest = FMath::Max(Map.FailsForTest - 1, 0);
	Renderer->EnqueueState(Slot, MoveTemp(Args));
	return true;
}

void FDreamSurfaceMaps::DrawCover(UDreamWorldSubsystem& Clock, const FVector2D& Center, float Extent, double Now)
{
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	// A roof capture that captured again redraws the cover at once.
	int32 RoofCaptures = 0;
	for (TObjectIterator<UDreamSurfaceRoofCaptureComponent> It; It; ++It)
	{
		if (It->GetWorld() == Clock.GetWorld())
		{
			RoofCaptures += It->GetCaptureCount();
		}
	}
	if (RoofCaptures == LastRoofCaptures && Center == CoverCenter && Extent == CoverExtent && Now - LastCoverDraw < S->CoverInterval)
	{
		return;
	}
	FDreamSurfaceMapRenderer::FCoverArgs Args;
	Args.Target = CoverFailsOnGameThread > 0 ? nullptr : Cover->GameThread_GetRenderTargetResource();
	if (!Args.Target)
	{
		// Not drawn: whatever asked for it (a roof captured again, the interval gone by, the map moving) still does.
		CoverFailsOnGameThread = FMath::Max(CoverFailsOnGameThread - 1, 0);
		return;
	}
	LastRoofCaptures = RoofCaptures;
	Args.Serial = ++CoverSerial;
	Args.bFailForTest = CoverFailsOnRenderThread > 0;
	CoverFailsOnRenderThread = FMath::Max(CoverFailsOnRenderThread - 1, 0);
	Args.Center = FVector2f(Center);
	Args.Extent = Extent;
	Args.LowRadius = UDreamSurfaceSettings::Get()->LowRadius;

	// The wind's baked level heights: the level's top surfaces (roofs, and the ground's lows for the puddles).
	UWorld* World = Clock.GetWorld();
	const UDreamWindSubsystem* Wind = World && UDreamWeatherSettings::Get()->bUseWindTerrainHeights ? World->GetSubsystem<UDreamWindSubsystem>() : nullptr;
	if (Wind)
	{
		const FDreamWindFrameData& Frame = Wind->GetFrameData();
		UTextureRenderTarget2D* Terrain = Frame.TerrainTexture.Get();
		if (Terrain && Frame.T1.X > 0.5f)
		{
			Args.Terrain = Terrain->GameThread_GetRenderTargetResource();
			Args.TerrainParams[0] = Frame.T0;
			Args.TerrainParams[1] = Frame.T1;
			Args.TerrainParams[2] = Frame.T2;
		}
		// The runtime terrain map's heights where it runs: the level as it stands now, roofs that moved included.
		UTextureRenderTarget2D* RuntimeHeight = Frame.L1NearHeight.Get();
		if (RuntimeHeight && Frame.L1Near.W > 0.5f)
		{
			Args.L1Height = RuntimeHeight->GameThread_GetRenderTargetResource();
			Args.L1Level = Frame.L1Near;
		}
	}

	// Shelter boxes in reach of the map.
	const FBox2D Reach(FVector2D(Center) - FVector2D(Extent), FVector2D(Center) + FVector2D(Extent));
	for (TObjectIterator<UDreamWeatherShelterComponent> It; It; ++It)
	{
		const UDreamWeatherShelterComponent* Box = *It;
		if (!Box || Box->GetWorld() != World || !Box->IsRegistered())
		{
			continue;
		}
		const FTransform& T = Box->GetComponentTransform();
		const FVector C = T.GetLocation();
		const float Radius = float(FVector2D(Box->Extent.X, Box->Extent.Y).Size()) + Box->FadeDistance;
		if (!Reach.ExpandBy(Radius).IsInside(FVector2D(C)))
		{
			continue;
		}
		const float Yaw = FMath::DegreesToRadians(float(T.Rotator().Yaw));
		Args.Shelters.Add(FVector4f(float(C.X), float(C.Y), FMath::Cos(Yaw), FMath::Sin(Yaw)));
		Args.Shelters.Add(FVector4f(float(Box->Extent.X), float(Box->Extent.Y), float(C.Z + Box->Extent.Z), Box->FadeDistance));
		Args.Shelters.Add(FVector4f(Box->Strength, 0.0f, 0.0f, 0.0f));
	}
	// Roof captures in reach (up to four, the nearest), and the mask brushes.
	TArray<const UDreamSurfaceRoofCaptureComponent*> Roofs;
	for (TObjectIterator<UDreamSurfaceRoofCaptureComponent> It; It; ++It)
	{
		const UDreamSurfaceRoofCaptureComponent* Roof = *It;
		if (Roof && Roof->GetWorld() == World && Roof->IsRegistered() && Roof->GetCaptureTarget() && Roof->GetCaptureCount() > 0
			&& Reach.ExpandBy(Roof->GetCaptureSize()).IsInside(FVector2D(Roof->GetComponentLocation())))
		{
			Roofs.Add(Roof);
		}
	}
	Roofs.Sort([&Center](const UDreamSurfaceRoofCaptureComponent& A, const UDreamSurfaceRoofCaptureComponent& B)
	{
		return FVector2D::DistSquared(FVector2D(A.GetComponentLocation()), Center) < FVector2D::DistSquared(FVector2D(B.GetComponentLocation()), Center);
	});
	for (const UDreamSurfaceRoofCaptureComponent* Roof : Roofs)
	{
		if (Args.RoofTargets.Num() >= 4)
		{
			break;
		}
		const FVector C = Roof->GetComponentLocation();
		const float Yaw = FMath::DegreesToRadians(float(Roof->GetComponentRotation().Yaw));
		Args.RoofTargets.Add(Roof->GetCaptureTarget()->GameThread_GetRenderTargetResource());
		Args.Roofs.Add(FVector4f(float(C.X), float(C.Y), FMath::Cos(Yaw), FMath::Sin(Yaw)));
		Args.Roofs.Add(FVector4f(float(Roof->Extent.X), float(Roof->Extent.Y), float(Roof->GetCaptureZ()), float(Roof->GetCaptureSize())));
		Args.Roofs.Add(FVector4f(Roof->Strength, float(Roof->Extent.Z * 2.0 + 10.0), 0.0f, 0.0f));
	}
	for (TObjectIterator<UDreamSurfaceMaskComponent> It; It; ++It)
	{
		const UDreamSurfaceMaskComponent* Brush = *It;
		if (Brush && Brush->GetWorld() == World && Brush->IsRegistered()
			&& Reach.ExpandBy(FMath::Max(Brush->Extent.X, Brush->Extent.Y) * 1.5 + Brush->FadeDistance).IsInside(FVector2D(Brush->GetComponentLocation())))
		{
			Brush->MakeMapRecord(Args.Masks);
		}
	}
	Args.MaskTarget = Mask->GameThread_GetRenderTargetResource();
	Renderer->EnqueueCover(MoveTemp(Args));
	CoverCenter = Center;
	CoverExtent = Extent;
	LastCoverDraw = Now;
}

void FDreamSurfaceMaps::DrawTrails(UDreamSurfaceSubsystem& Surface, UDreamWorldSubsystem& Clock, const FDreamWeatherSample& View, double Now, bool bValidGround)
{
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	const bool bPrints = Surface.GetPendingStamps().Num() > 0;
	if (bPrints)
	{
		WavesUntil = Now + 3.0 * double(FMath::Max(S->WaveSeconds, S->FlowBackSeconds));
	}
	// The map moves in eighths of its size. Restore an entering strip immediately, even on a paused clock.
	const float Extent = FMath::Max(500.0f, S->TrailExtent);
	const double Snap = Extent / 8.0;
	const FVector At = Clock.HasFocusLocation() ? Clock.GetFocusLocation() : FVector::ZeroVector;
	const FVector2D Relative = FVector2D(At) - TrailGridOrigin;
	const FVector2D Center = TrailGridOrigin + FVector2D(FMath::GridSnap(Relative.X, Snap), FMath::GridSnap(Relative.Y, Snap));
	const FIntPoint Resolution(Trails->SizeX, Trails->SizeY);
	const double WorldSeconds = Clock.GetWorldSeconds();
	const bool bFirst = TrailCenter.X > 1.0e29;
	const bool bReset = bFirst || WorldSeconds < LastTrailWorldSeconds || LastTrailExtent != Extent || LastTrailResolution != Resolution;
	// Age the visible snow with the very same site samples as a return trip. In particular, a camera under
	// a roof cannot protect tracks outside it. Keep a sub-percent step in normalised wind and snowfall,
	// and settle both sides of a moving strip to the same time. No full-window replay on a paused clock.
	const bool bRemembered = S->SnowPrintBudget > 0 && SnowPrints.Num() > 0;
	const double Step = UDreamSurfaceSubsystem::StepSeconds();
	const double MaxRate = 1.0 / FMath::Max(0.01f, S->PrintFillHours) + 1.0 / FMath::Max(0.01f, S->PrintWindHours)
		+ 1.0 / FMath::Max(0.01f, S->PrintFadeHours);
	const double Interval = S->bKeepSnowPrintsUntilThaw ? Step : FMath::Min(Step, 36.0 / MaxRate);
	const bool bDue = WorldSeconds > LastSnowSync && (WorldSeconds - LastSnowSync >= Interval || Center != TrailCenter);
	const bool bRefreshSnow = bDeferredSnow || (bRemembered && (bDue || bReset || bClearPrints))
		|| (bHadSnowPrints && !bRemembered && S->SnowPrintBudget > 0);
	if (!bReset && !bClearPrints && !bRefreshSnow && Center == TrailCenter && !bPrints && Now >= WavesUntil && Now - LastTrailDraw < S->MapInterval)
	{
		return;
	}
	FDreamSurfaceMapRenderer::FTrailArgs Args;
	Args.Target = Trails->GameThread_GetRenderTargetResource();
	if (!Args.Target)
	{
		return;
	}
	// A print fills with new snow, blows away with the wind and settles; the stirred water calms in real seconds.
	const double GameHours = bFirst ? 0.0 : FMath::Clamp((WorldSeconds - LastTrailWorldSeconds) / 3600.0, 0.0, 48.0);
	const double RealSeconds = bFirst ? 0.0 : FMath::Clamp(Now - LastTrailDraw, 0.0, 10.0);
	const double FillRate = View.SnowHere / FMath::Max(0.01f, S->PrintFillHours) + View.Wind / FMath::Max(0.01f, S->PrintWindHours)
		+ 1.0 / FMath::Max(0.01f, S->PrintFadeHours);
	// Subtract in double, then send centimetres relative to this map. No large float positions in TrailsCS.
	Args.PreviousCenter = bReset ? FVector2f::ZeroVector : FVector2f(TrailCenter - Center);
	Args.Extent = Extent;
	Args.PrintKeep = bClearPrints ? 0.0f : float(FMath::Exp(-GameHours * FillRate));
	// A zero keep replaces the positive layer from the local archive. Dust and active water remain live.
	Args.SnowKeep = (bRefreshSnow || bClearPrints) ? 0.0f : (bRemembered || S->bKeepSnowPrintsUntilThaw ? 1.0f : Args.PrintKeep);
	// Only compare seasons in a ready ground map. A relocation on a frozen clock changes no weather.
	// Integration can span several frames after a time jump. Wait for its final slice, even if time
	// has stopped again by then, so a half-built map never clears the tracks.
	if (bReset)
	{
		LastCoverCheckSeconds = WorldSeconds;
	}
	if (bValidGround && Near.Target && Near.Extent > 0.0f && WorldSeconds > LastCoverCheckSeconds)
	{
		const FVector2D UV = (Center - Near.Center) / double(Near.Extent) + FVector2D(0.5);
		Args.Ground = Near.Target->GameThread_GetRenderTargetResource();
		Args.GroundAtTrail = FVector4f(float(UV.X), float(UV.Y), 1.0f / Near.Extent, 1.0f);
		LastCoverCheckSeconds = WorldSeconds;
	}
	Args.RippleKeep = float(FMath::Exp(-RealSeconds / FMath::Max(0.05f, S->RippleSeconds)));
	// The water's surface: one step of the wave equation over the real time gone by (no further than half a texel's
	// reach, where it stays stable: a long frame slows the waves rather than blowing them up).
	const double Texel = Extent / FMath::Max(1, Trails->SizeX);
	const double Reach = FMath::Min(double(S->WaveSpeed) * RealSeconds / Texel, 0.7);
	Args.WaveStep = float(Reach * Reach);
	Args.WaveKeep = float(FMath::Exp(-RealSeconds / FMath::Max(0.05f, S->WaveSeconds)));
	Args.WaveSettle = float(FMath::Exp(-RealSeconds / FMath::Max(0.05f, S->FlowBackSeconds)));
	Args.bReset = bReset;
	// A queued contact can wait across a weather jump. During a full replay the archive already
	// includes its current pressure (possibly zero). Do not stamp the original pressure over it.
	// An empty archive can mean every pending contact expired before this world's first draw.
	const bool bUseArchivedSnow = S->SnowPrintBudget > 0 && (bRefreshSnow || bReset || !bRemembered);
	Args.Stamps = Surface.TakePendingStamps(&Center, bUseArchivedSnow);
	Args.NumStamps = uint32(Args.Stamps.Num() / 2);
	Args.ReplayGrid = SnowPrints.AppendReplay(Center, Extent, (bReset || bRefreshSnow) ? nullptr : &TrailCenter,
		[&Surface](const FVector& Position, double Time) { return Surface.DriveAt(Position, Time); }, Args.Stamps, &Surface);
	Renderer->EnqueueTrails(MoveTemp(Args));
	bHadSnowPrints = SnowPrints.Num() > 0;
	if (bRefreshSnow || !bHadSnowPrints)
	{
		LastSnowSync = WorldSeconds;
	}
	bDeferredSnow = false;
	bClearPrints = false;
	LastTrailExtent = Extent;
	LastTrailResolution = Resolution;
	TrailCenter = Center;
	LastTrailDraw = Now;
	LastTrailWorldSeconds = WorldSeconds;
}
