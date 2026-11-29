// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyLensSplashPass.h"

#include "DreamSkyLensSplash.h"
#include "DreamSkyStyle.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalShader.h"
#include "PixelShaderUtils.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"
#include "ShaderParameterStruct.h"

static_assert(DreamSky::LensSplash::MaxSplats == UDreamLensSplashSubsystem::MaxSplats, "the pass takes as many splats as the lens holds");

class FDreamSkyLensSplashPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyLensSplashPS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyLensSplashPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_ARRAY(FVector4f, Splats, [DreamSky::LensSplash::MaxSplats])
		SHADER_PARAMETER_ARRAY(FVector4f, SplatLooks, [DreamSky::LensSplash::MaxSplats])
		SHADER_PARAMETER(int32, SplatCount)
		SHADER_PARAMETER(FVector4f, SplashLook)
		SHADER_PARAMETER(FVector4f, MudTint)
		SHADER_PARAMETER(FVector4f, SnowTint)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, InputSampler)
		SHADER_PARAMETER(FVector2f, InputInvExtent)
		SHADER_PARAMETER(FVector2f, InputRectMin)
		SHADER_PARAMETER(FVector2f, InputRectSize)
		SHADER_PARAMETER(FVector2f, OutputRectMin)
		SHADER_PARAMETER(FVector2f, OutputRectSize)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDreamSkyLensSplashPS, "/Plugin/DreamDynamicWorld/Private/DreamSkyLensSplash.usf", "SplashPS", SF_Pixel);

void DreamSky::LensSplash::MakeSettings(FSettings& Out, const UDreamSkyStyle& Style, const UDreamLensSplashSubsystem* Splashes)
{
	Out.bEnabled = false;
	Out.Count = 0;
	if (!Splashes)
	{
		return;
	}
	for (const FDreamLensSplat& S : Splashes->GetSplats())
	{
		const float Shown = S.GetShown();
		if (Shown <= 1.0e-3f || Out.Count >= MaxSplats)
		{
			continue;
		}
		Out.Splats[Out.Count] = FVector4f(S.Where.X, S.Where.Y, S.Radius, float(uint8(S.Kind)));
		Out.SplatLooks[Out.Count] = FVector4f(Shown, S.Seed, 0.0f, 0.0f);
		++Out.Count;
	}
	if (Out.Count == 0)
	{
		return;
	}
	const FDreamSkyLensSplash& L = Style.LensSplash;
	Out.bEnabled = true;
	Out.Look = FVector4f(FMath::Max(L.Refraction, 0.0f), FMath::Clamp(L.MudOpacity, 0.0f, 1.0f), 0.0f, 0.0f);
	Out.MudTint = FVector4f(L.MudTint.R, L.MudTint.G, L.MudTint.B, 0.0f);
	Out.SnowTint = FVector4f(L.SnowTint.R, L.SnowTint.G, L.SnowTint.B, 0.0f);
}

FScreenPassTexture DreamSky::LensSplash::AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FSettings& Settings)
{
	FScreenPassTexture SceneColor = FScreenPassTexture::CopyFromSlice(GraphBuilder, Inputs.GetInput(EPostProcessMaterialInput::SceneColor));
	if (!Settings.bEnabled || Settings.Count <= 0 || !SceneColor.IsValid())
	{
		return SceneColor;
	}
	// (Into the frame's own output when this is the last pass, else a texture like the input.)
	FScreenPassRenderTarget Output = Inputs.OverrideOutput;
	if (!Output.IsValid())
	{
		Output = FScreenPassRenderTarget::CreateFromInput(GraphBuilder, SceneColor, ERenderTargetLoadAction::ENoAction, TEXT("DreamSky.LensSplash"));
	}
	RDG_EVENT_SCOPE(GraphBuilder, "DreamSky.LensSplash");
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetFeatureLevel());
	FDreamSkyLensSplashPS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyLensSplashPS::FParameters>();
	for (int32 Index = 0; Index < MaxSplats; ++Index)
	{
		Params->Splats[Index] = Index < Settings.Count ? Settings.Splats[Index] : FVector4f(0.0f);
		Params->SplatLooks[Index] = Index < Settings.Count ? Settings.SplatLooks[Index] : FVector4f(0.0f);
	}
	Params->SplatCount = FMath::Min(Settings.Count, MaxSplats);
	Params->SplashLook = Settings.Look;
	Params->MudTint = Settings.MudTint;
	Params->SnowTint = Settings.SnowTint;
	Params->InputTexture = SceneColor.Texture;
	Params->InputSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	const FIntPoint Extent = SceneColor.Texture->Desc.Extent;
	Params->InputInvExtent = FVector2f(1.0f / Extent.X, 1.0f / Extent.Y);
	Params->InputRectMin = FVector2f(SceneColor.ViewRect.Min);
	Params->InputRectSize = FVector2f(SceneColor.ViewRect.Size());
	Params->OutputRectMin = FVector2f(Output.ViewRect.Min);
	Params->OutputRectSize = FVector2f(Output.ViewRect.Size());
	Params->RenderTargets[0] = Output.GetRenderTargetBinding();
	TShaderMapRef<FDreamSkyLensSplashPS> Shader(ShaderMap);
	FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap, RDG_EVENT_NAME("Splash %d", Params->SplatCount), Shader, Params, Output.ViewRect);
	return FScreenPassTexture(Output);
}
