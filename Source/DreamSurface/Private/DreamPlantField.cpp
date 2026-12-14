// Copyright DreamMoon. All Rights Reserved.

#include "DreamPlantField.h"
#include "DreamSurfaceMaps.h"
#include "DreamSurfaceModule.h"
#include "DreamSurfaceSettings.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWindBackground.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldQuality.h"
#include "DreamWorldSubsystem.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/TextureRenderTargetVolume.h"
#include "Engine/World.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"
#include "ShaderParameterStruct.h"
#include "SystemTextures.h"
#include "TextureResource.h"

namespace DreamSurface::Plants
{
	static TAutoConsoleVariable<int32> CVarPlants(TEXT("r.DreamSurface.Plants"), -1,
		TEXT("Local spring fields. -1: project setting or a registered user. 0: wind only. 1: enable. Low surface quality always uses wind only."));

	FVector4f Spring(float Frequency, float Damping, float Seconds)
	{
		const float W = FMath::Clamp(Frequency, 1.0f, 60.0f);
		const float Z = FMath::Clamp(Damping, 0.05f, 0.99f);
		const float D = W * FMath::Sqrt(1.0f - Z * Z);
		const float Decay = FMath::Exp(-Z * W * Seconds);
		const float Cos = Decay * FMath::Cos(D * Seconds);
		const float Sin = Decay * FMath::Sin(D * Seconds) / D;
		return FVector4f(Cos + Z * W * Sin, Sin, -W * W * Sin, Cos - Z * W * Sin);
	}

	FIntPoint Shift(FIntPoint Before, FIntPoint Now, bool bReset)
	{
		const int64 X = int64(Now.X) - Before.X;
		const int64 Y = int64(Now.Y) - Before.Y;
		return bReset || FMath::Abs(X) >= Size || FMath::Abs(Y) >= Size ? FIntPoint(Size, Size) : FIntPoint(int32(X), int32(Y));
	}

	struct FFrame
	{
		FTextureRenderTargetResource* Low = nullptr;
		FTextureRenderTargetResource* Tall = nullptr;
		FTextureRenderTargetResource* NearAir = nullptr;
		FTextureRenderTargetResource* FarAir = nullptr;
		FTextureRenderTargetResource* Water = nullptr;
		FTextureRenderTargetResource* Wetness = nullptr;
		FTextureRenderTargetResource* Ice = nullptr;
		FDreamWindFrameData Wind;
		FDreamWindBackgroundResources Background;
		FVector4f WaterMap = FVector4f::Zero();
		FVector4f WetMap = FVector4f::Zero();
		FVector4f Window;
		FVector4f Response;
		FVector4f LowSpring;
		FVector4f TallSpring;
		FIntPoint Offset;
		FIntPoint ShiftBy;
		TArray<FVector4f> Records;
		TArray<uint32> Lookup;
	};

	// A short index list per 2 m square. The first Tiles^2+1 words are offsets into the
	// same buffer. No truncation when many steps land together, no per-cell global scan.
	void Bin(FFrame& Frame, TConstArrayView<FContact> Contacts, FVector Center)
	{
		struct FRange
		{
			FIntPoint From;
			FIntPoint To;
		};
		TArray<FRange, TInlineAllocator<32>> Ranges;
		Frame.Lookup.SetNumZeroed(Tiles * Tiles + 1);
		auto Visit = [](FRange Rect, auto&& Fn)
		{
			for (int32 Y = Rect.From.Y; Y <= Rect.To.Y; ++Y)
			{
				for (int32 X = Rect.From.X; X <= Rect.To.X; ++X)
				{
					Fn(Y * Tiles + X);
				}
			}
		};
		auto Index = [](FVector2D Point)
		{
			return FIntPoint(FMath::Clamp(FMath::FloorToInt(Point.X / (Tile * Texel)) + Tiles / 2, 0, Tiles - 1),
				FMath::Clamp(FMath::FloorToInt(Point.Y / (Tile * Texel)) + Tiles / 2, 0, Tiles - 1));
		};
		for (const FContact& Touch : Contacts)
		{
			FVector A = Touch.A - Center;
			FVector B = Touch.B - Center;
			const float Reach = Touch.Radius + (Touch.bRadial ? 0.0f : FMath::Max(Frame.Response.X, Frame.Response.Y));
			if (Touch.bGrounded)
			{
				// A foot is on the selected floor. Small terrain variations within that layer
				// must not lift its sole off the flat simulation plane.
				B.Z -= A.Z;
				A.Z = 0.;
			}
			const FVector2D Lo = FVector2D(A.ComponentMin(B)) - FVector2D(Reach, Reach);
			const FVector2D Hi = FVector2D(A.ComponentMax(B)) + FVector2D(Reach, Reach);
			if (Lo.X >= Extent * 0.5f || Lo.Y >= Extent * 0.5f || Hi.X < -Extent * 0.5f || Hi.Y < -Extent * 0.5f)
			{
				continue;
			}
			const FRange Rect{ Index(Lo), Index(Hi) };
			Ranges.Add(Rect);
			Visit(Rect, [&Frame](int32 N) { ++Frame.Lookup[N]; });
			Frame.Records.Emplace(FVector3f(A), Touch.Radius);
			Frame.Records.Emplace(FVector3f(B), Touch.Strength);
			Frame.Records.Emplace(float(Touch.Velocity.X), float(Touch.Velocity.Y), Touch.bRadial ? 1.0f : 0.0f, 0.0f);
		}
		uint32 End = uint32(Frame.Lookup.Num());
		for (uint32& Count : Frame.Lookup)
		{
			End += Count;
			Count = End;
		}
		Frame.Lookup.SetNumUninitialized(int32(End));
		for (int32 I = Ranges.Num() - 1; I >= 0; --I)
		{
			Visit(Ranges[I], [&Frame, I](int32 N) { Frame.Lookup[--Frame.Lookup[N]] = uint32(I * 3); });
		}
		if (Frame.Records.IsEmpty())
		{
			Frame.Records.Add(FVector4f::Zero());
		}
	}
}

class FDreamPlantCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamPlantCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamPlantCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FDreamWindBackgroundParameters, Background)
		SHADER_PARAMETER(FVector4f, V0)
		SHADER_PARAMETER(FVector4f, V1)
		SHADER_PARAMETER(FVector4f, V2)
		SHADER_PARAMETER(FVector4f, V3)
		SHADER_PARAMETER(FVector4f, Window)
		SHADER_PARAMETER(FVector4f, Response)
		SHADER_PARAMETER(FVector4f, LowSpring)
		SHADER_PARAMETER(FVector4f, TallSpring)
		SHADER_PARAMETER(FVector4f, WaterMap)
		SHADER_PARAMETER(FVector4f, WetMap)
		SHADER_PARAMETER(FIntPoint, RingOffset)
		SHADER_PARAMETER(FIntPoint, ShiftBy)
		SHADER_PARAMETER_RDG_TEXTURE(Texture3D, NearAir)
		SHADER_PARAMETER_RDG_TEXTURE(Texture3D, FarAir)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Water)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Wetness)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Ice)
		SHADER_PARAMETER_SAMPLER(SamplerState, AirSampler)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Records)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, Lookup)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FPlantCell>, Cells)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutLow)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutTall)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Out)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, Out);
		Out.SetDefine(TEXT("PLANT_SIZE"), DreamSurface::Plants::Size);
		Out.SetDefine(TEXT("PLANT_TILE"), DreamSurface::Plants::Tile);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDreamPlantCS, "/Plugin/DreamDynamicWorld/Private/DreamPlantField.usf", "PlantFieldCS", SF_Compute);

class FDreamPlantRenderer : public TSharedFromThis<FDreamPlantRenderer, ESPMode::ThreadSafe>
{
public:
	void Enqueue(DreamSurface::Plants::FFrame&& Frame)
	{
		ENQUEUE_RENDER_COMMAND(DreamPlantField)(
			[Self = AsShared(), Frame = MoveTemp(Frame)](FRHICommandListImmediate& RHICmdList)
			{
				FRDGBuilder Graph(RHICmdList, RDG_EVENT_NAME("DreamPlantField"));
				Self->Draw(Graph, Frame);
				Graph.Execute();
			});
	}

	// Drop the pooled state after any submitted work, on the thread that owns it.
	// The per-world dispatch count remains meaningful across stops and PIE transfers.
	void EnqueueReset()
	{
		ENQUEUE_RENDER_COMMAND(DreamPlantReset)(
			[Self = AsShared()](FRHICommandListImmediate&)
			{
				Self->History.SafeRelease();
			});
	}

	TAtomic<uint32> DrawCount{ 0 };

private:
	void Draw(FRDGBuilder& Graph, const DreamSurface::Plants::FFrame& F)
	{
		using namespace DreamSurface::Plants;
		auto Target = [](FTextureRenderTargetResource* Resource) -> FRHITexture*
		{
			return Resource ? Resource->GetRenderTargetTexture() : nullptr;
		};
		FRHITexture* Low = Target(F.Low);
		FRHITexture* Tall = Target(F.Tall);
		if (!Low || !Tall || Low == Tall || !EnumHasAnyFlags(Low->GetFlags(), TexCreate_UAV) || !EnumHasAnyFlags(Tall->GetFlags(), TexCreate_UAV))
		{
			History.SafeRelease();
			return;
		}
		// Ring storage for the simulation only. Each lane reads and writes its own world cell.
		// The two exported atlases are in logical order for ordinary bilinear material samples.
		const bool bNew = !History.IsValid();
		FRDGBufferRef Buffer = bNew
			? Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(24, Size * Size), TEXT("DreamPlant.Cells"))
			: Graph.RegisterExternalBuffer(History);
		if (bNew)
		{
			History = Graph.ConvertToExternalBuffer(Buffer);
		}
		auto* P = Graph.AllocParameters<FDreamPlantCS::FParameters>();
		DreamWind::Background::Fill(Graph, P->Background, F.Wind, F.Background);
		FRDGTextureRef BlackVolume = Graph.RegisterExternalTexture(GSystemTextures.VolumetricBlackDummy);
		FRHITexture* Near = Target(F.NearAir);
		FRHITexture* Far = Target(F.FarAir);
		P->NearAir = Near ? RegisterExternalTexture(Graph, Near, TEXT("DreamPlant.NearAir")) : BlackVolume;
		P->FarAir = Far ? RegisterExternalTexture(Graph, Far, TEXT("DreamPlant.FarAir")) : BlackVolume;
		P->V0 = F.Wind.V0;
		P->V1 = Near ? F.Wind.V1 : FVector4f::Zero();
		P->V2 = F.Wind.V2;
		P->V3 = Far ? F.Wind.V3 : FVector4f::Zero();
		P->AirSampler = TStaticSamplerState<SF_Trilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		FRHITexture* Water = Target(F.Water);
		P->Water = Water ? RegisterExternalTexture(Graph, Water, TEXT("DreamPlant.Waves")) : Graph.RegisterExternalTexture(GSystemTextures.BlackDummy);
		FRHITexture* Wetness = Target(F.Wetness);
		FRHITexture* Ice = Target(F.Ice);
		P->Wetness = Wetness ? RegisterExternalTexture(Graph, Wetness, TEXT("DreamPlant.Wetness")) : Graph.RegisterExternalTexture(GSystemTextures.BlackDummy);
		P->Ice = Ice ? RegisterExternalTexture(Graph, Ice, TEXT("DreamPlant.Ice")) : Graph.RegisterExternalTexture(GSystemTextures.BlackDummy);
		P->WetMap = F.WetMap;
		P->WaterMap = Water && Wetness && Ice ? F.WaterMap : FVector4f::Zero();
		P->Window = F.Window;
		P->Response = F.Response;
		P->LowSpring = F.LowSpring;
		P->TallSpring = F.TallSpring;
		P->RingOffset = F.Offset;
		P->ShiftBy = bNew ? FIntPoint(Size, Size) : F.ShiftBy;
		P->Records = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("DreamPlant.Records"), F.Records));
		P->Lookup = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("DreamPlant.Lookup"), F.Lookup));
		P->Cells = Graph.CreateUAV(Buffer);
		P->OutLow = Graph.CreateUAV(RegisterExternalTexture(Graph, Low, TEXT("DreamPlant.Low")));
		P->OutTall = Graph.CreateUAV(RegisterExternalTexture(Graph, Tall, TEXT("DreamPlant.Tall")));
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("DreamPlantSprings %d", Size),
			TShaderMapRef<FDreamPlantCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), P, FIntVector(Tiles, Tiles, 1));
		++DrawCount;
	}

	TRefCountPtr<FRDGPooledBuffer> History;
};

FDreamPlantField::~FDreamPlantField()
{
	if (bLive && Renderer)
	{
		Renderer->EnqueueReset();
	}
}

bool FDreamPlantField::IsRequested() const
{
	const int32 Mode = DreamSurface::Plants::CVarPlants.GetValueOnGameThread();
	return Mode != 0 && (Mode > 0 || !Users.IsEmpty() || UDreamSurfaceSettings::Get()->bPlantInteraction)
		&& UDreamWorldQuality::GetLevel(EDreamWorldQualityGroup::Surface) > 0;
}

void FDreamPlantField::Request(UObject* User, bool bEnable)
{
	if (bEnable)
	{
		Users.AddUnique(User);
	}
	else
	{
		Users.Remove(User);
	}
}

bool FDreamPlantField::Add(const DreamSurface::Plants::FContact& Contact, const FVector& Focus, double Ground)
{
	using namespace DreamSurface::Plants;
	if (Contacts.Num() >= Capacity || Contact.A.ContainsNaN() || Contact.B.ContainsNaN() || Contact.Velocity.ContainsNaN()
		|| !FMath::IsFinite(Contact.Radius) || !FMath::IsFinite(Contact.Strength) || Contact.Radius <= 0.0f || Contact.Strength <= 0.0f)
	{
		return false;
	}
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	const double Range = FMath::Clamp(S->PlantHeightRange, 1.0f, 500.0f);
	const float Radius = FMath::Min(Contact.Radius, 500.0f);
	const double Margin = Contact.bGrounded ? 0. : Radius;
	const FVector Lo = Contact.A.ComponentMin(Contact.B);
	const FVector Hi = Contact.A.ComponentMax(Contact.B);
	const double Reach = Extent * 0.5 + Texel + Radius + FMath::Max(S->PlantPressReach, S->PlantPartReach);
	if ((Contact.bGrounded && FMath::Abs(Contact.A.Z - Ground) > Range)
		|| Lo.Z > Ground + Range + Margin || Hi.Z < Ground - Range - Margin
		|| Lo.X > Focus.X + Reach || Hi.X < Focus.X - Reach || Lo.Y > Focus.Y + Reach || Hi.Y < Focus.Y - Reach)
	{
		return false;
	}
	FContact& Accepted = Contacts.Add_GetRef(Contact);
	Accepted.Radius = Radius;
	Accepted.Strength = FMath::Min(Contact.Strength, 1.0f);
	return true;
}

void FDreamPlantField::Ripple(FVector Location, float Radius, double Ground)
{
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	if (S->PlantWaveResponse <= 0.f || FMath::Abs(Location.Z - Ground) > FMath::Clamp(S->PlantHeightRange, 1.f, 500.f))
	{
		return;
	}
	const double Life = 3.0 * FMath::Max(S->WaveSeconds, S->FlowBackSeconds);
	const double Until = FPlatformTime::Seconds() + Life;
	const float Reach = FMath::Clamp(float(Life * S->WaveSpeed + 1.3 * Radius + 40.), 48.f, 3200.f);
	for (FSplash& Splash : Splashes)
	{
		if (FVector::DistSquared(Splash.At, Location) < 32. * 32.)
		{
			Splash.Until = Until;
			Splash.Radius = FMath::Max(Splash.Radius, Reach);
			return;
		}
	}
	if (Splashes.Num() >= 256)
	{
		Splashes.RemoveAt(0, 1, EAllowShrinking::No);
	}
	Splashes.Add({ Location, Reach, Until });
}

bool FDreamPlantField::Resolve()
{
	using namespace DreamSurface::Plants;
	if (Low && Tall)
	{
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (Now - LastResolve < 5.)
	{
		return false;
	}
	LastResolve = Now;
	auto Load = [](const FSoftObjectPath& Path) -> UTextureRenderTarget2D*
	{
		UTextureRenderTarget2D* RT = Cast<UTextureRenderTarget2D>(Path.TryLoad());
		return RT && RT->SizeX == Size && RT->SizeY == 2 * Size && RT->GetFormat() == PF_FloatRGBA && RT->bSupportsUAV ? RT : nullptr;
	};
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	Low = Load(S->PlantLowTexture);
	Tall = Load(S->PlantTallTexture);
	if (!Low || !Tall || Low == Tall)
	{
		Low = Tall = nullptr;
		UE_LOG(LogDreamSurface, Warning, TEXT("Plant fields missing or invalid. Run DreamDynamicWorldSetup. Using wind only."));
		return false;
	}
	return true;
}

void FDreamPlantField::Stop(UDreamWorldSubsystem& Clock)
{
	if (bLive)
	{
		Clock.SetVectorParameter(DreamSurface::Names::MPC_PlantMap, FLinearColor::Transparent);
		Clock.SetVectorParameter(DreamSurface::Names::MPC_PlantMotion, FLinearColor::Transparent);
		Renderer->EnqueueReset();
		bLive = false;
	}
	Contacts.Reset();
	Wakes.Reset();
	Splashes.Reset();
}

void FDreamPlantField::UpdateWakes(UDreamWorldSubsystem& Clock, float Delta, float Response)
{
	using namespace DreamSurface::Names;
	// One small, short-lived clearing per footfall. Holding a capsule cannot keep
	// emitting wakes. Move the rim a little along the step and with the local wind.
	if (Response <= 0.f)
	{
		Wakes.Reset();
	}
	else
	{
		const UDreamWindSubsystem* Wind = Clock.GetWorld()->GetSubsystem<UDreamWindSubsystem>();
		for (FWake& Wake : Wakes)
		{
			Wake.Age += Delta;
			const FVector At(Wake.Center, PreviousGround + 40.);
			const FVector2D Air = Wind ? FVector2D(Wind->SampleWindVelocity(At).GetClampedToMaxSize(600.)) : FVector2D::ZeroVector;
			Wake.Center += (Wake.Drift + Air * 0.12) * Delta;
			Wake.Drift *= FMath::Exp(-4.f * Delta);
		}
		Wakes.RemoveAll([](const FWake& Wake) { return Wake.Age >= 1.05f; });
		for (const DreamSurface::Plants::FContact& Touch : Contacts)
		{
			if (!Touch.bFootfall)
			{
				continue;
			}
			const FVector2D P(Touch.B);
			Wakes.RemoveAll([P](const FWake& Wake) { return (P - Wake.Center).SizeSquared() < 24. * 24.; });
			if (Wakes.Num() == 4)
			{
				Wakes.RemoveAt(0, 1, EAllowShrinking::No);
			}
			Wakes.Add({ P, FVector2D(Touch.Velocity.GetClampedToMaxSize(450.)) * 0.38,
				FMath::Clamp(Touch.Radius + 60.f, 68.f, 178.f), Touch.Strength, 0.f });
		}
	}
	if (!Wakes.IsEmpty())
	{
		FLinearColor X = FLinearColor::Transparent;
		FLinearColor Y = FLinearColor::Transparent;
		FLinearColor Scale = FLinearColor::Transparent;
		FLinearColor Weight = FLinearColor::Transparent;
		for (int32 I = 0; I < Wakes.Num(); ++I)
		{
			const FWake& Wake = Wakes[I];
			X.Component(I) = float(Wake.Center.X);
			Y.Component(I) = float(Wake.Center.Y);
			Scale.Component(I) = 1.f / FMath::Square(Wake.Radius + 45.f * Wake.Age);
			Weight.Component(I) = Response * Wake.Strength * (1.f - FMath::SmoothStep(0.07f, 1.05f, Wake.Age));
		}
		Clock.SetVectorParameter(MPC_PlantWakeX, X);
		Clock.SetVectorParameter(MPC_PlantWakeY, Y);
		Clock.SetVectorParameter(MPC_PlantWakeScale, Scale);
		Clock.SetVectorParameter(MPC_PlantWakeWeight, Weight);
	}
}

void FDreamPlantField::Update(UDreamSurfaceSubsystem& Surface, UDreamWorldSubsystem& Clock, float Seconds, double Ground)
{
	using namespace DreamSurface::Plants;
	Users.RemoveAllSwap([](const TWeakObjectPtr<UObject>& User) { return !User.IsValid(); });
	UWorld* World = Surface.GetWorld();
	bool bRedraw = false;
	const bool bCanDraw = World && World->Scene && FApp::CanEverRender() && !GUsingNullRHI && !IsRunningDedicatedServer();
	if (!bCanDraw || !IsRequested() || World->GetFeatureLevel() < ERHIFeatureLevel::SM5 || !Writer.Acquire(World, bRedraw) || !Resolve())
	{
		Stop(Clock);
		// A wind-only patch still needs the previous pose for velocity. Use the wind
		// clock itself, including its pause and time scale. No texture or buffer update.
		const bool bConsumer = !Users.IsEmpty() || UDreamSurfaceSettings::Get()->bPlantInteraction || CVarPlants.GetValueOnGameThread() > 0;
		const UDreamWindSubsystem* Wind = bCanDraw && bConsumer ? World->GetSubsystem<UDreamWindSubsystem>() : nullptr;
		if (Wind)
		{
			const float Time = Wind->GetWindTime();
			const float Previous = bWindOnly && Time >= LastWindTime ? LastWindTime : Time;
			Clock.SetVectorParameter(DreamSurface::Names::MPC_PlantMap,
				FLinearColor(Time, Previous, 0.f, Wind->IsWindEnabled() ? 1.f : -1.f));
			LastWindTime = Time;
		}
		else if (bWindOnly)
		{
			Clock.SetVectorParameter(DreamSurface::Names::MPC_PlantMap, FLinearColor::Transparent);
		}
		bWindOnly = Wind != nullptr;
		return;
	}
	bWindOnly = false;
	DreamSurface::Plants::FFrame Frame;
	Frame.Low = Low->GameThread_GetRenderTargetResource();
	Frame.Tall = Tall->GameThread_GetRenderTargetResource();
	if (!Frame.Low || !Frame.Tall)
	{
		Stop(Clock);
		return;
	}
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	const FVector Focus = Clock.GetFocusLocation();
	const float Range = FMath::Clamp(S->PlantHeightRange, 1.0f, 500.0f);
	const double Now = Clock.GetWorldSeconds();
	const bool bReset = !bLive || bRedraw || Now < LastWorldSeconds || FMath::Abs(Ground - PreviousGround) > Range;
	const FIntPoint Next(FMath::FloorToInt(Focus.X / Texel) - Size / 2, FMath::FloorToInt(Focus.Y / Texel) - Size / 2);
	// The focus or selected storey may have changed between submission and the draw.
	Contacts.RemoveAll([Ground, Range](const FContact& Touch) { return Touch.bGrounded && FMath::Abs(Touch.A.Z - Ground) > Range; });
	if (bReset || FMath::Abs(int64(Origin.X) - Next.X) >= Size || FMath::Abs(int64(Origin.Y) - Next.Y) >= Size)
	{
		Wakes.Reset();
	}
	Frame.ShiftBy = Shift(Origin, Next, bReset);
	Frame.Offset = FIntPoint(Next.X & (Size - 1), Next.Y & (Size - 1));
	Origin = Next;
	const FVector Center(GetCenter(), Ground);
	Frame.Window = FVector4f(FVector3f(Center), Texel);
	const float Dt = FMath::Clamp(Seconds, 0.0f, 0.25f);
	Frame.Response = FVector4f(FMath::Clamp(S->PlantPressReach, 0.0f, 150.0f), FMath::Clamp(S->PlantPartReach, 0.0f, 200.0f),
		FMath::Exp(-Dt / FMath::Clamp(S->PlantRecovery, 0.1f, 600.0f)), 0.00058f);
	Frame.LowSpring = Spring(S->PlantLowFrequency, S->PlantLowDamping, Dt);
	Frame.TallSpring = Spring(S->PlantTallFrequency, S->PlantTallDamping, Dt);

	if (const UDreamWindSubsystem* Wind = World->GetSubsystem<UDreamWindSubsystem>())
	{
		const FDreamWindFrameData& Air = Wind->GetFrameData();
		// Only the constants needed for the background and its two air volumes cross
		// the thread boundary. Sources and movers have their own variable length arrays.
		Frame.Wind.P0 = Air.P0;
		Frame.Wind.P1 = Air.P1;
		Frame.Wind.P2 = Air.P2;
		Frame.Wind.T0 = Air.T0;
		Frame.Wind.T1 = Air.T1;
		Frame.Wind.T2 = Air.T2;
		Frame.Wind.L1Near = Air.L1Near;
		Frame.Wind.L1Far = Air.L1Far;
		Frame.Wind.L1Params = Air.L1Params;
		Frame.Wind.V0 = Air.V0;
		Frame.Wind.V1 = Air.V1;
		Frame.Wind.V2 = Air.V2;
		Frame.Wind.V3 = Air.V3;
		Frame.Background = DreamWind::Background::Gather(Air);
		Frame.NearAir = Air.VolumeTexture.IsValid() && Air.V1.W > 0.5f ? Air.VolumeTexture->GameThread_GetRenderTargetResource() : nullptr;
		Frame.FarAir = Air.VolumeFarTexture.IsValid() && Air.V3.W > 0.5f ? Air.VolumeFarTexture->GameThread_GetRenderTargetResource() : nullptr;
		// A strong radial source also lays grass down. The existing volume still carries its wake.
		for (const DreamWind::Hlsl::FDreamWindSourceData& Source : Air.Sources)
		{
			if (Source.Misc.x == DW_SOURCE_RADIAL && Source.DirectionStrength.w > 0.0f && S->PlantBlastResponse > 0.f)
			{
				const auto& P = Source.PositionRadius;
				const FVector At(P.x, P.y, P.z);
				Contacts.Add({ At, At, FVector::ZeroVector, FMath::Clamp(P.w, 1.0f, Extent),
					FMath::Min(Source.DirectionStrength.w * FMath::Min(S->PlantBlastResponse, 2.f) / 2300.0f, 1.0f), true, false });
			}
		}
	}
	UpdateWakes(Clock, Dt, FMath::Clamp(S->PlantMistResponse, 0.f, 1.f));
	Bin(Frame, Contacts, Center);

	const double RealTime = FPlatformTime::Seconds();
	Splashes.RemoveAll([RealTime, Ground, Range](const FSplash& Splash)
	{
		return RealTime > Splash.Until || FMath::Abs(Splash.At.Z - Ground) > Range;
	});
	const FDreamSurfaceMaps* Maps = Surface.GetMaps();
	if (!Splashes.IsEmpty() && S->PlantWaveResponse > 0.f && Surface.IsActive() && S->bSurfaceMaps && Maps && Maps->HasMovingWater()
		&& Maps->GetNearMap() && Maps->GetNearIceMap() && Maps->GetNearExtent() > 0.f)
	{
		const FVector2D C = Maps->GetTrailCenter();
		const FVector2D N = Maps->GetNearCenter();
		Frame.Water = Maps->GetTrailMap()->GameThread_GetRenderTargetResource();
		Frame.Wetness = Maps->GetNearMap()->GameThread_GetRenderTargetResource();
		Frame.Ice = Maps->GetNearIceMap()->GameThread_GetRenderTargetResource();
		Frame.WaterMap = FVector4f(float(-C.X), float(-C.Y), 1.f / FMath::Max(500.f, S->TrailExtent), 1.f / Maps->GetTrailMap()->SizeX);
		Frame.WetMap = FVector4f(float(-N.X), float(-N.Y), 1.f / Maps->GetNearExtent(), FMath::Min(S->PlantWaveResponse, 2.f));
		// The high bit of a tile's first offset flags a possible ripple. Even if all
		// tiles receive all 256 contacts, the word offsets fit comfortably in 31 bits.
		for (const FSplash& Splash : Splashes)
		{
			const FVector2D P(Splash.At - Center);
			auto Index = [](double V) { return FMath::FloorToInt(V / (Tile * Texel)) + Tiles / 2; };
			if (FMath::Max(FMath::Abs(P.X), FMath::Abs(P.Y)) > Splash.Radius + Extent * 0.5)
			{
				continue;
			}
			for (int32 Y = FMath::Max(0, Index(P.Y - Splash.Radius)); Y <= FMath::Min(Tiles - 1, Index(P.Y + Splash.Radius)); ++Y)
			{
				for (int32 X = FMath::Max(0, Index(P.X - Splash.Radius)); X <= FMath::Min(Tiles - 1, Index(P.X + Splash.Radius)); ++X)
				{
					Frame.Lookup[Y * Tiles + X] |= 0x80000000u;
				}
			}
		}
	}
	Contacts.Reset();
	if (!Renderer)
	{
		Renderer = MakeShared<FDreamPlantRenderer, ESPMode::ThreadSafe>();
	}
	Renderer->Enqueue(MoveTemp(Frame));
	const float Previous = MotionTime;
	MotionTime = FMath::Fmod(MotionTime + Dt, 1024.0f);
	Clock.SetVectorParameter(DreamSurface::Names::MPC_PlantMap, FLinearColor(float(-Center.X), float(-Center.Y), 1.0f / Extent, Range));
	Clock.SetVectorParameter(DreamSurface::Names::MPC_PlantMotion, FLinearColor(float(Ground), MotionTime, bReset ? MotionTime : Previous, float(Wakes.Num())));
	LastWorldSeconds = Now;
	PreviousGround = Ground;
	bLive = true;
}

void FDreamPlantField::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(Low);
	Collector.AddReferencedObject(Tall);
}

uint32 FDreamPlantField::GetDrawCount() const
{
	return Renderer ? Renderer->DrawCount.Load() : 0;
}

FVector2D FDreamPlantField::GetCenter() const
{
	using namespace DreamSurface::Plants;
	return FVector2D((double(Origin.X) + Size / 2) * Texel, (double(Origin.Y) + Size / 2) * Texel);
}
