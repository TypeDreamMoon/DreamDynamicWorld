// Copyright DreamMoon. All Rights Reserved.

#include "DreamAtmosphereSubsystem.h"
#include "DreamSky.h"
#include "DreamSkyEclipse.h"
#include "DreamSkyLayerLook.h"
#include "DreamSkyModifier.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamSkyTestHelpers.h"
#include "DreamWorldSettings.h"
#include "DreamWorldSubsystem.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "Engine/World.h"
#include "GlobalShader.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RenderUtils.h"
#include "RHIGPUReadback.h"
#include "RHIStaticStates.h"
#include "ShaderParameterStruct.h"
#include "TextureResource.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSky::SunGlowTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** DSky_Shade's vectors in its order, as the shared parameter collection names them (DreamSkyDomeTest.usf's Dome). */
	const TCHAR* const DomeVectors[] =
	{
		TEXT("DDW_SunDir"), TEXT("DDW_MoonDir"), TEXT("DDW_Time"), TEXT("DDW_SkyZenith"), TEXT("DDW_SkyHorizon"), TEXT("DDW_SkyGround"),
		TEXT("DDW_SunHalo"), TEXT("DDW_SunDisk"), TEXT("DDW_MoonDisk"), TEXT("DDW_MoonHalo"), TEXT("DDW_Stars"), TEXT("DDW_Cloud0"),
		TEXT("DDW_Cloud1"), TEXT("DDW_Cloud2"), TEXT("DDW_Cloud3"), TEXT("DDW_CloudLit"), TEXT("DDW_CloudShadow"), TEXT("DDW_MainLight"),
		TEXT("DDW_MainLightColor"), TEXT("DDW_CloudLayer"), TEXT("DDW_WeatherMap"), TEXT("DDW_Flash"), TEXT("DDW_SkyExtra"),
		TEXT("DDW_SkyHaze"), TEXT("DDW_Aurora"), TEXT("DDW_AuroraLow"), TEXT("DDW_AuroraHigh"), TEXT("DDW_NightGlow"),
		TEXT("DDW_LightPollution"), TEXT("DDW_Eclipse"), TEXT("DDW_LunarEclipse"), TEXT("DDW_Halo"), TEXT("DDW_Halo2"), TEXT("DDW_Halo3"),
		TEXT("DDW_EarthShadow"), TEXT("DDW_EarthBelt"), TEXT("DDW_Noctilucent"), TEXT("DDW_NoctilucentColor"), TEXT("DDW_Meteors"),
		TEXT("DDW_MeteorRadiant"), TEXT("DDW_MeteorLook"), TEXT("DDW_FlatClouds"), TEXT("DDW_CloudClearing"), TEXT("DDW_SunPillar"),
		TEXT("DDW_DiskRefraction"), TEXT("DDW_GreenFlash"), TEXT("DDW_GreenFlashBase"), TEXT("DDW_Iridescence"), TEXT("DDW_AuroraTones"),
		TEXT("DDW_AuroraShape"), TEXT("DDW_AuroraShape2"), TEXT("DDW_AuroraShape3"), TEXT("DDW_MoonLook"), TEXT("DDW_StarLook"),
		TEXT("DDW_StarPole"), TEXT("DDW_StarEquinox"), TEXT("DDW_MilkyWay"), TEXT("DDW_MilkyWayDust"), TEXT("DDW_SkyGrade0"),
		TEXT("DDW_SkyGrade1"), TEXT("DDW_SkyGrade2"), TEXT("DDW_SkyGrade3"), TEXT("DDW_AtmosphereSun"), TEXT("DDW_AtmosphereMoon"),
		TEXT("DDW_FlashColor"), TEXT("DDW_BloodMoon"), TEXT("DDW_AfterglowLow"), TEXT("DDW_AfterglowHigh"), TEXT("DDW_SkyDetail"),
		TEXT("DDW_StarShape"), TEXT("DDW_DomeZenith"), TEXT("DDW_DomeHorizon"), TEXT("DDW_DomeGround"), TEXT("DDW_LayerLooks"),
		TEXT("DDW_LayerLooksFrom"), TEXT("DDW_LayerDissolve"), TEXT("DDW_PaintedSky"), TEXT("DDW_PaintedFlow"), TEXT("DDW_PaintedTint"),
	};
	constexpr int32 NumVectors = UE_ARRAY_COUNT(DomeVectors);
	static_assert(NumVectors == 79);
	/** The dome's own (its colours as seen, the layers' looks and a painted dome's painting): first of them. */
	constexpr int32 DomeOwnAt = 70;

	/** The glow's vectors: its strength, radius (degrees) and falloff in the spare component of each. */
	const FName GlowStrength(TEXT("DDW_SkyZenith"));   // .a
	const FName GlowRadius(TEXT("DDW_SkyGround"));     // .a
	const FName GlowFalloff(TEXT("DDW_SkyGrade3"));    // .a

	/** How the default style's glow goes with the sun's height (FDreamSkySunGlow::OverSunElevation's keys). */
	float OverElevation(float Elevation)
	{
		const FVector2f Keys[] = { {-6.0f, 0.0f}, {-2.0f, 0.6f}, {2.0f, 1.0f}, {12.0f, 1.0f}, {30.0f, 0.3f}, {45.0f, 0.0f} };
		if (Elevation <= Keys[0].X || Elevation >= Keys[5].X)
		{
			return 0.0f;
		}
		int32 i = 0;
		while (Elevation > Keys[i + 1].X)
		{
			++i;
		}
		return FMath::Lerp(Keys[i].Y, Keys[i + 1].Y, (Elevation - Keys[i].X) / (Keys[i + 1].X - Keys[i].X));
	}

	/** A world with a sky (of its own style, or the class defaults), its clock at Date over Tokyo, stopped. */
	struct FGlowWorld
	{
		UWorld* World = nullptr;
		UDreamWorldSubsystem* Clock = nullptr;
		UDreamSkySubsystem* SkySubsystem = nullptr;
		UDreamAtmosphereSubsystem* Atmosphere = nullptr;
		ADreamSky* Sky = nullptr;
		const UMaterialParameterCollection* Collection = nullptr;

		explicit FGlowWorld(const FDateTime& Date, UDreamSkyStyle* Style = nullptr)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!World)
			{
				return;
			}
			Collection = Cast<UMaterialParameterCollection>(UDreamWorldSettings::Get()->ParameterCollection.TryLoad());
			Clock = World->GetSubsystem<UDreamWorldSubsystem>();
			SkySubsystem = World->GetSubsystem<UDreamSkySubsystem>();
			Atmosphere = UDreamAtmosphereSubsystem::Get(World);
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Sky = World->SpawnActor<ADreamSky>(Params);
			if (Sky)
			{
				Sky->Style = Style;
			}
			FDreamWorldClockConfig Config;
			Config.StartTime = Date;
			Config.bAnimate = false;
			Config.Celestial.Mode = EDreamCelestialMode::Realistic;
			Config.Celestial.Latitude = 35.68;
			Config.Celestial.Longitude = 139.69;
			Config.Celestial.UtcOffsetHours = 9.0f;
			Clock->ApplyClockConfig(Config, true);
			Clock->Tick(0.0f);
		}
		~FGlowWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
		bool IsValid() const { return World && Clock && SkySubsystem && Atmosphere && Sky && Collection; }

		FLinearColor Parameter(FName Name) const
		{
			FLinearColor Value = FLinearColor::Transparent;
			if (const UMaterialParameterCollectionInstance* Instance = World->GetParameterCollectionInstance(Collection))
			{
				Instance->GetVectorParameterValue(Name, Value);
			}
			return Value;
		}

		/** The glow as the shaders get it: strength, radius, falloff. */
		FVector3f Glow() const
		{
			return FVector3f(Parameter(GlowStrength).A, Parameter(GlowRadius).A, Parameter(GlowFalloff).A);
		}

		void GoTo(const FDateTime& Date) const
		{
			Clock->SetDateTime(Date);
			Clock->Tick(0.0f);
		}

		/** The weather from now on; false if it was set over. */
		bool SetWeather(float Coverage, float Rain, float Fog, float Dust) const
		{
			FDreamWorldEnvironment Env;
			Env.bActive = true;
			Env.CloudCoverage = Coverage;
			Env.Precipitation = Rain;
			Env.Fog = Fog;
			Env.Dust = Dust;
			Clock->SetEnvironment(Env);
			Clock->Tick(0.0f);
			const FDreamWorldEnvironment& Now = Clock->GetEnvironment();
			return Now.bActive && Now.CloudCoverage == Coverage && Now.Precipitation == Rain && Now.Fog == Fog && Now.Dust == Dust;
		}

		/** The atmosphere's tables built, the sky following them. */
		void Settle() const
		{
			for (int32 i = 0; i < 3; ++i)
			{
				Atmosphere->Tick(0.0f);
				Clock->Tick(0.0f);
			}
			FlushRenderingCommands();
		}
	};

	/** A style's glow set by its properties' names; false where it has none. */
	bool SetGlow(UDreamSkyStyle& Style, const TCHAR* Values)
	{
		const FProperty* Property = FindFProperty<FProperty>(UDreamSkyStyle::StaticClass(), TEXT("SunGlow"));
		return Property && Property->ImportText_InContainer(Values, &Style, &Style, PPF_None) != nullptr;
	}

	/** The dome's whole shading along given directions (DreamSkyDomeTest.usf). */
	class FShadeCS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FShadeCS);
		SHADER_USE_PARAMETER_STRUCT(FShadeCS, FGlobalShader);

		class FNoGlow : SHADER_PERMUTATION_BOOL("DSKY_NO_SUN_GLOW");
		using FPermutationDomain = TShaderPermutationDomain<FNoGlow>;

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_ARRAY(FVector4f, Dome, [NumVectors])
			SHADER_PARAMETER(FVector3f, Camera)
			SHADER_PARAMETER(float, Seconds)
			SHADER_PARAMETER(float, Capture)
			SHADER_PARAMETER(FVector4f, WeatherFar)
			SHADER_PARAMETER(uint32, NumViews)
			SHADER_PARAMETER_TEXTURE(Texture2D, WeatherMap)
			SHADER_PARAMETER_TEXTURE(Texture2D, FlatTexture)
			SHADER_PARAMETER_TEXTURE(Texture3D, Noise)
			SHADER_PARAMETER_TEXTURE(Texture3D, SkyTable)
			SHADER_PARAMETER_SAMPLER(SamplerState, WrapSampler)
			SHADER_PARAMETER_SAMPLER(SamplerState, ClampSampler)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Views)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, OutColors)
		END_SHADER_PARAMETER_STRUCT()

		// (The editor's alone: no game is cooked with it.)
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5) && EnumHasAllFlags(Parameters.Flags, EShaderPermutationFlags::HasEditorOnlyData);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(FShadeCS, "/Plugin/DreamDynamicWorld/Private/DreamSkyDomeTest.usf", "ShadeCS", SF_Compute);

	/** What the dome is drawn from. */
	struct FDome
	{
		FVector4f Values[NumVectors];
		float Capture = 0.0f;
		bool bWeather = false;                       // the weather map full (else empty)
		FVector4f WeatherFar = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);   // DDW_WeatherFar (unwritten: the view's own)
		const FTextureResource* Noise = nullptr;     // (none: black)
		const FTextureResource* SkyTable = nullptr;  // (none: black)

		FVector4f& operator[](const TCHAR* Name)
		{
			for (int32 i = 0; i < NumVectors; ++i)
			{
				if (FCString::Strcmp(DomeVectors[i], Name) == 0)
				{
					return Values[i];
				}
			}
			checkf(false, TEXT("no vector %s"), Name);
			return Values[0];
		}

		/** As World writes it now. */
		static FDome From(const FGlowWorld& World)
		{
			FDome Dome;
			for (int32 i = 0; i < NumVectors; ++i)
			{
				Dome.Values[i] = FVector4f(World.Parameter(DomeVectors[i]));
			}
			return Dome;
		}
	};

	bool CanRender()
	{
		return FApp::CanEverRender() && !GUsingNullRHI;
	}

	TArray<FVector4f> Shade(const FDome& Dome, const TArray<FVector4f>& Views, bool bNoGlow)
	{
		TArray<FVector4f> Colors;
		ENQUEUE_RENDER_COMMAND(DreamSkyDomeTest)([&Dome, &Views, &Colors, bNoGlow](FRHICommandListImmediate& RHICmdList)
		{
			FRHIGPUBufferReadback Readback(TEXT("DreamSky.DomeTest"));
			const uint32 Bytes = uint32(Views.Num()) * sizeof(FVector4f);
			{
				FRDGBuilder GraphBuilder(RHICmdList, RDG_EVENT_NAME("DreamSky.DomeTest"));
				FRDGBufferRef Out = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FVector4f), Views.Num()), TEXT("DreamSky.DomeTestColors"));
				auto* P = GraphBuilder.AllocParameters<FShadeCS::FParameters>();
				for (int32 i = 0; i < NumVectors; ++i)
				{
					P->Dome[i] = Dome.Values[i];
				}
				P->Camera = FVector3f(1000.0f, -2000.0f, 200.0f);
				P->Seconds = 12.0f;
				P->Capture = Dome.Capture;
				P->WeatherFar = Dome.WeatherFar;
				P->NumViews = uint32(Views.Num());
				P->WeatherMap = Dome.bWeather ? GWhiteTexture->TextureRHI : GBlackTexture->TextureRHI;
				P->FlatTexture = GWhiteTexture->TextureRHI;
				P->Noise = Dome.Noise && Dome.Noise->TextureRHI ? Dome.Noise->TextureRHI : GBlackVolumeTexture->TextureRHI;
				P->SkyTable = Dome.SkyTable && Dome.SkyTable->TextureRHI ? Dome.SkyTable->TextureRHI : GBlackVolumeTexture->TextureRHI;
				P->WrapSampler = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap, AM_Wrap>::GetRHI();
				P->ClampSampler = TStaticSamplerState<SF_Trilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
				P->Views = GraphBuilder.CreateSRV(CreateStructuredBuffer(GraphBuilder, TEXT("DreamSky.DomeTestViews"), Views));
				P->OutColors = GraphBuilder.CreateUAV(Out);
				FShadeCS::FPermutationDomain Permutation;
				Permutation.Set<FShadeCS::FNoGlow>(bNoGlow);
				FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("DomeTest %d", Views.Num()),
					TShaderMapRef<FShadeCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel), Permutation), P,
					FIntVector(FMath::DivideAndRoundUp(Views.Num(), 64), 1, 1));
				AddEnqueueCopyPass(GraphBuilder, &Readback, Out, Bytes);
				GraphBuilder.Execute();
			}
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			if (const FVector4f* Data = static_cast<const FVector4f*>(Readback.Lock(Bytes)))
			{
				Colors.Append(Data, Views.Num());
				Readback.Unlock();
			}
		});
		FlushRenderingCommands();
		return Colors;
	}

	FVector Direction(double Azimuth, double Elevation)
	{
		const double A = FMath::DegreesToRadians(Azimuth), E = FMath::DegreesToRadians(Elevation);
		return FVector(FMath::Cos(E) * FMath::Cos(A), FMath::Cos(E) * FMath::Sin(A), FMath::Sin(E));
	}

	/** The direction Angle degrees from From, round it by Around degrees. */
	FVector Beside(const FVector& From, double Angle, double Around)
	{
		const FVector Right = FVector::CrossProduct(FVector::UpVector, From).GetSafeNormal();
		const FVector Up = FVector::CrossProduct(From, Right);
		const double R = FMath::DegreesToRadians(Around), A = FMath::DegreesToRadians(Angle);
		return From * FMath::Cos(A) + (Right * FMath::Cos(R) + Up * FMath::Sin(R)) * FMath::Sin(A);
	}

	FVector4f View(const FVector& V)
	{
		return FVector4f(FVector3f(V), 0.0f);
	}
}

// The glow's three values as the shaders get them: by the sun's height, with the weather and an eclipse (each dims it
// once), the switch, the style's own.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkySunGlowValuesTest, "DreamSky.SunGlow.Values", DreamSky::SunGlowTests::Flags)
bool FDreamSkySunGlowValuesTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	using namespace DreamSky::Names;
	DreamSkyTests::FKeptSetting Glow(TEXT("DreamSky.SunGlow"));
	if (!TestNotNull(TEXT("the glow's switch"), Glow.Variable))
	{
		return false;
	}
	UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
	// (A midsummer day: the sun from under the horizon to 78 degrees up by noon.)
	FGlowWorld W(FDateTime(2026, 6, 21, 3, 0, 0), Style);
	if (!TestTrue(TEXT("world"), W.IsValid()))
	{
		return false;
	}

	// By the sun's height, forced to 0.4 (whatever the style's own): none from 6 degrees under, none from 45 up; its
	// radius and falloff with it, all three 0 where there is none.
	Glow.Set(TEXT("0.4"));
	int32 Seen[7] = {};
	for (int32 Minutes = 3 * 60; Minutes <= 12 * 60; Minutes += 10)
	{
		W.GoTo(FDateTime(2026, 6, 21, Minutes / 60, Minutes % 60, 0));
		const float Elevation = W.Clock->GetCelestial().SunElevation;
		const float Expected = 0.4f * OverElevation(Elevation);
		const FVector3f Now = W.Glow();
		TestNearlyEqual(FString::Printf(TEXT("strength, the sun at %.2f"), Elevation), Now.X, Expected, 1.0e-4f);
		TestNearlyEqual(FString::Printf(TEXT("radius, the sun at %.2f"), Elevation), Now.Y, Expected > 0.0f ? 14.0f : 0.0f, 1.0e-5f);
		TestNearlyEqual(FString::Printf(TEXT("falloff, the sun at %.2f"), Elevation), Now.Z, Expected > 0.0f ? 1.5f : 0.0f, 1.0e-5f);
		++Seen[Elevation < -6.0f ? 0 : Elevation < -2.0f ? 1 : Elevation < 2.0f ? 2 : Elevation < 12.0f ? 3 : Elevation < 30.0f ? 4 : Elevation < 45.0f ? 5 : 6];
	}
	for (int32 i = 0; i < 7; ++i)
	{
		TestTrue(FString::Printf(TEXT("every part of the sun's way was looked at (%d: %d)"), i, Seen[i]), Seen[i] > 0);
	}

	// The weather, a low sun (the halo's colour is what the glow takes).
	W.GoTo(FDateTime(2026, 6, 21, 5, 20, 0));
	TestTrue(TEXT("clear weather held"), W.SetWeather(0.0f, 0.0f, 0.0f, 0.0f));
	const FVector3f Clear = W.Glow();
	const FLinearColor ClearHalo = W.Parameter(MPC_SunHalo);
	TestTrue(FString::Printf(TEXT("on, its halo lit (%.3f, %.3f)"), Clear.X, ClearHalo.R), Clear.X > 0.1f && ClearHalo.R > 0.05f);
	// (The cover closing dims the halo's colour: not the strength as well.)
	TestTrue(TEXT("half closed weather held"), W.SetWeather(0.7f, 0.0f, 0.0f, 0.0f));
	const float Closing = FMath::SmoothStep(0.45f, 0.95f, W.SkySubsystem->GetLook().CloudCoverage);
	TestTrue(FString::Printf(TEXT("the cover is closing (%.3f)"), Closing), Closing > 0.2f && Closing < 0.8f);
	TestNearlyEqual(TEXT("closing cover: the halo's colour dimmed by it"), W.Parameter(MPC_SunHalo).R / ClearHalo.R, 1.0f - Closing, 1.0e-3f);
	TestNearlyEqual(TEXT("and the strength as it was"), W.Glow().X, Clear.X, 1.0e-5f);
	TestTrue(TEXT("overcast held"), W.SetWeather(1.0f, 0.0f, 0.0f, 0.0f));
	TestTrue(TEXT("an overcast hides it"), W.Parameter(MPC_SunHalo).R * W.Glow().X < 1.0e-4f);
	// (Dust dims the sun's light and its disk by DustSunDimming, and leaves the halo's colour: the strength takes it, once.)
	for (const float Dust : { 0.5f, 1.0f })
	{
		TestTrue(TEXT("dust held"), W.SetWeather(0.0f, 0.0f, 0.0f, Dust));
		TestNearlyEqual(FString::Printf(TEXT("dust %.1f: the strength dimmed as the sun's disk is"), Dust), W.Glow().X, Clear.X * (1.0f - Style->DustSunDimming * Dust), 1.0e-5f);
		TestNearlyEqual(FString::Printf(TEXT("dust %.1f: the halo's colour is not"), Dust), W.Parameter(MPC_SunHalo).R, ClearHalo.R, 1.0e-4f);
	}
	TestTrue(TEXT("clear weather again"), W.SetWeather(0.0f, 0.0f, 0.0f, 0.0f));

	// An eclipse: the sky and the halo's colour keep until most of the sun is covered, then darken to totality (the eye
	// makes up for the rest): the glow with the halo's colour, its strength as it was, so it is never dimmed twice.
	UDreamSkyModifier* Eclipse = NewObject<UDreamSkyModifier>(GetTransientPackage());
	Eclipse->Settings.bOverride_SolarEclipse = true;
	Eclipse->Settings.SolarEclipse = 1.0f;
	for (const float Cover : { 0.5f, 0.9f, 1.0f })
	{
		W.SkySubsystem->SetModifierAlpha(Eclipse, Cover);
		W.Clock->Tick(0.0f);
		TestNearlyEqual(TEXT("so much of the sun covered"), W.Parameter(MPC_Eclipse).R, Cover, 1.0e-4f);
		const float Dark = FMath::SmoothStep(FMath::Min(Style->Eclipse.DarkensFrom, 0.99f), 1.0f, Cover);
		TestNearlyEqual(FString::Printf(TEXT("%.1f covered: the halo's colour darkened with the sky"), Cover), W.Parameter(MPC_SunHalo).R / ClearHalo.R, 1.0f - Dark, 1.0e-3f);
		TestNearlyEqual(FString::Printf(TEXT("%.1f covered: the strength as it was"), Cover), W.Glow().X, Clear.X, 1.0e-5f);
	}
	W.SkySubsystem->SetModifierAlpha(Eclipse, 0.0f);
	W.Clock->Tick(0.0f);

	// Turned off over a style that has it: none of it. The style's own without the switch.
	if (TestTrue(TEXT("a style's own glow"), SetGlow(*Style, TEXT("(Strength=0.5,Radius=20.0,Falloff=2.0)"))))
	{
		Glow.Set(TEXT("0"));
		W.Clock->Tick(0.0f);
		TestEqual(TEXT("off by the switch: all three 0"), W.Glow(), FVector3f::ZeroVector);
		Glow.Set(TEXT("-1"));
		W.Clock->Tick(0.0f);
		TestTrue(FString::Printf(TEXT("the style's (%s)"), *W.Glow().ToString()), W.Glow().Equals(FVector3f(0.5f * Clear.X / 0.4f, 20.0f, 2.0f), 1.0e-4f));
		TestTrue(TEXT("a style's with no radius or falloff"), SetGlow(*Style, TEXT("(Strength=0.5,Radius=0.0,Falloff=0.0)")));
		W.Clock->Tick(0.0f);
		TestTrue(FString::Printf(TEXT("keeps both above 0 (%s)"), *W.Glow().ToString()), W.Glow().Y >= 2.0f && W.Glow().Z >= 1.0f);
	}

	// Moonlight alone turns nothing on: a night with the moon the main light.
	Glow.Set(TEXT("1"));
	W.GoTo(FDateTime(2026, 12, 24, 23, 0, 0));
	TestEqual(TEXT("the moon is the main light"), W.Parameter(MPC_MainLightColor).A, 1.0f);
	TestTrue(TEXT("and up"), W.Clock->GetCelestial().MoonDirection.Z > 0.5);
	TestEqual(TEXT("moonlight: all three 0"), W.Glow(), FVector3f::ZeroVector);
	return true;
}

// On by default, lightly: 0.25 from the class defaults and the default style's asset (which stores none of its own), by
// the sun's height; at strength 0 -- a style's or the switch's -- the three values are exactly 0, as they were before there
// was a glow, all day and in any weather; the parameter collection's own defaults are 0.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkySunGlowDefaultTest, "DreamSky.SunGlow.Default", DreamSky::SunGlowTests::Flags)
bool FDreamSkySunGlowDefaultTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	DreamSkyTests::FKeptSetting Glow(TEXT("DreamSky.SunGlow"));
	Glow.Set(TEXT("-1"));
	UDreamSkyStyle* Asset = LoadObject<UDreamSkyStyle>(nullptr, TEXT("/DreamDynamicWorld/Sky/DS_DreamSkyStylized.DS_DreamSkyStylized"));
	if (!TestNotNull(TEXT("the default style's asset"), Asset))
	{
		return false;
	}
	TestEqual(TEXT("the class default"), FDreamSkySunGlow().Strength, 0.25f);
	TestEqual(TEXT("the default style's asset"), Asset->SunGlow.Strength, 0.25f);
	UDreamSkyStyle* None = NewObject<UDreamSkyStyle>(GetTransientPackage());
	None->SunGlow.Strength = 0.0f;
	for (UDreamSkyStyle* Style : { static_cast<UDreamSkyStyle*>(nullptr), Asset, None })
	{
		FGlowWorld W(FDateTime(2026, 6, 21, 3, 0, 0), Style);
		if (!TestTrue(TEXT("world"), W.IsValid()))
		{
			return false;
		}
		TestTrue(TEXT("the style meant"), W.Sky->GetEffectiveStyle() == (Style ? Style : UDreamSkySubsystem::GetDefaultStyle()));
		TestTrue(TEXT("clear weather held"), W.SetWeather(0.0f, 0.0f, 0.0f, 0.0f));
		const float Strength = Style == None ? 0.0f : 0.25f;
		for (const TCHAR* Switch : { TEXT("-1"), TEXT("0") })
		{
			Glow.Set(Switch);
			const float Meant = FCString::Atof(Switch) < 0.0f ? Strength : 0.0f;
			int32 Lit = 0;
			for (int32 Minutes = 3 * 60; Minutes <= 12 * 60; Minutes += 30)
			{
				W.GoTo(FDateTime(2026, 6, 21, Minutes / 60, Minutes % 60, 0));
				const float Elevation = W.Clock->GetCelestial().SunElevation;
				const float Expected = Meant * OverElevation(Elevation);
				const FVector3f Now = W.Glow();
				Lit += Expected > 0.0f ? 1 : 0;
				if (Expected > 0.0f)
				{
					TestNearlyEqual(FString::Printf(TEXT("switch %s: strength, the sun at %.1f"), Switch, Elevation), Now.X, Expected, 1.0e-4f);
				}
				else
				{
					TestTrue(FString::Printf(TEXT("switch %s: none, all three exactly 0, the sun at %.1f"), Switch, Elevation), Now == FVector3f::ZeroVector);
				}
			}
			TestTrue(FString::Printf(TEXT("switch %s: lit as meant (%d times)"), Switch, Lit), Meant > 0.0f ? Lit > 0 : Lit == 0);
		}
		Glow.Set(TEXT("-1"));
		TestTrue(TEXT("dust held"), W.SetWeather(0.5f, 0.2f, 0.2f, 0.5f));
		W.GoTo(FDateTime(2026, 6, 21, 5, 20, 0));
		TestTrue(TEXT("strength 0 in the weather: all three exactly 0; on otherwise"), Strength > 0.0f ? W.Glow().X > 0.0f : W.Glow() == FVector3f::ZeroVector);
		for (const FName Name : { GlowStrength, GlowRadius, GlowFalloff })
		{
			const FCollectionVectorParameter* Stored = W.Collection->GetVectorParameterByName(Name);
			TestTrue(FString::Printf(TEXT("%s stored with nothing in it"), *Name.ToString()), Stored && Stored->DefaultValue.A == 0.0f);
		}
	}
	return true;
}

// The glow as the dome draws it: what it adds is its formula's light at every angle from the sun, the same all round it
// (no band, no edge up the sky), less of it the further off; by the sun alone; only with the physical sky.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkySunGlowRoundTest, "DreamSky.Gpu.SunGlow.Round", DreamSky::SunGlowTests::Flags)
bool FDreamSkySunGlowRoundTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	if (!CanRender())
	{
		AddInfo(TEXT("No renderer (-nullrhi): the dome is not drawn. Run with a renderer (-RenderOffscreen)."));
		return true;
	}
	// What a difference may be off by: a thousandth of itself, or where it is less than a thousandth of the glow's peak, a
	// millionth of the peak.
	constexpr double Relative = 1.0e-3, Faint = 1.0e-3, Absolute = 1.0e-6;
	auto Near = [](double A, double B, double Peak)
	{
		const double Larger = FMath::Max(FMath::Abs(A), FMath::Abs(B));
		return FMath::Abs(A - B) <= (Larger < Faint * Peak ? Absolute * Peak : Relative * Larger);
	};

	FDome Dark;
	{
		FGlowWorld W(FDateTime(2026, 6, 21, 12, 0, 0));
		if (!TestTrue(TEXT("world"), W.IsValid()))
		{
			return false;
		}
		Dark = FDome::From(W);
	}
	// Nothing else lit: a black physical sky (an empty table), the style's halo the glow's colour.
	for (const TCHAR* Name : { TEXT("DDW_SkyZenith"), TEXT("DDW_SkyHorizon"), TEXT("DDW_SkyGround"), TEXT("DDW_SunDisk"), TEXT("DDW_MoonDisk"),
		TEXT("DDW_MoonHalo"), TEXT("DDW_Stars"), TEXT("DDW_Flash"), TEXT("DDW_SkyHaze"), TEXT("DDW_Aurora"), TEXT("DDW_NightGlow"),
		TEXT("DDW_LightPollution"), TEXT("DDW_Eclipse"), TEXT("DDW_LunarEclipse"), TEXT("DDW_Halo"), TEXT("DDW_Halo3"), TEXT("DDW_EarthBelt"),
		TEXT("DDW_Noctilucent"), TEXT("DDW_Meteors"), TEXT("DDW_FlatClouds"), TEXT("DDW_SunPillar"), TEXT("DDW_GreenFlash"),
		TEXT("DDW_Iridescence"), TEXT("DDW_MilkyWay"), TEXT("DDW_AtmosphereMoon"), TEXT("DDW_Cloud0") })
	{
		Dark[Name] = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
	}
	Dark[TEXT("DDW_Cloud0")].Z = 1.0f;
	Dark[TEXT("DDW_Cloud3")].Z = 0.0f;
	Dark[TEXT("DDW_CloudLayer")].W = 0.0f;   // (no panorama of clouds before the sky in the sky light)
	Dark[TEXT("DDW_SkyHorizon")].W = 1.0f;
	Dark[TEXT("DDW_SkyGrade0")] = FVector4f(1.0f, 1.0f, 0.0f, 1.0f);
	Dark[TEXT("DDW_SkyGrade1")] = FVector4f(1.0f, 1.0f, 1.0f, 0.5f);
	Dark[TEXT("DDW_SkyGrade2")] = FVector4f(1.0f, 1.0f, 1.0f, 0.0f);
	Dark[TEXT("DDW_SkyGrade3")] = FVector4f(1.0f, 1.0f, 1.0f, 0.0f);
	Dark[TEXT("DDW_AtmosphereSun")] = FVector4f(0.0f, 0.0f, 0.0f, 1.0f);
	const FVector3f HaloColor(1.0f, 0.7f, 0.4f);
	Dark[TEXT("DDW_SunHalo")] = FVector4f(HaloColor, 8.0f);
	const float SkyLightShare = 0.1f;
	Dark[TEXT("DDW_SkyExtra")].Z = SkyLightShare;

	auto Added = [](FDome Dome, const TArray<FVector4f>& Views, float Strength, float Radius, float Falloff)
	{
		const TArray<FVector4f> Off = Shade(Dome, Views, false);
		Dome[TEXT("DDW_SkyZenith")].W = Strength;
		Dome[TEXT("DDW_SkyGround")].W = Radius;
		Dome[TEXT("DDW_SkyGrade3")].W = Falloff;
		TArray<FVector4f> On = Shade(Dome, Views, false);
		for (int32 i = 0; i < On.Num() && i < Off.Num(); ++i)
		{
			On[i] -= Off[i];
		}
		return On;
	};

	const double Angles[] = { 0.5, 1.0, 2.0, 5.0, 8.0, 14.0, 20.0, 30.0, 45.0, 60.0, 90.0, 150.0 };
	constexpr int32 NumAngles = UE_ARRAY_COUNT(Angles), NumRound = 32;
	constexpr float Strength = 0.25f;
	struct FShape { double Elevation; float Radius; float Falloff; };
	const FShape Shapes[] = { { 2.0, 14.0f, 1.5f }, { 9.5, 14.0f, 1.5f }, { 40.0, 14.0f, 1.5f }, { -3.0, 14.0f, 1.5f }, { 9.5, 4.0f, 1.0f },
		{ 9.5, 40.0f, 1.0f }, { 9.5, 14.0f, 4.0f }, { 9.5, 40.0f, 4.0f }, { 88.0, 14.0f, 1.5f } };
	for (const FShape& Shape : Shapes)
	{
		const FString Name = FString::Printf(TEXT("the sun at %.1f, radius %.0f, falloff %.1f"), Shape.Elevation, Shape.Radius, Shape.Falloff);
		const FVector Sun = Direction(37.0, Shape.Elevation);
		FDome Dome = Dark;
		Dome[TEXT("DDW_SunDir")] = View(Sun);
		// (The moon near it, and the main light: neither has a glow.)
		const FVector Moon = Beside(Sun, 25.0, 200.0);
		Dome[TEXT("DDW_MoonDir")] = FVector4f(FVector3f(Moon), 0.5f);
		Dome[TEXT("DDW_MainLight")] = FVector4f(FVector3f(Moon), 1.0f);
		TArray<FVector4f> Views;
		for (const double Angle : Angles)
		{
			for (int32 r = 0; r < NumRound; ++r)
			{
				Views.Add(View(Beside(Sun, Angle, 360.0 * r / NumRound)));
			}
		}
		const TArray<FVector4f> Glow = Added(Dome, Views, Strength, Shape.Radius, Shape.Falloff);
		if (!TestEqual(Name + TEXT(": drawn"), Glow.Num(), Views.Num()))
		{
			continue;
		}
		int32 Uneven = 0, OffFormula = 0, Rising = 0;
		double Worst = 0.0;
		for (int32 c = 0; c < 3; ++c)
		{
			const double Peak = double(HaloColor[c]) * Strength;
			double Before = TNumericLimits<double>::Max();
			for (int32 a = 0; a < NumAngles; ++a)
			{
				const double Expected = Peak * FMath::Exp(-FMath::Pow(Angles[a] / Shape.Radius, double(Shape.Falloff)));
				double Least = TNumericLimits<double>::Max(), Most = -TNumericLimits<double>::Max();
				for (int32 r = 0; r < NumRound; ++r)
				{
					const double Value = Glow[a * NumRound + r][c];
					OffFormula += Near(Value, Expected, Peak) ? 0 : 1;
					Worst = FMath::Max(Worst, Expected > Faint * Peak ? FMath::Abs(Value - Expected) / Expected : 0.0);
					Least = FMath::Min(Least, Value);
					Most = FMath::Max(Most, Value);
				}
				Uneven += Near(Least, Most, Peak) ? 0 : 1;
				Rising += Most < Before || Expected < Absolute * Peak ? 0 : 1;
				Before = Least;
			}
		}
		TestEqual(Name + TEXT(": as bright all round, angles that are not"), Uneven, 0);
		TestEqual(FString::Printf(TEXT("%s: its formula's light, values that are not (the worst %.1e of itself)"), *Name, Worst), OffFormula, 0);
		TestEqual(Name + TEXT(": less of it further off, angles that are not"), Rising, 0);
	}

	// With the physical sky alone: half of it by half the gradient, none by all of it or without the table (there the
	// gradient has the style's own halo). The sky light takes the share of it that it takes of the sun's disk.
	{
		const FVector Sun = Direction(37.0, 9.5);
		FDome Dome = Dark;
		Dome[TEXT("DDW_SunDir")] = View(Sun);
		Dome[TEXT("DDW_MoonDir")] = FVector4f(FVector3f(-Sun), 0.5f);
		Dome[TEXT("DDW_MainLight")] = FVector4f(FVector3f(Sun), 1.0f);
		const TArray<FVector4f> Views = { View(Beside(Sun, 2.0, 30.0)), View(Beside(Sun, 5.0, 130.0)), View(Beside(Sun, 14.0, 290.0)) };
		const TArray<FVector4f> Whole = Added(Dome, Views, Strength, 14.0f, 1.5f);
		FDome Half = Dome, Gradient = Dome, NoTable = Dome, SkyLight = Dome;
		Half[TEXT("DDW_SkyGrade2")].W = 0.5f;
		Gradient[TEXT("DDW_SkyGrade2")].W = 1.0f;
		NoTable[TEXT("DDW_AtmosphereSun")].W = 0.0f;
		SkyLight.Capture = 1.0f;
		const TArray<FVector4f> HalfGlow = Added(Half, Views, Strength, 14.0f, 1.5f), GradientGlow = Added(Gradient, Views, Strength, 14.0f, 1.5f),
			NoTableGlow = Added(NoTable, Views, Strength, 14.0f, 1.5f), SkyLightGlow = Added(SkyLight, Views, Strength, 14.0f, 1.5f);
		if (TestTrue(TEXT("drawn by each share"), Whole.Num() == 3 && HalfGlow.Num() == 3 && GradientGlow.Num() == 3 && NoTableGlow.Num() == 3 && SkyLightGlow.Num() == 3))
		{
			for (int32 i = 0; i < 3; ++i)
			{
				const double Peak = double(HaloColor.X) * Strength;
				TestTrue(FString::Printf(TEXT("view %d: there is a glow (%.5f)"), i, Whole[i].X), Whole[i].X > 0.2 * Peak);
				// (The gradient's halo, up to 1 here, is in both what these take the difference of: to 2e-7 of it.)
				TestTrue(FString::Printf(TEXT("view %d: half by half the gradient (%.6f of %.6f)"), i, HalfGlow[i].X, Whole[i].X), Near(HalfGlow[i].X, 0.5 * Whole[i].X, Peak));
				TestEqual(FString::Printf(TEXT("view %d: none by the gradient"), i), GradientGlow[i].X, 0.0f);
				TestEqual(FString::Printf(TEXT("view %d: none without the table"), i), NoTableGlow[i].X, 0.0f);
				TestTrue(FString::Printf(TEXT("view %d: the sky light's share of it (%.6f of %.6f)"), i, SkyLightGlow[i].X, Whole[i].X), Near(SkyLightGlow[i].X, SkyLightShare * Whole[i].X, Peak));
			}
		}
	}
	return true;
}

// Off, the dome is to the last bit what it is without the glow's code: skies, weather and shares of the gradient as the sky
// writes them, whatever the radius and the falloff hold. (In a compute shader: it says nothing of what the material
// compiles to.)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkySunGlowOffTest, "DreamSky.Gpu.SunGlow.Off", DreamSky::SunGlowTests::Flags)
bool FDreamSkySunGlowOffTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	if (!CanRender())
	{
		AddInfo(TEXT("No renderer (-nullrhi): the dome is not drawn. Run with a renderer (-RenderOffscreen)."));
		return true;
	}
	DreamSkyTests::FKeptSetting Glow(TEXT("DreamSky.SunGlow"));
	// (The style's own strength is on by default: the switch at 0 is what turns it off.)
	Glow.Set(TEXT("0"));
	UVolumeTexture* Noise = LoadObject<UVolumeTexture>(nullptr, TEXT("/DreamDynamicWorld/Sky/T_DreamCloudNoise.T_DreamCloudNoise"));
	if (!TestNotNull(TEXT("the cloud noise"), Noise))
	{
		return false;
	}
	Noise->SetForceMipLevelsToBeResident(60.0f);
	Noise->WaitForStreaming();

	struct FSky { const TCHAR* Name; FDateTime Date; float Coverage, Rain, Fog, Dust; };
	const FSky Skies[] =
	{
		{ TEXT("sunrise"), FDateTime(2026, 6, 21, 4, 30, 0), 0.3f, 0.0f, 0.0f, 0.0f },
		{ TEXT("morning"), FDateTime(2026, 12, 21, 8, 0, 0), 0.4f, 0.0f, 0.0f, 0.0f },
		{ TEXT("noon"), FDateTime(2026, 6, 21, 12, 0, 0), 0.3f, 0.0f, 0.0f, 0.0f },
		{ TEXT("dusk"), FDateTime(2026, 6, 21, 19, 20, 0), 0.2f, 0.0f, 0.0f, 0.0f },
		{ TEXT("night"), FDateTime(2026, 12, 24, 23, 0, 0), 0.2f, 0.0f, 0.0f, 0.0f },
		{ TEXT("rain"), FDateTime(2026, 6, 21, 17, 30, 0), 0.8f, 0.7f, 0.2f, 0.0f },
		{ TEXT("dust"), FDateTime(2026, 6, 21, 17, 30, 0), 0.2f, 0.0f, 0.0f, 0.6f },
	};
	uint32 Inputs = 0, Outputs = 0;
	int32 Compared = 0, Lit = 0;
	FGlowWorld W(FDateTime(2026, 6, 21, 12, 0, 0));
	if (!TestTrue(TEXT("world"), W.IsValid()))
	{
		return false;
	}
	for (const FSky& Sky : Skies)
	{
		W.GoTo(Sky.Date);
		TestTrue(TEXT("the weather held"), W.SetWeather(Sky.Coverage, Sky.Rain, Sky.Fog, Sky.Dust));
		W.Settle();
		if (!TestTrue(TEXT("the atmosphere's sky is ready"), W.Atmosphere->IsSkyReady() && W.Atmosphere->GetSkyTexture() != nullptr))
		{
			return false;
		}
		FDome Dome = FDome::From(W);
		Dome.Noise = Noise->GetResource();
		Dome.SkyTable = W.Atmosphere->GetSkyTexture()->GetResource();
		TestTrue(TEXT("the physical sky"), Dome[TEXT("DDW_AtmosphereSun")].W > 0.0f);
		TestTrue(TEXT("the glow is off"), W.Glow() == FVector3f::ZeroVector);
		// (Every layer that has the sky behind it drawn: high cloud, flat clouds, rain shafts with the weather map full. No
		// star map: the stylized stars.)
		Dome[TEXT("DDW_Cloud3")].Z = 0.6f;
		Dome[TEXT("DDW_CloudLayer")].W = 0.0f;
		Dome[TEXT("DDW_FlatClouds")] = FVector4f(0.8f, 0.5f, 1.0f, 1.0f);
		Dome[TEXT("DDW_StarPole")].W = 0.0f;
		const FVector Sun = W.Clock->GetCelestial().SunDirection.GetSafeNormal();
		TArray<FVector4f> Views;
		for (int32 i = 0; i < 1536; ++i)
		{
			const double Z = 1.0 - 2.0 * (i + 0.5) / 1536.0;
			Views.Add(View(Direction(FMath::RadiansToDegrees(i * 2.399963229728653), FMath::RadiansToDegrees(FMath::Asin(Z)))));
		}
		for (int32 i = 0; i < 512; ++i)
		{
			Views.Add(View(Beside(Sun, 40.0 * (i + 0.5) / 512.0, i * 137.50776405)));
		}
		for (const float Share : { 0.0f, 0.5f, 1.0f })
		{
			for (int32 k = 0; k < 4; ++k)
			{
				Dome[TEXT("DDW_SkyGrade2")].W = Share;
				Dome.Capture = (k & 1) ? 1.0f : 0.0f;
				Dome.bWeather = (k & 2) != 0;
				FDome Held = Dome;
				Held[TEXT("DDW_SkyGround")].W = 14.0f;
				Held[TEXT("DDW_SkyGrade3")].W = 1.5f;
				const TArray<FVector4f> Without = Shade(Dome, Views, true), Off = Shade(Dome, Views, false), OffHeld = Shade(Held, Views, false);
				const FString Name = FString::Printf(TEXT("%s, %.1f of the gradient%s%s"), Sky.Name, Share, Dome.Capture > 0.0f ? TEXT(", in the sky light") : TEXT(""),
					Dome.bWeather ? TEXT(", the weather map full") : TEXT(""));
				if (!TestTrue(Name + TEXT(": drawn"), Without.Num() == Views.Num() && Off.Num() == Views.Num() && OffHeld.Num() == Views.Num()))
				{
					return false;
				}
				int32 Different = 0, DifferentHeld = 0, Bad = 0;
				for (int32 i = 0; i < Views.Num(); ++i)
				{
					Different += FMemory::Memcmp(&Without[i], &Off[i], sizeof(FVector4f)) != 0 ? 1 : 0;
					DifferentHeld += FMemory::Memcmp(&Without[i], &OffHeld[i], sizeof(FVector4f)) != 0 ? 1 : 0;
					Bad += Without[i].ContainsNaN() ? 1 : 0;
					Lit += Without[i].X > 1.0e-4f ? 1 : 0;
					++Compared;
				}
				TestEqual(Name + TEXT(": colours that differ from the dome without the glow's code"), Different, 0);
				TestEqual(Name + TEXT(": with a radius and a falloff, but no strength, colours that differ"), DifferentHeld, 0);
				TestEqual(Name + TEXT(": colours that are no number"), Bad, 0);
				Inputs = FCrc::MemCrc32(Dome.Values, sizeof(Dome.Values), Inputs);
				Outputs = FCrc::MemCrc32(Off.GetData(), Off.Num() * Off.GetTypeSize(), Outputs);
			}
		}
	}
	TestTrue(FString::Printf(TEXT("most of what was compared is lit (%d of %d)"), Lit, Compared), Compared > 0 && Lit > Compared / 2);
	// (To hold one build's dome against another's: the same of the first, the same of the second.)
	AddInfo(FString::Printf(TEXT("%d colours; what the dome was drawn from %08x, what it drew with the glow off %08x"), Compared, Inputs, Outputs));
	return true;
}

// The lightning lights the sky in the style's LightningColor, as it does the flash light and the ambient light: the
// colour the shaders get, and what the dome adds for a flash, in proportion to it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLightningColorTest, "DreamSky.Gpu.LightningColor", DreamSky::SunGlowTests::Flags)
bool FDreamSkyLightningColorTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	using namespace DreamSky::Names;
	UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
	FGlowWorld W(FDateTime(2026, 6, 21, 22, 0, 0), Style);
	if (!TestTrue(TEXT("world"), W.IsValid()))
	{
		return false;
	}
	// The default's the colour the shaders had written in, to the bit: the picture as it was.
	const FLinearColor Default = W.Parameter(MPC_FlashColor);
	TestTrue(FString::Printf(TEXT("the default style's flash (%s) is the old (0.75, 0.8, 1)"), *Default.ToString()),
		Default.R == 0.75f && Default.G == 0.8f && Default.B == 1.0f);
	const FLinearColor Red(1.0f, 0.2f, 0.1f, 1.0f);
	Style->LightningColor = Red;
	W.Clock->Tick(0.0f);
	const FLinearColor Now = W.Parameter(MPC_FlashColor);
	TestTrue(FString::Printf(TEXT("the style's own (%s)"), *Now.ToString()), Now.R == Red.R && Now.G == Red.G && Now.B == Red.B);
	if (!CanRender())
	{
		AddInfo(TEXT("no renderer: the dome not drawn"));
		return true;
	}

	// A flash overhead; what it adds to the dome straight up and to the side, for the old colour and for red.
	FDome Dome = FDome::From(W);
	Dome[TEXT("DDW_SkyExtra")].W = 1.0f;
	const TArray<FVector4f> Views = { View(FVector::UpVector), View(Direction(30.0, 40.0)), View(Direction(200.0, 15.0)) };
	Dome[TEXT("DDW_Flash")] = FVector4f(0.0f, 0.0f, 1.0f, 0.0f);
	const TArray<FVector4f> Off = Shade(Dome, Views, false);
	Dome[TEXT("DDW_Flash")].W = 1.0f;
	Dome[TEXT("DDW_FlashColor")] = FVector4f(0.75f, 0.8f, 1.0f, 1.0f);
	const TArray<FVector4f> Old = Shade(Dome, Views, false);
	Dome[TEXT("DDW_FlashColor")] = FVector4f(Red.R, Red.G, Red.B, 1.0f);
	const TArray<FVector4f> Tinted = Shade(Dome, Views, false);
	if (!TestTrue(TEXT("drawn"), Off.Num() == Views.Num() && Old.Num() == Views.Num() && Tinted.Num() == Views.Num()))
	{
		return false;
	}
	for (int32 i = 0; i < Views.Num(); ++i)
	{
		const FVector4f A = Old[i] - Off[i], B = Tinted[i] - Off[i];
		TestTrue(FString::Printf(TEXT("view %d: a flash lights the sky (%.4g)"), i, A.Z), A.Z > 1.0e-4f);
		// (Added on top of the sky in the colour's proportion: B = A * Red / old, channel by channel.)
		const float Scale[3] = { Red.R / 0.75f, Red.G / 0.8f, Red.B / 1.0f };
		for (int32 c = 0; c < 3; ++c)
		{
			const float Expected = A[c] * Scale[c];
			TestNearlyEqual(FString::Printf(TEXT("view %d channel %d in the style's colour"), i, c), B[c], Expected, FMath::Max(1.0e-3f * FMath::Abs(Expected), 1.0e-6f));
		}
	}
	return true;
}

// The eclipsed moon's disk in the style's BloodMoonColor, as the moonlight is: the copper the shaders get (the
// default's to the bit), and the disk in the umbra taking it, at the total lunar eclipse of 2026-03-03 from Tokyo.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyBloodMoonTest, "DreamSky.Gpu.BloodMoon", DreamSky::SunGlowTests::Flags)
bool FDreamSkyBloodMoonTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	using namespace DreamSky::Names;
	UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
	FGlowWorld W(FDateTime(2026, 3, 3, 20, 33, 0), Style);
	if (!TestTrue(TEXT("world"), W.IsValid()))
	{
		return false;
	}
	const FLinearColor Default = W.Parameter(MPC_BloodMoon);
	TestTrue(FString::Printf(TEXT("the default style's disk copper (%s) is the old (0.42, 0.12, 0.06)"), *Default.ToString()),
		Default.R == 0.42f && Default.G == 0.12f && Default.B == 0.06f);
	// Twice as red, half as green, as blue as the default: the disk's copper the same way.
	Style->Eclipse.BloodMoonColor = FLinearColor(2.0f, 0.21f, 0.25f, 1.0f);
	W.Clock->Tick(0.0f);
	const FLinearColor Now = W.Parameter(MPC_BloodMoon);
	TestNearlyEqual(TEXT("red with it"), Now.R, 0.84f, 1.0e-6f);
	TestNearlyEqual(TEXT("green with it"), Now.G, 0.06f, 1.0e-6f);
	TestNearlyEqual(TEXT("blue as it was"), Now.B, 0.06f, 1.0e-6f);
	if (!CanRender())
	{
		AddInfo(TEXT("no renderer: the dome not drawn"));
		return true;
	}

	// The middle of the disk, deep in the umbra: green copper turns it green, against the default's.
	FDome Dome = FDome::From(W);
	const FVector4f MoonDir = Dome[TEXT("DDW_MoonDir")];
	if (!TestTrue(FString::Printf(TEXT("the moon up (%.3f) and in the umbra (%.3f)"), MoonDir.Z, Dome[TEXT("DDW_LunarEclipse")].X), MoonDir.Z > 0.1f && Dome[TEXT("DDW_LunarEclipse")].X > 0.5f))
	{
		return false;
	}
	Dome[TEXT("DDW_DiskRefraction")] = FVector4f(0.0f, 1.0f, 0.0f, 1.0f);
	const FVector Toward = FVector(MoonDir.X, MoonDir.Y, MoonDir.Z).GetSafeNormal();
	const TArray<FVector4f> Views = { View(Toward) };
	Dome[TEXT("DDW_BloodMoon")] = FVector4f(0.42f, 0.12f, 0.06f, 1.0f);
	const TArray<FVector4f> Copper = Shade(Dome, Views, false);
	Dome[TEXT("DDW_BloodMoon")] = FVector4f(0.06f, 0.42f, 0.06f, 1.0f);
	const TArray<FVector4f> Green = Shade(Dome, Views, false);
	if (!TestTrue(TEXT("drawn"), Copper.Num() == 1 && Green.Num() == 1))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("the disk's middle: %s with the default's copper, %s with green"), *Copper[0].ToString(), *Green[0].ToString()));
	TestTrue(TEXT("greener with green copper"), Green[0].Y > Copper[0].Y);
	TestTrue(TEXT("less red"), Green[0].X < Copper[0].X);
	return true;
}

// What the style says of the afterglow band, the high cloud's streaks and the stars, as the shaders get it (the defaults
// the values the shaders had written in), and the dome taking the band's colours and the stars' layout.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapesTest, "DreamSky.Gpu.SkyShapes", DreamSky::SunGlowTests::Flags)
bool FDreamSkyShapesTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	using namespace DreamSky::Names;
	UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
	FGlowWorld W(FDateTime(2026, 6, 21, 22, 0, 0), Style);
	if (!TestTrue(TEXT("world"), W.IsValid()))
	{
		return false;
	}
	const FLinearColor Low = W.Parameter(MPC_AfterglowLow), High = W.Parameter(MPC_AfterglowHigh);
	TestTrue(FString::Printf(TEXT("the band's colours are the old ones (%s, %s)"), *Low.ToString(), *High.ToString()),
		Low.R == 0.16f && Low.G == 0.06f && Low.B == 0.13f && High.R == 0.55f && High.G == 0.24f && High.B == 0.12f);
	TestNearlyEqual(TEXT("it shows from the old sine (-0.21)"), Low.A, -0.21f, 1.0e-5f);
	TestNearlyEqual(TEXT("whole from the old sine (-0.03)"), High.A, -0.03f, 1.0e-5f);
	TestEqual(TEXT("the band's falloff, the streaks' size and opacity as they were"), W.Parameter(MPC_SkyDetail), FLinearColor(7.0f, 1.0f, 0.3f, 0.0f));
	TestEqual(TEXT("the stars' cells, sizes and brightest as they were"), W.Parameter(MPC_StarShape), FLinearColor(70.0f, 0.03f, 0.09f, 6.0f));

	Style->Grade.AfterglowLowColor = FLinearColor(0.0f, 0.3f, 0.0f, 1.0f);
	Style->Grade.AfterglowHighColor = FLinearColor(0.0f, 0.6f, 0.0f, 1.0f);
	Style->Grade.AfterglowHeight = 3.0f;
	Style->Grade.AfterglowFrom = -18.0f;
	Style->Grade.AfterglowTo = -4.0f;
	Style->CloudHighScale = 2.0f;
	Style->CloudHighOpacity = 0.6f;
	Style->StylizedStarCells = 30.0f;
	Style->StylizedStarSizeMin = 0.1f;
	Style->StylizedStarSizeMax = 0.05f;   // (under the smallest: held to it)
	Style->CatalogueStarBrightest = 12.0f;
	W.Clock->Tick(0.0f);
	const FLinearColor Low2 = W.Parameter(MPC_AfterglowLow), High2 = W.Parameter(MPC_AfterglowHigh);
	TestTrue(TEXT("the style's colours"), Low2.G == 0.3f && High2.G == 0.6f && Low2.R == 0.0f);
	TestNearlyEqual(TEXT("and its elevations' sines"), Low2.A, FMath::Sin(FMath::DegreesToRadians(-18.0f)), 1.0e-6f);
	TestNearlyEqual(TEXT("(whole)"), High2.A, FMath::Sin(FMath::DegreesToRadians(-4.0f)), 1.0e-6f);
	TestEqual(TEXT("the style's falloff and streaks"), W.Parameter(MPC_SkyDetail), FLinearColor(3.0f, 2.0f, 0.6f, 0.0f));
	TestEqual(TEXT("the style's stars"), W.Parameter(MPC_StarShape), FLinearColor(30.0f, 0.1f, 0.1f, 12.0f));
	if (!CanRender())
	{
		AddInfo(TEXT("no renderer: the dome not drawn"));
		return true;
	}

	// The band: the sun 5 degrees under in the west, the style's gradient sky; low over where it set, and opposite.
	FDome Dome = FDome::From(W);
	Dome[TEXT("DDW_AtmosphereSun")].W = 0.0f;
	Dome[TEXT("DDW_SunDir")] = View(Direction(270.0, -5.0));
	Dome[TEXT("DDW_Stars")] = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
	const TArray<FVector4f> Views = { View(Direction(270.0, 3.0)), View(Direction(90.0, 3.0)) };
	auto Band = [&](const FLinearColor& L, const FLinearColor& H)
	{
		Dome[TEXT("DDW_AfterglowLow")] = FVector4f(L.R, L.G, L.B, -0.21f);
		Dome[TEXT("DDW_AfterglowHigh")] = FVector4f(H.R, H.G, H.B, -0.03f);
		Dome[TEXT("DDW_SkyDetail")] = FVector4f(7.0f, 1.0f, 0.3f, 0.0f);
		return Shade(Dome, Views, false);
	};
	const TArray<FVector4f> None = Band(FLinearColor::Black, FLinearColor::Black);
	const TArray<FVector4f> Old = Band(FLinearColor(0.16f, 0.06f, 0.13f), FLinearColor(0.55f, 0.24f, 0.12f));
	const TArray<FVector4f> Green = Band(FLinearColor(0.0f, 0.3f, 0.0f), FLinearColor(0.0f, 0.6f, 0.0f));
	if (!TestTrue(TEXT("drawn"), None.Num() == 2 && Old.Num() == 2 && Green.Num() == 2))
	{
		return false;
	}
	const FVector4f Warm = Old[0] - None[0], Greened = Green[0] - None[0];
	AddInfo(FString::Printf(TEXT("the band over the sunset: %s with the old colours, %s with green"), *Warm.ToString(), *Greened.ToString()));
	TestTrue(TEXT("the old band is warm"), Warm.X > Warm.Y && Warm.X > 1.0e-4f);
	TestTrue(TEXT("the style's is green"), Greened.Y > 1.0e-4f && FMath::Abs(Greened.X) < 1.0e-5f);
	TestTrue(TEXT("over the sunset more than opposite"), (Old[0] - None[0]).X > (Old[1] - None[1]).X);

	// The stars: a dark, clear sky; the stylized scatter on its old lattice and on a coarser one.
	FDome Night = FDome::From(W);
	Night[TEXT("DDW_StarPole")].W = 0.0f;
	Night[TEXT("DDW_Stars")] = FVector4f(1.0f, 1.0f, 0.0f, 0.0f);
	TArray<FVector4f> Sky;
	for (int32 i = 0; i < 40000; ++i)
	{
		Sky.Add(View(Direction((i % 400) * 0.9, 20.0 + (i / 400) * 0.6)));
	}
	auto Stars = [&](const FVector4f& Shape)
	{
		Night[TEXT("DDW_StarShape")] = Shape;
		const TArray<FVector4f> Colors = Shade(Night, Sky, false);
		double Sum = 0.0;
		for (const FVector4f& C : Colors)
		{
			Sum += C.X + C.Y + C.Z;
		}
		return Sum;
	};
	const double Fine = Stars(FVector4f(70.0f, 0.03f, 0.09f, 6.0f));
	const double Coarse = Stars(FVector4f(20.0f, 0.03f, 0.09f, 6.0f));
	const double Big = Stars(FVector4f(70.0f, 0.2f, 0.3f, 6.0f));
	AddInfo(FString::Printf(TEXT("the sky's light along 40000 views: %.5g on the old lattice, %.5g on a coarser one, %.5g with bigger stars"), Fine, Coarse, Big));
	TestTrue(TEXT("another lattice, other stars"), !FMath::IsNearlyEqual(Fine, Coarse, 1.0e-6 * FMath::Max(Fine, 1.0)));
	TestTrue(TEXT("bigger stars, more light"), Big > Fine);
	return true;
}

// A dome in a look of its own changes the dome as seen only: what the sky light captures of it, the light and all
// else the sky writes are the style's to the bit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLooksDomeSkyLightTest, "DreamSky.Gpu.Looks.DomeSkyLight", DreamSky::SunGlowTests::Flags)
bool FDreamSkyLooksDomeSkyLightTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	if (!CanRender())
	{
		AddInfo(TEXT("No renderer (-nullrhi): the dome is not drawn. Run with a renderer (-RenderOffscreen)."));
		return true;
	}
	UVolumeTexture* Noise = LoadObject<UVolumeTexture>(nullptr, TEXT("/DreamDynamicWorld/Sky/T_DreamCloudNoise.T_DreamCloudNoise"));
	if (!TestNotNull(TEXT("the cloud noise"), Noise))
	{
		return false;
	}
	Noise->SetForceMipLevelsToBeResident(60.0f);
	Noise->WaitForStreaming();
	FGlowWorld W(FDateTime(2026, 6, 21, 15, 0, 0));
	if (!TestTrue(TEXT("world"), W.IsValid()) || !TestNotNull(TEXT("style"), W.Sky->GetEffectiveStyle()))
	{
		return false;
	}
	UDreamSkyStyle* Style = DuplicateObject<UDreamSkyStyle>(W.Sky->GetEffectiveStyle(), GetTransientPackage());
	W.Sky->Style = Style;
	TestTrue(TEXT("the weather held"), W.SetWeather(0.4f, 0.0f, 0.0f, 0.0f));
	W.Settle();
	if (!TestTrue(TEXT("the atmosphere's sky is ready"), W.Atmosphere->IsSkyReady() && W.Atmosphere->GetSkyTexture() != nullptr))
	{
		return false;
	}
	const FDome AsStyle = FDome::From(W);
	const FDreamSkyLighting Light = W.SkySubsystem->GetLighting();
	TestEqual(TEXT("as the style: no dome of its own"), AsStyle.Values[DomeOwnAt].W, 0.0f);
	if (!TestTrue(TEXT("the style draws the physical sky"), FDome(AsStyle)[TEXT("DDW_SkyGrade2")].W < 1.0f))
	{
		return false;
	}

	TArray<FVector4f> Views;
	for (int32 i = 0; i < 1024; ++i)
	{
		const double Z = 1.0 - 2.0 * (i + 0.5) / 1024.0;
		Views.Add(View(Direction(FMath::RadiansToDegrees(i * 2.399963229728653), FMath::RadiansToDegrees(FMath::Asin(Z)))));
	}
	for (const EDreamSkyLayerLook Look : { EDreamSkyLayerLook::Toon, EDreamSkyLayerLook::Realistic, EDreamSkyLayerLook::Painted })
	{
		const FString Name = UEnum::GetValueAsString(Look);
		Style->Looks.Dome = Look;
		W.Settle();
		const FDome Own = FDome::From(W);
		TestEqual(Name + TEXT(": a dome of its own"), Own.Values[DomeOwnAt].W, 1.0f);
		TestEqual(Name + TEXT(": its share of the gradient"), Own.Values[DomeOwnAt + 1].W, Look == EDreamSkyLayerLook::Realistic ? 0.0f : 1.0f);
		int32 Changed = 0;
		for (int32 i = 0; i < DomeOwnAt; ++i)
		{
			if (FMemory::Memcmp(&AsStyle.Values[i], &Own.Values[i], sizeof(FVector4f)) != 0)
			{
				AddError(FString::Printf(TEXT("%s: %s is not the style's"), *Name, DomeVectors[i]));
				++Changed;
			}
		}
		TestEqual(Name + TEXT(": everything but the dome's own the style's, to the bit"), Changed, 0);
		const FDreamSkyLighting& Now = W.SkySubsystem->GetLighting();
		TestTrue(Name + TEXT(": the light the style's, to the bit"), FMemory::Memcmp(&Now.SunColor, &Light.SunColor, sizeof(FLinearColor)) == 0
			&& Now.SunIlluminance == Light.SunIlluminance && Now.SkyLightIntensity == Light.SkyLightIntensity
			&& FMemory::Memcmp(&Now.AmbientSky, &Light.AmbientSky, sizeof(FLinearColor)) == 0
			&& FMemory::Memcmp(&Now.AmbientEquator, &Light.AmbientEquator, sizeof(FLinearColor)) == 0
			&& FMemory::Memcmp(&Now.AmbientGround, &Light.AmbientGround, sizeof(FLinearColor)) == 0
			&& FMemory::Memcmp(&Now.FogColor, &Light.FogColor, sizeof(FLinearColor)) == 0 && Now.FogDensity == Light.FogDensity);

		// The dome drawn into the sky light, and as seen.
		for (const float Capture : { 1.0f, 0.0f })
		{
			FDome A = AsStyle, B = Own;
			A.Capture = B.Capture = Capture;
			A.Noise = B.Noise = Noise->GetResource();
			A.SkyTable = B.SkyTable = W.Atmosphere->GetSkyTexture()->GetResource();
			const TArray<FVector4f> Before = Shade(A, Views, false), After = Shade(B, Views, false);
			if (!TestTrue(Name + TEXT(": drawn"), Before.Num() == Views.Num() && After.Num() == Views.Num()))
			{
				return false;
			}
			int32 Different = 0;
			for (int32 i = 0; i < Views.Num(); ++i)
			{
				Different += FMemory::Memcmp(&Before[i], &After[i], sizeof(FVector4f)) != 0 ? 1 : 0;
			}
			if (Capture > 0.0f)
			{
				TestEqual(Name + TEXT(": in the sky light, colours that differ from the style's"), Different, 0);
			}
			else if (Look != EDreamSkyLayerLook::Realistic)
			{
				TestTrue(FString::Printf(TEXT("%s: as seen, its own (%d of %d colours differ)"), *Name, Different, Views.Num()),
					Different > Views.Num() / 2);
			}
		}
	}
	Style->Looks.Dome = EDreamSkyLayerLook::AsStyle;
	W.Settle();
	TestEqual(TEXT("as the style again: no dome of its own"), FDome::From(W).Values[DomeOwnAt].W, 0.0f);
	return true;
}

// The sun and the moon in a look of their own change their disks and nothing else; a painted dome its sky as seen. In
// the sky light, as ever.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLooksSunMoonPaintedTest, "DreamSky.Gpu.Looks.SunMoonPainted", DreamSky::SunGlowTests::Flags)
bool FDreamSkyLooksSunMoonPaintedTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	if (!CanRender())
	{
		AddInfo(TEXT("No renderer (-nullrhi): the dome is not drawn. Run with a renderer (-RenderOffscreen)."));
		return true;
	}
	UVolumeTexture* Noise = LoadObject<UVolumeTexture>(nullptr, TEXT("/DreamDynamicWorld/Sky/T_DreamCloudNoise.T_DreamCloudNoise"));
	if (!TestNotNull(TEXT("the cloud noise"), Noise))
	{
		return false;
	}
	Noise->SetForceMipLevelsToBeResident(60.0f);
	Noise->WaitForStreaming();
	FGlowWorld W(FDateTime(2026, 6, 21, 15, 0, 0));
	if (!TestTrue(TEXT("world"), W.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("a clear sky held"), W.SetWeather(0.0f, 0.0f, 0.0f, 0.0f));
	W.Settle();
	FDome A = FDome::From(W);
	TestTrue(TEXT("as the style: no layer in a look of its own"), A[TEXT("DDW_LayerLooks")] == FVector4f(0.0f, 0.0f, 0.0f, 0.0f));
	A.Noise = Noise->GetResource();
	A.SkyTable = W.Atmosphere->GetSkyTexture() ? W.Atmosphere->GetSkyTexture()->GetResource() : nullptr;
	// (A crescent moon high in the east, bright enough to tell.)
	const FVector MoonDir = Direction(80.0, 40.0);
	A[TEXT("DDW_MoonDir")] = FVector4f(FVector3f(MoonDir), 0.2f);
	A[TEXT("DDW_MoonDisk")] = FVector4f(1.0f, 1.0f, 1.0f, FMath::Max(A[TEXT("DDW_MoonDisk")].W, 0.5f));
	const FVector SunDir = FVector(FVector3f(A[TEXT("DDW_SunDir")]));
	const double SunRadius = FMath::Max(A[TEXT("DDW_SunDisk")].W, 0.05f), MoonRadius = A[TEXT("DDW_MoonDisk")].W;

	TArray<FVector4f> Disks, Sky;
	for (const double Part : { 0.2, 0.5, 0.8, 0.95 })
	{
		for (int32 k = 0; k < 8; ++k)
		{
			Disks.Add(View(Beside(SunDir.GetSafeNormal(), SunRadius * Part, k * 45.0)));
			Disks.Add(View(Beside(MoonDir, MoonRadius * Part, k * 45.0 + 10.0)));
		}
	}
	for (int32 i = 0; i < 512; ++i)
	{
		const double Z = 1.0 - (i + 0.5) / 512.0;
		const FVector V = Direction(FMath::RadiansToDegrees(i * 2.399963229728653), FMath::RadiansToDegrees(FMath::Asin(Z)));
		if (FVector::DotProduct(V, SunDir.GetSafeNormal()) < 0.999 && FVector::DotProduct(V, MoonDir) < 0.999)
		{
			Sky.Add(View(V));
		}
	}
	auto Differ = [&](FDome& Before, FDome& After, const TArray<FVector4f>& Views)
	{
		const TArray<FVector4f> X = Shade(Before, Views, false), Y = Shade(After, Views, false);
		int32 Count = 0;
		for (int32 i = 0; i < FMath::Min(X.Num(), Y.Num()); ++i)
		{
			Count += FMemory::Memcmp(&X[i], &Y[i], sizeof(FVector4f)) != 0 ? 1 : 0;
		}
		return X.Num() == Views.Num() && Y.Num() == Views.Num() ? Count : -1;
	};

	for (const float Code : { 1.0f, 2.0f })
	{
		const FString Name = Code < 1.5f ? TEXT("toon sun and moon") : TEXT("painted sun and moon");
		FDome B = A;
		B[TEXT("DDW_LayerLooks")] = FVector4f(Code, 0.0f, 0.0f, 0.0f);
		A.Capture = B.Capture = 0.0f;
		const int32 OnDisks = Differ(A, B, Disks);
		TestTrue(FString::Printf(TEXT("%s: their disks their own (%d of %d)"), *Name, OnDisks, Disks.Num()), OnDisks > Disks.Num() / 2);
		TestEqual(Name + TEXT(": the sky round them as it was"), Differ(A, B, Sky), 0);
		A.Capture = B.Capture = 1.0f;
		TestEqual(Name + TEXT(": in the sky light, as ever"), Differ(A, B, Disks), 0);
	}

	// A painted dome: its sky as seen its own, with its strokes alone and with a painting over it.
	FDome P = A;
	P[TEXT("DDW_LayerLooks")] = FVector4f(0.0f, 2.0f, 0.0f, 0.0f);
	P[TEXT("DDW_PaintedFlow")] = FVector4f(0.3f, FMath::DegreesToRadians(20.0f), 0.0f, 0.0f);
	A.Capture = P.Capture = 0.0f;
	const int32 Strokes = Differ(A, P, Sky);
	TestTrue(FString::Printf(TEXT("painted: its sky its own (%d of %d)"), Strokes, Sky.Num()), Strokes > Sky.Num() * 3 / 4);
	A.Capture = P.Capture = 1.0f;
	TestEqual(TEXT("painted: in the sky light, as ever"), Differ(A, P, Sky), 0);
	// (The painting a white one tinted red, taking the whole sky: the sky high up away from the sun red.)
	P.Capture = 0.0f;
	P[TEXT("DDW_PaintedSky")] = FVector4f(1.0f, 0.5f, 0.0f, 0.0f);
	P[TEXT("DDW_PaintedTint")] = FVector4f(1.0f, 0.0f, 0.0f, 1.0f);
	TArray<FVector4f> High;
	for (int32 k = 0; k < 8; ++k)
	{
		const FVector V = Direction(k * 45.0, 50.0);
		if (FVector::DotProduct(V, SunDir.GetSafeNormal()) < 0.8)
		{
			High.Add(View(V));
		}
	}
	const TArray<FVector4f> Red = Shade(P, High, false);
	int32 Reds = 0;
	for (const FVector4f& C : Red)
	{
		Reds += C.X > 0.5f && C.X > 4.0f * FMath::Max(C.Y, C.Z) ? 1 : 0;
	}
	TestTrue(FString::Printf(TEXT("painted: the painting over it (%d of %d red)"), Reds, High.Num()), High.Num() > 0 && Reds == High.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyLooksOpticsStarsTest, "DreamSky.Gpu.Looks.OpticsMilkyWay", DreamSky::SunGlowTests::Flags)
bool FDreamSkyLooksOpticsStarsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	if (!CanRender())
	{
		AddInfo(TEXT("No renderer (-nullrhi): the dome is not drawn. Run with a renderer (-RenderOffscreen)."));
		return true;
	}
	FGlowWorld W(FDateTime(2026, 6, 21, 10, 0, 0));
	if (!TestTrue(TEXT("world"), W.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("a clear sky held"), W.SetWeather(0.0f, 0.0f, 0.0f, 0.0f));
	W.Settle();
	FDome A = FDome::From(W);
	// (The ring, the dogs, the 46 degree ring and the pillar, all clearly there, in a white light; the Milky Way on.)
	A[TEXT("DDW_Halo")] = FVector4f(0.6f, 0.5f, 0.0f, 0.0f);
	A[TEXT("DDW_Halo2")] = FVector4f(22.0f, 1.5f, 2.0f, 0.27f);
	A[TEXT("DDW_Halo3")] = FVector4f(0.3f, 0.0f, 8.0f, 60.0f);
	A[TEXT("DDW_SunPillar")] = FVector4f(0.5f, 8.0f, 3.0f, 1.0f);
	A[TEXT("DDW_CloudLit")] = FVector4f(1.0f, 1.0f, 1.0f, 1.0f);
	A[TEXT("DDW_MilkyWay")] = FVector4f(0.2f, 0.2f, 0.2f, 1.0f);
	A[TEXT("DDW_MilkyWayDust")] = FVector4f(0.5f, 1.0f, 0.0f, 0.0f);
	const FVector SunDir = FVector(FVector3f(A[TEXT("DDW_SunDir")])).GetSafeNormal();
	TestTrue(TEXT("the sun up"), SunDir.Z > 0.2);

	// Round the sun at the rings (and just inside them), and over it along the pillar.
	TArray<FVector4f> Rings, Pillar, Sky;
	for (const double Off : { 21.0, 21.8, 22.4, 23.5, 25.0, 45.5, 46.5, 48.0 })
	{
		for (int32 k = 0; k < 8; ++k)
		{
			Rings.Add(View(Beside(SunDir, Off, k * 45.0 + 5.0)));
		}
	}
	const FVector Flat = FVector(SunDir.X, SunDir.Y, 0.0).GetSafeNormal();
	for (const double Up : { 0.5, 1.0, 2.0, 3.0, 5.0, 8.0 })
	{
		const double Elevation = FMath::RadiansToDegrees(FMath::Asin(SunDir.Z)) + Up;
		Pillar.Add(View(FVector(Flat * FMath::Cos(FMath::DegreesToRadians(Elevation)) + FVector::UpVector * FMath::Sin(FMath::DegreesToRadians(Elevation)))));
	}
	for (int32 i = 0; i < 512; ++i)
	{
		const double Z = 1.0 - (i + 0.5) / 512.0;
		Sky.Add(View(Direction(FMath::RadiansToDegrees(i * 2.399963229728653), FMath::RadiansToDegrees(FMath::Asin(Z)))));
	}
	auto Differ = [&](FDome& Before, FDome& After, const TArray<FVector4f>& Views)
	{
		const TArray<FVector4f> X = Shade(Before, Views, false), Y = Shade(After, Views, false);
		int32 Count = 0;
		for (int32 i = 0; i < FMath::Min(X.Num(), Y.Num()); ++i)
		{
			Count += FMemory::Memcmp(&X[i], &Y[i], sizeof(FVector4f)) != 0 ? 1 : 0;
		}
		return X.Num() == Views.Num() && Y.Num() == Views.Num() ? Count : -1;
	};

	// A missing effect would also give identical pixels. Check both against the sky without it first.
	FDome NoRings = A, NoPillar = A;
	NoRings[TEXT("DDW_Halo")] = NoRings[TEXT("DDW_Halo3")] = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
	NoPillar[TEXT("DDW_SunPillar")].X = 0.0f;
	TestTrue(TEXT("the halos show"), Differ(A, NoRings, Rings) > Rings.Num() / 2);
	TestTrue(TEXT("the pillar shows"), Differ(A, NoPillar, Pillar) > Pillar.Num() / 2);

	for (const float Code : { 1.0f, 2.0f })
	{
		const FString Name = Code < 1.5f ? TEXT("legacy toon optics") : TEXT("legacy painted optics");
		FDome B = A;
		B[TEXT("DDW_LayerLooks")].Z = Code;
		A.Capture = B.Capture = 0.0f;
		TestEqual(Name + TEXT(" leaves the halos unchanged"), Differ(A, B, Rings), 0);
		TestEqual(Name + TEXT(" leaves the pillar unchanged"), Differ(A, B, Pillar), 0);
		A.Capture = B.Capture = 1.0f;
		TestEqual(Name + TEXT(": in the sky light, as ever"), Differ(A, B, Rings), 0);
		// (With none of them in the sky, nothing else changes.)
		FDome C = A, D = B;
		for (FDome* X : { &C, &D })
		{
			(*X)[TEXT("DDW_Halo")] = (*X)[TEXT("DDW_Halo3")] = (*X)[TEXT("DDW_SunPillar")] = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
			X->Capture = 0.0f;
		}
		TestEqual(Name + TEXT(": without them, the sky as it was"), Differ(C, D, Sky), 0);
	}

	// Isolate high and flat clouds. Both the old and the new material channels can contain a saved optics look.
	UVolumeTexture* Noise = LoadObject<UVolumeTexture>(nullptr, TEXT("/DreamDynamicWorld/Sky/T_DreamCloudNoise.T_DreamCloudNoise"));
	if (!TestNotNull(TEXT("the cloud noise"), Noise))
	{
		return false;
	}
	TArray<FVector4f> NearSun;
	for (int32 i = 0; i < 256; ++i)
	{
		NearSun.Add(View(Beside(SunDir, 1.0 + (i % 13), FMath::RadiansToDegrees(i * 2.399963229728653))));
	}
	for (bool bFlat : { false, true })
	{
		const FString Name = bFlat ? TEXT("flat cloud") : TEXT("high cloud");
		FDome Cloud = A;
		Cloud.Capture = 0.0f;
		Cloud.Noise = Noise->GetResource();
		Cloud[TEXT("DDW_WeatherMap")] = Cloud[TEXT("DDW_CloudClearing")] = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
		Cloud[TEXT("DDW_CloudLayer")].W = 0.0f;
		Cloud[TEXT("DDW_Cloud0")].X = bFlat ? 0.9f : 0.0f;
		Cloud[TEXT("DDW_Cloud3")].Z = bFlat ? 0.0f : 1.0f;
		Cloud[TEXT("DDW_FlatClouds")] = FVector4f(bFlat ? 0.6f : 0.0f, 0.0f, 1.0f, 1.0f);
		Cloud[TEXT("DDW_Iridescence")] = FVector4f(1.5f, 0.35f, 18.0f, 0.35f);
		FDome Off = Cloud;
		Off[TEXT("DDW_Iridescence")].X = 0.0f;
		TestTrue(Name + TEXT(" shows iridescence"), Differ(Cloud, Off, NearSun) > 0);
		for (float Mix : { 0.0f, 0.5f, 1.0f })
		{
			Cloud[TEXT("DDW_LayerDissolve")].X = Mix;
			FDome Legacy = Cloud;
			Legacy[TEXT("DDW_LayerLooksFrom")].Z = 1.0f;
			Legacy[TEXT("DDW_LayerLooks")].Z = 2.0f;
			TestEqual(FString::Printf(TEXT("%s keeps its iridescence at %.1f"), *Name, Mix), Differ(Cloud, Legacy, NearSun), 0);
		}
	}

	// The Milky Way in the stars' looks: its own as seen (up above), none of it in the sky light (as ever).
	TArray<FVector4f> Up;
	for (const FVector4f& V : Sky)
	{
		if (V.Z > 0.3f)
		{
			Up.Add(V);
		}
	}
	for (const float Code : { 1.0f, 2.0f })
	{
		const FString Name = Code < 1.5f ? TEXT("toon Milky Way") : TEXT("painted Milky Way");
		FDome B = A;
		B[TEXT("DDW_LayerLooks")] = FVector4f(0.0f, 0.0f, 0.0f, Code);
		A.Capture = B.Capture = 0.0f;
		const int32 Seen = Differ(A, B, Up);
		TestTrue(FString::Printf(TEXT("%s: its own (%d of %d)"), *Name, Seen, Up.Num()), Seen > Up.Num() * 3 / 4);
		A.Capture = B.Capture = 1.0f;
		TestEqual(Name + TEXT(": in the sky light, as ever"), Differ(A, B, Up), 0);
	}
	return true;
}

// The dome off the weather map: its rain curtains and flat clouds take the region's weather (DDW_WeatherFar) where the
// weather writes it, as the sky cloud renderer's clouds do; the view's own where it does not; on the map, the map's.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyDomeWeatherFarTest, "DreamSky.Gpu.DomeWeatherFar", DreamSky::SunGlowTests::Flags)
bool FDreamSkyDomeWeatherFarTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::SunGlowTests;
	if (!CanRender())
	{
		AddInfo(TEXT("no renderer: the dome not drawn"));
		return true;
	}
	UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(GetTransientPackage());
	FGlowWorld W(FDateTime(2026, 6, 21, 12, 0, 0), Style);
	UVolumeTexture* Noise = LoadObject<UVolumeTexture>(nullptr, TEXT("/DreamDynamicWorld/Sky/T_DreamCloudNoise.T_DreamCloudNoise"));
	if (!TestTrue(TEXT("world"), W.IsValid()) || !TestNotNull(TEXT("the cloud noise"), Noise))
	{
		return false;
	}
	// A clear view (no cover, no darkness), the renderer not drawing, the flat clouds in full; no weather map.
	FDome Dome = FDome::From(W);
	Dome.Noise = Noise->GetResource();
	Dome[TEXT("DDW_Cloud0")].X = 0.0f;
	Dome[TEXT("DDW_CloudLayer")].Y = 0.0f;
	Dome[TEXT("DDW_CloudLayer")].W = 0.0f;
	Dome[TEXT("DDW_FlatClouds")].X = 1.0f;
	Dome[TEXT("DDW_WeatherMap")] = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
	if (!TestTrue(TEXT("the cloud base over the view"), Dome[TEXT("DDW_CloudLayer")].X > 1000.0f))
	{
		return false;
	}
	// Round the horizon, half a degree up (the curtains, drawn with the flat clouds off: their sheet reaches down to it),
	// and round the sky 30 degrees up (the flat clouds, over where the curtains hang).
	TArray<FVector4f> Views;
	for (int32 i = 0; i < 180; ++i)
	{
		Views.Add(View(Direction(i * 2.0, 0.5)));
	}
	for (int32 i = 0; i < 180; ++i)
	{
		Views.Add(View(Direction(i * 2.0, 30.0)));
	}
	auto Drawn = [&](const FVector4f& Far)
	{
		Dome.WeatherFar = Far;
		Dome[TEXT("DDW_FlatClouds")].X = 0.0f;
		TArray<FVector4f> Colors = Shade(Dome, Views, false);
		Dome[TEXT("DDW_FlatClouds")].X = 1.0f;
		const TArray<FVector4f> Flat = Shade(Dome, Views, false);
		for (int32 i = 180; i < Colors.Num() && i < Flat.Num(); ++i)
		{
			Colors[i] = Flat[i];
		}
		return Colors;
	};
	const FVector4f Storm(1.0f, 0.8f, 1.0f, 1.0f);
	const TArray<FVector4f> Unwritten = Drawn(FVector4f(0.0f, 0.0f, 0.0f, 0.0f));
	const TArray<FVector4f> StormUnwritten = Drawn(FVector4f(1.0f, 0.8f, 1.0f, 0.0f));
	const TArray<FVector4f> Clear = Drawn(FVector4f(0.0f, 0.0f, 0.0f, 1.0f));
	const TArray<FVector4f> Stormy = Drawn(Storm);
	if (!TestTrue(TEXT("drawn"), Unwritten.Num() == 360 && StormUnwritten.Num() == 360 && Clear.Num() == 360 && Stormy.Num() == 360))
	{
		return false;
	}
	auto Changed = [&](const TArray<FVector4f>& A, const TArray<FVector4f>& B, int32 From)
	{
		int32 N = 0;
		for (int32 i = From; i < From + 180; ++i)
		{
			N += A[i] != B[i] ? 1 : 0;
		}
		return N;
	};
	auto Brighter = [&](const TArray<FVector4f>& A, const TArray<FVector4f>& B, int32 From)
	{
		double Sum = 0.0;
		for (int32 i = From; i < From + 180; ++i)
		{
			Sum += (B[i].X + B[i].Y + B[i].Z) - (A[i].X + A[i].Y + A[i].Z);
		}
		return Sum;
	};
	TestEqual(TEXT("unwritten, a storm in it changes nothing (the curtains)"), Changed(Unwritten, StormUnwritten, 0), 0);
	TestEqual(TEXT("(the flat clouds)"), Changed(Unwritten, StormUnwritten, 180), 0);
	TestEqual(TEXT("a clear region draws as the clear view (the curtains)"), Changed(Unwritten, Clear, 0), 0);
	TestEqual(TEXT("(the flat clouds)"), Changed(Unwritten, Clear, 180), 0);
	const int32 Curtains = Changed(Unwritten, Stormy, 0), Flat = Changed(Unwritten, Stormy, 180);
	AddInfo(FString::Printf(TEXT("a raining region off the map: %d of 180 views round the horizon changed (%.4g brighter), %d of 180 at 30 degrees (%.4g)"),
		Curtains, Brighter(Unwritten, Stormy, 0), Flat, Brighter(Unwritten, Stormy, 180)));
	TestTrue(TEXT("its curtains hang round the horizon"), Curtains >= 30);
	TestTrue(TEXT("its flat clouds cover the sky"), Flat >= 90);

	// On the map (all of it raining, the view at its middle): the map's, the region's not asked.
	Dome.bWeather = true;
	Dome[TEXT("DDW_WeatherMap")] = FVector4f(-1000.0f, 2000.0f, 1.0f / 100000000.0f, 1.0f);
	const TArray<FVector4f> MapOnly = Drawn(FVector4f(0.0f, 0.0f, 0.0f, 0.0f));
	const TArray<FVector4f> MapAndFar = Drawn(FVector4f(0.0f, 0.0f, 0.0f, 1.0f));
	if (!TestTrue(TEXT("drawn on the map"), MapOnly.Num() == 360 && MapAndFar.Num() == 360))
	{
		return false;
	}
	TestEqual(TEXT("on the map, the region changes nothing (the curtains)"), Changed(MapOnly, MapAndFar, 0), 0);
	TestEqual(TEXT("(the flat clouds)"), Changed(MapOnly, MapAndFar, 180), 0);
	TestTrue(TEXT("(and the map was read: its rain draws)"), Changed(Unwritten, MapOnly, 0) > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
