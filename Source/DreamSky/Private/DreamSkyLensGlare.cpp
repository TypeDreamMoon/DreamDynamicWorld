// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyLensGlare.h"
#include "DreamSkyLensFlare.h"

#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamSkyWhy.h"
#include "DreamWorldSubsystem.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "PixelShaderUtils.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"
#include "ShaderParameterStruct.h"
#include "SystemTextures.h"

static TAutoConsoleVariable<float> CVarDreamSkyLensGlare(
	TEXT("DreamSky.LensGlare"), -1.0f,
	TEXT("The glare from the bright points in the picture (star spikes, the horizontal streak, the sun's spikes and rays) at this")
	TEXT(" intensity whatever the style says (0 = none); -1 = the style's LensGlare."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarDreamSkyLightPillars(
	TEXT("DreamSky.LightPillars"), -1.0f,
	TEXT("The light pillars over bright lights at this intensity whatever the style says (0 = none), still only in the ice;")
	TEXT(" -1 = the style's LightPillars."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarDreamSkyLightPillarsIce(
	TEXT("DreamSky.LightPillars.Ice"), -1.0f,
	TEXT("The ice in the air the light pillars are drawn for, 0..1, whatever the weather says; -1 = the weather's."),
	ECVF_RenderThreadSafe);

namespace DreamSkyLensGlare
{
	BEGIN_SHADER_PARAMETER_STRUCT(FCommonParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_SAMPLER(SamplerState, LinearSampler)
		SHADER_PARAMETER(FIntPoint, GlareSize)
	END_SHADER_PARAMETER_STRUCT()

	/** How much brighter a streak is drawn than its normalised blur leaves it: about what its length spreads a point over. */
	constexpr float Gain = 0.012f;
}

class FDreamSkyLensGlareBrightCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyLensGlareBrightCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyLensGlareBrightCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(DreamSkyLensGlare::FCommonParameters, Common)
		SHADER_PARAMETER(FVector4f, Threshold)
		SHADER_PARAMETER(FVector4f, SunMask)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneColorTexture)
		SHADER_PARAMETER(FVector2f, SceneColorInvExtent)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutGlare)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

class FDreamSkyLensGlareStreakCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyLensGlareStreakCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyLensGlareStreakCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(DreamSkyLensGlare::FCommonParameters, Common)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
		SHADER_PARAMETER(FVector2f, Direction)
		SHADER_PARAMETER(float, Step)
		SHADER_PARAMETER(float, Falloff)
		SHADER_PARAMETER(float, FalloffBack)
		SHADER_PARAMETER(int32, FirstTap)
		SHADER_PARAMETER(int32, LastTap)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutGlare)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

class FDreamSkyLensGlareAccumulateCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyLensGlareAccumulateCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyLensGlareAccumulateCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(DreamSkyLensGlare::FCommonParameters, Common)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, BackTexture)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SourceTexture)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, GlareTexture)
		SHADER_PARAMETER(FVector4f, Tint)
		SHADER_PARAMETER(FVector4f, Scales)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutGlare)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

class FDreamSkyLensGlareCompositePS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyLensGlareCompositePS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyLensGlareCompositePS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(DreamSkyLensGlare::FCommonParameters, Common)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, GlareTexture)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDreamSkyLensGlareBrightCS, "/Plugin/DreamDynamicWorld/Private/DreamSkyLensGlare.usf", "BrightCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDreamSkyLensGlareStreakCS, "/Plugin/DreamDynamicWorld/Private/DreamSkyLensGlare.usf", "StreakCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDreamSkyLensGlareAccumulateCS, "/Plugin/DreamDynamicWorld/Private/DreamSkyLensGlare.usf", "AccumulateCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDreamSkyLensGlareCompositePS, "/Plugin/DreamDynamicWorld/Private/DreamSkyLensGlare.usf", "CompositePS", SF_Pixel);

float DreamSky::LensGlare::Strength(const UDreamSkyStyle& Style)
{
	const float Forced = CVarDreamSkyLensGlare.GetValueOnAnyThread();
	return Forced >= 0.0f ? Forced : (Style.LensGlare.bEnabled ? 1.0f : 0.0f);
}

float DreamSky::LensGlare::IceNearGround(const UDreamSkyStyle& Style, const UDreamWorldSubsystem& Clock)
{
	const float Forced = CVarDreamSkyLightPillarsIce.GetValueOnAnyThread();
	if (Forced >= 0.0f)
	{
		return FMath::Clamp(Forced, 0.0f, 1.0f);
	}
	const FDreamWorldEnvironment& Env = Clock.GetEnvironment();
	if (!Env.bActive)
	{
		return 0.0f;
	}
	// (The sun pillar's own reckoning of the ice, with its light held low, no high cloud and nothing overhead: what is
	// left is the cold air's ice.)
	FDreamSkySunPillar Ice = Style.SunPillar;
	Ice.bEnabled = true;
	return FMath::Clamp(Ice.Evaluate(Ice.LowFull, 0.0f, Env.Temperature, Env.Fog, Env.Precipitation * Env.SnowRatio, 0.0f), 0.0f, 1.0f);
}

float DreamSky::LensGlare::PillarStrength(const UDreamSkyStyle& Style, const UDreamWorldSubsystem& Clock, const FDreamSkyDirecting* Directed, FDreamSkyWhy* Why)
{
	const float Forced = CVarDreamSkyLightPillars.GetValueOnAnyThread();
	const FDreamSkyLightPillars& P = Style.LightPillars;
	const float Intensity = Forced >= 0.0f ? Forced : (P.bEnabled ? FMath::Max(P.Intensity, 0.0f) : 0.0f);
	// (A lamp's pillar is a sight of the dark: by day the sky outshines it. From the sun's setting, as the sky's twilight
	// goes, to the night.)
	const float SunElevation = Clock.GetCelestial().SunElevation;
	const float Dark = 1.0f - FMath::SmoothStep(FMath::Min(P.DarkBelow, P.DarkFrom - 0.1f), P.DarkFrom, SunElevation);
	const bool bPhysical = !Directed || Directed->IsPhysical();
	// (Directed: the ice gated, kept to the dark or not; the console's intensity as told.)
	const float Strength = bPhysical || Forced >= 0.0f ? 1.0f : Directed->Strength;
	const float Night = bPhysical || Directed->bKeepSeeable ? Dark : 1.0f;
	const float Ice = Intensity > 0.0f || Why ? IceNearGround(Style, Clock) : 0.0f;
	const float Gated = bPhysical ? Ice : Directed->Gate(Ice);
	if (Why)
	{
		// (What held them back, as reckoned here. The lights they stand over are the glare pass's to find.)
		Why->Begin();
		Why->Set(Forced >= 0.0f ? EDreamSkyWhy::Forced : EDreamSkyWhy::Switch, Intensity * Strength > 0.0f ? 1.0f : 0.0f);
		Why->Set(EDreamSkyWhy::Hours, Night);
		Why->Set(EDreamSkyWhy::GroundIce, Gated);
		Why->bLightsInShader = true;
		Why->Shown = (Intensity * Strength > 0.0f ? 1.0f : 0.0f) * Night * Gated;
	}
	return Intensity > 0.0f ? Intensity * Strength * Night * Gated : 0.0f;
}

int32 DreamSky::LensGlare::SpikeCount(int32 Blades)
{
	const int32 N = FMath::Clamp(Blades, 4, 8);
	return (N % 2 == 0) ? N : 2 * N;
}

void DreamSky::LensGlare::MakeSettings(FSettings& Out, const UDreamSkyStyle& Style, const UDreamSkySubsystem& Sky, const UDreamWorldSubsystem& Clock)
{
	Out = FSettings();
	const float Glare = Strength(Style);
	const FDreamSkyLensGlare& G = Style.LensGlare;
	const float Star = Glare * FMath::Max(G.Star, 0.0f);
	const float Streak = Glare * FMath::Max(G.Streak, 0.0f);
	const FDreamSkyDirecting PillarDirected = Sky.GetDirected(EDreamSkyDirected::LightPillars);
	const float Pillar = PillarStrength(Style, Clock, &PillarDirected);
	if (Star <= 0.0f && Streak <= 0.0f && Pillar <= 1.0e-3f)
	{
		return;
	}
	Out.bEnabled = true;
	const float Threshold = FMath::Max(G.Threshold, 0.0f);
	Out.Threshold = FVector4f(Threshold, FMath::Max(Threshold * FMath::Clamp(G.Knee, 0.0f, 1.0f), 1.0e-3f), FMath::Max(G.MaxBrightness, 1.0f), 0.0f);
	Out.Star = FVector4f(Star, FMath::Clamp(G.StarLength, 0.01f, 1.0f), FMath::DegreesToRadians(G.Rotation), float(SpikeCount(G.Blades) / 2));
	Out.Streak = FVector4f(Streak, FMath::Clamp(G.StreakLength, 0.01f, 1.0f), 0.0f, 0.0f);
	Out.StreakTint = FVector4f(G.StreakTint.R, G.StreakTint.G, G.StreakTint.B, 0.0f);
	const FDreamSkyLightPillars& P = Style.LightPillars;
	Out.Pillar = FVector4f(Pillar > 1.0e-3f ? Pillar : 0.0f, FMath::Clamp(P.Length * PillarDirected.Size, 0.02f, 1.0f), FMath::Clamp(P.DownShare, 0.0f, 1.0f),
		FMath::Clamp(P.Width, 0.0f, 0.1f));
	Out.PillarTint = FVector4f(P.Tint.R, P.Tint.G, P.Tint.B, 0.0f);
	// (The sun draws its own spikes in the flare's pass while they are on, and its own pillar on the dome: its disk stays
	// out of these.)
	if (Glare * FMath::Max(G.SunStar + G.SunRays, 0.0f) > 0.0f || Out.Pillar.X > 0.0f)
	{
		const FVector Sun = DreamSky::LensFlare::SeenSunDirection(Clock);
		Out.SunMask = FVector4f(float(Sun.X), float(Sun.Y), float(Sun.Z), FMath::DegreesToRadians(FMath::Max(Style.SunDiskSize * Sky.GetLook().SunDiskScale, 0.05f)));
	}
}

float DreamSky::LensGlare::StreakFalloff(float Length)
{
	return 1.0f / FMath::Max(Length, 0.25f);
}

TArray<float, TInlineAllocator<4>> DreamSky::LensGlare::StreakSteps(float Length)
{
	TArray<float, TInlineAllocator<4>> Steps;
	int32 Reach = 0;
	for (int32 Step = 1; Steps.Num() < 4 && (Steps.Num() == 0 || float(Reach) < 6.0f * Length); Step *= StreakTaps)
	{
		Steps.Add(float(Step));
		Reach += (StreakTaps - 1) * Step;
	}
	return Steps;
}

float DreamSky::LensGlare::StreakPassSum(float Length, float Step)
{
	float Sum = 0.0f;
	for (int32 Tap = 0; Tap < StreakTaps; ++Tap)
	{
		Sum += FMath::Exp(-StreakFalloff(Length) * Step * float(Tap));
	}
	return Sum;
}

float DreamSky::LensGlare::StreakResponse(float Length, int32 Offset)
{
	// (Each pass takes one digit of the offset, in steps of its own: the taps' weights multiplied.)
	float Response = 1.0f;
	int32 Left = FMath::Max(Offset, 0);
	for (const float Step : StreakSteps(Length))
	{
		const int32 Digit = Left % StreakTaps;
		Left /= StreakTaps;
		Response *= FMath::Exp(-StreakFalloff(Length) * Step * float(Digit));
	}
	return Left == 0 ? Response : 0.0f;
}

void DreamSky::LensGlare::AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassTexture& SceneColor, const FSettings& Settings)
{
	if (!Settings.bEnabled || !SceneColor.IsValid())
	{
		return;
	}
	RDG_EVENT_SCOPE(GraphBuilder, "DreamSky.LensGlare");
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetFeatureLevel());
	const FIntPoint Size = FIntPoint::DivideAndRoundUp(SceneColor.ViewRect.Size(), 4);
	const FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(Size, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV);
	auto FillCommon = [&](DreamSkyLensGlare::FCommonParameters& Common)
	{
		Common.View = View.ViewUniformBuffer;
		Common.LinearSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		Common.GlareSize = Size;
	};
	const FIntVector Groups = FComputeShaderUtils::GetGroupCount(Size, 8);

	FRDGTextureRef Bright = GraphBuilder.CreateTexture(Desc, TEXT("DreamSky.LensGlareBright"));
	{
		FDreamSkyLensGlareBrightCS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyLensGlareBrightCS::FParameters>();
		FillCommon(Params->Common);
		Params->Threshold = Settings.Threshold;
		Params->SunMask = Settings.SunMask;
		Params->SceneColorTexture = SceneColor.Texture;
		const FIntPoint Extent = SceneColor.Texture->Desc.Extent;
		Params->SceneColorInvExtent = FVector2f(1.0f / Extent.X, 1.0f / Extent.Y);
		Params->OutGlare = GraphBuilder.CreateUAV(Bright);
		TShaderMapRef<FDreamSkyLensGlareBrightCS> Shader(ShaderMap);
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Bright %dx%d", Size.X, Size.Y), Shader, Params, Groups);
	}

	// One streak along Direction, Length texels long, added into the glare at Weight in Tint.
	FRDGTextureRef Glare = nullptr;
	// One way of a streak from Source along Direction, falling off over Length texels: normalised, and the sum its weights
	// come to (the point itself at 1).
	auto AddWay = [&](FRDGTextureRef Source, const FVector2f& Direction, float Length, float& OutSum)
	{
		FRDGTextureRef Input = Source;
		OutSum = 1.0f;
		for (const float Step : DreamSky::LensGlare::StreakSteps(Length))
		{
			FRDGTextureRef Output = GraphBuilder.CreateTexture(Desc, TEXT("DreamSky.LensGlareStreak"));
			FDreamSkyLensGlareStreakCS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyLensGlareStreakCS::FParameters>();
			FillCommon(Params->Common);
			Params->InputTexture = Input;
			Params->Direction = Direction;
			Params->Step = Step;
			Params->Falloff = DreamSky::LensGlare::StreakFalloff(Length);
			Params->FalloffBack = Params->Falloff;
			Params->FirstTap = 0;
			Params->LastTap = DreamSky::LensGlare::StreakTaps - 1;
			Params->OutGlare = GraphBuilder.CreateUAV(Output);
			TShaderMapRef<FDreamSkyLensGlareStreakCS> Shader(ShaderMap);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Streak %d", int32(Step)), Shader, Params, Groups);
			OutSum *= DreamSky::LensGlare::StreakPassSum(Length, Step);
			Input = Output;
		}
		return Input;
	};
	auto AddStreak = [&](const FVector2f& Direction, float Length, const FVector3f& Tint, float Weight, float BackLength, FRDGTextureRef From = nullptr)
	{
		FRDGTextureRef Source = From ? From : Bright;
		// (Out along it and back the other way, each a falloff to the bit: StreakResponse.)
		float OutSum = 1.0f;
		FRDGTextureRef Out = AddWay(Source, Direction, Length, OutSum);
		float BackSum = 0.0f;
		FRDGTextureRef Back = nullptr;
		if (BackLength > 0.0f)
		{
			Back = AddWay(Source, -Direction, BackLength, BackSum);
		}
		FRDGTextureRef Sum = GraphBuilder.CreateTexture(Desc, TEXT("DreamSky.LensGlare"));
		FDreamSkyLensGlareAccumulateCS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyLensGlareAccumulateCS::FParameters>();
		FillCommon(Params->Common);
		Params->InputTexture = Out;
		Params->BackTexture = Back ? Back : GSystemTextures.GetBlackDummy(GraphBuilder);
		Params->SourceTexture = Source;
		Params->Scales = FVector4f(OutSum, Back ? BackSum : 0.0f, Back ? 1.0f : 0.0f, 0.0f);
		Params->GlareTexture = Glare ? Glare : GSystemTextures.GetBlackDummy(GraphBuilder);
		// (The falloff's sum is about the lengths out and back: as much light as the streak spread before, a point's.)
		Params->Tint = FVector4f(Tint.X, Tint.Y, Tint.Z, Weight * DreamSkyLensGlare::Gain * 0.5f);
		Params->OutGlare = GraphBuilder.CreateUAV(Sum);
		TShaderMapRef<FDreamSkyLensGlareAccumulateCS> Shader(ShaderMap);
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Accumulate"), Shader, Params, Groups);
		Glare = Sum;
	};

	// The spikes: a line through each point for every pair of spikes, turned from upright.
	if (Settings.Star.X > 0.0f)
	{
		const int32 Lines = FMath::Clamp(int32(Settings.Star.W + 0.5f), 1, 8);
		const float Length = Settings.Star.Y * Size.Y;
		for (int32 Line = 0; Line < Lines; ++Line)
		{
			const float Angle = Settings.Star.Z + PI * float(Line) / float(Lines);
			AddStreak(FVector2f(FMath::Sin(Angle), FMath::Cos(Angle)), Length, FVector3f(1.0f), Settings.Star.X, Length);
		}
	}
	// The horizontal streak.
	if (Settings.Streak.X > 0.0f)
	{
		const float Length = Settings.Streak.Y * Size.X;
		AddStreak(FVector2f(1.0f, 0.0f), Length, FVector3f(Settings.StreakTint.X, Settings.StreakTint.Y, Settings.StreakTint.Z), Settings.Streak.X, Length);
	}
	// The light pillars: straight up the view (y down in the texture) from each light, a shorter way down -- from the
	// lights first spread sideways as wide as the pillars stand (as bright down the middle as a pillar of the light's
	// own width would be, near enough).
	if (Settings.Pillar.X > 0.0f)
	{
		const float Length = Settings.Pillar.Y * Size.Y;
		const float Across = Settings.Pillar.W * Size.Y;
		FRDGTextureRef Wide = nullptr;
		if (Across > 0.75f)
		{
			Wide = GraphBuilder.CreateTexture(Desc, TEXT("DreamSky.LensGlarePillarWidth"));
			FDreamSkyLensGlareStreakCS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyLensGlareStreakCS::FParameters>();
			FillCommon(Params->Common);
			Params->InputTexture = Bright;
			Params->Direction = FVector2f(1.0f, 0.0f);
			Params->Step = FMath::Max(Across / 3.0f, 0.5f);
			Params->Falloff = 1.0f / Across;
			Params->FalloffBack = Params->Falloff;
			Params->FirstTap = -3;
			Params->LastTap = 3;
			Params->OutGlare = GraphBuilder.CreateUAV(Wide);
			TShaderMapRef<FDreamSkyLensGlareStreakCS> Shader(ShaderMap);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("PillarWidth"), Shader, Params, Groups);
		}
		AddStreak(FVector2f(0.0f, -1.0f), Length, FVector3f(Settings.PillarTint.X, Settings.PillarTint.Y, Settings.PillarTint.Z),
			Settings.Pillar.X * (Wide ? FMath::Sqrt(2.0f * Across) : 1.0f), Length * Settings.Pillar.Z, Wide);
	}
	if (!Glare)
	{
		return;
	}

	FDreamSkyLensGlareCompositePS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyLensGlareCompositePS::FParameters>();
	FillCommon(Params->Common);
	Params->GlareTexture = Glare;
	Params->RenderTargets[0] = FRenderTargetBinding(SceneColor.Texture, ERenderTargetLoadAction::ELoad);
	TShaderMapRef<FDreamSkyLensGlareCompositePS> Shader(ShaderMap);
	FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap, RDG_EVENT_NAME("Composite"), Shader, Params, SceneColor.ViewRect,
		TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_One>::GetRHI());
}
