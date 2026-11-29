// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyLensFog.h"

#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "PixelShaderUtils.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"
#include "ShaderParameterStruct.h"

static TAutoConsoleVariable<float> CVarDreamSkyLensFog(
	TEXT("DreamSky.LensFog"), -1.0f,
	TEXT("The mist on a lens carried from the cold into the warm at this intensity whatever the style says (0 = none); -1 = the")
	TEXT(" style's LensFog."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarDreamSkyLensFogAmount(
	TEXT("DreamSky.LensFog.Amount"), -1.0f,
	TEXT("How misted the lens is drawn, 0..1, whatever the lens's temperature says (to look at it); -1 = the lens's."),
	ECVF_RenderThreadSafe);

class FDreamSkyLensFogPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyLensFogPS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyLensFogPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FVector4f, Fog)
		SHADER_PARAMETER(FVector4f, FogTint)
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

IMPLEMENT_GLOBAL_SHADER(FDreamSkyLensFogPS, "/Plugin/DreamDynamicWorld/Private/DreamSkyLensFog.usf", "FogPS", SF_Pixel);

float DreamSky::LensFog::Strength(const UDreamSkyStyle& Style, const UDreamSkySubsystem& Sky)
{
	const float Forced = CVarDreamSkyLensFog.GetValueOnAnyThread();
	const float Intensity = Forced >= 0.0f ? Forced : (Style.LensFog.bEnabled ? FMath::Max(Style.LensFog.Intensity, 0.0f) : 0.0f);
	const float ForcedAmount = CVarDreamSkyLensFogAmount.GetValueOnAnyThread();
	const float Amount = ForcedAmount >= 0.0f ? FMath::Clamp(ForcedAmount, 0.0f, 1.0f) : Sky.GetLensFog();
	return Intensity * Amount;
}

void DreamSky::LensFog::MakeSettings(FSettings& Out, const UDreamSkyStyle& Style, const UDreamSkySubsystem& Sky)
{
	Out = FSettings();
	const float Amount = Strength(Style, Sky);
	if (Amount <= 1.0e-3f)
	{
		return;
	}
	const FDreamSkyLensFog& F = Style.LensFog;
	Out.bEnabled = true;
	Out.Fog = FVector4f(FMath::Min(Amount, 1.0f), FMath::Max(F.Blur, 0.0f), FMath::Clamp(F.Whiten, 0.0f, 1.0f), 0.0f);
	Out.Tint = FVector4f(F.Tint.R, F.Tint.G, F.Tint.B, 0.0f);
}

FScreenPassTexture DreamSky::LensFog::AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FSettings& Settings)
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
		Output = FScreenPassRenderTarget::CreateFromInput(GraphBuilder, SceneColor, ERenderTargetLoadAction::ENoAction, TEXT("DreamSky.LensFog"));
	}
	RDG_EVENT_SCOPE(GraphBuilder, "DreamSky.LensFog");
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetFeatureLevel());
	FDreamSkyLensFogPS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyLensFogPS::FParameters>();
	Params->Fog = Settings.Fog;
	Params->FogTint = Settings.Tint;
	Params->InputTexture = SceneColor.Texture;
	Params->InputSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	const FIntPoint Extent = SceneColor.Texture->Desc.Extent;
	Params->InputInvExtent = FVector2f(1.0f / Extent.X, 1.0f / Extent.Y);
	Params->InputRectMin = FVector2f(SceneColor.ViewRect.Min);
	Params->InputRectSize = FVector2f(SceneColor.ViewRect.Size());
	Params->OutputRectMin = FVector2f(Output.ViewRect.Min);
	Params->OutputRectSize = FVector2f(Output.ViewRect.Size());
	Params->RenderTargets[0] = Output.GetRenderTargetBinding();
	TShaderMapRef<FDreamSkyLensFogPS> Shader(ShaderMap);
	FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap, RDG_EVENT_NAME("Fog"), Shader, Params, Output.ViewRect);
	return FScreenPassTexture(Output);
}
