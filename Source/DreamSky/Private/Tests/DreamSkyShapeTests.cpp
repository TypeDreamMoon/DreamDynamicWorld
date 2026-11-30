// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamWorldParameters.h"
#include "DreamWorldSettings.h"
#include "DreamWorldSubsystem.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "GlobalShader.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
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

		/** A clear sky west of x = 0 closing to an overcast (a sheet of its own) within Width cm east of it. */
		static FShapeScene Closing(float Width)
		{
			FShapeScene Scene = Even(0.15f, 0.0f);
			for (int32 I = 0; I < Scene.Map.Num(); ++I)
			{
				const float X = ((I % MapSize + 0.5f) / MapSize - 0.5f) * MapExtent;
				const float Cover = FMath::Lerp(0.15f, 1.0f, FMath::SmoothStep(0.0f, Width, X));
				Scene.Map[I] = FFloat16Color(FLinearColor(Cover, 0.0f, 0.0f, Cover));
			}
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

// Where the weather is read for the clouds never folds back over itself, however far it wanders and whatever the clouds'
// scale, and strays no further than it may; under one weather everywhere it makes no difference; a value that was never
// written is read as the default.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeReadTest, "DreamSky.Shape.Read", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeReadTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	// How the read moves with the place: at each point over 400 km, from four reads 60 m round it. Where the determinant
	// of that is below 0 it runs backwards.
	constexpr int32 Num = 16384;
	constexpr float Round = 6000.0f;
	const float Heights[] = { 5000.0f, 50000.0f, 100000.0f, 200000.0f, 390000.0f };
	FRandomStream Random(4711);
	TArray<FVector4f> Points;
	Points.Reserve(Num * 4 * UE_ARRAY_COUNT(Heights));
	for (const float Z : Heights)
	{
		for (int32 i = 0; i < Num; ++i)
		{
			const float X = Random.FRandRange(-2.0e7f, 2.0e7f), Y = Random.FRandRange(-2.0e7f, 2.0e7f);
			Points.Emplace(X + Round, Y, Z, 0.0f);
			Points.Emplace(X - Round, Y, Z, 0.0f);
			Points.Emplace(X, Y + Round, Z, 0.0f);
			Points.Emplace(X, Y - Round, Z, 0.0f);
		}
	}
	for (const float Most : { 25000.0f, 50000.0f, 100000.0f, 150000.0f, 250000.0f })
	{
		for (const float Scale : { 0.5f, 1.0f, 2.0f })
		{
			const FString Name = FString::Printf(TEXT("%.2f km at most, scale %.1f"), Most * 1.0e-5f, Scale);
			FShapeScene Scene = FShapeScene::Even(0.15f, 0.0f);
			Scene.Cloud0.Y = Most;
			Scene.Cloud0.Z = Scale;
			const FSamples Samples = Sample(Scene, Points);
			if (!TestEqual(Name + TEXT(": every point read"), Samples.Reads.Num(), Points.Num()))
			{
				return false;
			}
			double Off = 0.0;
			float Furthest = 0.0f;
			for (int32 h = 0; h < UE_ARRAY_COUNT(Heights); ++h)
			{
				int32 Folded = 0;
				for (int32 i = h * Num; i < (h + 1) * Num; ++i)
				{
					const FVector4f* P = &Points[i * 4];
					const FVector4f* Read = &Samples.Reads[i * 4];
					const float DX = P[0].X - P[1].X, DY = P[2].Y - P[3].Y;
					const float XX = 1.0f + (Read[0].X - Read[1].X) / DX, YX = (Read[0].Y - Read[1].Y) / DX;
					const float XY = (Read[2].X - Read[3].X) / DY, YY = 1.0f + (Read[2].Y - Read[3].Y) / DY;
					Folded += XX * YY - XY * YX < 0.0f ? 1 : 0;
					Off += FVector2f(Read[0].X, Read[0].Y).Size();
					Furthest = FMath::Max3(Furthest, FMath::Abs(Read[0].X), FMath::Abs(Read[0].Y));
				}
				TestTrue(FString::Printf(TEXT("%s, %.0f m up: at most 0.1%% of it folds (%.3f%%)"), *Name, Heights[h] * 0.01f, 100.0 * Folded / Num), Folded * 1000 <= Num);
			}
			Off /= double(Num * UE_ARRAY_COUNT(Heights));
			TestTrue(FString::Printf(TEXT("%s: no further off than that (%.0f cm), nor than the limit"), *Name, Furthest), Furthest <= FMath::Min(Most, WanderLimit));
			TestTrue(FString::Printf(TEXT("%s: it does wander (%.0f cm on average)"), *Name, Off), Off > 0.2 * Most);
			if (Most == 100000.0f)
			{
				TestTrue(FString::Printf(TEXT("%s: by default 0.6 km on average at most (%.3f km)"), *Name, Off * 1.0e-5), Off <= 60000.0);
			}
		}
	}

	// Under one weather everywhere where it is read cannot matter.
	const TArray<FVector4f> Field = Scattered(1 << 17, 4000000.0f);
	for (const float Cover : { 0.15f, 0.45f, 0.55f, 0.9f })
	{
		for (const float Darkness : { 0.0f, 0.25f, 0.85f })
		{
			FShapeScene Scene = FShapeScene::Even(Cover, Darkness);
			const FSamples Still = Sample(Scene, Field);
			for (const float Most : { 100000.0f, 250000.0f })
			{
				Scene.Cloud0.Y = Most;
				const FDifference Moved(Still, Sample(Scene, Field));
				TestTrue(FString::Printf(TEXT("cover %.2f, darkness %.2f: the same read %.1f km off -- %s"), Cover, Darkness, Most * 1.0e-5f, *Moved.ToString()), Moved.IsNone());
			}
		}
	}

	// A value no sky ever wrote (0.08, what the collection was made with before) is the default; 0 is none at all.
	{
		FShapeScene Scene = FShapeScene::Closing(150000.0f);
		TArray<FVector4f> Edge = Scattered(1 << 17, 400000.0f);
		Scene.Cloud0.Y = 100000.0f;
		const FSamples Default = Sample(Scene, Edge);
		Scene.Cloud0.Y = 0.08f;
		const FDifference Old(Default, Sample(Scene, Edge));
		TestTrue(TEXT("0.08 cm is read as the default -- ") + Old.ToString(), Old.Num > 0 && Old.NotBitwise == 0);
		Scene.Cloud0.Y = 0.0f;
		const FSamples None = Sample(Scene, Edge);
		const FDifference Still(Default, None);
		TestTrue(TEXT("no wandering is not the default -- ") + Still.ToString(), Still.Num > 0 && Still.Crossed > 100);
		int32 Moved = 0;
		for (const FVector4f& Read : None.Reads)
		{
			Moved += Read.X != 0.0f || Read.Y != 0.0f ? 1 : 0;
		}
		TestEqual(TEXT("no wandering reads the weather where it stands"), Moved, 0);
	}
	return true;
}

// What the sky writes for the shape: the style's values, held to their ranges, and never one that reads as not written.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeValuesTest, "DreamSky.Shape.Values", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeValuesTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::Names;
	const UDreamSkyStyle* Default = GetDefault<UDreamSkyStyle>();
	const TArray<FDreamWorldParameterDesc> All = FDreamWorldParameters::GetAll();
	const FDreamWorldParameterDesc* Cloud0 = All.FindByPredicate([](const FDreamWorldParameterDesc& Desc) { return Desc.Name == MPC_Cloud0; });
	if (TestNotNull(TEXT("the parameter's registration"), Cloud0))
	{
		TestEqual(TEXT("registered as the default style writes it"), float(Cloud0->Default.G), Default->CloudEdgeWander * 100000.0f);
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("a world"), World))
	{
		return false;
	}
	UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
	const UMaterialParameterCollection* Collection = Cast<UMaterialParameterCollection>(UDreamWorldSettings::Get()->ParameterCollection.TryLoad());
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADreamSky* Sky = World->SpawnActor<ADreamSky>(Params);
	if (TestNotNull(TEXT("the clock"), Clock) && TestNotNull(TEXT("the sky"), Sky) && TestNotNull(TEXT("the collection"), Collection))
	{
		auto Written = [&](FName Name, float& Out)
		{
			FLinearColor Value = FLinearColor::Transparent;
			Clock->Tick(0.0f);
			const UMaterialParameterCollectionInstance* Instance = World->GetParameterCollectionInstance(Collection);
			const bool bFound = Instance && Instance->GetVectorParameterValue(Name, Value);
			Out = Value.G;
			return bFound;
		};
		const TPair<float, float> Wanders[] = { { 1.0f, 100000.0f }, { 2.5f, 250000.0f }, { 9.0f, 250000.0f }, { 0.01f, 1000.0f }, { 0.009f, 0.0f }, { 0.0f, 0.0f }, { -1.0f, 0.0f } };
		for (const TPair<float, float>& Wander : Wanders)
		{
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudEdgeWander = Wander.Key;
			Sky->Style = Style;
			float Value = -1.0f;
			TestTrue(TEXT("the value is written"), Written(MPC_Cloud0, Value));
			TestNearlyEqual(*FString::Printf(TEXT("%.3f km is written as centimetres"), Wander.Key), Value, Wander.Value, 1.0f);
			TestTrue(TEXT("and is 0 or at least 10 m"), Value == 0.0f || Value >= 1000.0f);
		}
	}
	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
