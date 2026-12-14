// Copyright DreamMoon. All Rights Reserved.

#include "DreamWindSubsystem.h"
#include "DreamWindModule.h"
#include "DreamWindSettings.h"
#include "DreamWindSourceComponent.h"
#include "DreamWindMoverComponent.h"
#include "DreamWindPreset.h"
#include "DreamWindTerrainMap.h"
#include "DreamWindVolumeRenderer.h"
#include "DreamWindFluid.h"
#include "DreamWindProbes.h"
#include "DreamWindDistanceField.h"
#include "DreamWindViewExtension.h"
#include "DreamWindTerrainField.h"
#include "DreamWindTerrainGrid.h"
#include "DataDrivenShaderPlatformInfo.h"

#include "Components/WindDirectionalSourceComponent.h"
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/TextureRenderTargetVolume.h"
#include "Containers/ResourceArray.h"
#include "RenderingThread.h"
#include "RenderUtils.h"
#include "RHIResources.h"
#include "RHICommandList.h"
#include "RHIUtilities.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "DreamWorldSubsystem.h"
#include "DreamWorldInterior.h"
#include "Misc/App.h"
#include "SceneInterface.h"
#include "SceneViewExtension.h"
#include "TextureResource.h"
#include "UObject/Package.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamWindSubsystem)

DECLARE_STATS_GROUP(TEXT("DreamWind"), STATGROUP_DreamWind, STATCAT_Advanced);
DECLARE_CYCLE_STAT(TEXT("DreamWind Tick"), STAT_DreamWindTick, STATGROUP_DreamWind);
DECLARE_CYCLE_STAT(TEXT("DreamWind Sample (CPU)"), STAT_DreamWindSample, STATGROUP_DreamWind);

namespace DreamWind
{
	// Console overrides for A/B tests and profiling. -1 = follow the project settings.
	static int32 GCVarEnable = -1;
	static FAutoConsoleVariableRef CVarEnable(TEXT("DreamWind.Enable"), GCVarEnable,
		TEXT("Override the wind master switch: -1 = project setting, 0 = off (calm), 1 = on."), ECVF_Default);
	static int32 GCVarVolume = -1;
	static FAutoConsoleVariableRef CVarVolume(TEXT("DreamWind.Volume"), GCVarVolume,
		TEXT("Override the dynamic volume: -1 = project setting, 0 = off, 1 = on."), ECVF_Default);
	static int32 GCVarDebugDraw = 0;
	static FAutoConsoleVariableRef CVarDebugDraw(TEXT("DreamWind.DebugDraw"), GCVarDebugDraw,
		TEXT("Draw the wind: 1 = volume windows, sources and the global direction; 2 = also the arrow field (a lattice fixed in world space, drawn around the camera); 3 = the arrow field only."), ECVF_Default);
	static int32 GCVarDebugField3D = 1;
	static FAutoConsoleVariableRef CVarDebugField3D(TEXT("DreamWind.DebugDraw.Field3D"), GCVarDebugField3D,
		TEXT("Arrow field shape: 1 = a 3D lattice inside a sphere of Range around the camera (default); 0 = flat sheet(s): Layers horizontal layers starting at world Z = Height, within Range in XY."), ECVF_Default);
	static float GCVarDebugRange = 2000.0f;
	static FAutoConsoleVariableRef CVarDebugRange(TEXT("DreamWind.DebugDraw.Range"), GCVarDebugRange,
		TEXT("Arrow field: radius around the camera (cm) inside which lattice cells are drawn. Default 2000."), ECVF_Default);
	static float GCVarDebugSpacing = 250.0f;
	static FAutoConsoleVariableRef CVarDebugSpacing(TEXT("DreamWind.DebugDraw.Spacing"), GCVarDebugSpacing,
		TEXT("Arrow field: lattice spacing (cm); the lattice is anchored at the world origin in X, Y and Z. Default 250. Widened automatically when the range would need more than 4096 cells."), ECVF_Default);
	static float GCVarDebugHeight = 100.0f;
	static FAutoConsoleVariableRef CVarDebugHeight(TEXT("DreamWind.DebugDraw.Height"), GCVarDebugHeight,
		TEXT("Arrow field, sheet mode (Field3D 0): world Z of the first layer (cm). Default 100."), ECVF_Default);
	static int32 GCVarDebugLayers = 1;
	static FAutoConsoleVariableRef CVarDebugLayers(TEXT("DreamWind.DebugDraw.Layers"), GCVarDebugLayers,
		TEXT("Arrow field, sheet mode (Field3D 0): number of horizontal layers, one Spacing apart, starting at Height. Default 1."), ECVF_Default);
	static float GCVarDebugMaxSpeed = 1500.0f;
	static FAutoConsoleVariableRef CVarDebugMaxSpeed(TEXT("DreamWind.DebugDraw.MaxSpeed"), GCVarDebugMaxSpeed,
		TEXT("Arrow field: wind speed (cm/s) that maps to the top of the colour ramp / full brightness. Default 1500."), ECVF_Default);
	static float GCVarDebugScale = 0.25f;
	static FAutoConsoleVariableRef CVarDebugScale(TEXT("DreamWind.DebugDraw.Scale"), GCVarDebugScale,
		TEXT("Arrow field: arrow length in cm per cm/s of wind (clamped to 90% of the spacing). Default 0.25."), ECVF_Default);
	static int32 GCVarDebugColor = 0;
	static FAutoConsoleVariableRef CVarDebugColor(TEXT("DreamWind.DebugDraw.Color"), GCVarDebugColor,
		TEXT("Arrow field colouring: 0 = speed ramp (blue -> green -> yellow -> red up to MaxSpeed), 1 = direction hue like M_DreamWindDebug (+X red, +Y green, -X cyan) with brightness = speed, 2 = gust factor (blue = lull, white = nominal, red = strong gust)."), ECVF_Default);
	static int32 GCVarOcclusion = -1;
	static FAutoConsoleVariableRef CVarOcclusion(TEXT("DreamWind.Occlusion"), GCVarOcclusion,
		TEXT("Override the terrain map's wind shadow: -1 = project setting (Occlusion Strength), 0 = off (every consumer skips its upwind march), 1 = on at the project's strength."), ECVF_Default);
	static int32 GCVarRuntimeTerrain = -1;
	static FAutoConsoleVariableRef CVarRuntimeTerrain(TEXT("DreamWind.RuntimeTerrain"), GCVarRuntimeTerrain,
		TEXT("Override the runtime terrain wind map: -1 = project setting, 0 = off (the level's baked map and its upwind march), 1 = on."), ECVF_Default);
	static float GCVarTimeScale = -1.0f;
	static FAutoConsoleVariableRef CVarTimeScale(TEXT("DreamWind.TimeScale"), GCVarTimeScale,
		TEXT("Override the wind time scale: <0 = the value set through the API (default 1), 0 freezes the wind."), ECVF_Default);
	static int32 GCVarFluid = -1;
	static FAutoConsoleVariableRef CVarFluid(TEXT("DreamWind.Fluid"), GCVarFluid,
		TEXT("Override the wind fluid: -1 = project setting (bFluid), 0 = the residual volume (no walls), 1 = the fluid."), ECVF_Default);
	static int32 GCVarFluidDistanceField = -1;
	static FAutoConsoleVariableRef CVarFluidDistanceField(TEXT("DreamWind.Fluid.DistanceField"), GCVarFluidDistanceField,
		TEXT("Override where the fluid's walls come from: -1 = project setting (bFluidDistanceField), 0 = the terrain map's heights (2.5D), 1 = the global distance field (asking the renderer for it)."), ECVF_Default);
	static int32 GCVarFluidShowDivergence = 0;
	static FAutoConsoleVariableRef CVarFluidShowDivergence(TEXT("DreamWind.Fluid.ShowDivergence"), GCVarFluidShowDivergence,
		TEXT("1: the volumes' w holds what the pressure iterations left of the divergence (relative), for DreamWind.Slice 5, instead of the walls."), ECVF_Default);

	static bool IsFluidWanted(const UDreamWindSettings* Settings)
	{
		return (GCVarFluid < 0 ? Settings->bFluid : GCVarFluid != 0) && GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM5;
	}

	static bool IsWindEnabledBySettings(const UDreamWindSettings* Settings)
	{
		return GCVarEnable < 0 ? Settings->bEnabled : (GCVarEnable != 0);
	}
	static bool IsVolumeEnabledBySettings(const UDreamWindSettings* Settings)
	{
		return GCVarVolume < 0 ? Settings->bVolumeEnabled : (GCVarVolume != 0);
	}

	static FVector SafeDirection(const FVector& In)
	{
		const FVector N = In.GetSafeNormal();
		return N.IsNearlyZero() ? FVector(1.0, 0.0, 0.0) : N;
	}

	static FDreamWindGlobalWind LerpWind(const FDreamWindGlobalWind& A, const FDreamWindGlobalWind& B, float T)
	{
		FDreamWindGlobalWind R;
		R.Direction            = SafeDirection(FMath::Lerp(SafeDirection(A.Direction), SafeDirection(B.Direction), T));
		R.Speed                = FMath::Lerp(A.Speed, B.Speed, T);
		R.GustStrength         = FMath::Lerp(A.GustStrength, B.GustStrength, T);
		R.GustWavelength       = FMath::Lerp(A.GustWavelength, B.GustWavelength, T);
		R.GustSpeedScale       = FMath::Lerp(A.GustSpeedScale, B.GustSpeedScale, T);
		R.GustFrequency        = FMath::Lerp(A.GustFrequency, B.GustFrequency, T);
		R.TurbulenceStrength   = FMath::Lerp(A.TurbulenceStrength, B.TurbulenceStrength, T);
		R.TurbulenceWavelength = FMath::Lerp(A.TurbulenceWavelength, B.TurbulenceWavelength, T);
		return R;
	}
}

// -------------------------------------------------------------------------------------------------

void FDreamWindTerrainCpuData::BuildFromMap(const UDreamWindTerrainMap& Map)
{
	Bounds = Map.Bounds;
	Width = Map.Width;
	Height = Map.Height;
	HeightBase = float(Map.HeightRange.X);
	Texels.Reset();
	if (!Map.IsValidMap())
	{
		Width = Height = 0;
		return;
	}
	// level 0 = the map, then the max chain below it: level L is (W >> L) x (H >> L) starting at row
	// 2H - 2H / 2^L (see DW_TerrainAtlasUV); .x = 1, .yz = 0 there so a stray fetch is harmless
	Texels.Init(FVector4f(1, 0, 0, 0), Width * Height * 2);
	FMemory::Memcpy(Texels.GetData(), Map.Texels.GetData(), Map.Texels.Num() * sizeof(FVector4f));
	int32 PrevRow = 0, PrevW = Width, PrevH = Height;
	for (int32 L = 1; L <= DW_TERRAIN_MAX_LEVEL; ++L)
	{
		const int32 LW = FMath::Max(Width >> L, 1);
		const int32 LH = FMath::Max(Height >> L, 1);
		const int32 Row = 2 * Height - ((2 * Height) >> L);
		for (int32 y = 0; y < LH; ++y)
		{
			for (int32 x = 0; x < LW; ++x)
			{
				float M = -FLT_MAX;
				for (int32 dy = 0; dy < 2; ++dy)
				{
					for (int32 dx = 0; dx < 2; ++dx)
					{
						const int32 sx = FMath::Min(2 * x + dx, PrevW - 1);
						const int32 sy = FMath::Min(2 * y + dy, PrevH - 1);
						M = FMath::Max(M, Texels[(PrevRow + sy) * Width + sx].W);
					}
				}
				Texels[(Row + y) * Width + x] = FVector4f(1, 0, 0, M);
			}
		}
		PrevRow = Row; PrevW = LW; PrevH = LH;
	}
}

FVector4f FDreamWindTerrainCpuData::Sample(double WorldX, double WorldY) const
{
	if (Width <= 0 || Height <= 0 || Texels.Num() != Width * Height * 2 || !Bounds.bIsValid)
	{
		return FVector4f(1, 0, 0, 0);
	}
	const FVector2D Size = Bounds.GetSize();
	const double U = (WorldX - Bounds.Min.X) / FMath::Max(Size.X, 1.0);
	const double V = (WorldY - Bounds.Min.Y) / FMath::Max(Size.Y, 1.0);
	// texel centres at (i + 0.5) / N, matching a GPU bilinear fetch of level 0
	const double FX = FMath::Clamp(U * Width - 0.5, 0.0, double(Width - 1));
	const double FY = FMath::Clamp(V * Height - 0.5, 0.0, double(Height - 1));
	const int32 X0 = FMath::FloorToInt32(FX);
	const int32 Y0 = FMath::FloorToInt32(FY);
	const int32 X1 = FMath::Min(X0 + 1, Width - 1);
	const int32 Y1 = FMath::Min(Y0 + 1, Height - 1);
	const float TX = float(FX - X0);
	const float TY = float(FY - Y0);
	const FVector4f A = Texels[Y0 * Width + X0];
	const FVector4f B = Texels[Y0 * Width + X1];
	const FVector4f C = Texels[Y1 * Width + X0];
	const FVector4f D = Texels[Y1 * Width + X1];
	return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
}

float FDreamWindTerrainCpuData::HeightBilinear(double WorldX, double WorldY, int32 Level) const
{
	if (Width <= 0 || Height <= 0 || Texels.Num() != Width * Height * 2 || !Bounds.bIsValid)
	{
		return 0.0f;
	}
	Level = FMath::Clamp(Level, 0, DW_TERRAIN_MAX_LEVEL);
	const int32 LW = FMath::Max(Width >> Level, 1);
	const int32 LH = FMath::Max(Height >> Level, 1);
	const int32 Row = Level == 0 ? 0 : 2 * Height - ((2 * Height) >> Level);
	const FVector2D Size = Bounds.GetSize();
	const double U = (WorldX - Bounds.Min.X) / FMath::Max(Size.X, 1.0);
	const double V = (WorldY - Bounds.Min.Y) / FMath::Max(Size.Y, 1.0);
	// texel centres at (i + 0.5) / N, matching a GPU bilinear fetch of the same level (DW_TerrainAtlasUV)
	const double FX = FMath::Clamp(U * LW - 0.5, 0.0, double(LW - 1));
	const double FY = FMath::Clamp(V * LH - 0.5, 0.0, double(LH - 1));
	const int32 X0 = FMath::FloorToInt32(FX);
	const int32 Y0 = FMath::FloorToInt32(FY);
	const int32 X1 = FMath::Min(X0 + 1, LW - 1);
	const int32 Y1 = FMath::Min(Y0 + 1, LH - 1);
	const float TX = float(FX - X0);
	const float TY = float(FY - Y0);
	const float A = Texels[(Row + Y0) * Width + X0].W;
	const float B = Texels[(Row + Y0) * Width + X1].W;
	const float C = Texels[(Row + Y1) * Width + X0].W;
	const float D = Texels[(Row + Y1) * Width + X1].W;
	return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
}

float FDreamWindTerrainCpuData::HeightAt(double WorldX, double WorldY, int32 Level) const
{
	if (Width <= 0 || Height <= 0 || Texels.Num() != Width * Height * 2 || !Bounds.bIsValid)
	{
		return 0.0f;
	}
	Level = FMath::Clamp(Level, 0, DW_TERRAIN_MAX_LEVEL);
	const int32 LW = FMath::Max(Width >> Level, 1);
	const int32 LH = FMath::Max(Height >> Level, 1);
	const int32 Row = Level == 0 ? 0 : 2 * Height - ((2 * Height) >> Level);
	const FVector2D Size = Bounds.GetSize();
	const double U = FMath::Clamp((WorldX - Bounds.Min.X) / FMath::Max(Size.X, 1.0), 0.0, 1.0);
	const double V = FMath::Clamp((WorldY - Bounds.Min.Y) / FMath::Max(Size.Y, 1.0), 0.0, 1.0);
	// the texel that contains the point, matching DW_TerrainAtlasTexelUV
	const int32 X = FMath::Clamp(FMath::FloorToInt32(U * LW), 0, LW - 1);
	const int32 Y = FMath::Clamp(FMath::FloorToInt32(V * LH), 0, LH - 1);
	return Texels[(Row + Y) * Width + X].W;
}

float FDreamWindTerrainCpuData::OcclusionShadow(const DreamWind::Hlsl::FDreamWindTerrainParams& T, const DreamWind::Hlsl::float3& Pos, const DreamWind::Hlsl::float3& Velocity) const
{
	using namespace DreamWind::Hlsl;
	const float Speed2 = Velocity.x * Velocity.x + Velocity.y * Velocity.y;
	if (!DW_OcclusionActive(T, FMath::Sqrt(Speed2)))
	{
		return 0.0f;
	}
	float Shadow = DW_OcclusionSelf(HeightBilinear(Pos.x, Pos.y, 0) + T.HeightBase, Pos.z);
	if (Shadow >= 1.0f)
	{
		return Shadow;
	}
	const float InvSpeed = 1.0f / FMath::Sqrt(Speed2);
	const float2 UpDir(-Velocity.x * InvSpeed, -Velocity.y * InvSpeed);
	for (int32 k = 1; k <= DW_OCCLUSION_TAPS; ++k)
	{
		const int32 Level = DW_OcclusionTapLevel(k, T);
		const float TapDist = DW_OcclusionTapDistance(k, T);
		const float2 XY = DW_OcclusionXYAt(Pos, UpDir, TapDist);
		if (!IsInside(XY.x, XY.y))
		{
			break;   // the map ends here; beyond it there is nothing baked to shade us
		}
		const float MidDist = DW_OcclusionMidDistance(k, T);
		const float2 MidXY = DW_OcclusionXYAt(Pos, UpDir, MidDist);
		Shadow = DW_OcclusionAccumulate(Shadow, HeightBilinear(MidXY.x, MidXY.y, Level) + T.HeightBase, Pos.z, MidDist, T);
		Shadow = DW_OcclusionAccumulate(Shadow, HeightBilinear(XY.x, XY.y, Level) + T.HeightBase, Pos.z, TapDist, T);
	}
	return Shadow;
}

DreamWind::Hlsl::FDreamWindSample FDreamWindTerrainCpuData::ApplyAll(DreamWind::Hlsl::FDreamWindSample S, const DreamWind::Hlsl::FDreamWindTerrainParams& T, const DreamWind::Hlsl::float3& Pos) const
{
	using namespace DreamWind::Hlsl;
	const float2 UV = DW_TerrainUV(Pos, T);
	const float Inside = DW_TerrainInside(UV, T);
	if (Inside <= 0.0f)
	{
		return S;
	}
	S = DW_ApplyTerrain(S, ToHlsl(Sample(Pos.x, Pos.y)), T, Inside);
	return DW_ApplyOcclusion(S, OcclusionShadow(T, Pos, S.Velocity), T);
}

UDreamWindSubsystem::UDreamWindSubsystem()
{
}

UDreamWindSubsystem* UDreamWindSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine)
	{
		return nullptr;
	}
	const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	return World ? World->GetSubsystem<UDreamWindSubsystem>() : nullptr;
}

bool UDreamWindSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World)
	{
		return false;
	}
	return World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Editor;
}

void UDreamWindSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// A door or window opened or closed: the walls there are looked at again (the runtime terrain map, its CPU grid).
	if (UDreamWorldSubsystem* Clock = Collection.InitializeDependency<UDreamWorldSubsystem>())
	{
		PortalChangedHandle = Clock->OnPortalChanged.AddWeakLambda(this, [this](const FBox& Bounds) { MarkObstaclesDirty(Bounds); });
	}

	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	BaseWind = Settings->DefaultWind;
	CurrentWind = BaseWind;
	WindTime = 0.0;
	TimeScale = 1.0f;

	VolumeRenderer = MakeShared<FDreamWindVolumeRenderer, ESPMode::ThreadSafe>();
	VolumeRendererFar = MakeShared<FDreamWindVolumeRenderer, ESPMode::ThreadSafe>();

	if (FApp::CanEverRender())
	{
		ViewExtension = FSceneViewExtensions::NewExtension<FDreamWindViewExtension>(GetWorld(), this);
	}

	if (Settings->DefaultTerrainMap.IsValid())
	{
		if (UDreamWindTerrainMap* DefaultMap = Cast<UDreamWindTerrainMap>(Settings->DefaultTerrainMap.TryLoad()))
		{
			SetTerrainMap(DefaultMap);
			bTerrainMapExplicit = false;
		}
	}

	// A first frame of data so samples taken before the first tick already see the default wind.
	UpdateQualityTier(0.0f);
	GatherSources();
	BuildFrameData(0.0f);
}

void UDreamWindSubsystem::PostInitialize()
{
	Super::PostInitialize();
}

void UDreamWindSubsystem::Deinitialize()
{
	if (UDreamWorldSubsystem* Clock = GetWorld() ? GetWorld()->GetSubsystem<UDreamWorldSubsystem>() : nullptr)
	{
		Clock->OnPortalChanged.Remove(PortalChangedHandle);
	}
	if (ViewExtension.IsValid())
	{
		ViewExtension->SetFluid(nullptr);
		ViewExtension->Detach();
		ViewExtension.Reset();
	}

	if (VolumeRenderer.IsValid())
	{
		VolumeRenderer->EnqueueReset();
		VolumeRenderer.Reset();
	}
	if (VolumeRendererFar.IsValid())
	{
		VolumeRendererFar->EnqueueReset();
		VolumeRendererFar.Reset();
	}
	if (Fluid.IsValid())
	{
		Fluid->EnqueueReset();
		Fluid.Reset();
	}
	if (bFluidDistanceFieldRequested)
	{
		DreamWind::DistanceField::Request(false);
		bFluidDistanceFieldRequested = false;
	}
	// (Its captures and render commands hold only resources the render thread keeps alive; flush before letting go.
	// The probes' readbacks likewise.)
	if (TerrainField.IsValid() || Probes.IsValid())
	{
		FlushRenderingCommands();
		TerrainField.Reset();
		Probes.Reset();
	}

	if (EngineWindComponent)
	{
		if (EngineWindComponent->IsRegistered())
		{
			EngineWindComponent->UnregisterComponent();
		}
		EngineWindComponent->DestroyComponent();
		EngineWindComponent = nullptr;
	}

	SourceComponents.Reset();
	MoverComponents.Reset();
	Impulses.Reset();

	Super::Deinitialize();
}

bool UDreamWindSubsystem::IsTickable() const
{
	return Super::IsTickable() && !IsTemplate() && GetWorld() != nullptr;
}

bool UDreamWindSubsystem::IsTickableInEditor() const
{
	return UDreamWindSettings::Get()->bTickInEditor;
}

float UDreamWindSubsystem::GetTimeScale() const
{
	return DreamWind::GCVarTimeScale >= 0.0f ? DreamWind::GCVarTimeScale : TimeScale;
}

TStatId UDreamWindSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDreamWindSubsystem, STATGROUP_Tickables);
}

// -------------------------------------------------------------------------------------------------
// Tick
// -------------------------------------------------------------------------------------------------

void UDreamWindSubsystem::Tick(float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_DreamWindTick);
	Super::Tick(DeltaTime);

	UWorld* World = GetWorld();
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	if (!World || !Settings)
	{
		return;
	}

	const bool bCanRender = FApp::CanEverRender() && World->Scene != nullptr && !IsRunningDedicatedServer();
	const bool bWasEnabled = bEnabledThisFrame;
	bEnabledThisFrame = DreamWind::IsWindEnabledBySettings(Settings);
	if (!bEnabledThisFrame)
	{
		FrameData.Sources.Reset();
		FrameData.P0 = FVector4f(1, 0, 0, 0);
		FrameData.V1.W = 0.0f;
		FrameData.V3.W = 0.0f;
		if (bWasEnabled)
		{
			// Stop the fluid and publish calm once. Otherwise the last probes and materials stay windy.
			UpdateVolume(0.0f);
			if (bCanRender)
			{
				UpdateEngineWindSource();
				UpdateMaterialParameterCollection();
			}
		}
		return;
	}

	const float WindDelta = DeltaTime * GetTimeScale();
	WindTime += WindDelta;

	AdvanceGlobalWind(DeltaTime);
	UpdateQualityTier(DeltaTime);
	GatherSources();
	BuildFrameData(DeltaTime);
	GatherMovers();

	// The runtime terrain map's CPU grid: wherever there is collision (a dedicated server too), not only where it renders.
	const bool bRuntimeTerrain = (DreamWind::GCVarRuntimeTerrain >= 0 ? DreamWind::GCVarRuntimeTerrain != 0 : Settings->bRuntimeTerrain) && Settings->bTerrainEnabled;
	if (bRuntimeTerrain)
	{
		if (!TerrainGrid.IsValid())
		{
			TerrainGrid = MakeShared<FDreamWindTerrainGrid, ESPMode::ThreadSafe>();
		}
		if (!bTerrainGridPinned)
		{
			TerrainGrid->Update(*World, FindFocusLocation(), GetGlobalWindDirection());
		}
		FrameData.TerrainGrid = TerrainGrid->GetSnapshot();
	}
	else
	{
		TerrainGrid.Reset();
		FrameData.TerrainGrid.Reset();
	}

	if (bCanRender)
	{
		ResolveAssets();
		UpdateEngineWindSource();
		UpdateTerrainTexture();
		UpdateRuntimeTerrain();
		UpdateVolume(WindDelta);
		UpdateMaterialParameterCollection();
	}

	if (Settings->bShowDebugText)
	{
		UpdateDebugDisplay();
	}
	if (DreamWind::GCVarDebugDraw > 0)
	{
		DrawDebug();
	}

	++TickCounter;
}

void UDreamWindSubsystem::UpdateQualityTier(float DeltaTime)
{
	const FDreamWindQualityTier Wanted = FDreamWindQualityTier::Resolve(*UDreamWindSettings::Get(), FDreamWindQualityTier::CurrentLevel());
	if (!bTierValid)
	{
		Tier = Wanted;
		bTierValid = true;
		VolumeFade = 1.0f;
		return;
	}
	// The same grids: the new level at once (iterations, how often the far level steps), the volume fading in if it was
	// out. Other grids: the volume fades out over half a second first, then the new ones start (afresh: as the consumers
	// had the wind without them) and fade in -- nothing jumps when the level changes at run time.
	const bool bSame = Wanted.SameLayout(Tier);
	const float Rate = FMath::Max(DeltaTime, 0.0f) / 0.5f;
	if (bSame || !Tier.bVolume || VolumeFade <= 0.0f)
	{
		if (!bSame)
		{
			UE_LOG(LogDreamWind, Log, TEXT("Wind quality %d -> %d: near %dx%dx%d at %.0f cm%s."), Tier.Level, Wanted.Level, Wanted.NearResolution.X, Wanted.NearResolution.Y,
				Wanted.NearResolution.Z, Wanted.NearCell, Wanted.bVolume ? (Wanted.bFar ? TEXT(", far level on") : TEXT(", no far level")) : TEXT(" (no volume)"));
			bFluidHistoryDirty = true;
			bVolumeHistoryDirty = true;
			bVolumeHistoryDirtyFar = true;
			bFluidFloorValid = false;
			VolumeFade = 0.0f;
		}
		Tier = Wanted;
		VolumeFade = FMath::Min(VolumeFade + Rate, 1.0f);
	}
	else
	{
		VolumeFade = FMath::Max(VolumeFade - Rate, 0.0f);
	}
}

void UDreamWindSubsystem::AdvanceGlobalWind(float DeltaTime)
{
	if (bBlending)
	{
		BlendElapsed += DeltaTime;
		const float T = BlendDuration > 0.0f ? FMath::Clamp(BlendElapsed / BlendDuration, 0.0f, 1.0f) : 1.0f;
		BaseWind = DreamWind::LerpWind(BlendFromWind, BlendToWind, FMath::SmoothStep(0.0f, 1.0f, T));
		if (T >= 1.0f)
		{
			BaseWind = BlendToWind;
			bBlending = false;
		}
	}
	ApplyWindModifiers();
}

void UDreamWindSubsystem::ApplyWindModifiers()
{
	CurrentWind = BaseWind;
	if (WindLocks.Num() > 0)
	{
		const FVector4& Lock = WindLocks.Last().Value;
		CurrentWind.Direction = FVector(Lock.X, Lock.Y, Lock.Z);
		CurrentWind.Speed = float(Lock.W);
	}
	float Scale = 1.0f;
	for (const TPair<FName, float>& Entry : WindScales)
	{
		Scale *= Entry.Value;
	}
	CurrentWind.Speed *= Scale;
}

void UDreamWindSubsystem::SetWindScale(FName Source, float Scale)
{
	WindScales.Add(Source, FMath::IsFinite(Scale) ? FMath::Clamp(Scale, 0.0f, 1.0f) : 1.0f);
	ApplyWindModifiers();
}

void UDreamWindSubsystem::LockWind(FName Source, FVector Direction, float Speed)
{
	WindLocks.RemoveAll([Source](const TPair<FName, FVector4>& Lock) { return Lock.Key == Source; });
	const FVector Dir = DreamWind::SafeDirection(Direction);
	WindLocks.Emplace(Source, FVector4(Dir.X, Dir.Y, Dir.Z, FMath::IsFinite(Speed) ? FMath::Max(Speed, 0.0f) : 0.0f));
	ApplyWindModifiers();
}

void UDreamWindSubsystem::ClearWindModifier(FName Source)
{
	WindScales.Remove(Source);
	WindLocks.RemoveAll([Source](const TPair<FName, FVector4>& Lock) { return Lock.Key == Source; });
	ApplyWindModifiers();
}

void UDreamWindSubsystem::GatherSources()
{
	FrameData.Sources.Reset();
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	const double Now = WindTime;
	const float DeltaTime = static_cast<float>(FApp::GetDeltaTime());

	// impulses
	for (int32 Index = Impulses.Num() - 1; Index >= 0; --Index)
	{
		FActiveImpulse& Impulse = Impulses[Index];
		if (Now >= Impulse.EndTime && Impulse.bApplied)
		{
			Impulses.RemoveAtSwap(Index);
			continue;
		}
		Impulse.bApplied = true;
		float Envelope = 1.0f;
		if (Impulse.FadeOutTime > 0.0f)
		{
			Envelope = FMath::Clamp(static_cast<float>((Impulse.EndTime - Now) / Impulse.FadeOutTime), 0.0f, 1.0f);
		}
		if (Envelope > 0.0f)
		{
			FrameData.Sources.Add(PackSource(Impulse.Desc, Envelope));
		}
	}

	// components
	for (int32 Index = SourceComponents.Num() - 1; Index >= 0; --Index)
	{
		UDreamWindSourceComponent* Component = SourceComponents[Index].Get();
		if (!Component || !IsValid(Component))
		{
			SourceComponents.RemoveAtSwap(Index);
			continue;
		}
		FDreamWindSourceDesc Desc;
		if (Component->BuildSourceDesc(Desc, DeltaTime))
		{
			if (Component->CullDistance > 0.0f && bHasViewOrigin)
			{
				if (FVector::DistSquared(Desc.Position, VolumeCenter) > FMath::Square(Component->CullDistance + Desc.GetBoundingRadius()))
				{
					continue;
				}
			}
			FrameData.Sources.Add(PackSource(Desc, 1.0f));
		}
	}

	// The rooms (UDreamInteriorComponent): calm inside -- a shelter box, to the CPU sample in full and to the fluid as a
	// slow pull (its walls make the room; the draught through its openings must live). Their open doors and windows that
	// let the air through: the outdoor wind across each blows in or out of it, a short jet (the fluid also carves them
	// out of its walls, UpdateFluid).
	if (const UDreamWorldSubsystem* Clock = UDreamWorldSubsystem::Get(this))
	{
		const FVector Outdoor = DreamWind::SafeDirection(CurrentWind.Direction) * double(CurrentWind.Speed);
		for (const UDreamInteriorComponent* Room : Clock->GetInteriors())
		{
			if (!Room->bShelterWind)
			{
				continue;
			}
			FDreamWindSourceDesc Desc;
			Desc.Type = EDreamWindSourceType::Shelter;
			Desc.Position = Room->GetCenter();
			Desc.BoxExtent = Room->Extent.GetAbs();
			Desc.BoxRotation = Room->GetRotation().Rotator();
			Desc.Radius = Desc.GetBoundingRadius();
			Desc.Strength = 0.0f;
			Desc.InjectRate = 1.0f;
			Desc.InnerRadiusFraction = 0.8f;
			FrameData.Sources.Add(PackSource(Desc, 1.0f));
		}
		for (const UDreamPortalComponent* Portal : Clock->GetPortals())
		{
			const float Ventilation = Portal->GetVentilation();
			const FVector Out = Portal->GetOutward();
			const float Across = float(FVector::DotProduct(Outdoor, Out));
			const float Strength = FMath::Abs(Across) * Ventilation * 0.6f;
			if (Strength < 1.0f)
			{
				continue;
			}
			FDreamWindSourceDesc Desc;
			Desc.Type = EDreamWindSourceType::Directional;
			Desc.Position = Portal->GetComponentLocation();
			Desc.Direction = Across >= 0.0f ? Out : -Out;
			Desc.Radius = 0.5f * FMath::Max(Portal->Width * Ventilation, Portal->Height);
			Desc.Stretch = 2.5f;
			Desc.Strength = Strength;
			Desc.InjectRate = 10.0f;
			Desc.InnerRadiusFraction = 0.3f;
			FrameData.Sources.Add(PackSource(Desc, 1.0f));
		}
	}

	// shelters first (they are structure, and a calm one has strength 0), then strongest first,
	// then cap what the GPU sees
	FrameData.Sources.Sort([](const DreamWind::Hlsl::FDreamWindSourceData& A, const DreamWind::Hlsl::FDreamWindSourceData& B)
	{
		const bool bShelterA = int32(A.Misc.x) == DW_SOURCE_SHELTER;
		const bool bShelterB = int32(B.Misc.x) == DW_SOURCE_SHELTER;
		if (bShelterA != bShelterB)
		{
			return bShelterA;
		}
		return FMath::Abs(A.DirectionStrength.w) > FMath::Abs(B.DirectionStrength.w);
	});
	const int32 MaxSources = FMath::Max(1, Settings ? Settings->MaxGpuSources : 64);
	if (FrameData.Sources.Num() > MaxSources)
	{
		FrameData.Sources.SetNum(MaxSources);
	}
}

DreamWind::Hlsl::FDreamWindSourceData UDreamWindSubsystem::PackSource(const FDreamWindSourceDesc& Desc, float StrengthScale)
{
	using namespace DreamWind::Hlsl;
	const FVector Dir = DreamWind::SafeDirection(Desc.Direction);
	FDreamWindSourceData S;
	// PositionRadius.w stays the footprint radius R the shader scales by; the bounding sphere of a
	// stretched jet is what the culling uses (GetBoundingRadius), not this
	S.PositionRadius    = float4(float(Desc.Position.X), float(Desc.Position.Y), float(Desc.Position.Z), FMath::Max(Desc.Type == EDreamWindSourceType::Shelter ? Desc.GetBoundingRadius() : Desc.Radius, 1.0f));
	S.DirectionStrength = float4(float(Dir.X), float(Dir.Y), float(Dir.Z), Desc.Strength * StrengthScale);
	S.Misc              = float4(float(static_cast<int32>(Desc.Type)), FMath::Max(Desc.InjectRate, 0.0f), FMath::Clamp(Desc.InnerRadiusFraction, 0.0f, 1.0f), FMath::Max(Desc.Stretch, 1.0f));
	S.BoxExtent         = float4(0.0f, 0.0f, 0.0f, 0.0f);
	S.BoxRotation       = float4(0.0f, 0.0f, 0.0f, 1.0f);
	if (Desc.Type == EDreamWindSourceType::Shelter)
	{
		const FVector Ext = Desc.BoxExtent.GetAbs().ComponentMax(FVector(1.0));
		const FQuat Q = Desc.BoxRotation.Quaternion().GetNormalized();
		S.BoxExtent   = float4(float(Ext.X), float(Ext.Y), float(Ext.Z), 0.0f);
		S.BoxRotation = float4(float(Q.X), float(Q.Y), float(Q.Z), float(Q.W));
	}
	else if (Desc.Type == EDreamWindSourceType::Twister)
	{
		S.BoxExtent = float4(Desc.Updraft * StrengthScale, Desc.Inflow * StrengthScale, 0.0f, 0.0f);
	}
	return S;
}

void UDreamWindSubsystem::BuildFrameData(float DeltaTime)
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	const FVector Dir = DreamWind::SafeDirection(CurrentWind.Direction);

	FrameData.P0 = FVector4f(float(Dir.X), float(Dir.Y), float(Dir.Z), CurrentWind.Speed);
	FrameData.P1 = FVector4f(CurrentWind.GustStrength, CurrentWind.GustWavelength, CurrentWind.GustSpeedScale, CurrentWind.GustFrequency);
	FrameData.P2 = FVector4f(CurrentWind.TurbulenceStrength, CurrentWind.TurbulenceWavelength, static_cast<float>(WindTime), static_cast<float>(Settings->Seed));

	// Volume windows for this frame. Whether they are actually driven is decided in UpdateVolume,
	// which flips V1.w / V3.w back to 0 when this world does not own the render targets.
	const FVector RawCenter = ChooseVolumeCenter();
	const FIntVector Res = Tier.NearResolution;
	const FIntVector ResFar = Tier.FarResolution;
	const float Voxel = Tier.NearCell;
	const float VoxelFar = Tier.FarCell;
	// The far level steps every FarInterval frames and keeps its window in between (its volume is where it was solved).
	bFarStepThisFrame = Tier.FarInterval <= 1 || bFluidHistoryDirty || (TickCounter % uint64(Tier.FarInterval)) == 0;
	const bool bFluid = DreamWind::IsFluidWanted(Settings) && DreamWind::IsVolumeEnabledBySettings(Settings) && Tier.bVolume;
	if (bFluid)
	{
		// The fluid's grids sit on the ground (the air that shows is near it) in whole cells of the world.
		if (!bFluidFloorValid)
		{
			FluidFloorZ = FluidFloorZFar = -1.0e30;
			bFarStepThisFrame = true;
		}
		VolumeCenter = ChooseFluidCenter(RawCenter, Res, Voxel, FluidFloorZ);
		if (bFarStepThisFrame)
		{
			VolumeCenterFar = ChooseFluidCenter(RawCenter, ResFar, VoxelFar, FluidFloorZFar);
		}
		bFluidFloorValid = true;
	}
	else
	{
		VolumeCenter = SnapToVoxels(RawCenter, Voxel);
		VolumeCenterFar = SnapToVoxels(RawCenter, VoxelFar);
		bFluidFloorValid = false;
		bFarStepThisFrame = true;
	}
	const FVector3f Extent(float(Res.X) * Voxel, float(Res.Y) * Voxel, float(Res.Z) * Voxel);
	const FVector3f ExtentFar(float(ResFar.X) * VoxelFar, float(ResFar.Y) * VoxelFar, float(ResFar.Z) * VoxelFar);
	FrameData.V0 = FVector4f(float(VolumeCenter.X), float(VolumeCenter.Y), float(VolumeCenter.Z), Settings->VolumeBorderFade);
	FrameData.V1 = FVector4f(1.0f / Extent.X, 1.0f / Extent.Y, 1.0f / Extent.Z, 0.0f);
	FrameData.V2 = FVector4f(float(VolumeCenterFar.X), float(VolumeCenterFar.Y), float(VolumeCenterFar.Z), Settings->VolumeBorderFade);
	FrameData.V3 = FVector4f(1.0f / ExtentFar.X, 1.0f / ExtentFar.Y, 1.0f / ExtentFar.Z, 0.0f);
	FrameData.VolumeTexture = nullptr;
	FrameData.VolumeFarTexture = nullptr;

	// Terrain map: geometry from the active map; enabled only when both the map and its texture exist
	// (the texture flag is finalised in UpdateTerrainTexture, the CPU side needs only the map).
	const bool bTerrain = Settings->bTerrainEnabled && TerrainCpu.IsValid() && TerrainCpu->Bounds.bIsValid;
	if (bTerrain)
	{
		const FVector2D Size = TerrainCpu->Bounds.GetSize();
		FrameData.T0 = FVector4f(float(TerrainCpu->Bounds.Min.X), float(TerrainCpu->Bounds.Min.Y), 1.0f / float(FMath::Max(Size.X, 1.0)), 1.0f / float(FMath::Max(Size.Y, 1.0)));
		FrameData.T1 = FVector4f(1.0f, Settings->TerrainSteerScale, Settings->TerrainSpeedScale, TerrainCpu->TexelSize());
		const float Occlusion = DreamWind::GCVarOcclusion == 0 ? 0.0f : Settings->OcclusionStrength;
		FrameData.T2 = FVector4f(Occlusion, Settings->OcclusionRange, Settings->OcclusionSlope, TerrainCpu->HeightBase);
	}
	else
	{
		FrameData.T0 = FVector4f::Zero();
		FrameData.T1 = FVector4f::Zero();
		FrameData.T2 = FVector4f::Zero();
	}
	FrameData.TerrainCpu = bTerrain ? TerrainCpu : nullptr;
	FrameData.bGpuBakedShadow = Tier.bBakedShadow;
	FrameData.TerrainTexture = nullptr;
	FrameData.FrameNumber = GFrameCounter;
}

FVector UDreamWindSubsystem::ChooseVolumeCenter() const
{
	FVector Center = VolumeCenter;
	if (bVolumeCenterOverridden)
	{
		Center = VolumeCenterOverride;
	}
	else
	{
		Center = FindFocusLocation();
	}

	return Center;
}

FVector UDreamWindSubsystem::SnapToVoxels(const FVector& Center, float VoxelSize) const
{
	if (!UDreamWindSettings::Get()->bVolumeSnapToVoxels)
	{
		return Center;
	}
	const double Voxel = FMath::Max(VoxelSize, 1.0f);
	return FVector(
		FMath::RoundToDouble(Center.X / Voxel) * Voxel,
		FMath::RoundToDouble(Center.Y / Voxel) * Voxel,
		FMath::RoundToDouble(Center.Z / Voxel) * Voxel);
}

bool UDreamWindSubsystem::FindGroundHeight(const FVector& Position, double& OutZ) const
{
	if (const FDreamWindTerrainGridData* Grid = FrameData.TerrainGrid.Get())
	{
		const float Z = Grid->HeightAt(Position.X, Position.Y);
		if (DreamWind::Hlsl::DW_HeightKnown(Z))
		{
			OutZ = Z;
			return true;
		}
	}
	if (TerrainCpu.IsValid() && TerrainCpu->IsInside(Position.X, Position.Y))
	{
		OutZ = double(TerrainCpu->HeightAt(Position.X, Position.Y, 0)) + TerrainCpu->HeightBase;
		return true;
	}
	return false;
}

FVector UDreamWindSubsystem::ChooseFluidCenter(const FVector& Camera, const FIntVector& Res, float CellSize, double& InOutFloorZ) const
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	const double H = FMath::Max(CellSize, 1.0f);
	const FVector Half = FVector(Res) * H * 0.5;
	// The ground: the lowest top surface the terrain maps know within 10 m (the camera's own cell may be a roof beside it).
	double Ground = TNumericLimits<double>::Max();
	for (int32 DY = -2; DY <= 2; ++DY)
	{
		for (int32 DX = -2; DX <= 2; ++DX)
		{
			double Z = 0.0;
			if (FindGroundHeight(Camera + FVector(DX * 500.0, DY * 500.0, 0.0), Z))
			{
				Ground = FMath::Min(Ground, Z);
			}
		}
	}
	if (Ground == TNumericLimits<double>::Max())
	{
		Ground = Camera.Z - 200.0;   // nothing known below: a standing eye's height
	}
	// On the ground, a few cells into it; a camera high above keeps to the middle; one below the top surface (a cave,
	// under a roof) stays inside.
	double Floor = FMath::Max(Ground - FMath::Max(Settings->FluidCellsBelowGround, 1) * H, Camera.Z - Half.Z);
	Floor = FMath::Min(Floor, Camera.Z - 2.0 * H);
	Floor = FMath::FloorToDouble(Floor / H) * H;
	if (FMath::Abs(Floor - InOutFloorZ) >= 2.0 * H)
	{
		InOutFloorZ = Floor;
	}
	const double OriginX = FMath::RoundToDouble((Camera.X - Half.X) / H) * H;
	const double OriginY = FMath::RoundToDouble((Camera.Y - Half.Y) / H) * H;
	return FVector(OriginX + Half.X, OriginY + Half.Y, InOutFloorZ + Half.Z);
}

void UDreamWindSubsystem::ReportViewOrigin(const FVector& ViewOrigin, bool bIsGameView)
{
	// A game view beats editor views of the same world (PIE-in-editor viewport vs. level viewport).
	if (bHasGameViewOrigin && !bIsGameView)
	{
		return;
	}
	LatestViewOrigin = ViewOrigin;
	bHasViewOrigin = true;
	bHasGameViewOrigin |= bIsGameView;
}

uint32 UDreamWindSubsystem::RequestDistanceFieldProbe(UTextureRenderTarget2D* Target, FVector Center, float Size)
{
	FTextureRenderTargetResource* Resource = Target ? Target->GameThread_GetRenderTargetResource() : nullptr;
	if (!Resource || !ViewExtension.IsValid() || !FApp::CanEverRender())
	{
		return 0;
	}
	DreamWind::DistanceField::FProbeRequest Request;
	Request.Target = Resource;
	Request.Resolution = FIntPoint(Target->SizeX, Target->SizeY);
	Request.Center = Center;
	Request.Size = FMath::Max(Size, 1.0f);
	ViewExtension->QueueDistanceProbe(Request);
	// (One probe at a time: a second request before the first is written replaces it.)
	return ViewExtension->GetDistanceProbeCount() + 1;
}

uint32 UDreamWindSubsystem::GetDistanceProbeCount() const
{
	return ViewExtension.IsValid() ? ViewExtension->GetDistanceProbeCount() : 0;
}

void UDreamWindSubsystem::OverrideVolumeCenter(FVector Center, bool bEnable)
{
	VolumeCenterOverride = Center;
	bVolumeCenterOverridden = bEnable;
}

// -------------------------------------------------------------------------------------------------
// Assets, engine bridge, materials, volume
// -------------------------------------------------------------------------------------------------

void UDreamWindSubsystem::ResolveAssets()
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	const double Now = FPlatformTime::Seconds();
	const bool bRetryDue = (Now - LastAssetResolveTime) > 5.0;

	if (!VolumeTexture && bRetryDue && DreamWind::IsVolumeEnabledBySettings(Settings) && Settings->VolumeTexture.IsValid())
	{
		VolumeTexture = Cast<UTextureRenderTargetVolume>(Settings->VolumeTexture.TryLoad());
		if (!VolumeTexture && !bAssetsResolved)
		{
			UE_LOG(LogDreamWind, Warning, TEXT("Volume render target '%s' not found. The dynamic wind volume is off until Tools > DreamWind > Setup Assets has run."), *Settings->VolumeTexture.ToString());
		}
	}

	if (!VolumeFarTexture && bRetryDue && Settings->bVolumeFarLevel && DreamWind::IsVolumeEnabledBySettings(Settings) && Settings->VolumeFarTexture.IsValid())
	{
		VolumeFarTexture = Cast<UTextureRenderTargetVolume>(Settings->VolumeFarTexture.TryLoad());
		if (!VolumeFarTexture && !bAssetsResolved)
		{
			UE_LOG(LogDreamWind, Warning, TEXT("Far volume render target '%s' not found. Run Tools > DreamWind > Setup Assets, or turn the far level off."), *Settings->VolumeFarTexture.ToString());
		}
	}

	if (!TerrainTexture && bRetryDue && Settings->bTerrainEnabled && Settings->TerrainTexture.IsValid())
	{
		TerrainTexture = Cast<UTextureRenderTarget2D>(Settings->TerrainTexture.TryLoad());
		bTerrainTextureDirty = TerrainTexture != nullptr;
		if (!TerrainTexture && !bAssetsResolved)
		{
			UE_LOG(LogDreamWind, Warning, TEXT("Terrain render target '%s' not found. Materials ignore the terrain map until Tools > DreamWind > Setup Assets has run."), *Settings->TerrainTexture.ToString());
		}
	}

	// (The volumes are made writable where they are written, by the world that owns them: UpdateVolume.)
	if (bRetryDue)
	{
		LastAssetResolveTime = Now;
		bAssetsResolved = true;
	}
}

void UDreamWindSubsystem::UpdateEngineWindSource()
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	UWorld* World = GetWorld();

	if (!bEnabledThisFrame || !Settings->bDriveEngineWindSource)
	{
		if (EngineWindComponent)
		{
			if (EngineWindComponent->IsRegistered())
			{
				EngineWindComponent->UnregisterComponent();
			}
			EngineWindComponent->DestroyComponent();
			EngineWindComponent = nullptr;
		}
		return;
	}

	if (!EngineWindComponent)
	{
		// Owner-less, transient, registered straight into the world like FPreviewScene does, so the
		// level is never dirtied and nothing shows in the outliner.
		EngineWindComponent = NewObject<UWindDirectionalSourceComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		EngineWindComponent->bAutoActivate = true;
		EngineWindComponent->bPointWind = false;
		EngineWindComponent->Strength = Settings->EngineWindStrength;
		EngineWindComponent->Speed = 0.0f;
		EngineWindComponent->MinGustAmount = 0.0f;
		EngineWindComponent->MaxGustAmount = 0.0f;
		EngineWindComponent->RegisterComponentWithWorld(World);
		LastEngineDirection = FVector::ZeroVector;
		LastEngineSpeed = LastEngineMinGust = LastEngineMaxGust = LastEngineStrength = -1.0f;
	}

	const FVector Dir = DreamWind::SafeDirection(CurrentWind.Direction);
	const float Speed = CurrentWind.Speed * Settings->EngineWindSpeedScale;
	const float MinGust = 0.0f;
	const float MaxGust = Speed * FMath::Max(CurrentWind.GustStrength, 0.0f);
	const float Strength = Settings->EngineWindStrength;

	if (!Dir.Equals(LastEngineDirection, 1e-4))
	{
		EngineWindComponent->SetWorldRotation(Dir.Rotation());
		LastEngineDirection = Dir;
	}
	if (!FMath::IsNearlyEqual(Speed, LastEngineSpeed, 1e-4f))
	{
		EngineWindComponent->SetSpeed(Speed);
		LastEngineSpeed = Speed;
	}
	if (!FMath::IsNearlyEqual(MinGust, LastEngineMinGust, 1e-4f))
	{
		EngineWindComponent->SetMinimumGustAmount(MinGust);
		LastEngineMinGust = MinGust;
	}
	if (!FMath::IsNearlyEqual(MaxGust, LastEngineMaxGust, 1e-4f))
	{
		EngineWindComponent->SetMaximumGustAmount(MaxGust);
		LastEngineMaxGust = MaxGust;
	}
	if (!FMath::IsNearlyEqual(Strength, LastEngineStrength, 1e-4f))
	{
		EngineWindComponent->SetStrength(Strength);
		LastEngineStrength = Strength;
	}
}

void UDreamWindSubsystem::UpdateMaterialParameterCollection()
{
	// The plugin's shared collection, written through the world clock (one instance, unchanged values skipped).
	UDreamWorldSubsystem* Shared = UDreamWorldSubsystem::Get(this);
	if (!Shared)
	{
		return;
	}
	using namespace DreamWind::Hlsl;
	Shared->SetVectorParameter(DreamWind::Names::MPC_P0, ToLinearColor(ToHlsl(FrameData.P0)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_P1, ToLinearColor(ToHlsl(FrameData.P1)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_P2, ToLinearColor(ToHlsl(FrameData.P2)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_V0, ToLinearColor(ToHlsl(FrameData.V0)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_V1, ToLinearColor(ToHlsl(FrameData.V1)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_V2, ToLinearColor(ToHlsl(FrameData.V2)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_V3, ToLinearColor(ToHlsl(FrameData.V3)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_T0, ToLinearColor(ToHlsl(FrameData.T0)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_T1, ToLinearColor(ToHlsl(FrameData.T1)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_T2, ToLinearColor(ToHlsl(FrameData.GpuT2())));
	Shared->SetVectorParameter(DreamWind::Names::MPC_L1Near, ToLinearColor(ToHlsl(FrameData.L1Near)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_L1Far, ToLinearColor(ToHlsl(FrameData.L1Far)));
	Shared->SetVectorParameter(DreamWind::Names::MPC_L1Params, ToLinearColor(ToHlsl(FrameData.L1Params)));
}

void UDreamWindSubsystem::UpdateRuntimeTerrain()
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	UWorld* World = GetWorld();
	FrameData.L1Near = FVector4f::Zero();
	FrameData.L1Far = FVector4f::Zero();
	FrameData.L1Params = FVector4f::Zero();
	// The maps are shared by every world: computed only by the one that owns them (afresh when they come back to it).
	bool bRedrawAll = false;
	const bool bWanted = DreamWind::GCVarRuntimeTerrain >= 0 ? DreamWind::GCVarRuntimeTerrain != 0 : Settings->bRuntimeTerrain;
	const bool bRun = bWanted && Tier.bRuntimeTerrain && Settings->bTerrainEnabled && World && FApp::CanEverRender() && GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM5
		&& RuntimeTerrainWriter.Acquire(World, bRedrawAll);
	if (!bRun)
	{
		if (TerrainField.IsValid())
		{
			TerrainField->Stop();
		}
		return;
	}
	if (!TerrainField.IsValid())
	{
		TerrainField = MakeShared<FDreamWindTerrainField>();
	}
	TerrainField->Update(*World, FindFocusLocation(), GetGlobalWindDirection(), bRedrawAll);
	FrameData.L1Near = TerrainField->GetNearLevel();
	FrameData.L1Far = TerrainField->GetFarLevel();
	FrameData.L1Params = TerrainField->GetParams();
	if (DreamWind::GCVarOcclusion == 0)
	{
		FrameData.L1Params.X = 0.0f;
	}
	FrameData.L1NearDerived = TerrainField->GetNearDerived();
	FrameData.L1FarDerived = TerrainField->GetFarDerived();
	FrameData.L1NearHeight = TerrainField->GetNearHeight();
	FrameData.L1FarHeight = TerrainField->GetFarHeight();
}

void UDreamWindSubsystem::MarkObstaclesDirty(FBox Bounds)
{
	if (TerrainField.IsValid())
	{
		TerrainField->MarkDirty(Bounds);
	}
	if (TerrainGrid.IsValid())
	{
		TerrainGrid->MarkDirty(Bounds);
	}
}

uint32 UDreamWindSubsystem::GetTerrainCaptureCount() const
{
	return TerrainField.IsValid() ? TerrainField->GetCaptureCount() : 0;
}

uint32 UDreamWindSubsystem::GetTerrainDeriveCount() const
{
	return TerrainField.IsValid() ? TerrainField->GetDeriveCount() : 0;
}

void UDreamWindSubsystem::EnsureVolumeTextureMatches(UTextureRenderTargetVolume* Texture, const FIntVector& Res, const TSharedPtr<FDreamWindVolumeRenderer, ESPMode::ThreadSafe>& Renderer)
{
	const bool bMismatch =
		Texture->SizeX != Res.X || Texture->SizeY != Res.Y || Texture->SizeZ != Res.Z ||
		Texture->GetFormat() != PF_FloatRGBA || !Texture->bSupportsUAV;
	if (!bMismatch)
	{
		return;
	}
	UE_LOG(LogDreamWind, Log, TEXT("Re-initialising wind volume render target '%s' to %dx%dx%d RGBA16F with UAV support (in memory)."),
		*Texture->GetPathName(), Res.X, Res.Y, Res.Z);
	Texture->bSupportsUAV = true;
	Texture->bHDR = true;
	Texture->OverrideFormat = PF_FloatRGBA;
	Texture->ClearColor = FLinearColor::Transparent;
	Texture->Init(Res.X, Res.Y, Res.Z, PF_FloatRGBA);
	Texture->UpdateResourceImmediate(true);
	if (Renderer.IsValid())
	{
		Renderer->EnqueueReset();
	}
}

void UDreamWindSubsystem::UpdateVolume(float WindDelta)
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	UWorld* World = GetWorld();

	FrameData.V1.W = 0.0f;
	FrameData.V3.W = 0.0f;
	const bool bWasFluid = bFluidActive;
	bFluidActive = false;
	auto StopFluidSampling = [this]()
	{
		ProbeAsks.Reset();
		if (bFluidDistanceFieldRequested)
		{
			DreamWind::DistanceField::Request(false);
			bFluidDistanceFieldRequested = false;
		}
	};
	if (!bEnabledThisFrame || !DreamWind::IsVolumeEnabledBySettings(Settings) || !Tier.bVolume || !VolumeTexture || !VolumeRenderer.IsValid())
	{
		StopFluidSampling();
		if (bWasFluid && Fluid.IsValid())
		{
			Fluid->EnqueueReset();   // (its grids' memory back; it starts afresh when it runs again)
		}
		return;
	}

	// The volumes are shared by every world: only the world that owns them writes (and reads them as its wind field);
	// back from another world, their history is that world's wind and starts afresh.
	bool bRedrawAll = false;
	if (!VolumeWriter.Acquire(World, bRedrawAll))
	{
		StopFluidSampling();
		return;
	}
	if (bRedrawAll)
	{
		bVolumeHistoryDirty = true;
		bVolumeHistoryDirtyFar = true;
		bFluidHistoryDirty = true;
	}
	EnsureVolumeTextureMatches(VolumeTexture, Tier.NearResolution, VolumeRenderer);
	if (Tier.bFar && VolumeFarTexture && VolumeRendererFar.IsValid())
	{
		EnsureVolumeTextureMatches(VolumeFarTexture, Tier.FarResolution, VolumeRendererFar);
	}

	if (DreamWind::IsFluidWanted(Settings))
	{
		if (!bWasFluid)
		{
			bFluidHistoryDirty = true;
		}
		if (UpdateFluid(WindDelta, bRedrawAll))
		{
			// (the residual volume starts afresh if it is switched back to)
			bVolumeHistoryDirty = true;
			bVolumeHistoryDirtyFar = true;
			return;
		}
	}
	StopFluidSampling();

	if (UpdateVolumeLevel(WindDelta, VolumeTexture, VolumeRenderer, Tier.NearResolution, Tier.NearCell, VolumeCenter, PrevVolumeCenter, bVolumeHistoryDirty))
	{
		FrameData.V1.W = VolumeFade;
		FrameData.VolumeTexture = VolumeTexture;
	}
	if (Tier.bFar && VolumeFarTexture && VolumeRendererFar.IsValid())
	{
		if (UpdateVolumeLevel(WindDelta, VolumeFarTexture, VolumeRendererFar, Tier.FarResolution, Tier.FarCell, VolumeCenterFar, PrevVolumeCenterFar, bVolumeHistoryDirtyFar))
		{
			FrameData.V3.W = VolumeFade;
			FrameData.VolumeFarTexture = VolumeFarTexture;
		}
	}
}

bool UDreamWindSubsystem::UpdateFluid(float WindDelta, bool bRedrawAll)
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	FTextureRenderTargetResource* NearResource = VolumeTexture ? VolumeTexture->GameThread_GetRenderTargetResource() : nullptr;
	if (!NearResource)
	{
		return false;
	}
	if (!Fluid.IsValid())
	{
		Fluid = MakeShared<FDreamWindFluid, ESPMode::ThreadSafe>();
		if (ViewExtension.IsValid())
		{
			ViewExtension->SetFluid(Fluid);
		}
		bFluidHistoryDirty = true;
	}

	// The walls from the global distance field: ask the renderer to keep it while the fluid runs.
	const bool bWantDistanceField = (DreamWind::GCVarFluidDistanceField >= 0 ? DreamWind::GCVarFluidDistanceField != 0 : Settings->bFluidDistanceField)
		&& DreamWind::DistanceField::IsSupported();
	if (bWantDistanceField != bFluidDistanceFieldRequested)
	{
		DreamWind::DistanceField::Request(bWantDistanceField);
		bFluidDistanceFieldRequested = bWantDistanceField;
	}

	// One frame's time, kept to a usable range (a hitch runs the fluid a little slow; paused: nothing moves, the grids still follow).
	const float DeltaTime = WindDelta > 0.0f ? FMath::Clamp(WindDelta, 1.0f / 120.0f, 1.0f / 20.0f) : 0.0f;
	auto Level = [Settings](FTextureRenderTargetResource* Resource, const FIntVector& Res, float CellSize, const FVector& Center, const FVector4f& V0, const FVector4f& V1,
		int32 Iterations, float Vorticity, float Step)
	{
		FDreamWindFluid::FLevelArgs L;
		L.bEnabled = Resource != nullptr;
		L.Target = Resource;
		L.Resolution = Res;
		L.CellSize = CellSize;
		L.Origin = FVector3f(Center - FVector(Res) * CellSize * 0.5);
		L.V0 = V0;
		L.V1 = V1;
		L.PressureIterations = Iterations;
		L.Vorticity = Vorticity;
		L.DeltaTime = Step;
		// (per step toward the cells beside: a checkerboard shrinks by exp(-dt / damping) a step)
		L.Smoothing = Settings->FluidCheckerboardDamping > 0.0f ? 0.5f * (1.0f - FMath::Exp(-Step / Settings->FluidCheckerboardDamping)) : 0.0f;
		L.WallThickness = Settings->FluidWallThickness;
		return L;
	};
	FTextureRenderTargetResource* FarResource = (Tier.bFar && VolumeFarTexture) ? VolumeFarTexture->GameThread_GetRenderTargetResource() : nullptr;

	FDreamWindFluid::FStepArgs Args;
	Args.Frame = FrameData;
	Args.Background = DreamWind::Background::Gather(FrameData);
	Args.Near = Level(NearResource, Tier.NearResolution, Tier.NearCell, VolumeCenter, FrameData.V0, FrameData.V1, Tier.NearIterations, Tier.Vorticity, DeltaTime);
	Args.Near.bMacCormack = Tier.bMacCormack;
	Args.Far = Level(FarResource, Tier.FarResolution, Tier.FarCell, VolumeCenterFar, FrameData.V2, FrameData.V3, Tier.FarIterations, 0.0f, DeltaTime * float(FMath::Max(Tier.FarInterval, 1)));
	Args.Far.bStep = bFarStepThisFrame;
	// The far level's walls as thick in cm as a 1 m grid's (its coarse cells would otherwise swell every wall by metres).
	Args.Far.WallThickness = Settings->FluidWallThickness * FMath::Max(Tier.NearCell, FMath::Max(Settings->VolumeVoxelSize, 1.0f)) / FMath::Max(Tier.FarCell, 1.0f);
	Args.Relaxation = Settings->FluidPressureRelaxation;
	Args.NudgeTime = Settings->FluidNudgeTime;
	Args.SpongeTime = Settings->FluidSpongeTime;
	Args.SpongeCells = Settings->FluidSpongeCells;
	Args.MaxSpeed = Settings->FluidMaxSpeed;
	Args.bDistanceField = bWantDistanceField;
	Args.bShowDivergence = DreamWind::GCVarFluidShowDivergence != 0;
	Args.bReset = bFluidHistoryDirty || bRedrawAll;
	// The open doors and windows that let the air through, nearest first: carved out of the walls (as wide as they are open).
	if (const UDreamWorldSubsystem* Clock = UDreamWorldSubsystem::Get(this))
	{
		TArray<const UDreamPortalComponent*> Open;
		for (const UDreamPortalComponent* Portal : Clock->GetPortals())
		{
			if (Portal->GetVentilation() > 0.05f)
			{
				Open.Add(Portal);
			}
		}
		const FVector Here = VolumeCenter;
		Open.Sort([&Here](const UDreamPortalComponent& A, const UDreamPortalComponent& B)
		{
			return FVector::DistSquared(A.GetComponentLocation(), Here) < FVector::DistSquared(B.GetComponentLocation(), Here);
		});
		for (int32 i = 0; i < FMath::Min(Open.Num(), FDreamWindFluid::MaxPortals); ++i)
		{
			const UDreamPortalComponent* P = Open[i];
			const FQuat Q = P->GetComponentQuat();
			Args.Portals.Add(FVector4f(FVector3f(P->GetComponentLocation()), 0.0f));
			Args.Portals.Add(FVector4f(P->Depth * 0.5f, P->Width * 0.5f * P->GetVentilation(), P->Height * 0.5f, 0.0f));
			Args.Portals.Add(FVector4f(float(Q.X), float(Q.Y), float(Q.Z), float(Q.W)));
		}
	}
	if ((Args.bReset || !Settings->bFluidProbes) && Probes.IsValid())
	{
		Probes->Clear();
	}
	Fluid->EnqueueStep(MoveTemp(Args));
	bFluidHistoryDirty = false;
	FrameData.V1.W = VolumeFade;
	FrameData.V3.W = FarResource ? VolumeFade : 0.0f;

	// The points asked of SampleWindVisual since the last step, read from this step's volumes (answers a few frames on).
	if (Settings->bFluidProbes && ProbeAsks.Num() > 0)
	{
		if (!Probes.IsValid())
		{
			Probes = MakeShared<FDreamWindFluidProbes, ESPMode::ThreadSafe>();
		}
		FDreamWindFluidProbes::FRequest Request;
		for (const TPair<FName, FVector>& Ask : ProbeAsks)
		{
			Request.Keys.Add(Ask.Key);
			Request.Points.Add(FVector4f(FVector3f(Ask.Value), 0.0f));
		}
		Request.Near = NearResource;
		Request.Far = FarResource;
		Request.V0 = FrameData.V0;
		Request.V1 = FrameData.V1;
		Request.V2 = FrameData.V2;
		Request.V3 = FrameData.V3;
		Probes->Enqueue(MoveTemp(Request));
	}
	ProbeAsks.Reset();

	bFluidActive = true;
	FrameData.VolumeTexture = VolumeTexture;
	if (FarResource)
	{
		FrameData.VolumeFarTexture = VolumeFarTexture;
	}
	return true;
}

// DreamWind.Fluid.Stats: read the volumes back and log what they hold (a long run's health: no NaN, nothing running away).
static FAutoConsoleCommandWithWorld GDreamWindFluidStatsCommand(
	TEXT("DreamWind.Fluid.Stats"),
	TEXT("Read the wind volumes back (slow) and log the fluid's largest and mean deviation, its walls and any NaN."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		const UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(World);
		if (!Wind)
		{
			return;
		}
		for (const bool bFar : { false, true })
		{
			TArray<FFloat16Color> Texels;
			FIntVector Size;
			FVector4f V0, V1;
			if (!Wind->ReadVolume(bFar, Texels, Size, V0, V1))
			{
				UE_LOG(LogDreamWind, Display, TEXT("Fluid stats (%s): not running"), bFar ? TEXT("far") : TEXT("near"));
				continue;
			}
			double Sum = 0.0;
			float Largest = 0.0f;
			int32 Walls = 0, Bad = 0;
			for (const FFloat16Color& T : Texels)
			{
				const FVector3f D(T.R.GetFloat(), T.G.GetFloat(), T.B.GetFloat());
				if (!FMath::IsFinite(D.X) || !FMath::IsFinite(D.Y) || !FMath::IsFinite(D.Z))
				{
					++Bad;
					continue;
				}
				Walls += T.A.GetFloat() > 0.5f ? 1 : 0;
				Largest = FMath::Max(Largest, D.Size());
				Sum += D.Size();
			}
			UE_LOG(LogDreamWind, Display, TEXT("Fluid stats (%s): steps %u, deviation largest %.0f cm/s, mean %.1f cm/s, walls %d of %d cells, not finite %d, window at (%.0f %.0f %.0f)"),
				bFar ? TEXT("far") : TEXT("near"), Wind->GetFluidStepCount(), Largest, Sum / FMath::Max(Texels.Num(), 1), Walls, Texels.Num(), Bad, V0.X, V0.Y, V0.Z);
		}
	}));

uint32 UDreamWindSubsystem::GetFluidStepCount() const
{
	return Fluid.IsValid() ? Fluid->GetStepCount() : 0;
}

uint32 UDreamWindSubsystem::GetFluidWallPassCount() const
{
	return Fluid.IsValid() ? Fluid->GetWallPassCount() : 0;
}

bool UDreamWindSubsystem::ReadVolume(bool bFar, TArray<FFloat16Color>& OutTexels, FIntVector& OutSize, FVector4f& OutV0, FVector4f& OutV1) const
{
	OutTexels.Reset();
	UTextureRenderTargetVolume* Texture = bFar ? VolumeFarTexture.Get() : VolumeTexture.Get();
	const bool bActive = bFar ? FrameData.V3.W > 0.0f : FrameData.V1.W > 0.0f;
	FTextureRenderTargetResource* Resource = Texture ? Texture->GameThread_GetRenderTargetResource() : nullptr;
	if (!bActive || !Resource)
	{
		return false;
	}
	OutV0 = bFar ? FrameData.V2 : FrameData.V0;
	OutV1 = bFar ? FrameData.V3 : FrameData.V1;
	OutSize = FIntVector(Texture->SizeX, Texture->SizeY, Texture->SizeZ);
	TArray<FFloat16Color>* Out = &OutTexels;
	const FIntVector Size = OutSize;
	ENQUEUE_RENDER_COMMAND(DreamWindReadVolume)([Resource, Out, Size](FRHICommandListImmediate& RHICmdList)
	{
		FRHITexture* RHI = Resource->GetRenderTargetTexture();
		if (!RHI)
		{
			return;
		}
		RHICmdList.Read3DSurfaceFloatData(RHI, FIntRect(0, 0, Size.X, Size.Y), FIntPoint(0, Size.Z), *Out);
	});
	FlushRenderingCommands();
	return OutTexels.Num() == Size.X * Size.Y * Size.Z;
}

bool UDreamWindSubsystem::UpdateVolumeLevel(float WindDelta, UTextureRenderTargetVolume* Texture, const TSharedPtr<FDreamWindVolumeRenderer, ESPMode::ThreadSafe>& Renderer,
	const FIntVector& Resolution, float VoxelSize, const FVector& Center, FVector& InOutPrevCenter, bool& bInOutHistoryDirty)
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	FTextureRenderTargetResource* Resource = Texture->GameThread_GetRenderTargetResource();
	if (!Resource)
	{
		return false;
	}

	FDreamWindVolumeRenderer::FUpdateArgs Args;
	Args.Frame = FrameData;
	Args.TargetResource = Resource;
	Args.Background = DreamWind::Background::Gather(FrameData);
	Args.Resolution = Resolution;
	Args.PrevCenter = FVector3f(InOutPrevCenter);
	Args.NewCenter = FVector3f(Center);
	Args.VoxelSize = VoxelSize;
	Args.DeltaTime = FMath::Max(WindDelta, 0.0f);
	Args.DecayFactor = FMath::Exp(-Args.DeltaTime / FMath::Max(Settings->VolumeDecayTime, 0.01f));
	Args.bAdvect = Settings->bVolumeAdvect;
	Args.bResetHistory = bInOutHistoryDirty;
	Renderer->EnqueueUpdate(MoveTemp(Args));

	bInOutHistoryDirty = false;
	InOutPrevCenter = Center;
	return true;
}

void UDreamWindSubsystem::UpdateDebugDisplay()
{
	if (!GEngine)
	{
		return;
	}
	const FVector Dir = DreamWind::SafeDirection(CurrentWind.Direction);
	const uint64 Key = static_cast<uint64>(GetTypeHash(this)) ^ 0x4D6F6F6E57696E64ull; // "DreamWind"
	GEngine->AddOnScreenDebugMessage(Key, 0.0f, FColor::Cyan,
		FString::Printf(TEXT("DreamWind  dir(%.2f %.2f %.2f) speed %.0f cm/s  gust %.2f  turb %.2f  t=%.1fs  sources %d  volume %s @ (%.0f %.0f %.0f)"),
			Dir.X, Dir.Y, Dir.Z, CurrentWind.Speed, CurrentWind.GustStrength, CurrentWind.TurbulenceStrength, WindTime,
			FrameData.Sources.Num(), FrameData.V1.W > 0.0f ? (FrameData.V3.W > 0.0f ? TEXT("near+far") : TEXT("near")) : TEXT("off"), VolumeCenter.X, VolumeCenter.Y, VolumeCenter.Z));
}

void UDreamWindSubsystem::UpdateTerrainTexture()
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	if (!Settings->bTerrainEnabled || !TerrainTexture)
	{
		FrameData.T1.X = 0.0f;   // GPU consumers: no texture, no terrain
		return;
	}
	if (!TerrainCpu.IsValid() || !TerrainCpu->Bounds.bIsValid)
	{
		FrameData.T1.X = 0.0f;
		return;
	}

	// The terrain map is shared by every world: only the world that owns it uploads, and afresh when it comes back.
	bool bRedrawAll = false;
	if (!TerrainWriter.Acquire(GetWorld(), bRedrawAll))
	{
		return;
	}
	bTerrainTextureDirty |= bRedrawAll;
	if (bTerrainTextureDirty)
	{
		bTerrainTextureDirty = false;
		const int32 W = TerrainCpu->Width;
		const int32 H = TerrainCpu->Height * 2;   // the atlas: the map plus its max-height chain
		if (TerrainTexture->SizeX != W || TerrainTexture->SizeY != H || TerrainTexture->GetFormat() != PF_FloatRGBA)
		{
			TerrainTexture->InitCustomFormat(W, H, PF_FloatRGBA, true);
			TerrainTexture->UpdateResourceImmediate(false);
		}
		FTextureRenderTargetResource* Resource = TerrainTexture->GameThread_GetRenderTargetResource();
		if (Resource)
		{
			// Upload through a staging texture created with the data, then a GPU copy: works for
			// render targets on every RHI, unlike a raw UpdateTexture2D.
			TSharedPtr<const FDreamWindTerrainCpuData, ESPMode::ThreadSafe> Data = TerrainCpu;
			ENQUEUE_RENDER_COMMAND(DreamWindTerrainUpload)(
				[Resource, Data, W, H](FRHICommandListImmediate& RHICmdList)
				{
					FRHITexture* Dst = Resource->GetRenderTargetTexture();
					if (!Dst)
					{
						return;
					}
					TArray<FFloat16Color> Pixels;
					Pixels.SetNumUninitialized(W * H);
					for (int32 i = 0; i < W * H; ++i)
					{
						const FVector4f& T = Data->Texels[i];
						Pixels[i] = FFloat16Color(FLinearColor(T.X, T.Y, T.Z, T.W));
					}
					struct FPixelsBulkData final : public FResourceBulkDataInterface
					{
						const void* Ptr; uint32 Bytes;
						FPixelsBulkData(const void* InPtr, uint32 InBytes) : Ptr(InPtr), Bytes(InBytes) {}
						virtual const void* GetResourceBulkData() const override { return Ptr; }
						virtual uint32 GetResourceBulkDataSize() const override { return Bytes; }
						virtual void Discard() override {}
					};
					FPixelsBulkData BulkData(Pixels.GetData(), uint32(Pixels.Num() * sizeof(FFloat16Color)));
					const FRHITextureCreateDesc Desc = FRHITextureCreateDesc::Create2D(TEXT("DreamWind.TerrainUpload"), W, H, PF_FloatRGBA)
						.SetFlags(ETextureCreateFlags::ShaderResource)
						.SetInitialState(ERHIAccess::CopySrc)
						.SetInitActionBulkData(&BulkData);
					FTextureRHIRef Staging = RHICmdList.CreateTexture(Desc);
					if (Staging.IsValid())
					{
						TransitionAndCopyTexture(RHICmdList, Staging, Dst, FRHICopyTextureInfo());
					}
				});
		}
	}
	FrameData.T1.X = 1.0f;
	FrameData.TerrainTexture = TerrainTexture;
}

void UDreamWindSubsystem::SetTerrainMap(UDreamWindTerrainMap* Map)
{
	bTerrainMapExplicit = true;
	if (TerrainMap == Map && (Map == nullptr || TerrainCpu.IsValid()))
	{
		return;
	}
	TerrainMap = Map;
	if (Map && Map->IsValidMap())
	{
		TSharedRef<FDreamWindTerrainCpuData, ESPMode::ThreadSafe> Cpu = MakeShared<FDreamWindTerrainCpuData, ESPMode::ThreadSafe>();
		Cpu->BuildFromMap(*Map);
		TerrainCpu = Cpu;
	}
	else
	{
		TerrainCpu.Reset();
	}
	bTerrainTextureDirty = true;
}

FBox2D UDreamWindSubsystem::PinTerrainGridForTest(const FVector& Center, TFunctionRef<float(const FVector2D& CellCentre)> HeightAt)
{
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	const bool bRuntimeTerrain = (DreamWind::GCVarRuntimeTerrain >= 0 ? DreamWind::GCVarRuntimeTerrain != 0 : Settings->bRuntimeTerrain) && Settings->bTerrainEnabled;
	if (!bRuntimeTerrain)
	{
		return FBox2D(ForceInit);
	}
	if (!TerrainGrid.IsValid())
	{
		TerrainGrid = MakeShared<FDreamWindTerrainGrid, ESPMode::ThreadSafe>();
	}
	const int32 N = TerrainGrid->GetSize();
	const double Cell = TerrainGrid->GetCellSize();
	const FIntPoint Min(FMath::FloorToInt32(Center.X / Cell) - N / 2, FMath::FloorToInt32(Center.Y / Cell) - N / 2);
	TArray<float> Heights;
	Heights.SetNumUninitialized(N * N);
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			Heights[Y * N + X] = HeightAt(FVector2D((Min.X + X + 0.5) * Cell, (Min.Y + Y + 0.5) * Cell));
		}
	}
	TerrainGrid->SetHeightsForTest(Min, Heights, GetGlobalWindDirection());
	bTerrainGridPinned = true;
	FrameData.TerrainGrid = TerrainGrid->GetSnapshot();
	return FBox2D(FVector2D(Min.X * Cell, Min.Y * Cell), FVector2D((Min.X + N) * Cell, (Min.Y + N) * Cell));
}

void UDreamWindSubsystem::UnpinTerrainGridForTest()
{
	bTerrainGridPinned = false;
	TerrainGrid.Reset();
	FrameData.TerrainGrid.Reset();
}

namespace DreamWindSubsystemSampling
{
	/** What a frame's terrain maps do to an analytic sample: the runtime map's CPU grid where it reaches, the level's baked map beyond it. */
	static DreamWind::Hlsl::FDreamWindSample ApplyTerrain(const FDreamWindFrameData& Frame, DreamWind::Hlsl::FDreamWindSample S, DreamWind::Hlsl::float3 Pos)
	{
		using namespace DreamWind::Hlsl;
		if (Frame.TerrainGrid.IsValid() && Frame.TerrainGrid->Weight(Pos.x, Pos.y) > 0.0f)
		{
			return Frame.TerrainGrid->Apply(S, Pos);
		}
		if (!Frame.TerrainCpu.IsValid() || Frame.T1.X <= 0.0f)
		{
			return S;
		}
		return Frame.TerrainCpu->ApplyAll(S, Frame.GetTerrainParams(), Pos);
	}

	/** The CPU sample of a frame (SampleWind, and a snapshot of it on any thread). */
	static FDreamWindSampleResult Sample(const FDreamWindFrameData& Frame, const FVector& GlobalDirection, bool bDisabled,
		const FVector& WorldPosition, EDreamWindQuality Quality, bool bSources)
	{
		using namespace DreamWind::Hlsl;
		FDreamWindSampleResult Result;
		Result.Direction = GlobalDirection;
		if (bDisabled)
		{
			return Result;
		}

		const FDreamWindParams P = Frame.GetParams();
		const float3 Pos = ToHlsl(WorldPosition);
		const FDreamWindSample S = ApplyTerrain(Frame, (Quality == EDreamWindQuality::Full) ? DW_SampleAnalytic(P, Pos) : DW_SampleAnalyticCheap(P, Pos), Pos);

		float3 V = S.Velocity;
		if (bSources)
		{
			for (const FDreamWindSourceData& Source : Frame.Sources)
			{
				V = DW_ApplySource(V, Source, Pos, 1.0f);
			}
		}

		Result.Velocity = ToVector(V);
		Result.Gust = S.Gust;
		Result.Speed = static_cast<float>(Result.Velocity.Size());
		if (Result.Speed > KINDA_SMALL_NUMBER)
		{
			Result.Direction = Result.Velocity / Result.Speed;
		}
		return Result;
	}
}

DreamWind::Hlsl::FDreamWindSample UDreamWindSubsystem::ApplyTerrain(DreamWind::Hlsl::FDreamWindSample S, DreamWind::Hlsl::float3 Pos) const
{
	return DreamWindSubsystemSampling::ApplyTerrain(FrameData, S, Pos);
}

float UDreamWindSubsystem::GetTerrainWindFactor(const FVector& Position) const
{
	using namespace DreamWind::Hlsl;
	const FDreamWindTerrainGridData* Grid = FrameData.TerrainGrid.Get();
	const float Weight = Grid ? Grid->Weight(Position.X, Position.Y) : 0.0f;
	if (Weight <= 0.0f)
	{
		return 1.0f;
	}
	const float Top = Grid->HeightAt(Position.X, Position.Y);
	const double Z = DW_HeightKnown(Top) ? double(Top) + 30.0 : Position.Z;
	FDreamWindSample S;
	S.Velocity = float3(1.0f, 0.0f, 0.0f);
	S.Gust = 1.0f;
	S = Grid->Apply(S, float3(float(Position.X), float(Position.Y), float(Z)));
	return FVector3f(S.Velocity.x, S.Velocity.y, S.Velocity.z).Size();   // (Apply weighs it by the window)
}

void UDreamWindSubsystem::DrawDebug()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	using namespace DreamWind::Hlsl;
	if (DreamWind::GCVarDebugDraw >= 3)
	{
		DrawDebugField(World);
		return;
	}
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	const FVector Dir = DreamWind::SafeDirection(CurrentWind.Direction);

	// volume window
	if (FrameData.V1.W > 0.0f)
	{
		const FIntVector Res = Tier.NearResolution;
		const float Voxel = Tier.NearCell;
		const FVector HalfExtent(Res.X * Voxel * 0.5, Res.Y * Voxel * 0.5, Res.Z * Voxel * 0.5);
		DrawDebugBox(World, VolumeCenter, HalfExtent, FColor(80, 200, 255), false, -1.0f, 0, 2.0f);
	}
	if (FrameData.V3.W > 0.0f)
	{
		const FIntVector Res = Tier.FarResolution;
		const float Voxel = Tier.FarCell;
		const FVector HalfExtent(Res.X * Voxel * 0.5, Res.Y * Voxel * 0.5, Res.Z * Voxel * 0.5);
		DrawDebugBox(World, VolumeCenterFar, HalfExtent, FColor(40, 120, 200), false, -1.0f, 0, 1.0f);
	}

	// global direction at the volume centre / camera
	const FVector ArrowBase = VolumeCenter + FVector(0, 0, 50);
	DrawDebugDirectionalArrow(World, ArrowBase, ArrowBase + Dir * FMath::Clamp(CurrentWind.Speed * 0.5f, 100.0f, 800.0f), 60.0f, FColor::Cyan, false, -1.0f, 0, 4.0f);
	DrawDebugString(World, ArrowBase + FVector(0, 0, 40), FString::Printf(TEXT("DreamWind %.0f cm/s  gust %.2f  t %.1f"), CurrentWind.Speed, CurrentWind.GustStrength, WindTime), nullptr, FColor::Cyan, 0.0f, true);

	// sources
	for (const FDreamWindSourceData& S : FrameData.Sources)
	{
		const FVector Centre(S.PositionRadius.x, S.PositionRadius.y, S.PositionRadius.z);
		const int32 Type = int32(S.Misc.x);
		if (Type == DW_SOURCE_SHELTER)
		{
			const FColor Colour = S.DirectionStrength.w > 0.0f ? FColor(120, 255, 120) : FColor(90, 200, 90);
			const FQuat Q(S.BoxRotation.x, S.BoxRotation.y, S.BoxRotation.z, S.BoxRotation.w);
			DrawDebugBox(World, Centre, FVector(S.BoxExtent.x, S.BoxExtent.y, S.BoxExtent.z), Q, Colour, false, -1.0f, 0, 1.5f);
			if (S.DirectionStrength.w > 0.0f)
			{
				const FVector Axis(S.DirectionStrength.x, S.DirectionStrength.y, S.DirectionStrength.z);
				DrawDebugDirectionalArrow(World, Centre, Centre + Axis * FMath::Min(S.PositionRadius.w, 300.0f), 40.0f, Colour, false, -1.0f, 0, 3.0f);
			}
			continue;
		}
		if (Type == DW_SOURCE_TWISTER)
		{
			// the column it reaches, and its core
			const FVector Axis(S.DirectionStrength.x, S.DirectionStrength.y, S.DirectionStrength.z);
			const FVector Top = Centre + Axis * (S.PositionRadius.w * FMath::Max(S.Misc.w, 1.0f));
			DrawDebugCylinder(World, Centre, Top, S.PositionRadius.w, 24, FColor::Magenta, false, -1.0f, 0, 1.0f);
			DrawDebugCylinder(World, Centre, Top, S.PositionRadius.w * S.Misc.z, 16, FColor(255, 120, 255), false, -1.0f, 0, 2.0f);
			continue;
		}
		const FColor Colour = Type == DW_SOURCE_RADIAL ? FColor::Orange : (Type == DW_SOURCE_VORTEX ? FColor::Magenta : FColor::Yellow);
		const float R = S.PositionRadius.w;
		const float Stretch = FMath::Max(S.Misc.w, 1.0f);
		const FVector Axis(S.DirectionStrength.x, S.DirectionStrength.y, S.DirectionStrength.z);
		if (Type != DW_SOURCE_RADIAL && Stretch > 1.0f)
		{
			// the egg: R behind the centre, R * Stretch ahead of it - drawn as the capsule that contains it
			const float HalfHeight = R * (Stretch + 1.0f) * 0.5f;
			const FVector CapsuleCentre = Centre + Axis * (R * (Stretch - 1.0f) * 0.5f);
			DrawDebugCapsule(World, CapsuleCentre, HalfHeight, R, FRotationMatrix::MakeFromZ(Axis).ToQuat(), Colour, false, -1.0f, 0, 1.0f);
		}
		else
		{
			DrawDebugSphere(World, Centre, R, 16, Colour, false, -1.0f, 0, 1.0f);
		}
		if (Type != DW_SOURCE_RADIAL)
		{
			DrawDebugDirectionalArrow(World, Centre, Centre + Axis * FMath::Min(R * Stretch, 300.0f), 40.0f, Colour, false, -1.0f, 0, 3.0f);
		}
	}

	// the arrow field (levels 2 and 3)
	if (DreamWind::GCVarDebugDraw >= 2)
	{
		DrawDebugField(World);
	}
}

namespace DreamWind
{
	static FColor SpeedRampColor(float T)
	{
		// blue -> green -> yellow -> red
		static const FLinearColor Stops[4] = { FLinearColor(0.15f, 0.35f, 1.0f), FLinearColor(0.15f, 0.9f, 0.45f), FLinearColor(1.0f, 0.85f, 0.15f), FLinearColor(1.0f, 0.15f, 0.1f) };
		T = FMath::Clamp(T, 0.0f, 1.0f) * 3.0f;
		const int32 I = FMath::Min(int32(T), 2);
		return FMath::Lerp(Stops[I], Stops[I + 1], T - float(I)).ToFColor(false);
	}

	static FColor DirectionHueColor(const FVector& Dir, float Brightness)
	{
		// the same wheel as M_DreamWindDebug: +X red, +Y green, -X cyan-ish, -Y magenta-ish
		const FLinearColor C(FMath::Clamp(float(Dir.X) * 0.5f + 0.5f, 0.0f, 1.0f), FMath::Clamp(float(Dir.Y) * 0.5f + 0.5f, 0.0f, 1.0f), FMath::Clamp(float(-Dir.X) * 0.5f + 0.5f, 0.0f, 1.0f));
		return (C * FMath::Clamp(Brightness, 0.08f, 1.0f)).ToFColor(false);
	}

	static FColor GustColor(float Gust)
	{
		// lull (0) blue, nominal (1) white, strong gust (2) red
		const FLinearColor C = Gust < 1.0f
			? FMath::Lerp(FLinearColor(0.2f, 0.4f, 1.0f), FLinearColor::White, FMath::Clamp(Gust, 0.0f, 1.0f))
			: FMath::Lerp(FLinearColor::White, FLinearColor(1.0f, 0.15f, 0.1f), FMath::Clamp(Gust - 1.0f, 0.0f, 1.0f));
		return C.ToFColor(false);
	}
}

void UDreamWindSubsystem::DrawDebugField(UWorld* World)
{
	// A 3D lattice anchored at the world origin (X, Y and Z): the arrows stay put while the camera moves
	// and cells appear/disappear at the range boundary. Sampled with the CPU path (analytic + terrain +
	// sources, no volume read-back), so it is exactly what cloth and gameplay queries see.
	const FVector Cam = FindCameraLocation();
	const bool b3D = DreamWind::GCVarDebugField3D != 0;
	const float Range = FMath::Max(DreamWind::GCVarDebugRange, 50.0f);
	const int32 Layers = b3D ? 1 : FMath::Clamp(DreamWind::GCVarDebugLayers, 1, 16);
	float Spacing = FMath::Max(DreamWind::GCVarDebugSpacing, 10.0f);
	{
		// keep the cell count sane whatever the range: widen the lattice instead of dropping cells
		constexpr float MaxCells = 4096.0f;
		const float Needed = b3D
			? (4.0f / 3.0f) * PI * FMath::Cube(Range / Spacing)
			: PI * FMath::Square(Range / Spacing) * float(Layers);
		if (Needed > MaxCells)
		{
			Spacing = b3D
				? Range * FMath::Pow((4.0f / 3.0f) * PI / MaxCells, 1.0f / 3.0f)
				: Range * FMath::Sqrt(PI * float(Layers) / MaxCells);
		}
	}
	const float MaxSpeed = FMath::Max(DreamWind::GCVarDebugMaxSpeed, 1.0f);
	const float Scale = FMath::Max(DreamWind::GCVarDebugScale, 0.0f);
	const int32 ColorMode = DreamWind::GCVarDebugColor;

	const int32 X0 = FMath::FloorToInt(float(Cam.X - Range) / Spacing), X1 = FMath::CeilToInt(float(Cam.X + Range) / Spacing);
	const int32 Y0 = FMath::FloorToInt(float(Cam.Y - Range) / Spacing), Y1 = FMath::CeilToInt(float(Cam.Y + Range) / Spacing);
	// 3D: every lattice plane inside the sphere; sheet mode: Layers planes from Height upward
	const int32 Z0 = b3D ? FMath::FloorToInt(float(Cam.Z - Range) / Spacing) : 0;
	const int32 Z1 = b3D ? FMath::CeilToInt(float(Cam.Z + Range) / Spacing) : Layers - 1;
	const float RangeSq = Range * Range;
	const float TooCloseSq = FMath::Square(Spacing * 0.6f); // do not draw cells sitting on the lens
	int32 Drawn = 0;
	for (int32 L = Z0; L <= Z1; ++L)
	{
		const double Z = b3D ? double(L) * Spacing : double(DreamWind::GCVarDebugHeight) + double(L) * Spacing;
		for (int32 X = X0; X <= X1; ++X)
		{
			for (int32 Y = Y0; Y <= Y1; ++Y)
			{
				const FVector P(double(X) * Spacing, double(Y) * Spacing, Z);
				const float DistSq = b3D ? float(FVector::DistSquared(P, Cam)) : float(FVector::DistSquaredXY(P, Cam));
				if (DistSq > RangeSq || DistSq < TooCloseSq)
				{
					continue;
				}
				const FDreamWindSampleResult R = SampleWind(P, EDreamWindQuality::Cheap);
				const float Speed01 = FMath::Clamp(R.Speed / MaxSpeed, 0.0f, 1.0f);
				FColor Colour;
				switch (ColorMode)
				{
				case 1:  Colour = DreamWind::DirectionHueColor(R.Direction, Speed01); break;
				case 2:  Colour = DreamWind::GustColor(R.Gust); break;
				default: Colour = DreamWind::SpeedRampColor(Speed01); break;
				}
				if (R.Speed < MaxSpeed * 0.01f)
				{
					// calm cell (a shelter, the eye of a vortex): a dot, so calm reads as calm and not as "no data"
					DrawDebugPoint(World, P, 5.0f, Colour, false, -1.0f, 0);
				}
				else
				{
					const float Len = FMath::Clamp(R.Speed * Scale, Spacing * 0.08f, Spacing * 0.9f);
					DrawDebugDirectionalArrow(World, P, P + R.Direction * Len, FMath::Clamp(Len * 0.25f, 6.0f, 40.0f), Colour, false, -1.0f, 0, 1.0f + 2.0f * Speed01);
				}
				++Drawn;
			}
		}
	}

	static const TCHAR* ColorNames[] = { TEXT("speed"), TEXT("direction"), TEXT("gust") };
	DrawDebugString(World, Cam + FVector(0, 0, -60), FString::Printf(TEXT("DreamWind field (%s): %d cells, spacing %.0f, range %.0f, colour = %s (0..%.0f cm/s)"), b3D ? TEXT("3D") : TEXT("sheet"), Drawn, Spacing, Range, ColorNames[FMath::Clamp(ColorMode, 0, 2)], MaxSpeed), nullptr, FColor(200, 200, 200), 0.0f, true);
}

FVector UDreamWindSubsystem::FindCameraLocation() const
{
	if (const UWorld* World = GetWorld(); World && World->IsGameWorld())
	{
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager)
			{
				return PC->PlayerCameraManager->GetCameraLocation();
			}
			if (const APawn* Pawn = PC->GetPawn())
			{
				return Pawn->GetActorLocation();
			}
		}
	}
	return bHasViewOrigin ? LatestViewOrigin : VolumeCenter;
}

FVector UDreamWindSubsystem::FindFocusLocation() const
{
	const UDreamWorldSubsystem* Clock = GetWorld() ? GetWorld()->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
	return Clock && Clock->GetViewFocusId() != 0 ? Clock->GetFocusLocation() : FindCameraLocation();
}

// -------------------------------------------------------------------------------------------------
// Public API
// -------------------------------------------------------------------------------------------------

void UDreamWindSubsystem::SetGlobalWind(const FDreamWindGlobalWind& Wind, float BlendTime)
{
	if (BlendTime <= 0.0f)
	{
		BaseWind = Wind;
		bBlending = false;
		ApplyWindModifiers();
	}
	else
	{
		BlendFromWind = BaseWind;
		BlendToWind = Wind;
		BlendDuration = BlendTime;
		BlendElapsed = 0.0f;
		bBlending = true;
	}
}

void UDreamWindSubsystem::SetGlobalWindSpeedAndGust(float Speed, float GustStrength)
{
	BaseWind.Speed = Speed;
	BaseWind.GustStrength = GustStrength;
	if (bBlending)
	{
		// (Both ends of the blend: the blend's speed and gusts are these all the way, its direction still turning.)
		BlendFromWind.Speed = BlendToWind.Speed = Speed;
		BlendFromWind.GustStrength = BlendToWind.GustStrength = GustStrength;
	}
	ApplyWindModifiers();
}

void UDreamWindSubsystem::SetGlobalWindDirectionAndSpeed(FVector Direction, float Speed, float BlendTime)
{
	FDreamWindGlobalWind Wind = bBlending ? BlendToWind : BaseWind;
	Wind.Direction = Direction;
	Wind.Speed = FMath::Max(Speed, 0.0f);
	SetGlobalWind(Wind, BlendTime);
}

void UDreamWindSubsystem::ApplyPreset(const UDreamWindPreset* Preset, float BlendTime)
{
	if (Preset)
	{
		SetGlobalWind(Preset->Wind, BlendTime);
	}
}

void UDreamWindSubsystem::ApplyPresetKeepDirection(const UDreamWindPreset* Preset, float BlendTime)
{
	if (Preset)
	{
		FDreamWindGlobalWind Wind = Preset->Wind;
		Wind.Direction = BlendDuration > 0.0f ? BlendToWind.Direction : BaseWind.Direction;
		SetGlobalWind(Wind, BlendTime);
	}
}

FVector UDreamWindSubsystem::GetGlobalWindDirection() const
{
	return DreamWind::SafeDirection(CurrentWind.Direction);
}

FDreamWindSampleResult UDreamWindSubsystem::SampleWind(FVector WorldPosition, EDreamWindQuality Quality) const
{
	return SampleWindImpl(WorldPosition, Quality, true);
}

FDreamWindSampleResult UDreamWindSubsystem::SampleWindVisual(FName Key, FVector WorldPosition, EDreamWindQuality Quality) const
{
	FDreamWindSampleResult Plain = SampleWindImpl(WorldPosition, Quality, true);
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	if (!bFluidActive || !Settings->bFluidProbes || Key.IsNone())
	{
		return Plain;
	}
	if (ProbeAsks.Num() < FDreamWindFluidProbes::MaxProbes || ProbeAsks.Contains(Key))
	{
		ProbeAsks.Add(Key, WorldPosition);
	}
	FVector4f Answer;
	if (!Probes.IsValid() || !Probes->Get(Key, Answer))
	{
		return Plain;
	}
	// The background the deviation is measured against (the sources are in the deviation), plus the deviation; toward
	// the plain sample where the volumes fade out.
	FDreamWindSampleResult Visual = SampleWindImpl(WorldPosition, Quality, false);
	Visual.Velocity = FMath::Lerp(Plain.Velocity, Visual.Velocity + FVector(Answer.X, Answer.Y, Answer.Z), double(FMath::Clamp(Answer.W, 0.0f, 1.0f)));
	Visual.Speed = float(Visual.Velocity.Size());
	if (Visual.Speed > KINDA_SMALL_NUMBER)
	{
		Visual.Direction = Visual.Velocity / Visual.Speed;
	}
	return Visual;
}

FDreamWindSampleResult UDreamWindSubsystem::SampleWindImpl(FVector WorldPosition, EDreamWindQuality Quality, bool bSources) const
{
	SCOPE_CYCLE_COUNTER(STAT_DreamWindSample);
	return DreamWindSubsystemSampling::Sample(FrameData, GetGlobalWindDirection(), !bEnabledThisFrame && TickCounter > 0, WorldPosition, Quality, bSources);
}

FDreamWindSampleSnapshot UDreamWindSubsystem::CaptureSampleSnapshot() const
{
	FDreamWindSampleSnapshot Snapshot;
	Snapshot.Frame.P0 = FrameData.P0;
	Snapshot.Frame.P1 = FrameData.P1;
	Snapshot.Frame.P2 = FrameData.P2;
	Snapshot.Frame.T0 = FrameData.T0;
	Snapshot.Frame.T1 = FrameData.T1;
	Snapshot.Frame.T2 = FrameData.T2;
	Snapshot.Frame.Sources = FrameData.Sources;
	Snapshot.Frame.TerrainCpu = FrameData.TerrainCpu;
	Snapshot.Frame.TerrainGrid = FrameData.TerrainGrid;
	Snapshot.Frame.FrameNumber = FrameData.FrameNumber;
	Snapshot.GlobalDirection = GetGlobalWindDirection();
	Snapshot.bDisabled = !bEnabledThisFrame && TickCounter > 0;
	Snapshot.bValid = true;
	return Snapshot;
}

FDreamWindSampleResult FDreamWindSampleSnapshot::Sample(const FVector& WorldPosition, EDreamWindQuality Quality) const
{
	return DreamWindSubsystemSampling::Sample(Frame, GlobalDirection, bDisabled, WorldPosition, Quality, true);
}

FVector UDreamWindSubsystem::SampleWindVelocity(FVector WorldPosition) const
{
	return SampleWind(WorldPosition, EDreamWindQuality::Cheap).Velocity;
}

FDreamWindImpulseHandle UDreamWindSubsystem::AddImpulse(const FDreamWindSourceDesc& Source, float Duration, float FadeOutTime)
{
	FActiveImpulse Impulse;
	Impulse.Desc = Source;
	Impulse.Id = NextImpulseId++;
	Impulse.StartTime = WindTime;
	Impulse.EndTime = WindTime + FMath::Max(Duration, 0.0f);
	Impulse.FadeOutTime = FMath::Clamp(FadeOutTime, 0.0f, FMath::Max(Duration, 0.0f));
	Impulses.Add(Impulse);

	FDreamWindImpulseHandle Handle;
	Handle.Id = Impulse.Id;
	return Handle;
}

FDreamWindImpulseHandle UDreamWindSubsystem::AddRadialImpulse(FVector Position, float Radius, float Strength, float Duration)
{
	FDreamWindSourceDesc Desc;
	Desc.Type = EDreamWindSourceType::Radial;
	Desc.Position = Position;
	Desc.Radius = Radius;
	Desc.Strength = Strength;
	Desc.InjectRate = 40.0f;
	Desc.InnerRadiusFraction = 0.1f;
	return AddImpulse(Desc, Duration, Duration * 0.5f);
}

FDreamWindImpulseHandle UDreamWindSubsystem::AddDirectionalImpulse(FVector Position, FVector Direction, float Radius, float Strength, float Duration)
{
	FDreamWindSourceDesc Desc;
	Desc.Type = EDreamWindSourceType::Directional;
	Desc.Position = Position;
	Desc.Direction = Direction;
	Desc.Radius = Radius;
	Desc.Strength = Strength;
	Desc.InjectRate = 25.0f;
	Desc.InnerRadiusFraction = 0.25f;
	return AddImpulse(Desc, Duration, Duration * 0.5f);
}

void UDreamWindSubsystem::CancelImpulse(FDreamWindImpulseHandle Handle)
{
	Impulses.RemoveAll([Handle](const FActiveImpulse& I) { return I.Id == Handle.Id; });
}

void UDreamWindSubsystem::RegisterSourceComponent(UDreamWindSourceComponent* Component)
{
	if (Component)
	{
		SourceComponents.AddUnique(Component);
	}
}

void UDreamWindSubsystem::UnregisterSourceComponent(UDreamWindSourceComponent* Component)
{
	SourceComponents.RemoveAll([Component](const TWeakObjectPtr<UDreamWindSourceComponent>& W) { return !W.IsValid() || W.Get() == Component; });
}

void UDreamWindSubsystem::RegisterMover(UDreamWindMoverComponent* Mover)
{
	if (Mover)
	{
		MoverComponents.AddUnique(Mover);
	}
}

void UDreamWindSubsystem::UnregisterMover(UDreamWindMoverComponent* Mover)
{
	MoverComponents.RemoveAll([Mover](const TWeakObjectPtr<UDreamWindMoverComponent>& W) { return !W.IsValid() || W.Get() == Mover; });
}

void UDreamWindSubsystem::GatherMovers()
{
	// Every mover advances its velocity every frame; the nearest MaxMovers to the camera reach the fluid.
	struct FNear
	{
		double Distance2;
		int32 First;
		int32 Count;
	};
	const float DeltaTime = static_cast<float>(FApp::GetDeltaTime());
	TArray<FDreamWindSourceDesc> Descs;
	TArray<FNear> Order;
	for (int32 Index = MoverComponents.Num() - 1; Index >= 0; --Index)
	{
		UDreamWindMoverComponent* Mover = MoverComponents[Index].Get();
		if (!Mover || !IsValid(Mover))
		{
			MoverComponents.RemoveAtSwap(Index);
			continue;
		}
		const int32 First = Descs.Num();
		Mover->BuildSources(Descs, DeltaTime);
		if (Descs.Num() > First)
		{
			Order.Add({ FVector::DistSquared(Mover->GetComponentLocation(), VolumeCenter), First, Descs.Num() - First });
		}
	}
	const UDreamWindSettings* Settings = UDreamWindSettings::Get();
	const int32 MaxMovers = FMath::Max(Settings->MaxMovers, 0);
	// What the providers are asked about: the far level's window round the centre (the near one when there is no far one).
	const FIntVector Res = Tier.bFar ? Tier.FarResolution : Tier.NearResolution;
	const float ProviderRadius = 0.5f * FMath::Max(Res.X, Res.Y) * (Tier.bFar ? Tier.FarCell : Tier.NearCell) * UE_SQRT_2;

	// The providers' bodies (crowds, traffic) compete with the components for the same places.
	if (MaxMovers > 0)
	{
		TArray<FDreamWindMoverBody> Bodies;
		for (const TPair<FDelegateHandle, FDreamWindMoverProvider>& Provider : MoverProviders)
		{
			Bodies.Reset();
			Provider.Value.ExecuteIfBound(VolumeCenter, ProviderRadius, MaxMovers, Bodies);
			for (int32 b = 0; b < FMath::Min(Bodies.Num(), MaxMovers); ++b)
			{
				const int32 First = Descs.Num();
				UDreamWindMoverComponent::BuildBodySources(Bodies[b], Descs);
				if (Descs.Num() > First)
				{
					Order.Add({ FVector::DistSquared(Bodies[b].Location, VolumeCenter), First, Descs.Num() - First });
				}
			}
		}
	}

	Order.Sort([](const FNear& A, const FNear& B) { return A.Distance2 < B.Distance2; });
	FrameData.Movers.Reset();
	for (int32 i = 0; i < FMath::Min(Order.Num(), MaxMovers); ++i)
	{
		for (int32 k = 0; k < Order[i].Count; ++k)
		{
			FrameData.Movers.Add(PackSource(Descs[Order[i].First + k], 1.0f));
		}
	}

	// The providers' calm boxes, for the fluid alone, the nearest MaxFluidShelters.
	const int32 MaxShelters = FMath::Max(Settings->MaxFluidShelters, 0);
	if (MaxShelters > 0 && FluidShelterProviders.Num() > 0)
	{
		TArray<FDreamWindSourceDesc> Boxes;
		for (const TPair<FDelegateHandle, FDreamWindFluidShelterProvider>& Provider : FluidShelterProviders)
		{
			Provider.Value.ExecuteIfBound(VolumeCenter, ProviderRadius, MaxShelters, Boxes);
		}
		Boxes.RemoveAll([](const FDreamWindSourceDesc& Box) { return Box.Type != EDreamWindSourceType::Shelter; });
		Boxes.Sort([this](const FDreamWindSourceDesc& A, const FDreamWindSourceDesc& B)
		{
			return FVector::DistSquared(A.Position, VolumeCenter) < FVector::DistSquared(B.Position, VolumeCenter);
		});
		for (int32 i = 0; i < FMath::Min(Boxes.Num(), MaxShelters); ++i)
		{
			FDreamWindSourceDesc Box = Boxes[i];
			Box.Radius = Box.GetBoundingRadius();
			FrameData.Movers.Add(PackSource(Box, 1.0f));
		}
	}
}

FDelegateHandle UDreamWindSubsystem::AddMoverProvider(FDreamWindMoverProvider Provider)
{
	const FDelegateHandle Handle(FDelegateHandle::GenerateNewHandle);
	MoverProviders.Emplace(Handle, MoveTemp(Provider));
	return Handle;
}

void UDreamWindSubsystem::RemoveMoverProvider(FDelegateHandle Handle)
{
	MoverProviders.RemoveAll([Handle](const TPair<FDelegateHandle, FDreamWindMoverProvider>& P) { return P.Key == Handle; });
}

FDelegateHandle UDreamWindSubsystem::AddFluidShelterProvider(FDreamWindFluidShelterProvider Provider)
{
	const FDelegateHandle Handle(FDelegateHandle::GenerateNewHandle);
	FluidShelterProviders.Emplace(Handle, MoveTemp(Provider));
	return Handle;
}

void UDreamWindSubsystem::RemoveFluidShelterProvider(FDelegateHandle Handle)
{
	FluidShelterProviders.RemoveAll([Handle](const TPair<FDelegateHandle, FDreamWindFluidShelterProvider>& P) { return P.Key == Handle; });
}

FDreamWindImpulseHandle UDreamWindSubsystem::AddExplosion(FVector Position, float Radius, float Strength, float Duration)
{
	FDreamWindSourceDesc Desc;
	Desc.Type = EDreamWindSourceType::Radial;
	Desc.Position = Position;
	Desc.Radius = FMath::Max(Radius, 1.0f);
	Desc.Strength = Strength;
	Desc.InjectRate = 60.0f;
	Desc.InnerRadiusFraction = 0.0f;
	return AddImpulse(Desc, FMath::Max(Duration, 0.01f), FMath::Max(Duration, 0.01f) * 0.5f);
}

// DreamWind.SetWind speed [gust] [turbulence] [yaw]: the global wind at once (tours, debugging).
static FAutoConsoleCommandWithWorldAndArgs GDreamWindSetWindCommand(
	TEXT("DreamWind.SetWind"),
	TEXT("DreamWind.SetWind <speed cm/s> [gust strength] [turbulence strength] [yaw degrees, 0 = along +x]: set the global wind at once (until something else sets it)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(World);
		if (!Wind || Args.Num() < 1)
		{
			return;
		}
		FDreamWindGlobalWind W = Wind->GetBaseGlobalWind();
		W.Speed = FMath::Max(FCString::Atof(*Args[0]), 0.0f);
		if (Args.Num() > 1) { W.GustStrength = FMath::Max(FCString::Atof(*Args[1]), 0.0f); }
		if (Args.Num() > 2) { W.TurbulenceStrength = FMath::Max(FCString::Atof(*Args[2]), 0.0f); }
		if (Args.Num() > 3)
		{
			const float Yaw = FMath::DegreesToRadians(FCString::Atof(*Args[3]));
			W.Direction = FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0);
		}
		Wind->SetGlobalWind(W, 0.0f);
	}));

// DreamWind.TerrainFactor X Y: how much of the wind reaches the top surface there (what the surfaces' drifts follow).
static FAutoConsoleCommandWithWorldAndArgs GDreamWindTerrainFactorCommand(
	TEXT("DreamWind.TerrainFactor"),
	TEXT("DreamWind.TerrainFactor <x> <y>: how much of the wind reaches the top surface at a point, as the runtime terrain map's CPU grid has it (1 open, under 1 a lee, over 1 a ridge), and its speed-up, wind shadow height and top there."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(World);
		if (!Wind || Args.Num() < 2)
		{
			return;
		}
		const FVector P(FCString::Atod(*Args[0]), FCString::Atod(*Args[1]), 0.0);
		const FDreamWindTerrainGridData* Grid = Wind->GetFrameData().TerrainGrid.Get();
		const FVector4f D = Grid ? Grid->SampleDerived(P.X, P.Y) : FVector4f(1.0f, 0.0f, 0.0f, 0.0f);
		UE_LOG(LogDreamWind, Display, TEXT("Terrain factor at (%.0f, %.0f): %.2f (speed-up %.2f, wind shadow height %.0f cm, top %.0f cm, grid weight %.2f)"),
			P.X, P.Y, Wind->GetTerrainWindFactor(P), D.X, D.W, Grid ? Grid->HeightAt(P.X, P.Y) : 0.0f, Grid ? Grid->Weight(P.X, P.Y) : 0.0f);
	}));

// DreamWind.Explode X Y Z [radius] [strength]: an explosion there (the wind fluid pushes it out round the walls).
static FAutoConsoleCommandWithWorldAndArgs GDreamWindExplodeCommand(
	TEXT("DreamWind.Explode"),
	TEXT("DreamWind.Explode <x> <y> <z> [radius cm, 400] [strength cm/s, 2000] [duration s, 0.25]: an explosion of the wind at a point."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(World);
		if (!Wind || Args.Num() < 3)
		{
			return;
		}
		const FVector At(FCString::Atod(*Args[0]), FCString::Atod(*Args[1]), FCString::Atod(*Args[2]));
		Wind->AddExplosion(At, Args.Num() > 3 ? FCString::Atof(*Args[3]) : 400.0f, Args.Num() > 4 ? FCString::Atof(*Args[4]) : 2000.0f, Args.Num() > 5 ? FCString::Atof(*Args[5]) : 0.25f);
	}));
