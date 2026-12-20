// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyModule.h"
#include "DreamSkyAtmosphereBridge.h"
#include "DreamWorldParameters.h"
#include "Interfaces/IPluginManager.h"
#include "UObject/CoreRedirects.h"

DEFINE_LOG_CATEGORY(LogDreamSky);

void FDreamSkyModule::StartupModule()
{
	// Dream Sky's settings that were named for the engine's volumetric clouds, kept by the sky cloud renderer, and the
	// choice of what drew the clouds, read once into the renderer's look: a level saved with the old names reads them.
	// (This module starts before the object system, and a plugin's own config is not read for redirects: they go in as
	// soon as a loading phase ends with the object system up, well before any level loads.)
	auto AddRedirects = []()
	{
		TArray<FCoreRedirect> Redirects;
		Redirects.Emplace(ECoreRedirectFlags::Type_Property, TEXT("/Script/DreamSky.DreamSky.Clouds"), TEXT("/Script/DreamSky.DreamSky.Clouds_DEPRECATED"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Property, TEXT("/Script/DreamSky.DreamSky.VolumetricCloudMaterial"), TEXT("/Script/DreamSky.DreamSky.VolumetricCloudMaterial_DEPRECATED"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Property, TEXT("/Script/DreamSky.DreamSky.VolumetricSunScattering"), TEXT("/Script/DreamSky.DreamSky.CloudSunScattering"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Property, TEXT("/Script/DreamSky.DreamSky.VolumetricShadowTracingDistance"), TEXT("/Script/DreamSky.DreamSky.CloudShadowTracingDistance"));
		FCoreRedirects::AddRedirectList(Redirects, TEXT("DreamSky"));
	};
	if (FCoreRedirects::IsInitialized())
	{
		AddRedirects();
	}
	else
	{
		RedirectsHandle = IPluginManager::Get().OnLoadingPhaseComplete().AddLambda([this, AddRedirects](ELoadingPhase::Type, bool)
		{
			if (FCoreRedirects::IsInitialized() && RedirectsHandle.IsValid())
			{
				const FDelegateHandle CompletedHandle = RedirectsHandle;
				RedirectsHandle.Reset();
				AddRedirects();
				// Removing this delegate can destroy the running lambda and its captures.
				IPluginManager::Get().OnLoadingPhaseComplete().Remove(CompletedHandle);
			}
		});
	}

	using namespace DreamSky::Names;
	const FName Owner(TEXT("DreamSky"));
	const FLinearColor Black(0.0f, 0.0f, 0.0f, 0.0f);
	FDreamWorldParameters::RegisterVector(Owner, MPC_Zenith, FLinearColor(0.2f, 0.4f, 0.75f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Horizon, FLinearColor(0.6f, 0.72f, 0.85f, 0.5f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Ground, FLinearColor(0.2f, 0.22f, 0.25f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_SunHalo, FLinearColor(1.0f, 0.9f, 0.7f, 8.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_SunDisk, FLinearColor(20.0f, 19.0f, 17.0f, 1.2f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_MoonDisk, FLinearColor(1.0f, 1.0f, 1.0f, 1.5f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_MoonHalo, FLinearColor(0.1f, 0.12f, 0.2f, 16.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Stars, Black);
	FDreamWorldParameters::RegisterVector(Owner, MPC_StarLook, FLinearColor(1.0f, 1.0f, 0.35f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_StarPole, FLinearColor(0.0f, 0.0f, 1.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_MoonLook, FLinearColor(0.12f, 0.06f, 0.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Halo, Black);
	FDreamWorldParameters::RegisterVector(Owner, MPC_CloudClearing, FLinearColor(0.0f, 0.0f, 14.0f, 2.0f));
	for (int32 i = 0; i < 4; ++i)
	{
		FDreamWorldParameters::RegisterVector(Owner, MPC_Funnel[i], Black);
		FDreamWorldParameters::RegisterVector(Owner, MPC_FunnelShape[i], Black);
	}
	FDreamWorldParameters::RegisterVector(Owner, MPC_FunnelDecay, Black);
	FDreamWorldParameters::RegisterVector(Owner, MPC_FlatClouds, FLinearColor(0.0f, 0.0f, 1.0f, 0.65f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Meteors, Black);
	FDreamWorldParameters::RegisterVector(Owner, MPC_MeteorRadiant, FLinearColor(0.0f, 0.0f, 1.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_MeteorLook, FLinearColor(0.85f, 0.95f, 1.0f, 1.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Noctilucent, FLinearColor(0.0f, 82.0f, 50.0f, 0.05f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_NoctilucentColor, FLinearColor(0.62f, 0.8f, 1.0f, 9.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_EarthShadow, FLinearColor(0.5f, 0.56f, 0.82f, 2.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_EarthBelt, FLinearColor(1.45f, 0.95f, 1.12f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Halo2, FLinearColor(22.0f, 1.6f, 2.5f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Iridescence, FLinearColor(0.0f, 0.0f, 10.0f, 0.35f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Halo3, FLinearColor(0.0f, 0.0f, 3.0f, 40.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_SunPillar, FLinearColor(0.0f, 7.0f, 2.5f, 0.7f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_DiskRefraction, FLinearColor(0.0f, 1.0f, 0.0f, 1.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_GreenFlash, FLinearColor(0.0f, 0.0f, 0.0f, 0.35f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_GreenFlashBase, FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_FlashColor, FLinearColor(0.75f, 0.8f, 1.0f, 1.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AuroraShape, FLinearColor(900.0f, 260.0f, 13.0f, 45.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AuroraShape2, FLinearColor(1.4f, 1.5f, 0.22f, 0.33f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AuroraShape3, FLinearColor(95.0f, 320.0f, 0.7f, 3.5f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AuroraTones, FLinearColor(0.14f, 0.295f, 0.52f, 1.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_MilkyWay, FLinearColor(0.0f, 0.0f, 0.0f, 1.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_MilkyWayDust, FLinearColor(1.0f, 1.0f, 0.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_StarEquinox, FLinearColor(1.0f, 0.0f, 0.0f, 0.8f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Cloud0, FLinearColor(0.45f, 100000.0f, 1.0f, 3.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Cloud1, FLinearColor(0.0f, 0.0f, 0.25f, 0.15f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Cloud2, FLinearColor(0.6f, 0.5f, 0.08f, 2.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_CloudShape, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_RainCurtain, FLinearColor(0.0f, 0.3f, 0.7f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Cloud3, FLinearColor(0.5585f, 0.3f, 400000.0f, 250000.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_CloudLit, FLinearColor(1.0f, 1.0f, 1.0f, 0.5f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_CloudShadow, FLinearColor(0.6f, 0.65f, 0.75f, 1.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_CloudLayer, FLinearColor(150000.0f, 0.0f, 0.6f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_SkyExtra, FLinearColor(0.6f, 0.5f, 0.1f, 1.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_SkyHaze, FLinearColor(0.5f, 0.5f, 0.5f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_SkyModClouds, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Aurora, FLinearColor(0.0f, 1.0f, 1.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AuroraLow, FLinearColor(0.15f, 1.0f, 0.45f, 250.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AuroraHigh, FLinearColor(0.75f, 0.2f, 0.55f, 70.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_NightGlow, FLinearColor(0.0f, 0.0f, 0.0f, 3.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_LightPollution, FLinearColor(0.0f, 0.0f, 0.0f, 0.18f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_Eclipse, FLinearColor(0.0f, 1000.0f, 0.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_LunarEclipse, FLinearColor(0.0f, 1000.0f, 0.0f, 2.7f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_BloodMoon, FLinearColor(0.42f, 0.12f, 0.06f, 1.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AfterglowLow, FLinearColor(0.16f, 0.06f, 0.13f, -0.21f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AfterglowHigh, FLinearColor(0.55f, 0.24f, 0.12f, -0.03f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_SkyDetail, FLinearColor(7.0f, 1.0f, 0.3f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_DomeZenith, FLinearColor::Transparent);
	FDreamWorldParameters::RegisterVector(Owner, MPC_DomeHorizon, FLinearColor::Transparent);
	FDreamWorldParameters::RegisterVector(Owner, MPC_DomeGround, FLinearColor::Transparent);
	FDreamWorldParameters::RegisterVector(Owner, MPC_LayerLooks, FLinearColor::Transparent);
	FDreamWorldParameters::RegisterVector(Owner, MPC_LayerLooksFrom, FLinearColor::Transparent);
	FDreamWorldParameters::RegisterVector(Owner, MPC_LayerLooksDissolve, FLinearColor(1.0f, 0.0f, 1.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_PaintedSky, FLinearColor::Transparent);
	FDreamWorldParameters::RegisterVector(Owner, MPC_PaintedFlow, FLinearColor::Transparent);
	FDreamWorldParameters::RegisterVector(Owner, MPC_PaintedTint, FLinearColor::White);
	FDreamWorldParameters::RegisterVector(Owner, MPC_StarShape, FLinearColor(70.0f, 0.03f, 0.09f, 6.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_MainLight, FLinearColor(0.0f, 0.0f, 1.0f, 10.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_MainLightColor, FLinearColor(1.0f, 1.0f, 1.0f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AirLight, FLinearColor(0.0f, 0.0f, 1.0f, 10.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AmbientSky, FLinearColor(0.3f, 0.4f, 0.6f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AmbientEquator, FLinearColor(0.3f, 0.3f, 0.35f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_AmbientGround, FLinearColor(0.1f, 0.1f, 0.1f, 0.0f));
	FDreamWorldParameters::RegisterVector(Owner, MPC_DayPhase, FLinearColor(1.0f, 0.0f, 0.0f, 0.5f));
	DreamSky::AtmosphereBridge::RegisterParameters(Owner);
}

void FDreamSkyModule::ShutdownModule()
{
	if (RedirectsHandle.IsValid())
	{
		IPluginManager::Get().OnLoadingPhaseComplete().Remove(RedirectsHandle);
		RedirectsHandle.Reset();
	}
	FDreamWorldParameters::UnregisterOwner(TEXT("DreamSky"));
}

IMPLEMENT_MODULE(FDreamSkyModule, DreamSky)
