// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterLensPass.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalShader.h"
#include "PixelShaderUtils.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"

class FDreamWaterLensPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamWaterLensPS);
	SHADER_USE_PARAMETER_STRUCT(FDreamWaterLensPS, FGlobalShader);

	class FLite : SHADER_PERMUTATION_BOOL("DWW_LENS_LITE");
	using FPermutationDomain = TShaderPermutationDomain<FLite>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER(FVector4f, Film)
		SHADER_PARAMETER(FVector4f, WaterPlane)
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

IMPLEMENT_GLOBAL_SHADER(FDreamWaterLensPS, "/Plugin/DreamDynamicWorld/Private/DreamWaterLens.usf", "ExitLensPS", SF_Pixel);

FScreenPassTexture DreamSky::WaterLens::Draw(FRDGBuilder& GraphBuilder, const FSceneView& View,
	const FPostProcessMaterialInputs& Inputs, FFilm Settings)
{
	FScreenPassTexture SceneColor = FScreenPassTexture::CopyFromSlice(GraphBuilder, Inputs.GetInput(EPostProcessMaterialInput::SceneColor));
	if (!SceneColor.IsValid()) { return SceneColor; }

	FScreenPassRenderTarget Output = Inputs.OverrideOutput;
	if (!Output.IsValid())
	{
		Output = FScreenPassRenderTarget::CreateFromInput(GraphBuilder, SceneColor, ERenderTargetLoadAction::ENoAction, TEXT("DreamWater.ExitLens"));
	}
	RDG_EVENT_SCOPE(GraphBuilder, "DreamWater.ExitLens");
	FDreamWaterLensPS::FParameters* Params = GraphBuilder.AllocParameters<FDreamWaterLensPS::FParameters>();
	Params->View = View.ViewUniformBuffer;
	Params->Film = Settings.Film;
	Params->WaterPlane = Settings.Plane;
	Params->InputTexture = SceneColor.Texture;
	Params->InputSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	const FIntPoint Extent = SceneColor.Texture->Desc.Extent;
	Params->InputInvExtent = FVector2f(1.f / Extent.X, 1.f / Extent.Y);
	Params->InputRectMin = FVector2f(SceneColor.ViewRect.Min);
	Params->InputRectSize = FVector2f(SceneColor.ViewRect.Size());
	Params->OutputRectMin = FVector2f(Output.ViewRect.Min);
	Params->OutputRectSize = FVector2f(Output.ViewRect.Size());
	Params->RenderTargets[0] = Output.GetRenderTargetBinding();
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetFeatureLevel());
	FDreamWaterLensPS::FPermutationDomain Permutation;
	Permutation.Set<FDreamWaterLensPS::FLite>(Settings.Quality == 1);
	TShaderMapRef<FDreamWaterLensPS> Shader(ShaderMap, Permutation);
	FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap, RDG_EVENT_NAME("Drain"), Shader, Params, Output.ViewRect);
	return FScreenPassTexture(Output);
}
