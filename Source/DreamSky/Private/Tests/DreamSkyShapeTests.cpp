// Copyright DreamMoon. All Rights Reserved.

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Texture.h"
#include "GlobalShader.h"
#include "Math/Float16Color.h"
#include "Math/RandomStream.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RenderUtils.h"
#include "RHIGPUReadback.h"
#include "RHIStaticStates.h"
#include "ShaderParameterStruct.h"
#include "TextureResource.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSky::ShapeTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** How far the weather a sample reads may wander from where it stands, each way (cm): DCS_WEATHER_WANDER. */
	constexpr float WanderLimit = 250000.0f;

	/** The clouds' shape at given points (DreamSkyShapeTest.usf). */
	class FShapeCS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FShapeCS);
		SHADER_USE_PARAMETER_STRUCT(FShapeCS, FGlobalShader);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER(FVector4f, Cloud0)
			SHADER_PARAMETER(FVector4f, Cloud1)
			SHADER_PARAMETER(FVector4f, Cloud2)
			SHADER_PARAMETER(FVector4f, CloudLayer)
			SHADER_PARAMETER(FVector4f, MapParams)
			SHADER_PARAMETER(uint32, NumPoints)
			SHADER_PARAMETER_TEXTURE(Texture2D, WeatherMap)
			SHADER_PARAMETER_SAMPLER(SamplerState, WeatherMapSampler)
			SHADER_PARAMETER_TEXTURE(Texture3D, CloudNoise)
			SHADER_PARAMETER_SAMPLER(SamplerState, CloudNoiseSampler)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Points)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, OutShapes)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, OutReads)
		END_SHADER_PARAMETER_STRUCT()

		// (The editor's alone: no game is cooked with it.)
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5) && EnumHasAllFlags(Parameters.Flags, EShaderPermutationFlags::HasEditorOnlyData);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(FShapeCS, "/Plugin/DreamDynamicWorld/Private/DreamSkyShapeTest.usf", "ShapeCS", SF_Compute);

	/**
	 * The weather the clouds stand in: a map as the weather draws it (512 texels over 120 km round the origin; cover,
	 * darkness, precipitation, the region's cover), and the parameters the sky writes (the day's growth whole, the default
	 * style's erosion, a layer at 1.5 km, no wind, every storm grown).
	 */
	struct FShapeScene
	{
		static constexpr int32 MapSize = 512;
		static constexpr float MapExtent = 12000000.0f;

		TArray<FFloat16Color> Map;
		FVector4f Cloud0 = FVector4f(0.15f, 0.0f, 1.0f, 3.0f);
		FVector4f Cloud1 = FVector4f(0.0f, 0.0f, 0.25f, -1.0f);
		FVector4f Cloud2 = FVector4f(1.0f, 0.6f, 0.12f, 0.0f);
		FVector4f CloudLayer = FVector4f(150000.0f, 0.0f, 0.6f, 1.0f);

		/** One weather everywhere. */
		static FShapeScene Even(float Cover, float Darkness)
		{
			FShapeScene Scene;
			Scene.Map.Init(FFloat16Color(FLinearColor(Cover, Darkness, 0.0f, Cover)), MapSize * MapSize);
			Scene.Cloud0.X = Cover;
			Scene.CloudLayer.Y = Darkness;
			return Scene;
		}
	};

	/** What DreamSkyShapeTest.usf gives at a point. */
	struct FSamples
	{
		TArray<FVector4f> Shapes; // solid, signed, density, height
		TArray<FVector4f> Reads;  // how far off the weather was read (cm, x, y); a near sample's solid and signed
	};

	/** The clouds' noise on the GPU, or none: without a renderer, or without the asset. */
	const FTextureResource* CloudNoise()
	{
		if (!FApp::CanEverRender() || GUsingNullRHI)
		{
			return nullptr;
		}
		UTexture* Noise = LoadObject<UTexture>(nullptr, TEXT("/DreamDynamicWorld/Sky/T_DreamCloudNoise.T_DreamCloudNoise"));
		if (!Noise)
		{
			return nullptr;
		}
		Noise->SetForceMipLevelsToBeResident(30.0f);
		Noise->WaitForStreaming();
		FlushRenderingCommands();
		const FTextureResource* Resource = Noise->GetResource();
		return Resource && Resource->TextureRHI ? Resource : nullptr;
	}

	/** Whether the shape can be sampled here; says why not. */
	bool CanSample(FAutomationTestBase& Test)
	{
		if (!FApp::CanEverRender() || GUsingNullRHI)
		{
			Test.AddInfo(TEXT("No RHI: skipped"));
			return false;
		}
		return Test.TestNotNull(TEXT("the clouds' noise"), CloudNoise());
	}

	/** The shape at Points (in the world, cm; z above the layer's base). */
	FSamples Sample(const FShapeScene& Scene, TConstArrayView<FVector4f> Points)
	{
		constexpr int32 Most = 1 << 20;
		FSamples Samples;
		Samples.Shapes.Reserve(Points.Num());
		Samples.Reads.Reserve(Points.Num());
		const FTextureResource* Noise = CloudNoise();
		check(Noise && Scene.Map.Num() == FShapeScene::MapSize * FShapeScene::MapSize);
		for (int32 First = 0; First < Points.Num(); First += Most)
		{
			const TConstArrayView<FVector4f> Batch = Points.Mid(First, FMath::Min(Most, Points.Num() - First));
			ENQUEUE_RENDER_COMMAND(DreamSkyShapeTest)([&Scene, &Samples, Batch, Noise](FRHICommandListImmediate& RHICmdList)
			{
				FRHIGPUBufferReadback Shapes(TEXT("DreamSky.ShapeTest.Shapes"));
				FRHIGPUBufferReadback Reads(TEXT("DreamSky.ShapeTest.Reads"));
				const uint32 Bytes = uint32(Batch.Num()) * sizeof(FVector4f);
				const uint32 Size = uint32(FShapeScene::MapSize);
				FTextureRHIRef Map = RHICmdList.CreateTexture(FRHITextureCreateDesc::Create2D(TEXT("DreamSky.ShapeTest.Map"), FIntPoint(Size, Size), PF_FloatRGBA)
					.SetFlags(ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask));
				RHICmdList.UpdateTexture2D(Map, 0, FUpdateTextureRegion2D(0, 0, 0, 0, Size, Size), Size * sizeof(FFloat16Color),
					reinterpret_cast<const uint8*>(Scene.Map.GetData()));
				{
					FRDGBuilder GraphBuilder(RHICmdList, RDG_EVENT_NAME("DreamSky.ShapeTest"));
					const FRDGBufferDesc Desc = FRDGBufferDesc::CreateStructuredDesc(sizeof(FVector4f), Batch.Num());
					FRDGBufferRef OutShapes = GraphBuilder.CreateBuffer(Desc, TEXT("DreamSky.ShapeTest.OutShapes"));
					FRDGBufferRef OutReads = GraphBuilder.CreateBuffer(Desc, TEXT("DreamSky.ShapeTest.OutReads"));
					auto* P = GraphBuilder.AllocParameters<FShapeCS::FParameters>();
					P->Cloud0 = Scene.Cloud0;
					P->Cloud1 = Scene.Cloud1;
					P->Cloud2 = Scene.Cloud2;
					P->CloudLayer = Scene.CloudLayer;
					P->MapParams = FVector4f(0.0f, 0.0f, 1.0f / FShapeScene::MapExtent, 1.0f);
					P->NumPoints = uint32(Batch.Num());
					P->WeatherMap = Map;
					P->WeatherMapSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
					P->CloudNoise = Noise->TextureRHI;
					P->CloudNoiseSampler = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap, AM_Wrap>::GetRHI();
					P->Points = GraphBuilder.CreateSRV(CreateStructuredBuffer(GraphBuilder, TEXT("DreamSky.ShapeTest.Points"), sizeof(FVector4f),
						Batch.Num(), Batch.GetData(), Bytes));
					P->OutShapes = GraphBuilder.CreateUAV(OutShapes);
					P->OutReads = GraphBuilder.CreateUAV(OutReads);
					FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("ShapeTest %d", Batch.Num()),
						TShaderMapRef<FShapeCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), P, FIntVector(FMath::DivideAndRoundUp(Batch.Num(), 64), 1, 1));
					AddEnqueueCopyPass(GraphBuilder, &Shapes, OutShapes, Bytes);
					AddEnqueueCopyPass(GraphBuilder, &Reads, OutReads, Bytes);
					GraphBuilder.Execute();
				}
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				if (const FVector4f* Data = static_cast<const FVector4f*>(Shapes.Lock(Bytes)))
				{
					Samples.Shapes.Append(Data, Batch.Num());
					Shapes.Unlock();
				}
				if (const FVector4f* Data = static_cast<const FVector4f*>(Reads.Lock(Bytes)))
				{
					Samples.Reads.Append(Data, Batch.Num());
					Reads.Unlock();
				}
			});
			FlushRenderingCommands();
		}
		return Samples;
	}

	/** Points all over a square of Half cm about the origin and up through the layer, the same every time. */
	TArray<FVector4f> Scattered(int32 Num, float Half)
	{
		FRandomStream Random(20261130);
		TArray<FVector4f> Points;
		Points.Reserve(Num);
		for (int32 i = 0; i < Num; ++i)
		{
			const float X = Random.FRandRange(-Half, Half), Y = Random.FRandRange(-Half, Half);
			Points.Emplace(X, Y, Random.FRandRange(1000.0f, 399000.0f), 0.0f);
		}
		return Points;
	}

	/** How two sets of samples of the same points differ. */
	struct FDifference
	{
		float Largest = 0.0f;   // of the solid, the signed shape, the density and the height
		int32 NotBitwise = 0;   // points that are not the same to the bit
		int32 Crossed = 0;      // points that are cloud in one and clear in the other
		int32 Num = 0;

		FDifference(const FSamples& A, const FSamples& B)
			: Num(A.Shapes.Num() == B.Shapes.Num() ? A.Shapes.Num() : 0)
		{
			for (int32 i = 0; i < Num; ++i)
			{
				const FVector4f& X = A.Shapes[i];
				const FVector4f& Y = B.Shapes[i];
				for (int32 Axis = 0; Axis < 4; ++Axis)
				{
					Largest = FMath::Max(Largest, FMath::Abs(X[Axis] - Y[Axis]));
				}
				NotBitwise += FMemory::Memcmp(&X, &Y, sizeof(FVector4f)) != 0 ? 1 : 0;
				Crossed += (X.X > 0.0f) != (Y.X > 0.0f) ? 1 : 0;
			}
		}
		bool IsNone() const { return Num > 0 && Largest <= 1.0e-5f && Crossed == 0; }
		FString ToString() const
		{
			return FString::Printf(TEXT("%d points, the largest difference %g, %d not bitwise the same, %d cloud in one only"), Num, Largest, NotBitwise, Crossed);
		}
	};
}

// The field sampled on the GPU: the same twice, finely enough to tell a cover a thousandth off, a near sample the same as
// the full one it takes for its anchor, the weather read no further off than the storms' search allows for.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeSampleTest, "DreamSky.Shape.Sample", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeSampleTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	const TArray<FVector4f> Points = Scattered(1 << 18, 4000000.0f);
	for (const FVector2f& Weather : { FVector2f(0.15f, 0.0f), FVector2f(0.55f, 0.0f), FVector2f(0.9f, 0.25f), FVector2f(1.0f, 0.85f) })
	{
		const FString Name = FString::Printf(TEXT("cover %.2f, darkness %.2f"), Weather.X, Weather.Y);
		const FSamples First = Sample(FShapeScene::Even(Weather.X, Weather.Y), Points);
		if (!TestEqual(Name + TEXT(": every point sampled"), First.Shapes.Num(), Points.Num()) || !TestEqual(Name + TEXT(": and read"), First.Reads.Num(), Points.Num()))
		{
			return false;
		}
		int32 Cloud = 0, Apart = 0;
		float Off = 0.0f;
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			Cloud += First.Shapes[i].X > 0.0f ? 1 : 0;
			Apart += FMath::Abs(First.Shapes[i].X - First.Reads[i].Z) > 1.0e-5f || FMath::Abs(First.Shapes[i].Y - First.Reads[i].W) > 1.0e-5f ? 1 : 0;
			Off = FMath::Max3(Off, FMath::Abs(First.Reads[i].X), FMath::Abs(First.Reads[i].Y));
		}
		TestTrue(FString::Printf(TEXT("%s: some of it cloud, some clear (%d of %d)"), *Name, Cloud, Points.Num()), Cloud > 100 && Cloud < Points.Num() - 100);
		// (Where no storm stands: a near sample's search for one is the anchor's.)
		if (Weather.Y < 0.5f)
		{
			TestEqual(Name + TEXT(": near samples that are not the full sample they take for their anchor"), Apart, 0);
		}
		TestTrue(FString::Printf(TEXT("%s: the weather read within the limit (%.0f cm off at most)"), *Name, Off), Off <= WanderLimit);
		const FDifference Again(First, Sample(FShapeScene::Even(Weather.X, Weather.Y), Points));
		TestTrue(Name + TEXT(": the same again, to the bit -- ") + Again.ToString(), Again.Num > 0 && Again.NotBitwise == 0);
		const FDifference More(First, Sample(FShapeScene::Even(Weather.X - 0.001f, Weather.Y), Points));
		TestTrue(Name + TEXT(": a cover 0.001 less is told -- ") + More.ToString(), More.Num > 0 && !More.IsNone());
		AddInfo(FString::Printf(TEXT("%s: %d of %d cloud; a cover 0.001 less: %s"), *Name, Cloud, Points.Num(), *More.ToString()));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
