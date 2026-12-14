// Copyright DreamMoon. All Rights Reserved.

#include "DreamSurfaceSubsystem.h"
#include "DreamPlantField.h"
#include "DreamSurfaceHlslShim.h"
#include "DreamSurfaceGroundLow.h"
#include "DreamSurfaceMaps.h"
#include "DreamSurfaceInteraction.h"
#include "DreamSurfaceMask.h"
#include "DreamSurfaceModule.h"
#include "DreamSurfaceSettings.h"

#include "DreamWeatherChannels.h"
#include "DreamWeatherSettings.h"
#include "DreamWaterHydro.h"
#include "DreamWaterSubsystem.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldSubsystem.h"
#include "DreamWindSubsystem.h"
#include "Engine/World.h"
#include "Misc/CoreDelegates.h"

namespace DreamSurface::Private
{
	DreamWind::Hlsl::float4 ToHlsl4(const FVector4f& V)
	{
		return DreamWind::Hlsl::float4(V.X, V.Y, V.Z, V.W);
	}

	/** The view moving less than this keeps its step's start state (the weather does not change over a few metres). */
	constexpr double ViewAnchorReach = 500.0;

	// A dry volume follows the wet records and takes two slots. A.xy and B.z in each slot
	// remain the centre, so origin rebasing also works for old steps kept by the snow archive.
	// The other nine floats are the three world axes divided by their half sizes. -1 is padding.
	constexpr float DrainMarker = -2.f;

	static void AppendDrains(const UDreamWaterSubsystem& Water, TArray<FVector4f>& Records)
	{
		const int32 Wet = Records.Num();
		if (!Wet) { return; }
		for (const auto& Entry : Water.GetDryVolumes())
		{
			const UDreamWaterDryVolumeComponent* V = Entry.Get();
			if (!V || !V->bDrainGround || !V->IsUsable()) { continue; }
			const FTransform& Frame = V->GetComponentTransform();
			const FVector At = Frame.GetLocation();
			const FVector Half = FBox(-V->Extent, V->Extent).TransformBy(Frame).GetExtent();
			bool bTouches = false;
			for (int32 I = 0; I + 1 < Wet; I += 2)
			{
				const FVector4f& A = Records[I];
				const FVector4f& B = Records[I + 1];
				if (At.Z - Half.Z >= B.Z) { continue; }
				const double DX = At.X - A.X, DY = At.Y - A.Y;
				if (FMath::Abs(DX * A.Z + DY * A.W) <= B.X + Half.X * FMath::Abs(A.Z) + Half.Y * FMath::Abs(A.W)
					&& FMath::Abs(DY * A.Z - DX * A.W) <= B.Y + Half.X * FMath::Abs(A.W) + Half.Y * FMath::Abs(A.Z))
				{
					bTouches = true;
					break;
				}
			}
			if (!bTouches) { continue; }
			const FVector Radius = V->Extent * Frame.GetScale3D().GetAbs();
			const FVector3f Centre(At);
			const FVector3f X(Frame.GetUnitAxis(EAxis::X) / Radius.X);
			const FVector3f Y(Frame.GetUnitAxis(EAxis::Y) / Radius.Y);
			const FVector3f Z(Frame.GetUnitAxis(EAxis::Z) / Radius.Z);
			Records.Emplace(Centre.X, Centre.Y, X.X, X.Y);
			Records.Emplace(DrainMarker, X.Z, Centre.Z, Y.X);
			Records.Emplace(Centre.X, Centre.Y, Y.Y, Y.Z);
			Records.Emplace(Z.X, Z.Y, Centre.Z, Z.Z);
		}
	}

	/**
	 * A state under the mask brushes' multipliers (wet, water, snow, dust): the glaze goes with the wet, the frost and the
	 * rime with the snow (white deposits a brush keeping the snow off keeps off too). The materials do the same (DSM_MaskIce).
	 */
	FDreamSurfaceState Masked(const FDreamSurfaceState& State, const FVector4f& Mask)
	{
		const FVector4f V = State.ToVector();
		const FVector4f C = State.ToIceVector();
		auto Unit = [](float X) { return FMath::Clamp(X, 0.0f, 1.0f); };
		// (The hail with the snow, a white cover a brush keeping the snow off keeps off too: DSM_HailShown. A flood and the
		// silt it leaves are no weather a brush keeps off.)
		return FDreamSurfaceState::FromVectors(FVector4f(Unit(V.X * Mask.X), Unit(V.Y * Mask.Y), Unit(V.Z * Mask.Z), Unit(V.W * Mask.W)),
			FVector4f(Unit(C.X * Mask.X), Unit(C.Y * Mask.Z), Unit(C.Z * Mask.Z), Unit(C.W)), FVector4f(Unit(State.Hail * Mask.Z), State.Flooded, State.Silt, 0.0f));
	}
}

UDreamSurfaceSubsystem* UDreamSurfaceSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDreamSurfaceSubsystem>() : nullptr;
}

uint32 UDreamSurfaceSubsystem::GetMapDrawCount() const
{
	return Maps.IsValid() ? Maps->GetDrawCount() : 0;
}

bool UDreamSurfaceSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Editor);
}

void UDreamSurfaceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ClockSubsystem = Collection.InitializeDependency<UDreamWorldSubsystem>();
	if (UDreamWeatherSubsystem* Weather = Collection.InitializeDependency<UDreamWeatherSubsystem>())
	{
		WeatherSubsystem = Weather;
		FrameHandle = Weather->OnWeatherFrame.AddUObject(this, &UDreamSurfaceSubsystem::OnWeatherFrame);
		StoppedHandle = Weather->OnWeatherStopped.AddWeakLambda(this, [this]()
		{
			ViewState = FDreamSurfaceState();
			RegionState = FDreamSurfaceState();
			ViewStep = TNumericLimits<int64>::Min();
			GroundStep = TNumericLimits<int64>::Min();
			if (Maps)
			{
				Maps->Stop(ClockSubsystem.Get());
			}
		});
	}
	Maps = MakeShared<FDreamSurfaceMaps>();
	OriginHandle = FCoreDelegates::PostWorldOriginOffset.AddUObject(this, &UDreamSurfaceSubsystem::OnOriginShift);
	Plants = MakeShared<FDreamPlantField>();
	if (UDreamWorldSubsystem* Clock = ClockSubsystem.Get())
	{
		PlantFrameHandle = Clock->OnWorldTick.AddUObject(this, &UDreamSurfaceSubsystem::OnPlantFrame);
	}
}

void UDreamSurfaceSubsystem::OnOriginShift(UWorld* World, FIntVector From, FIntVector To)
{
	if (World != GetWorld() || From == To)
	{
		return;
	}

	// Convert before subtracting. A teleport between the two ends of an int32 axis can exceed int32.
	const FVector Delta = FVector(From) - FVector(To);
	for (int32 i = 0; i < PendingStampData.Num(); ++i)
	{
		PendingStampData[i].Position += FVector2D(Delta);
		PendingStamps[2 * i].X = float(PendingStampData[i].Position.X);
		PendingStamps[2 * i].Y = float(PendingStampData[i].Position.Y);
	}
	for (auto& Pair : WaterHistory)
	{
		FDreamSnowPrintHistory::ShiftWater(Pair.Value, Delta);
	}
	if (Maps)
	{
		Maps->ShiftSnowPrints(Delta);
	}
	ViewStep = GroundStep = TNumericLimits<int64>::Min();
}

void UDreamSurfaceSubsystem::Deinitialize()
{
	FCoreDelegates::PostWorldOriginOffset.Remove(OriginHandle);
	if (UDreamWeatherSubsystem* Weather = WeatherSubsystem.Get())
	{
		Weather->OnWeatherFrame.Remove(FrameHandle);
		Weather->OnWeatherStopped.Remove(StoppedHandle);
	}
	if (UDreamWorldSubsystem* Clock = ClockSubsystem.Get())
	{
		Clock->OnWorldTick.Remove(PlantFrameHandle);
	}
	Plants.Reset();
	History.Reset();
	Maps.Reset();
	Super::Deinitialize();
}

bool UDreamSurfaceSubsystem::IsActive() const
{
	const UDreamWeatherSubsystem* Weather = WeatherSubsystem.Get();
	return UDreamSurfaceSettings::Get()->bEnabled && Weather && Weather->IsActive() && ClockSubsystem.IsValid();
}

double UDreamSurfaceSubsystem::StepSeconds()
{
	return FMath::Max(1.0, double(UDreamSurfaceSettings::Get()->StepMinutes)) * 60.0;
}

int32 UDreamSurfaceSubsystem::MemorySteps()
{
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	return FMath::Max(1, FMath::CeilToInt32(double(S->MemoryHours) * 3600.0 / StepSeconds()));
}

FDreamSurfaceState UDreamSurfaceSubsystem::Step(const FDreamSurfaceState& State, const FDreamSurfaceDrive& Drive, const FDreamSurfaceRates& Rates, float Hours)
{
	using namespace DreamSurface::Private;
	using DreamWind::Hlsl::float4;
	const float4 S = ToHlsl4(State.ToVector());
	const float4 S2 = ToHlsl4(State.ToIceVector());
	const float4 S3 = ToHlsl4(State.ToHailVector());
	const float4 D0 = ToHlsl4(Drive.D0());
	const float4 D1 = ToHlsl4(Drive.D1());
	const float4 D2 = ToHlsl4(Drive.D2());
	const float4 R0 = ToHlsl4(Rates.R0());
	const float4 R3 = ToHlsl4(Rates.R3());
	const float4 R4 = ToHlsl4(Rates.R4());
	const float4 R5 = ToHlsl4(Rates.R5());
	const float H = FMath::Max(Hours, 0.0f);
	// Every side from the state at the start of the step, as the surface map does.
	const float4 Out = DreamWind::Hlsl::DSF_Step(S, S2, S3, D0, D1, D2, R0, ToHlsl4(Rates.R1()), ToHlsl4(Rates.R2()), R3, R4, R5, H);
	const float4 Cold = DreamWind::Hlsl::DSF_StepIce(S, S2, D0, D1, R0, R3, R4, H);
	float4 Hail = DreamWind::Hlsl::DSF_StepHail(S3, D0, D1, D2, R4, R5, H);
	// Then a water body's flood over it (DreamWater), as the surface map has it.
	const float Flooded = DreamWind::Hlsl::DSF_Flooded(Drive.Flood);
	const float4 Wet = DreamWind::Hlsl::DSF_FloodWater(Out, Flooded);
	Hail = DreamWind::Hlsl::DSF_StepFlood(Hail, Flooded, Drive.Turbidity, D0, H);
	return FDreamSurfaceState::FromVectors(FVector4f(Wet.x, Wet.y, Wet.z, Wet.w), FVector4f(Cold.x, Cold.y, Cold.z, Cold.w), FVector4f(Hail.x, Hail.y, Hail.z, Hail.w));
}

FDreamWeatherValues UDreamSurfaceSubsystem::GlobalAtStep(int64 StepIndex) const
{
	if (const FDreamWeatherValues* Seen = History.Find(StepIndex))
	{
		return *Seen;
	}
	const UDreamWeatherSubsystem* Weather = WeatherSubsystem.Get();
	return Weather ? Weather->EvaluateSchedule(double(StepIndex) * StepSeconds()) : FDreamWeatherChannels::Defaults();
}

float UDreamSurfaceSubsystem::WindFactorAt(const FVector& Position) const
{
	const UWorld* World = GetWorld();
	const UDreamWindSubsystem* Wind = World && UDreamSurfaceSettings::Get()->bWindDrift ? World->GetSubsystem<UDreamWindSubsystem>() : nullptr;
	return Wind ? Wind->GetTerrainWindFactor(Position) : 1.0f;
}

FDreamSurfaceDrive UDreamSurfaceSubsystem::DriveAt(const FVector& Position, double WorldSeconds, bool bOpenSky, bool bRegion) const
{
	const int64 StepIndex = FMath::FloorToInt64(WorldSeconds / StepSeconds());
	static const TArray<FVector4f> NoWater;
	return DriveFrom(Position, WorldSeconds, GlobalAtStep(StepIndex), bRegion ? NoWater : WaterAtStep(StepIndex), bOpenSky, bRegion);
}

FDreamSurfaceDrive UDreamSurfaceSubsystem::DriveFrom(const FVector& Position, double WorldSeconds, const FDreamWeatherValues& Global,
	const TArray<FVector4f>& Water, bool bOpenSky, bool bRegion) const
{
	bOpenSky |= bRegion;
	FDreamSurfaceDrive Drive;
	const UDreamWeatherSubsystem* Weather = WeatherSubsystem.Get();
	const UDreamWorldSubsystem* Clock = ClockSubsystem.Get();
	if (!Weather || !Clock)
	{
		return Drive;
	}
	const FDreamWeatherSample W = bRegion ? Weather->SampleRegionalWeatherAt(Position, Global, WorldSeconds)
		: Weather->SampleWeatherAt(Position, Global, WorldSeconds);
	const FDreamCelestialState Sky = DreamWorld::Celestial::Evaluate(Clock->GetCelestialSettings(), WorldSeconds);
	// The open-sky drive is the one the surface map computes per texel (DSF_OpenD0 / D1)...
	using namespace DreamSurface::Private;
	const FVector4f Here(W.CloudCoverage, W.CloudDarkness, W.Precipitation, W.Values.Get(FDreamWeatherChannels::SnowRatio));
	const FVector4f Air(W.Temperature, W.Wind, W.Dust, float(Sky.SunDirection.Z));
	const float Freezing = W.Values.Get(FDreamWeatherChannels::FreezingRain);
	const DreamWind::Hlsl::float2 Kinds(W.Values.Get(FDreamWeatherChannels::Hail), W.Values.Get(FDreamWeatherChannels::Sleet));
	DreamWind::Hlsl::float4 D0 = DreamWind::Hlsl::DSF_OpenD0(ToHlsl4(Here), ToHlsl4(Air), Freezing, Kinds);
	const DreamWind::Hlsl::float4 D1 = DreamWind::Hlsl::DSF_OpenD1(ToHlsl4(Here), ToHlsl4(Air), W.Values.Get(FDreamWeatherChannels::Fog));
	DreamWind::Hlsl::float4 D2 = DreamWind::Hlsl::DSF_OpenD2(ToHlsl4(Here), ToHlsl4(Air), Freezing, Kinds);
	// ...with the wind where it lies (the runtime terrain map's lees and ridges, as the surface map has them)...
	const float WindFactor = bRegion ? 1.0f : WindFactorAt(Position);
	D2 = DreamWind::Hlsl::DSF_LocalD2(D2, D0, WindFactor);
	D0 = DreamWind::Hlsl::DSF_LocalD0(D0, WindFactor);
	// ...then the cover: under a roof nothing lands, the air is stiller, the sun and the sky are off and less dust gets in.
	const float Exposure = bOpenSky ? 1.0f : W.Exposure;
	Drive.Rain = D0.x * Exposure;
	Drive.Snow = D0.y * Exposure;
	Drive.Temperature = D0.z;
	Drive.Wind = D0.w * (0.3f + 0.7f * Exposure);
	Drive.Sunlight = D1.x * Exposure;
	Drive.Dust = D1.y * (0.2f + 0.8f * Exposure);
	Drive.OpenSky = D1.z * Exposure;
	Drive.Fog = D1.w;
	Drive.Hail = D2.x * Exposure;
	Drive.Lee = D2.y;
	Drive.Exposed = D2.z;
	// A water body's water over the point at that step (the deepest of those whose area it is in; none for the region).
	for (int32 i = 0; i + 1 < Water.Num(); i += 2)
	{
		const FVector4f& A = Water[i];
		const FVector4f& B = Water[i + 1];
		const float DX = float(Position.X) - A.X, DY = float(Position.Y) - A.Y;
		if (B.X == DrainMarker && i + 3 < Water.Num())
		{
			if (Drive.Flood <= 0.f) { break; }
			const FVector4f& C = Water[i + 2];
			const FVector4f& D = Water[i + 3];
			const float DZ = float(Position.Z) - B.Z;
			if (FMath::Abs(DX * A.Z + DY * A.W + DZ * B.Y) <= 1.f
				&& FMath::Abs(DX * B.W + DY * C.Z + DZ * C.W) <= 1.f
				&& FMath::Abs(DX * D.X + DY * D.Y + DZ * D.W) <= 1.f)
			{
				Drive.Flood = 0.f;
				Drive.Turbidity = 0.f;
				break;
			}
			i += 2;
			continue;
		}
		const float LX = DX * A.Z + DY * A.W, LY = -DX * A.W + DY * A.Z;
		const float Depth = B.Z - float(Position.Z);
		if (FMath::Abs(LX) <= B.X && FMath::Abs(LY) <= B.Y && Depth > Drive.Flood)
		{
			Drive.Flood = Depth;
			Drive.Turbidity = B.W;
		}
	}
	return Drive;
}

TArray<FVector4f> UDreamSurfaceSubsystem::WaterNow() const
{
	if (const UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(GetWorld()))
	{
		TArray<FVector4f> Records = UDreamWaterBodyComponent::BuildFloodRecords(Water->GetBodies(), FDreamSurfaceMapSteps::MaxFloodBodies);
		DreamSurface::Private::AppendDrains(*Water, Records);
		return Records;
	}
	return {};
}

const TArray<FVector4f>& UDreamSurfaceSubsystem::WaterAtStep(int64 StepIndex) const
{
	if (const TArray<FVector4f>* Seen = WaterHistory.Find(StepIndex))
	{
		return *Seen;
	}
	WaterNowCache = WaterNow();
	return WaterNowCache;
}

FDreamSurfaceState UDreamSurfaceSubsystem::IntegrateSteps(const FVector& Position, int64 FirstStep, int64 EndStep, const FDreamSurfaceState& Start, bool bOpenSky, bool bRegion) const
{
	const FDreamSurfaceRates& Rates = UDreamSurfaceSettings::Get()->Rates;
	const double Seconds = StepSeconds();
	const float Hours = float(Seconds / 3600.0);
	FDreamSurfaceState S = Start;
	for (int64 k = FirstStep; k < EndStep; ++k)
	{
		S = Step(S, DriveAt(Position, double(k) * Seconds, bOpenSky, bRegion), Rates, Hours);
	}
	return S;
}

FDreamSurfaceState UDreamSurfaceSubsystem::SampleSurfaceAt(const FVector& Position, double WorldSeconds) const
{
	if (!IsActive())
	{
		return FDreamSurfaceState();
	}
	// Whole steps of the timeline's own grid up to the step holding WorldSeconds, then the part of it gone by: two
	// questions a moment apart share every whole step.
	const double Seconds = StepSeconds();
	const int64 Now = FMath::FloorToInt64(WorldSeconds / Seconds);
	const FDreamSurfaceState AtStep = IntegrateSteps(Position, Now - MemorySteps(), Now, FDreamSurfaceState());
	const float Partial = float((WorldSeconds - double(Now) * Seconds) / 3600.0);
	const FDreamSurfaceState State = Step(AtStep, DriveAt(Position, double(Now) * Seconds), UDreamSurfaceSettings::Get()->Rates, Partial);
	// The mask brushes over the point (what the materials read from the mask map).
	const FVector4f Mask = GetMaskAt(Position);
	return DreamSurface::Private::Masked(State, Mask);
}

FDreamSurfaceState UDreamSurfaceSubsystem::SampleOpenSurface(FVector Position) const
{
	const UDreamWorldSubsystem* Clock = ClockSubsystem.Get();
	if (!IsActive() || !Clock)
	{
		return FDreamSurfaceState();
	}
	const double WorldSeconds = Clock->GetWorldSeconds();
	const double Seconds = StepSeconds();
	const int64 Now = FMath::FloorToInt64(WorldSeconds / Seconds);
	const FDreamSurfaceState AtStep = IntegrateSteps(Position, Now - MemorySteps(), Now, FDreamSurfaceState(), true);
	const float Partial = float((WorldSeconds - double(Now) * Seconds) / 3600.0);
	return Step(AtStep, DriveAt(Position, double(Now) * Seconds, true), UDreamSurfaceSettings::Get()->Rates, Partial);
}

namespace DreamSurface::Contact
{
	/** How far the ground lies below its surroundings at a point (DSF_GroundLow), cm, from the wind's level heights as the
	 *  cover map has them (the runtime terrain map's where it swept, the baked map's elsewhere); 0 where neither has any. */
	static float GroundLowAt(const UWorld* World, const FVector& Location)
	{
		const UDreamWindSubsystem* Wind = World && UDreamWeatherSettings::Get()->bUseWindTerrainHeights ? World->GetSubsystem<UDreamWindSubsystem>() : nullptr;
		if (!Wind)
		{
			return 0.0f;
		}
		// (The frame's snapshots, held while they are read: immutable, whatever the wind's next frame swaps in.)
		const FDreamWindFrameData& Frame = Wind->GetFrameData();
		const TSharedPtr<const FDreamWindTerrainGridData, ESPMode::ThreadSafe> Grid = Frame.L1Near.W > 0.5f ? Frame.TerrainGrid : nullptr;
		const TSharedPtr<const FDreamWindTerrainCpuData, ESPMode::ThreadSafe> Baked = Frame.T1.X > 0.5f ? Frame.TerrainCpu : nullptr;
		return DreamSurface::GroundLow::LowAt(Grid.Get(), Baked.Get(), Location.X, Location.Y, UDreamSurfaceSettings::Get()->LowRadius);
	}
}

FDreamSurfaceContact UDreamSurfaceSubsystem::SampleContact(FVector Location, FVector Normal) const
{
	FDreamSurfaceContact Contact;
	Contact.Location = Location;
	Contact.Normal = Normal;
	Contact.State = SampleSurface(Location);
	const float Up = FMath::Clamp(float(Normal.Z), 0.0f, 1.0f);
	// Where the materials put the water and the snow (DSM_Realistic, on a hard surface).
	using namespace DreamWind::Hlsl;
	const float X = float(Location.X), Y = float(Location.Y);
	const float Hollow = DSF_Hollow(X, Y, 260.0f);
	const float Depth = DSF_PuddleDepth(DSF_Hollow(X + 57.0f, Y - 23.0f, FMath::Max(UDreamSurfaceSettings::Get()->PuddleScale, 20.0f)),
		DreamSurface::Contact::GroundLowAt(GetWorld(), Location));
	Contact.Puddle = DSF_PuddleCover(Contact.State.Water, Up, Depth, 0.0f);
	const float SnowCover = DSF_SnowCover(Contact.State.Snow, Up, Hollow, DSF_SnowEdge(X, Y));
	Contact.SnowDepth = Contact.State.Snow * SnowCover * UDreamSurfaceSettings::Get()->MaxSnowDepth;
	// The grip: the worst of what lies there, each by how much of it covers the point (as the materials draw it).
	const FDreamSurfaceState& S = Contact.State;
	const float FrostCover = FMath::Clamp(FMath::Max(S.Frost, S.Rime) * (1.0f - SnowCover), 0.0f, 1.0f);
	const float FrozenPuddle = Contact.Puddle * S.FrozenWater;
	const float IceCover = FMath::Clamp(S.Ice * (1.0f - SnowCover), 0.0f, 1.0f);
	const float HailCover = FMath::Clamp(S.Hail * Up * (1.0f - SnowCover), 0.0f, 1.0f);
	const FDreamSurfaceGrip& Grip = UDreamSurfaceSettings::Get()->Grip;
	Contact.Grip = DSF_Grip(DreamSurface::Private::ToHlsl4(Grip.G0()), DreamSurface::Private::ToHlsl4(Grip.G1()),
		float4(IceCover, FrozenPuddle, FrostCover, SnowCover), float4(Contact.Puddle * (1.0f - S.FrozenWater), S.Wetness, HailCover, 0.0f));
	// The dominant: snow over ice over frost over water over dust over a wet film.
	if (SnowCover > 0.5f)
	{
		Contact.Kind = EDreamSurfaceContactKind::Snow;
	}
	else if (IceCover > 0.4f || FrozenPuddle > 0.5f)
	{
		Contact.Kind = EDreamSurfaceContactKind::Ice;
	}
	else if (HailCover > 0.4f)
	{
		Contact.Kind = EDreamSurfaceContactKind::Hail;
	}
	else if (FrostCover > 0.4f)
	{
		Contact.Kind = EDreamSurfaceContactKind::Frost;
	}
	else if (Contact.Puddle > 0.5f)
	{
		Contact.Kind = EDreamSurfaceContactKind::Puddle;
	}
	else if (Contact.State.Dust > 0.5f)
	{
		Contact.Kind = EDreamSurfaceContactKind::Dust;
	}
	else if (Contact.State.Wetness > 0.3f)
	{
		Contact.Kind = EDreamSurfaceContactKind::Wet;
	}
	return Contact;
}

float UDreamSurfaceSubsystem::GetGripAt(FVector Location) const
{
	return SampleContact(Location, FVector::UpVector).Grip;
}

void UDreamSurfaceSubsystem::Stamp(FVector Location, float Radius, float Strength, bool bSnowAndDust, bool bPuddles)
{
	ReportStep(Location, FVector::ZeroVector, Radius, Strength, bSnowAndDust, bPuddles);
}

bool UDreamSurfaceSubsystem::WantsPlantMotion() const
{
	return Plants && Plants->IsRequested();
}

void UDreamSurfaceSubsystem::RequestPlantMotion(UObject* User, bool bEnable)
{
	if (Plants && User && (!bEnable || User->GetWorld() == GetWorld()))
	{
		Plants->Request(User, bEnable);
	}
}

int32 UDreamSurfaceSubsystem::GetPendingPlantCount() const
{
	return Plants ? Plants->Pending() : 0;
}

uint32 UDreamSurfaceSubsystem::GetPlantDrawCount() const
{
	return Plants ? Plants->GetDrawCount() : 0;
}

double UDreamSurfaceSubsystem::PlantGround(const FVector& Focus) const
{
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	return S->bFollowPlantGround ? GroundHeightUnder(Focus) : double(S->PlantGroundZ);
}

void UDreamSurfaceSubsystem::OnPlantFrame(UDreamWorldSubsystem& Clock, float RealDeltaSeconds)
{
	if (Plants)
	{
		const double Ground = WantsPlantMotion() ? PlantGround(Clock.GetFocusLocation()) : 0.;
		Plants->Update(*this, Clock, RealDeltaSeconds, Ground);
	}
}

void UDreamSurfaceSubsystem::PushPlantCapsule(FVector Start, FVector End, FVector Velocity, float Radius, float Strength, bool bGrounded)
{
	if (WantsPlantMotion() && ClockSubsystem.IsValid())
	{
		const FVector Focus = ClockSubsystem->GetFocusLocation();
		Plants->Add({ Start, End, Velocity, Radius, Strength, false, bGrounded }, Focus, PlantGround(Focus));
	}
}

void UDreamSurfaceSubsystem::ReportStep(FVector Location, FVector Velocity, float Radius, float Strength, bool bSnowAndDust, bool bPuddles, bool bWheel)
{
	QueueStep(Location, Velocity, Radius, Strength, bSnowAndDust, bPuddles, bWheel, bWheel ? FVector::ZeroVector : Velocity, nullptr);
}

void UDreamSurfaceSubsystem::ReportContact(const FDreamSurfaceContact& Contact, FVector Velocity, FVector SoleForward, float Radius, float Strength, bool bSnowAndDust, bool bPuddles)
{
	QueueStep(Contact.Location, Velocity, Radius, Strength, bSnowAndDust, bPuddles, false, SoleForward, &Contact);
}

void UDreamSurfaceSubsystem::SyncStampTimeline(double WorldSeconds)
{
	// A rewind can happen between two draws. Drop the old queue before accepting a step on the new
	// timeline, even if the clock is still ahead of the last GPU draw. Equal times share one queue.
	if (WorldSeconds < LastStampWorldSeconds)
	{
		PendingStamps.Reset();
		PendingStampData.Reset();
		if (Maps)
		{
			Maps->ClearSnowPrints();
		}
	}
	LastStampWorldSeconds = WorldSeconds;
}

void UDreamSurfaceSubsystem::QueueStep(FVector Location, FVector Velocity, float Radius, float Strength, bool bSnowAndDust, bool bPuddles, bool bWheel,
	FVector SoleForward, const FDreamSurfaceContact* Sampled)
{
	if (Location.ContainsNaN() || !FMath::IsFinite(Radius) || !FMath::IsFinite(Strength))
	{
		return;
	}
	if (Strength > 0.0f && WantsPlantMotion() && ClockSubsystem.IsValid())
	{
		// The ground can be full, or its weather map stopped. Neither should starve the plant field.
		const FVector Focus = ClockSubsystem->GetFocusLocation();
		const FVector Travel = Velocity.ContainsNaN() ? FVector::ZeroVector : Velocity;
		const FVector Axle = bWheel ? Travel.GetSafeNormal2D() * FMath::Clamp(double(Radius), 1., 100.) : FVector::ZeroVector;
		if (Plants->Add({ Location - Axle, Location + FVector(0., 0., 40.), Travel, Radius, Strength, false, true, true }, Focus, PlantGround(Focus)))
		{
			OnPlantStep.Broadcast(Location, Travel, Radius, FMath::Min(Strength, 1.0f));
		}
	}
	const UDreamWorldSubsystem* Clock = ClockSubsystem.Get();
	if (Clock)
	{
		SyncStampTimeline(Clock->GetWorldSeconds());
	}
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	const bool bFull = PendingStamps.Num() >= 512;
	const bool bCheckSnow = bSnowAndDust && Strength > 0.0f && Maps && Clock && S->bSurfaceMaps && IsActive();
	if (bFull && (!bCheckSnow || S->SnowPrintBudget <= 0))
	{
		return;
	}
	const FVector2f Sole = SoleForward.ContainsNaN() ? FVector2f::ZeroVector : FVector2f(FVector2D(SoleForward).GetSafeNormal());
	const float Size = FMath::Max(Radius, 1.0f);
	const float Pressure = FMath::Clamp(Strength, 0.0f, 1.0f);
	if (!bFull)
	{
		if (bPuddles && Clock && WantsPlantMotion() && IsActive() && S->bSurfaceMaps)
		{
			Plants->Ripple(Location, Radius, PlantGround(Clock->GetFocusLocation()));
		}
		PendingStampData.Add(FPendingStamp{ FVector2D(Location) });
		PendingStamps.Add(FVector4f(float(Location.X), float(Location.Y), Size, Pressure));
		PendingStamps.Add(FVector4f(bSnowAndDust ? 1.0f : 0.0f, bPuddles ? 1.0f : 0.0f, Sole.X, Sole.Y));
	}
	if (bCheckSnow)
	{
		// Use the same underlying snow channel as the ground map. A thin, broken cover can be bare at
		// the centre of the sole and still carry snow at the toe. Only the material decides the fine edge.
		const FDreamSurfaceState Ground = Sampled ? Sampled->State : SampleSurface(Location);
		if (Ground.Snow > 0.0f && (!Sampled || Sampled->Normal.Z > 0.3))
		{
			if (bFull)
			{
				// The 256 live slots also serve water and dust. Merge only the excess snow through history.
				Maps->RememberSnowPrint(Location, Size, Pressure, Sole, Ground, Clock->GetWorldSeconds(), /*bDeferred=*/true);
				return;
			}
			PendingStamps.Last().X = 2.0f;
			if (S->SnowPrintBudget > 0)
			{
				PendingStampData.Last().bArchived = Maps->RememberSnowPrint(Location, Size, Pressure, Sole, Ground, Clock->GetWorldSeconds());
			}
		}
	}
}

TArray<FVector4f> UDreamSurfaceSubsystem::TakePendingStamps(const FVector2D* RelativeTo, bool bUseArchivedSnow)
{
	check(PendingStampData.Num() * 2 == PendingStamps.Num());
	for (int32 i = 0; i < PendingStampData.Num(); ++i)
	{
		if (bUseArchivedSnow && PendingStampData[i].bArchived)
		{
			PendingStamps[2 * i + 1].X = 0.0f; // The live ripple in Y must still reach the GPU once.
		}
		if (RelativeTo)
		{
			const FVector2D Offset = PendingStampData[i].Position - *RelativeTo;
			PendingStamps[2 * i].X = float(Offset.X);
			PendingStamps[2 * i].Y = float(Offset.Y);
		}
	}
	PendingStampData.Reset();
	return MoveTemp(PendingStamps);
}

int32 UDreamSurfaceSubsystem::GetSnowPrintCount() const
{
	return Maps ? Maps->GetSnowPrintCount() : 0;
}

void UDreamSurfaceSubsystem::ClearSurfacePrints()
{
	// Suppress only prints queued before the clear. The second word still carries the splash request.
	for (int32 i = 1; i < PendingStamps.Num(); i += 2)
	{
		PendingStamps[i].X = 0.0f;
	}
	if (Maps)
	{
		Maps->ClearSnowPrints();
	}
}

void UDreamSurfaceSubsystem::RegisterMask(UDreamSurfaceMaskComponent* Mask)
{
	MaskBrushes.AddUnique(Mask);
}

void UDreamSurfaceSubsystem::UnregisterMask(UDreamSurfaceMaskComponent* Mask)
{
	MaskBrushes.Remove(Mask);
}

FVector4f UDreamSurfaceSubsystem::GetMaskAt(const FVector& Position) const
{
	FVector4f Product(1.0f, 1.0f, 1.0f, 1.0f);
	for (const TWeakObjectPtr<UDreamSurfaceMaskComponent>& Weak : MaskBrushes)
	{
		if (const UDreamSurfaceMaskComponent* Mask = Weak.Get())
		{
			Product *= Mask->GetMultipliersAt(Position);
		}
	}
	return Product;
}

FDreamSurfaceState UDreamSurfaceSubsystem::SampleSurface(FVector Position) const
{
	const UDreamWorldSubsystem* Clock = ClockSubsystem.Get();
	return Clock ? SampleSurfaceAt(Position, Clock->GetWorldSeconds()) : FDreamSurfaceState();
}

float UDreamSurfaceSubsystem::GetSnowDepthAt(FVector Position) const
{
	return SampleSurface(Position).Snow * UDreamSurfaceSettings::Get()->MaxSnowDepth;
}

void UDreamSurfaceSubsystem::Record(int64 StepIndex, const FDreamWeatherValues& Global)
{
	// A jump back in time: what was recorded after it never happened in this timeline.
	for (auto It = History.CreateIterator(); It; ++It)
	{
		if (It.Key() > StepIndex || It.Key() < StepIndex - MemorySteps() - 1)
		{
			It.RemoveCurrent();
		}
	}
	if (!History.Contains(StepIndex))
	{
		History.Add(StepIndex, Global);
	}
	// The water bodies as the step began (their levels move with the weather; what they flood follows them).
	for (auto It = WaterHistory.CreateIterator(); It; ++It)
	{
		if (It.Key() > StepIndex || It.Key() < StepIndex - MemorySteps() - 1)
		{
			It.RemoveCurrent();
		}
	}
	if (!WaterHistory.Contains(StepIndex))
	{
		WaterHistory.Add(StepIndex, WaterNow());
	}
}

void UDreamSurfaceSubsystem::OnWeatherFrame(UDreamWorldSubsystem& Clock, UDreamWeatherSubsystem& Weather, const FDreamWeatherSample& View, float RealDeltaSeconds)
{
	const double Now = Clock.GetWorldSeconds();
	SyncStampTimeline(Now);
	if (!IsActive())
	{
		ViewState = FDreamSurfaceState();
		RegionState = FDreamSurfaceState();
		ViewStep = TNumericLimits<int64>::Min();
		GroundStep = TNumericLimits<int64>::Min();
		if (Maps)
		{
			Maps->Stop(&Clock);
		}
		return;
	}
	const double Seconds = StepSeconds();
	const int64 StepIndex = FMath::FloorToInt64(Now / Seconds);
	Record(StepIndex, Weather.GetGlobalValues());

	// The view's state in the open: the whole steps are integrated once per step (or again after a move), each frame
	// only adds its part of the current step.
	const FVector At = Clock.HasFocusLocation() ? Clock.GetFocusLocation() : FVector::ZeroVector;
	const bool bMoved = FVector::DistSquared(At, ViewAnchor) > FMath::Square(DreamSurface::Private::ViewAnchorReach);
	if (bMoved || StepIndex != ViewStep)
	{
		ViewAnchor = At;
		ViewStep = StepIndex;
		ViewStepStart = IntegrateSteps(At, StepIndex - MemorySteps(), StepIndex, FDreamSurfaceState(), true);
	}
	// The region's state and the maps' steps at the ground under the view: only moving across it changes them, not going
	// up or down.
	const bool bMovedOver = FVector2D::DistSquared(FVector2D(At), FVector2D(GroundAnchor)) > FMath::Square(DreamSurface::Private::ViewAnchorReach);
	if (bMovedOver || StepIndex != GroundStep)
	{
		GroundAnchor = FVector(At.X, At.Y, GroundHeightUnder(At));
		GroundStep = StepIndex;
		RegionStepStart = IntegrateSteps(GroundAnchor, StepIndex - MemorySteps(), StepIndex, FDreamSurfaceState(), true, true);
		BuildMapSteps(StepIndex);
	}
	const float Partial = float((Now - double(StepIndex) * Seconds) / 3600.0);
	ViewState = Step(ViewStepStart, DriveAt(ViewAnchor, double(StepIndex) * Seconds, true), UDreamSurfaceSettings::Get()->Rates, Partial);
	RegionState = Step(RegionStepStart, DriveAt(GroundAnchor, double(StepIndex) * Seconds, true, true), UDreamSurfaceSettings::Get()->Rates, Partial);
	MapSteps.PartialHours = Partial;

	if (Maps)
	{
		Maps->Update(*this, Clock, Weather);
	}
}

double UDreamSurfaceSubsystem::GroundHeightUnder(const FVector& Position) const
{
	const UWorld* World = GetWorld();
	const UDreamWindSubsystem* Wind = World ? World->GetSubsystem<UDreamWindSubsystem>() : nullptr;
	if (Wind)
	{
		// The runtime terrain grid's top surface where it has swept something, else the baked map's.
		if (const FDreamWindTerrainGridData* Grid = Wind->GetFrameData().TerrainGrid.Get())
		{
			const float Height = Grid->HeightAt(Position.X, Position.Y);
			if (DreamWind::Hlsl::DW_HeightKnown(Height))
			{
				return Height;
			}
		}
		if (const FDreamWindTerrainCpuData* Terrain = Wind->GetFrameData().TerrainCpu.Get())
		{
			if (Terrain->IsInside(Position.X, Position.Y))
			{
				return double(Terrain->HeightBase) + Terrain->HeightBilinear(Position.X, Position.Y, 0);
			}
		}
	}
	return UDreamWeatherSettings::Get()->BaseHeight;
}

void UDreamSurfaceSubsystem::MapStepRecord(int64 StepIndex, FVector4f& OutWeather, FVector4f& OutChannels, FVector4f& OutAir, FVector4f& OutKinds) const
{
	using C = FDreamWeatherChannels;
	const double T = double(StepIndex) * StepSeconds();
	const FDreamWeatherValues Global = GlobalAtStep(StepIndex);
	OutKinds = FVector4f(Global.Get(C::Hail), Global.Get(C::Sleet), 0.0f, 0.0f);
	// The global values: the map applies the zones to them per texel.
	OutWeather = FVector4f(Global.Get(C::CloudCoverage), Global.Get(C::CloudDarkness), Global.Get(C::Precipitation), Global.Get(C::SnowRatio));
	OutChannels = FVector4f(Global.Get(C::Temperature), Global.Get(C::Dust), Global.Get(C::Wind), Global.Get(C::Fog));
	const UDreamWeatherSubsystem* Weather = WeatherSubsystem.Get();
	const UDreamWorldSubsystem* Clock = ClockSubsystem.Get();
	if (!Weather || !Clock)
	{
		OutAir = FVector4f(15.0f, -1.0f, 0.0f, 0.0f);
		return;
	}
	// The temperature of the hour at the ground under the view (not at the view: a camera high above must not freeze the
	// ground) with no offset and a clear sky, and how much less of the daily swing a closed cover leaves: a texel takes its
	// own cover's share of that, its own height's lapse (AirLapse) and adds its own offset (a cloudy zone's night is milder
	// there, as a query has it).
	const FDreamCelestialState Sky = DreamWorld::Celestial::Evaluate(Clock->GetCelestialSettings(), T);
	const float ClearSky = Weather->GetBaseTemperatureAt(GroundAnchor, 0.0f, 0.0f, T);
	const float Overcast = Weather->GetBaseTemperatureAt(GroundAnchor, 0.0f, 1.0f, T);
	OutAir = FVector4f(ClearSky, float(Sky.SunDirection.Z), ClearSky - Overcast, Global.Get(C::FreezingRain));
}

void UDreamSurfaceSubsystem::BuildMapSteps(int64 StepIndex)
{
	MapSteps.Step = StepIndex;
	// (TemperatureFor: LapseRatePer100m colder each 100 m, 10 000 cm, above the base height.)
	MapSteps.AirLapse = FVector2f(UDreamWeatherSettings::Get()->LapseRatePer100m / 10000.0f, float(GroundAnchor.Z));
	MapSteps.Steps.Reset(MemorySteps() * FDreamSurfaceMapSteps::FloatsPerStep);
	for (int64 k = StepIndex - MemorySteps(); k < StepIndex; ++k)
	{
		FVector4f Weather, Channels, Air, Kinds;
		MapStepRecord(k, Weather, Channels, Air, Kinds);
		MapSteps.Steps.Add(Weather);
		MapSteps.Steps.Add(Channels);
		MapSteps.Steps.Add(Air);
		MapSteps.Steps.Add(Kinds);
	}
	MapStepRecord(StepIndex, MapSteps.PartialWeather, MapSteps.PartialChannels, MapSteps.PartialAir, MapSteps.PartialKinds);
	// One stride for the whole map window, including reaches that have dried up or streamed out.
	// Unseen steps use today's water just as WaterAtStep does.
	const TArray<FVector4f> CurrentWater = WaterNow();
	const TArray<FVector4f>* Widest = &CurrentWater;
	const int32 WholeSteps = MapSteps.Steps.Num() / FDreamSurfaceMapSteps::FloatsPerStep;
	for (const auto& Pair : WaterHistory)
	{
		if (Pair.Key >= StepIndex - WholeSteps && Pair.Key <= StepIndex && Pair.Value.Num() > Widest->Num())
		{
			Widest = &Pair.Value;
		}
	}
	MapSteps.NumFloodBodies = Widest->Num() / 2;
	MapSteps.Floods.Reset((WholeSteps + 1) * Widest->Num());
	for (int64 k = StepIndex - WholeSteps; k <= StepIndex; ++k)
	{
		const TArray<FVector4f>* Recorded = WaterHistory.Find(k);
		const TArray<FVector4f>& Water = Recorded ? *Recorded : CurrentWater;
		MapSteps.Floods.Append(Water);
		for (int32 b = Water.Num(); b < Widest->Num(); b += 2)
		{
			// A negative extent never floods, even below sea level. Keep padding inside the real bounds.
			MapSteps.Floods.Add((*Widest)[b]);
			MapSteps.Floods.Add(FVector4f(-1.0f, -1.0f, 0.0f, 0.0f));
		}
	}
}

void UDreamSurfaceSubsystem::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(InThis, Collector);
	UDreamSurfaceSubsystem* This = CastChecked<UDreamSurfaceSubsystem>(InThis);
	if (This->Maps)
	{
		This->Maps->AddReferencedObjects(Collector);
	}
	if (This->Plants)
	{
		This->Plants->AddReferencedObjects(Collector);
	}
}
