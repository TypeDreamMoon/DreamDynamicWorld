// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyLensFlare.h"

#include "DreamSky.h"
#include "DreamSkyLensGlare.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldSubsystem.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "PixelShaderUtils.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"
#include "ShaderParameterStruct.h"
#include "SystemTextures.h"

static TAutoConsoleVariable<float> CVarDreamSkyLensFlare(
	TEXT("DreamSky.LensFlare"), 1.0f,
	TEXT("Multiplies how bright the sun's lens flare is drawn (the style's LensFlare); 0 = none."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarDreamSkyLensFlarePreset(
	TEXT("DreamSky.LensFlare.Preset"), -1,
	TEXT("The sun's lens flare as this preset whatever the style says: 0 none, 1 natural, 2 anamorphic, 3 stylized; -1 = the style's."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarDreamSkyLensFlareDebug(
	TEXT("DreamSky.LensFlare.Debug"), 0,
	TEXT("1 = two bars at the view's bottom left: how bright the sun is measured on screen (red) and how bright the lens leak")
	TEXT(" expects it (green), each as far as log10 of it from -1 to 4. 0 = off."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarDreamSkyLensLeak(
	TEXT("DreamSky.LensLeak"), -1.0f,
	TEXT("The sun's light leaking into the lens from outside the view at this intensity whatever the style says (0 = none);")
	TEXT(" -1 = the style's LensLeak."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarDreamSkyLensLeakFringe(
	TEXT("DreamSky.LensLeak.Fringe"), -1.0f,
	TEXT("How far the leaking light parts the picture's colours whatever the style says (0 = none); -1 = the style's LensLeak.Fringe."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarDreamSkyLensDirt(
	TEXT("DreamSky.LensDirt"), -1.0f,
	TEXT("The dirt on the lens the sun lights at this intensity whatever the style says (0 = none); -1 = the style's LensDirt."),
	ECVF_RenderThreadSafe);

class FDreamSkyLensFlareMeasureCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyLensFlareMeasureCS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyLensFlareMeasureCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER(FVector4f, SunDirection)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneColorTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SceneColorSampler)
		SHADER_PARAMETER(FVector2f, SceneColorInvExtent)
		SHADER_PARAMETER(FVector4f, SceneColorRect)
		SHADER_PARAMETER(float, SunSquash)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutMeasure)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

class FDreamSkyLensFlarePS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyLensFlarePS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyLensFlarePS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER(FVector4f, SunDirection)
		SHADER_PARAMETER(FVector4f, Flare)
		SHADER_PARAMETER(FVector4f, FlareDissolve)
		SHADER_PARAMETER(FVector4f, FlareTint)
		SHADER_PARAMETER(FVector4f, FlareLook)
		SHADER_PARAMETER(FVector4f, SunStar)
		SHADER_PARAMETER(FVector4f, SunStarShape)
		SHADER_PARAMETER(FVector4f, Leak)
		SHADER_PARAMETER(FVector4f, LeakField)
		SHADER_PARAMETER(FVector4f, LeakSun)
		SHADER_PARAMETER(FVector4f, Dirt)
		SHADER_PARAMETER(FVector4f, DirtTint)
		SHADER_PARAMETER(FVector4f, CloudShadowUV)
		SHADER_PARAMETER(int32, DebugMode)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Measure)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, CloudShadowTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, CloudShadowSampler)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, DirtTexture)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, WetTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, DirtSampler)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

class FDreamSkyLensFringePS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDreamSkyLensFringePS);
	SHADER_USE_PARAMETER_STRUCT(FDreamSkyLensFringePS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER(FVector4f, SunDirection)
		SHADER_PARAMETER(FVector4f, Flare)
		SHADER_PARAMETER(FVector4f, LeakField)
		SHADER_PARAMETER(FVector4f, LeakSun)
		SHADER_PARAMETER(FVector4f, Dirt)
		SHADER_PARAMETER(FVector4f, CloudShadowUV)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, CloudShadowTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, CloudShadowSampler)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneColorTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SceneColorSampler)
		SHADER_PARAMETER(FVector2f, SceneColorInvExtent)
		SHADER_PARAMETER(FVector4f, SceneColorRect)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDreamSkyLensFringePS, "/Plugin/DreamDynamicWorld/Private/DreamSkyLensFlare.usf", "FringePS", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FDreamSkyLensFlareMeasureCS, "/Plugin/DreamDynamicWorld/Private/DreamSkyLensFlare.usf", "MeasureCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDreamSkyLensFlarePS, "/Plugin/DreamDynamicWorld/Private/DreamSkyLensFlare.usf", "FlarePS", SF_Pixel);

float DreamSky::LensFlare::LeakStrength(const UDreamSkyStyle& Style)
{
	const float Forced = CVarDreamSkyLensLeak.GetValueOnAnyThread();
	return Forced >= 0.0f ? Forced : (Style.LensLeak.bEnabled ? FMath::Max(Style.LensLeak.Intensity, 0.0f) : 0.0f);
}

float DreamSky::LensFlare::DirtStrength(const UDreamSkyStyle& Style)
{
	const float Forced = CVarDreamSkyLensDirt.GetValueOnAnyThread();
	return Forced >= 0.0f ? Forced : (Style.LensDirt.bEnabled ? FMath::Max(Style.LensDirt.Intensity, 0.0f) : 0.0f);
}

FVector DreamSky::LensFlare::LiftDirection(const FVector& Dir, float LiftDegrees)
{
	const double Flat = FVector2D(Dir.X, Dir.Y).Size();
	if (LiftDegrees <= 0.0f || Flat < 1.0e-4)
	{
		return Dir;
	}
	const double Height = FMath::Asin(FMath::Clamp(Dir.Z, -1.0, 1.0)) + FMath::DegreesToRadians(double(LiftDegrees));
	return FVector(Dir.X / Flat * FMath::Cos(Height), Dir.Y / Flat * FMath::Cos(Height), FMath::Sin(Height));
}

FVector DreamSky::LensFlare::SeenSunDirection(const UDreamWorldSubsystem& Clock, float* OutSquash)
{
	// (The sun as the picture has it: the flare is the disk's.)
	const FVector Sun = Clock.GetCelestial().SunDiskDirection.GetSafeNormal();
	// (Read back from the shared parameters as the sky wrote them: the style's refraction and the console's over it, in
	// one place. A collection made before the parameter was added has none: no lift.)
	FLinearColor Air(0.0f, 1.0f, 0.0f, 1.0f);
	UWorld* World = Clock.GetWorld();
	const UMaterialParameterCollection* Collection = Clock.GetParameterCollection();
	if (const UMaterialParameterCollectionInstance* Instance = (World && Collection) ? World->GetParameterCollectionInstance(Collection) : nullptr)
	{
		Instance->GetVectorParameterValue(DreamSky::Names::MPC_DiskRefraction, Air);
	}
	if (OutSquash)
	{
		*OutSquash = FMath::Clamp(Air.G, 0.2f, 1.0f);
	}
	return LiftDirection(Sun, Air.R);
}

EDreamSkyLensFlarePreset DreamSky::LensFlare::PresetFor(EDreamSkyLensFlarePreset Own, const TOptional<EDreamSkyCloudLook>& Look)
{
	// The flare's own look picks how it is drawn, never whether: toon and painted stylized, realistic not.
	if (!Look || Own == EDreamSkyLensFlarePreset::None)
	{
		return Own;
	}
	return *Look != EDreamSkyCloudLook::Realistic ? EDreamSkyLensFlarePreset::Stylized
		: Own == EDreamSkyLensFlarePreset::Stylized ? EDreamSkyLensFlarePreset::Natural : Own;
}

void DreamSky::LensFlare::MakeSettings(FSettings& Out, const UDreamSkyStyle& Style, const UDreamSkySubsystem& Sky, const UDreamWorldSubsystem& Clock)
{
	Out = FSettings();
	const FDreamSkyLensFlare& F = Style.LensFlare;
	const int32 Forced = CVarDreamSkyLensFlarePreset.GetValueOnGameThread();
	const EDreamSkyLensFlarePreset Preset = Forced >= 0 ? EDreamSkyLensFlarePreset(FMath::Min(Forced, 3))
		: PresetFor(F.Preset, Sky.ResolveLayerLook(EDreamSkyLayer::LensFlare));
	// While the look dissolves (a sky modifier's LookDissolveSeconds), the preset it comes from, faded out as the new one
	// fades in; the console's preset holds through it.
	const float Mix = FMath::Clamp(Sky.GetLayerLookMix(), 0.0f, 1.0f);
	const EDreamSkyLensFlarePreset From = Forced >= 0 || Mix >= 1.0f ? Preset : PresetFor(F.Preset, Sky.ResolveLayerLookFrom(EDreamSkyLayer::LensFlare));
	const float Strength = FMath::Max(CVarDreamSkyLensFlare.GetValueOnGameThread(), 0.0f) * FMath::Max(Sky.GetLook().LensFlare, 0.0f);
	const float Flare = Preset != EDreamSkyLensFlarePreset::None ? Strength : 0.0f;
	const float Leak = LeakStrength(Style);
	const float Dirt = DirtStrength(Style);
	const float Glare = DreamSky::LensGlare::Strength(Style);
	const FDreamSkyLensGlare& G = Style.LensGlare;
	const float SunSpikes = Glare * FMath::Max(G.SunStar, 0.0f);
	const float SunRays = Glare * FMath::Max(G.SunRays, 0.0f);
	float Squash = 1.0f;
	const FVector Sun = SeenSunDirection(Clock, &Squash);
	if ((Flare <= 0.0f && Leak <= 0.0f && Dirt <= 0.0f && SunSpikes <= 0.0f && SunRays <= 0.0f) || Sun.Z <= -0.05)
	{
		return;
	}
	Out.SunStar = FVector4f(SunSpikes, SunRays, FMath::Clamp(G.SunStarLength, 0.02f, 1.0f), float(DreamSky::LensGlare::SpikeCount(G.Blades)));
	Out.SunStarShape = FVector4f(FMath::DegreesToRadians(G.Rotation), 0.0f, 0.0f, 0.0f);
	Out.bEnabled = true;
	Out.SunSquash = Squash;
	Out.SunDirection =FVector4f(float(Sun.X), float(Sun.Y), float(Sun.Z), FMath::DegreesToRadians(FMath::Max(Style.SunDiskSize * Sky.GetLook().SunDiskScale, 0.05f)));
	// (The leak's ghosts are the flare's: none without a preset, as bright as the flare would draw them.)
	Out.Flare = FVector4f(Flare, FMath::Max(F.Threshold, 0.0f), float(uint8(Preset)), float(uint8(Preset)));
	if (From != Preset)
	{
		Out.FlareDissolve = FVector4f(float(uint8(From)), Mix, float(uint8(From)), 0.0f);
	}
	Out.Tint = FVector4f(F.Tint.R, F.Tint.G, F.Tint.B, 1.0f);
	// (Its colour fringes as saturated as the sky's other optics.)
	Out.Look = FVector4f(FMath::Max(F.Ghosts, 0.0f), FMath::Max(F.Halo, 0.0f), FMath::Max(F.HaloRadius, 0.25f),
		FMath::Max(F.Dispersion, 0.0f) * FMath::Clamp(Style.OpticsSaturation, 0.0f, 1.0f));

	const FDreamSkyLensLeak& L = Style.LensLeak;
	const FDreamSkyLensDirt& D = Style.LensDirt;
	Out.Leak = FVector4f(Leak, FMath::Max(L.Veil, 0.0f), FMath::Max(L.Ghosts, 0.0f), FMath::Max(L.Arc, 0.0f));
	Out.LeakField = FVector4f(FMath::DegreesToRadians(FMath::Max(L.FieldDegrees, 1.0f)), FMath::DegreesToRadians(FMath::Max(L.HandoverDegrees, 0.1f)),
		FMath::DegreesToRadians(FMath::Max(D.FieldDegrees, 1.0f)),
		FMath::Max(CVarDreamSkyLensLeakFringe.GetValueOnGameThread() >= 0.0f ? CVarDreamSkyLensLeakFringe.GetValueOnGameThread() : L.Fringe, 0.0f));
	if (Leak > 0.0f || Dirt > 0.0f)
	{
		// The sun as the dome draws its disk (the weather's overcast and dust already in it), going under the horizon as the
		// dome's does, its share past the scene round the lens, and the clouds: the renderer's are read on the GPU at the lens;
		// the dome's flat clouds and the high cloud are taken as the dome takes them over the disk, on average.
		const FDreamSkyLook& Look = Sky.GetLook();
		float Through = FMath::SmoothStep(-0.02f, 0.0f, float(Sun.Z)) * Sky.GetLensSunReach() * (1.0f - FMath::Clamp(Look.SolarEclipse, 0.0f, 1.0f));
		const float High = 1.0f - 0.3f * FMath::Clamp(Look.HighCover, 0.0f, 1.0f);
		Through *= High * High * High * High;
		const ADreamSky* Actor = Sky.GetSky();
		if (!Actor || !Actor->DrawsClouds())
		{
			const float Clear = 1.0f - FMath::SmoothStep(0.45f, 0.9f, FMath::Clamp(Look.CloudCoverage, 0.0f, 1.0f));
			Through *= Clear * Clear;
		}
		// (Over the disk the dome adds its halo, at its brightest there: the flare measures both.)
		const FLinearColor Disk = (Look.SunDisk + Look.SunHalo) * Through;
		Out.LeakSun = FVector4f(Disk.R, Disk.G, Disk.B, 0.0f);
	}
	if (Dirt > 0.0f)
	{
		const float Wet = FMath::Clamp(Sky.GetScreenWetness() / FMath::Max(D.WetFull, 0.01f), 0.0f, 1.0f);
		Out.Dirt = FVector4f(Dirt, FMath::Clamp(D.AheadShare, 0.0f, 1.0f), FMath::Max(D.Scale, 0.25f), FMath::SmoothStep(0.0f, 1.0f, Wet));
		Out.DirtTexture = D.Texture ? D.Texture->GetResource() : nullptr;
		Out.WetTexture = (Out.DirtTexture && D.WetTexture) ? D.WetTexture->GetResource() : nullptr;
		Out.DirtTint = FVector4f(D.Tint.R, D.Tint.G, D.Tint.B, Out.WetTexture ? 2.0f : (Out.DirtTexture ? 1.0f : 0.0f));
	}
	Out.Debug = CVarDreamSkyLensFlareDebug.GetValueOnGameThread();
}

DreamSky::LensFlare::FLeakGeometry DreamSky::LensFlare::EvaluateLeak(const FVector3f& Sun, const FVector3f& Forward, const FVector3f& Right, const FVector3f& Up,
	float ProjX, float ProjY, float Aspect, float DiskRadius, float Field, float Handover, float DirtField, float DirtAhead)
{
	auto Smooth = [](float A, float B, float X) { const float T = FMath::Clamp((X - A) / (B - A), 0.0f, 1.0f); return T * T * (3.0f - 2.0f * T); };
	FLeakGeometry L;
	const float Vx = FVector3f::DotProduct(Sun, Right);
	const float Vy = FVector3f::DotProduct(Sun, Up);
	const float Vz = FVector3f::DotProduct(Sun, Forward);
	const FVector2f Raw(ProjX * Aspect * Vx, -ProjY * Vy);
	const float RawLength = Raw.Size();
	L.Direction = RawLength > 1.0e-6f ? Raw / RawLength : FVector2f(1.0f, 0.0f);
	const float T = FMath::Min(Aspect / FMath::Max(FMath::Abs(L.Direction.X), 1.0e-6f), 1.0f / FMath::Max(FMath::Abs(L.Direction.Y), 1.0e-6f));
	L.Edge = L.Direction * T;
	const float EdgeAngle = FMath::Atan(FVector2f(L.Edge.X / (ProjX * Aspect), L.Edge.Y / ProjY).Size());
	L.Outside = FMath::Acos(FMath::Clamp(Vz, -1.0f, 1.0f)) - EdgeAngle;
	L.Sun = Vz > 1.0e-4f ? Raw / Vz : L.Direction * 1.0e4f;
	const float Hold = FMath::Min(1.0f, FMath::Min(Aspect / FMath::Max(FMath::Abs(L.Sun.X), 1.0e-6f), 1.0f / FMath::Max(FMath::Abs(L.Sun.Y), 1.0e-6f)));
	L.GhostSun = L.Sun * Hold;
	L.Handover = Smooth(-FMath::Max(Handover, DiskRadius + 0.002f), -DiskRadius, L.Outside);
	const float Fall = 1.0f - Smooth(0.0f, Field, L.Outside);
	L.Ghosts = L.Handover * Fall;
	L.Veil = L.Handover * Fall;
	L.Arc = Smooth(0.0f, 0.05f, L.Outside) * Fall;
	L.Dirt = L.Outside < 0.0f ? FMath::Lerp(DirtAhead, 1.0f, Smooth(-EdgeAngle, 0.0f, L.Outside)) : 1.0f - Smooth(0.0f, DirtField, L.Outside);
	return L;
}

namespace DreamSkyLensFlarePrivate
{
	/** The rect of the picture its pass wrote (texture pixels: min xy, max xy): the lens passes read only inside it. */
	FVector4f RectOf(const FScreenPassTexture& Picture)
	{
		return FVector4f(float(Picture.ViewRect.Min.X), float(Picture.ViewRect.Min.Y), float(Picture.ViewRect.Max.X), float(Picture.ViewRect.Max.Y));
	}
}

FScreenPassTexture DreamSky::LensFlare::AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassTexture& SceneColor, const FSettings& Settings)
{
	if (!Settings.bEnabled || !SceneColor.IsValid())
	{
		return SceneColor;
	}
	RDG_EVENT_SCOPE(GraphBuilder, "DreamSky.LensFlare");
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetFeatureLevel());
	FRDGTextureRef Measure = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(FIntPoint(1, 1), PF_A32B32G32R32F, FClearValueBinding::None,
		TexCreate_ShaderResource | TexCreate_UAV), TEXT("DreamSky.LensFlareMeasure"));
	{
		FDreamSkyLensFlareMeasureCS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyLensFlareMeasureCS::FParameters>();
		Params->View = View.ViewUniformBuffer;
		Params->SunDirection = Settings.SunDirection;
		Params->SceneColorTexture = SceneColor.Texture;
		Params->SceneColorSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		const FIntPoint Extent = SceneColor.Texture->Desc.Extent;
		Params->SceneColorInvExtent = FVector2f(1.0f / Extent.X, 1.0f / Extent.Y);
		Params->SceneColorRect = DreamSkyLensFlarePrivate::RectOf(SceneColor);
		Params->SunSquash = FMath::Clamp(Settings.SunSquash, 0.2f, 1.0f);
		Params->OutMeasure = GraphBuilder.CreateUAV(Measure);
		TShaderMapRef<FDreamSkyLensFlareMeasureCS> Shader(ShaderMap);
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Measure"), Shader, Params, FIntVector(1, 1, 1));
	}
	FDreamSkyLensFlarePS::FParameters* Params = GraphBuilder.AllocParameters<FDreamSkyLensFlarePS::FParameters>();
	Params->View = View.ViewUniformBuffer;
	Params->SunDirection = Settings.SunDirection;
	Params->Flare = Settings.Flare;
	Params->FlareDissolve = Settings.FlareDissolve;
	Params->FlareTint = Settings.Tint;
	Params->FlareLook = Settings.Look;
	Params->SunStar = Settings.SunStar;
	Params->SunStarShape = Settings.SunStarShape;
	Params->Leak = Settings.Leak;
	Params->LeakField = Settings.LeakField;
	Params->LeakSun = Settings.LeakSun;
	Params->Dirt = Settings.Dirt;
	Params->DirtTint = Settings.DirtTint;
	Params->DebugMode = Settings.Debug;
	Params->Measure = Measure;

	// The clouds' transmittance toward the sun where the lens stands: up the sun's direction to the layer's base, there in
	// the ground shadow's texture (as M_DreamCloudShadow reads it for the ground; all of it, whatever share the looks lay on
	// the ground).
	FRHITexture* ShadowRHI = Settings.CloudShadow ? Settings.CloudShadow->TextureRHI.GetReference() : nullptr;
	Params->CloudShadowUV = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
	if (ShadowRHI && (Settings.Leak.X > 0.0f || Settings.Dirt.X > 0.0f))
	{
		const FVector Lens = View.ViewMatrices.GetViewOrigin();
		const FVector3f L = FVector3f(Settings.SunDirection.X, Settings.SunDirection.Y, Settings.SunDirection.Z).GetSafeNormal();
		const float Up = FMath::Max(Settings.CloudBase - float(Lens.Z), 0.0f) / FMath::Max(L.Z, 0.05f);
		const FVector4f& P = Settings.CloudShadowPlacement;
		const float HalfWidth = FMath::Max(P.Z, 1.0f);
		const FVector2f UV((float(Lens.X) + L.X * Up - P.X) / (2.0f * HalfWidth) + 0.5f, (float(Lens.Y) + L.Y * Up - P.Y) / (2.0f * HalfWidth) + 0.5f);
		const float Edge = FMath::Min(FMath::Min(UV.X, 1.0f - UV.X), FMath::Min(UV.Y, 1.0f - UV.Y));
		Params->CloudShadowUV = FVector4f(FMath::Clamp(UV.X, 0.0f, 1.0f), FMath::Clamp(UV.Y, 0.0f, 1.0f), 1.0f, FMath::Clamp(Edge * 10.0f, 0.0f, 1.0f));
		Params->CloudShadowTexture = RegisterExternalTexture(GraphBuilder, ShadowRHI, TEXT("DreamSky.CloudShadow"));
	}
	else
	{
		Params->CloudShadowTexture = GSystemTextures.GetWhiteDummy(GraphBuilder);
	}
	Params->CloudShadowSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	FRHITexture* DirtRHI = Settings.DirtTexture ? Settings.DirtTexture->TextureRHI.GetReference() : nullptr;
	FRHITexture* WetRHI = Settings.WetTexture ? Settings.WetTexture->TextureRHI.GetReference() : nullptr;
	Params->DirtTexture = DirtRHI ? RegisterExternalTexture(GraphBuilder, DirtRHI, TEXT("DreamSky.LensDirt")) : GSystemTextures.GetBlackDummy(GraphBuilder);
	Params->WetTexture = WetRHI ? RegisterExternalTexture(GraphBuilder, WetRHI, TEXT("DreamSky.LensWet")) : GSystemTextures.GetBlackDummy(GraphBuilder);
	if (!DirtRHI)
	{
		Params->DirtTint.W = 0.0f;
	}
	else if (!WetRHI)
	{
		Params->DirtTint.W = FMath::Min(Params->DirtTint.W, 1.0f);
	}
	Params->DirtSampler = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap, AM_Wrap>::GetRHI();
	Params->RenderTargets[0] = FRenderTargetBinding(SceneColor.Texture, ERenderTargetLoadAction::ELoad);
	TShaderMapRef<FDreamSkyLensFlarePS> Shader(ShaderMap);
	FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap, RDG_EVENT_NAME("Flare"), Shader, Params, SceneColor.ViewRect,
		TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_One>::GetRHI());

	// The colours parted by the leaking light: only while the leak shows at this view's angle (the same reckoning as the
	// shader's), into a texture of its own -- it reads the picture round each point.
	if (Settings.Leak.X <= 0.0f || Settings.LeakField.W <= 0.0f || !View.IsPerspectiveProjection())
	{
		return SceneColor;
	}
	const FMatrix& Projection = View.ViewMatrices.GetProjectionMatrix();
	const FIntPoint Size = SceneColor.ViewRect.Size();
	const FLeakGeometry Leak = EvaluateLeak(FVector3f(Settings.SunDirection.X, Settings.SunDirection.Y, Settings.SunDirection.Z), FVector3f(View.GetViewDirection()),
		FVector3f(View.GetViewRight()), FVector3f(View.GetViewUp()), float(Projection.M[0][0]), float(Projection.M[1][1]), float(Size.X) / float(FMath::Max(Size.Y, 1)),
		Settings.SunDirection.W, Settings.LeakField.X, Settings.LeakField.Y, Settings.LeakField.Z, Settings.Dirt.Y);
	if (Leak.Veil <= 1.0e-3f)
	{
		return SceneColor;
	}
	FScreenPassRenderTarget Output = FScreenPassRenderTarget::CreateFromInput(GraphBuilder, SceneColor, ERenderTargetLoadAction::ENoAction, TEXT("DreamSky.LensFringe"));
	FDreamSkyLensFringePS::FParameters* Fringe = GraphBuilder.AllocParameters<FDreamSkyLensFringePS::FParameters>();
	Fringe->View = View.ViewUniformBuffer;
	Fringe->SunDirection = Settings.SunDirection;
	Fringe->Flare = Settings.Flare;
	Fringe->LeakField = Settings.LeakField;
	Fringe->LeakSun = Settings.LeakSun;
	Fringe->Dirt = Settings.Dirt;
	Fringe->CloudShadowUV = Params->CloudShadowUV;
	Fringe->CloudShadowTexture = Params->CloudShadowTexture;
	Fringe->CloudShadowSampler = Params->CloudShadowSampler;
	Fringe->SceneColorTexture = SceneColor.Texture;
	Fringe->SceneColorSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	const FIntPoint Extent = SceneColor.Texture->Desc.Extent;
	Fringe->SceneColorInvExtent = FVector2f(1.0f / Extent.X, 1.0f / Extent.Y);
	Fringe->SceneColorRect = DreamSkyLensFlarePrivate::RectOf(SceneColor);
	Fringe->RenderTargets[0] = Output.GetRenderTargetBinding();
	TShaderMapRef<FDreamSkyLensFringePS> FringeShader(ShaderMap);
	FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap, RDG_EVENT_NAME("Fringe"), FringeShader, Fringe, Output.ViewRect);
	return FScreenPassTexture(Output);
}
