// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyScreen.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalShader.h"
#include "PixelShaderUtils.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"
#include "SceneTexturesConfig.h"
#include "ShaderParameterStruct.h"
#include "SystemTextures.h"

class FDreamSkyScreenPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyScreenPS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyScreenPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FVector4f, Screen)
		SHADER_PARAMETER(FVector4f, Frost)
		SHADER_PARAMETER(FVector4f, FrostTint)
		SHADER_PARAMETER(FVector4f, Haze)
		SHADER_PARAMETER(FVector4f, HazeMotion)
		SHADER_PARAMETER(FVector4f, Mirage)
		SHADER_PARAMETER(FVector4f, Rainbow)
		SHADER_PARAMETER(FVector4f, RainbowAxis)
		SHADER_PARAMETER(FVector4f, RainbowLight)
		SHADER_PARAMETER(FVector4f, RainbowRange)
		SHADER_PARAMETER(FVector4f, RainbowRain)
		SHADER_PARAMETER(FVector4f, RainHeight)
		SHADER_PARAMETER(FVector4f, OpticsTone)
		SHADER_PARAMETER(FVector4f, OpticsDissolve)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float2>, RainAround)
		SHADER_PARAMETER_SAMPLER(SamplerState, RainAroundSampler)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, FrostLayer)
		SHADER_PARAMETER_SAMPLER(SamplerState, FrostLayerSampler)
		SHADER_PARAMETER(FVector4f, Fogbow)
		SHADER_PARAMETER(FVector4f, Glory)
		SHADER_PARAMETER(FVector4f, GloryAxis)
		SHADER_PARAMETER(FVector4f, GloryLight)
		SHADER_PARAMETER(FVector4f, GloryRange)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, CloudColor)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, CloudDepth)
		SHADER_PARAMETER(int32, CloudDownsample)
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneDepth)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, InputSampler)
		SHADER_PARAMETER(FVector2f, InputInvExtent)
		SHADER_PARAMETER(FVector2f, InputRectMin)
		SHADER_PARAMETER(FVector2f, InputRectSize)
		SHADER_PARAMETER(FVector2f, OutputRectMin)
		SHADER_PARAMETER(FVector2f, OutputRectSize)
		SHADER_PARAMETER(float, Seconds)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDreamSkyScreenPS, "/Plugin/DreamDynamicWorld/Private/DreamSkyScreen.usf", "ScreenPS", SF_Pixel);

/** The rain (and the clouds) every way round the view at some distances out, read off the weather map once a frame for the rainbow (DreamSkyScreen.usf). */
class FDreamSkyRainAroundCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyRainAroundCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyRainAroundCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FVector4f, RainbowRain)
		SHADER_PARAMETER(FVector4f, RainMap)
		SHADER_PARAMETER(FVector2f, ViewPlace)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, WeatherMap)
		SHADER_PARAMETER_SAMPLER(SamplerState, WeatherMapSampler)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float2>, OutRainAround)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDreamSkyRainAroundCS, "/Plugin/DreamDynamicWorld/Private/DreamSkyScreen.usf", "RainAroundCS", SF_Compute);

/** The frost on the lens at half the picture's resolution (DreamSkyScreen.usf). */
class FDreamSkyFrostCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyFrostCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyFrostCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FVector4f, Frost)
		SHADER_PARAMETER(FVector2f, FrostSize)
		SHADER_PARAMETER(float, Seconds)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutFrostLayer)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDreamSkyFrostCS, "/Plugin/DreamDynamicWorld/Private/DreamSkyScreen.usf", "FrostCS", SF_Compute);

namespace DreamSkyScreenPrivate
{
	/** The directions round the view the rain table holds, and the distances out (RAIN_AROUND, RAIN_STEPS in DreamSkyScreen.usf). */
	constexpr int32 RainAround = 64;
	constexpr int32 RainSteps = 8;
}

FScreenPassTexture DreamSky::Screen::AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FSettings& Settings,
	const FCloudsBelow& Clouds, FRDGTextureRef RainMap)
{
	FScreenPassTexture SceneColor = FScreenPassTexture::CopyFromSlice(GraphBuilder, Inputs.GetInput(EPostProcessMaterialInput::SceneColor));
	if (!Settings.bEnabled || !SceneColor.IsValid())
	{
		return SceneColor;
	}
	// (Into the frame's own output when this is the last pass, else a texture like the input.)
	FScreenPassRenderTarget Output = Inputs.OverrideOutput;
	if (!Output.IsValid())
	{
		Output = FScreenPassRenderTarget::CreateFromInput(GraphBuilder, SceneColor, ERenderTargetLoadAction::ENoAction, TEXT("DreamSky.Screen"));
	}
	RDG_EVENT_SCOPE(GraphBuilder, "DreamSky.Screen");
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetFeatureLevel());
	FDreamSkyScreenPS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyScreenPS::FParameters>();
	Params->Screen = Settings.Screen;
	Params->Frost = Settings.Frost;
	Params->FrostTint = Settings.FrostTint;
	// (The frost's pattern at half resolution first, while there is any.)
	FRDGTextureRef FrostLayer = nullptr;
	if (Settings.Frost.X > 0.0f)
	{
		const FIntPoint FrostSize = FIntPoint::DivideAndRoundUp(Output.ViewRect.Size(), 2);
		FrostLayer = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(FrostSize, PF_FloatRGBA, FClearValueBinding::None,
			TexCreate_ShaderResource | TexCreate_UAV), TEXT("DreamSky.LensFrost"));
		FDreamSkyFrostCS::FParameters* FrostParams = GraphBuilder.AllocParameters<FDreamSkyFrostCS::FParameters>();
		FrostParams->Frost = Settings.Frost;
		FrostParams->FrostSize = FVector2f(FrostSize);
		FrostParams->Seconds = View.Family ? float(FMath::Fmod(View.Family->Time.GetWorldTimeSeconds(), 3600.0)) : 0.0f;
		FrostParams->OutFrostLayer = GraphBuilder.CreateUAV(FrostLayer);
		TShaderMapRef<FDreamSkyFrostCS> FrostShader(ShaderMap);
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Frost %dx%d", FrostSize.X, FrostSize.Y), FrostShader, FrostParams,
			FComputeShaderUtils::GetGroupCount(FrostSize, 8));
	}
	Params->FrostLayer = FrostLayer ? FrostLayer : GSystemTextures.GetBlackDummy(GraphBuilder);
	Params->FrostLayerSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	Params->Haze = Settings.Haze;
	Params->HazeMotion = Settings.HazeMotion;
	Params->Mirage = Settings.Mirage;
	Params->Rainbow = Settings.Rainbow;
	Params->RainbowAxis = Settings.RainbowAxis;
	Params->RainbowLight = Settings.RainbowLight;
	Params->RainbowRange = Settings.RainbowRange;
	Params->RainbowRain = Settings.RainbowRain;
	const bool bRainAround = RainMap && Settings.RainbowRain.Y > 0.0f && Settings.Rainbow.X > 0.0f;
	Params->RainbowRain.Y = bRainAround ? Params->RainbowRain.Y : 0.0f;
	FRDGTextureRef RainAround = nullptr;
	if (bRainAround)
	{
		RainAround = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(FIntPoint(DreamSkyScreenPrivate::RainAround, DreamSkyScreenPrivate::RainSteps), PF_G16R16F,
			FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), TEXT("DreamSky.RainAround"));
		FDreamSkyRainAroundCS::FParameters* RainParams = GraphBuilder.AllocParameters<FDreamSkyRainAroundCS::FParameters>();
		RainParams->RainbowRain = Settings.RainbowRain;
		RainParams->RainMap = Settings.RainMap;
		RainParams->ViewPlace = FVector2f(float(View.ViewLocation.X), float(View.ViewLocation.Y));
		RainParams->WeatherMap = RainMap;
		RainParams->WeatherMapSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		RainParams->OutRainAround = GraphBuilder.CreateUAV(RainAround);
		TShaderMapRef<FDreamSkyRainAroundCS> RainShader(GetGlobalShaderMap(View.GetFeatureLevel()));
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("RainAround"), RainShader, RainParams, FIntVector(1, DreamSkyScreenPrivate::RainSteps, 1));
	}
	// (The rain under the cloud base, the view's height against it.)
	Params->RainHeight = Settings.RainHeight;
	Params->RainHeight.X = float(View.ViewLocation.Z);
	Params->RainAround = RainAround ? RainAround : GSystemTextures.GetBlackDummy(GraphBuilder);
	Params->RainAroundSampler = TStaticSamplerState<SF_Bilinear, AM_Wrap, AM_Clamp, AM_Clamp>::GetRHI();
	Params->OpticsTone = Settings.OpticsTone;
	Params->OpticsDissolve = Settings.OpticsDissolve;
	Params->Fogbow = Settings.Fogbow;
	Params->Glory = Settings.Glory;
	Params->GloryAxis = Settings.GloryAxis;
	Params->GloryLight = Settings.GloryLight;
	Params->GloryRange = Settings.GloryRange;
	// (The glory on the clouds only where the cloud renderer drew them below the view.)
	const bool bClouds = Clouds.Color && Clouds.Depth;
	Params->CloudColor = bClouds ? Clouds.Color : GSystemTextures.GetBlackDummy(GraphBuilder);
	Params->CloudDepth = bClouds ? Clouds.Depth : GSystemTextures.GetBlackDummy(GraphBuilder);
	Params->CloudDownsample = FMath::Max(Clouds.Downsample, 1);
	Params->Glory.Y = bClouds ? Params->Glory.Y : 0.0f;
	Params->View = View.ViewUniformBuffer;
	// (The depth at the render's own resolution: the shimmer reads it through the view's rect.)
	FRDGTextureRef Depth = Inputs.SceneTextures.SceneTextures ? Inputs.SceneTextures.SceneTextures->GetParameters()->SceneDepthTexture : nullptr;
	if (!Depth || !View.IsPerspectiveProjection())
	{
		Depth = GSystemTextures.GetDepthDummy(GraphBuilder);
		Params->Haze.X = 0.0f;
		Params->Mirage.X = 0.0f;
		Params->Rainbow.X = 0.0f;
		Params->Glory = FVector4f(0.0f, 0.0f, Params->Glory.Z, Params->Glory.W);
	}
	Params->SceneDepth = Depth;
	Params->InputTexture = SceneColor.Texture;
	Params->InputSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	const FIntPoint Extent = SceneColor.Texture->Desc.Extent;
	Params->InputInvExtent = FVector2f(1.0f / Extent.X, 1.0f / Extent.Y);
	Params->InputRectMin = FVector2f(SceneColor.ViewRect.Min);
	Params->InputRectSize = FVector2f(SceneColor.ViewRect.Size());
	Params->OutputRectMin = FVector2f(Output.ViewRect.Min);
	Params->OutputRectSize = FVector2f(Output.ViewRect.Size());
	// (The world's time: the drops stand still with the game paused.)
	Params->Seconds = View.Family ? float(FMath::Fmod(View.Family->Time.GetWorldTimeSeconds(), 3600.0)) : 0.0f;
	Params->RenderTargets[0] = Output.GetRenderTargetBinding();
	TShaderMapRef<FDreamSkyScreenPS> Shader(ShaderMap);
	FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap, RDG_EVENT_NAME("Screen"), Shader, Params, Output.ViewRect);
	return FScreenPassTexture(Output);
}
