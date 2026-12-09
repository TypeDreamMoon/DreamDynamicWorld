// Copyright DreamMoon. All Rights Reserved.

#include "DreamSky.h"
#include "DreamSkyCloudRenderer.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamWorldParameters.h"
#include "DreamWorldSettings.h"
#include "DreamWorldSubsystem.h"
#include "DreamWorldTestVariables.h"

#include "Async/ParallelFor.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "Interfaces/IPluginManager.h"
#include "GlobalShader.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Math/Float16Color.h"
#include "Math/RandomStream.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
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
			SHADER_PARAMETER(FVector4f, CloudShape)
			SHADER_PARAMETER(FVector4f, CloudLayer)
			SHADER_PARAMETER(FVector4f, MapParams)
			SHADER_PARAMETER(FVector4f, WeatherFar)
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

	/** The cloud types' tops and the types that reach them (DreamSkyShapeTest.usf's TypeCS). */
	class FShapeTypeCS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FShapeTypeCS);
		SHADER_USE_PARAMETER_STRUCT(FShapeTypeCS, FGlobalShader);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER(uint32, NumPoints)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, OutTypes)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return FShapeCS::ShouldCompilePermutation(Parameters);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(FShapeTypeCS, "/Plugin/DreamDynamicWorld/Private/DreamSkyShapeTest.usf", "TypeCS", SF_Compute);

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
		FVector4f Cloud2 = FVector4f(1.0f, 0.6f, 0.12f, 2.0f);
		FVector4f CloudShape = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
		FVector4f CloudLayer = FVector4f(150000.0f, 0.0f, 0.6f, 1.0f);
		/** The weather off the map (DDW_WeatherFar): unwritten, the view's own there. */
		FVector4f WeatherFar = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);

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
					P->CloudShape = Scene.CloudShape;
					P->CloudLayer = Scene.CloudLayer;
					P->MapParams = FVector4f(0.0f, 0.0f, 1.0f / FShapeScene::MapExtent, 1.0f);
					P->WeatherFar = Scene.WeatherFar;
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

	/**
	 * A cloud painting over a clear sky, as UDreamCloudPainting keeps one (256 texels over 40 km, 8 bits each: its cover, how
	 * far it pulls, how convective it is) and as DreamWeatherMap.usf draws it into the map.
	 */
	struct FPainting
	{
		static constexpr int32 N = 256;
		static constexpr double Size = 4000000.0;
		TArray<uint8> Cover, Amount, Kind;

		FPainting()
		{
			for (TArray<uint8>* Channel : { &Cover, &Amount, &Kind })
			{
				Channel->Init(0, N * N);
			}
		}

		static uint8 ToByte(float Value) { return uint8(FMath::Clamp(FMath::RoundToInt(Value * 255.0f), 0, 255)); }

		/** UDreamCloudPainting::PaintAt with a cover of 1. */
		void PaintAt(const FVector2D& UV, double Radius, float Strength, bool bConvective)
		{
			for (int32 I = 0; I < N * N; ++I)
			{
				const double D = FVector2D::Distance(FVector2D((I % N + 0.5) / N, (I / N + 0.5) / N), UV) / Radius;
				if (D >= 1.0)
				{
					continue;
				}
				const float W = Strength * float(FMath::Square(1.0 - D * D));
				const float A = Amount[I] / 255.0f, C = Cover[I] / 255.0f;
				const float NewA = W + A * (1.0f - W);
				Cover[I] = ToByte(NewA > 1.0e-4f ? (W + C * A * (1.0f - W)) / NewA : C);
				Amount[I] = ToByte(NewA);
				Kind[I] = ToByte(FMath::Lerp(Kind[I] / 255.0f, bConvective ? 1.0f : 0.0f, W));
			}
		}

		/** The bank the showcase is painted with. */
		void PaintBank()
		{
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				for (int32 i = 0; i <= 60; ++i)
				{
					const double T = i / 60.0;
					PaintAt(FVector2D(0.8 + 0.035 * FMath::Sin(T * 9.0 + Pass) + 0.012 * Pass, FMath::Lerp(0.16, 0.84, T)), 0.065 - 0.012 * Pass, 0.45f, false);
				}
			}
		}

		/** And its three heaps. */
		void PaintHeaps(bool bConvective)
		{
			for (const FVector2D& UV : { FVector2D(0.7, 0.3), FVector2D(0.68, 0.55), FVector2D(0.72, 0.74) })
			{
				PaintAt(UV, 0.03, 0.8f, bConvective);
			}
		}

		/** (cover, how far it pulls, how convective it is) at a place, bilinear; nothing off the painting. */
		FVector3f At(const FVector2D& P) const
		{
			const FVector2D UV = P / Size + FVector2D(0.5, 0.5);
			FVector3f Out = FVector3f::ZeroVector;
			if (UV.X < 0.0 || UV.X > 1.0 || UV.Y < 0.0 || UV.Y > 1.0)
			{
				return Out;
			}
			const double X = UV.X * N - 0.5, Y = UV.Y * N - 0.5;
			const int32 X0 = FMath::FloorToInt(X), Y0 = FMath::FloorToInt(Y);
			const float FX = float(X - X0), FY = float(Y - Y0);
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const bool bRight = (Corner & 1) != 0, bDown = (Corner & 2) != 0;
				const int32 K = FMath::Clamp(Y0 + (bDown ? 1 : 0), 0, N - 1) * N + FMath::Clamp(X0 + (bRight ? 1 : 0), 0, N - 1);
				Out += FVector3f(Cover[K], Amount[K], Kind[K]) * ((bRight ? FX : 1.0f - FX) * (bDown ? FY : 1.0f - FY) / 255.0f);
			}
			return Out;
		}
	};

	/**
	 * The weather map of the pale weather whose cover Under gives at a place, a painting over it. The region's cover as
	 * the map's pass takes it (DWX_RegionalCover: the mean of the point and its ring, no less than the ring's third
	 * highest), or, with bMeanRegion, the mean alone as it was before.
	 */
	FShapeScene DrawMap(TFunctionRef<float(const FVector2D&)> Under, const FPainting& Painting, bool bMeanRegion = false)
	{
		FShapeScene Scene = FShapeScene::Even(0.15f, 0.0f);
		auto CoverAt = [&](const FVector2D& P)
		{
			const FVector3f Paint = Painting.At(P);
			return FMath::Lerp(Under(P), Paint.X, Paint.Y);
		};
		ParallelFor(Scene.Map.Num(), [&](int32 I)
		{
			const FVector2D P = (FVector2D(I % FShapeScene::MapSize + 0.5, I / FShapeScene::MapSize + 0.5) / FShapeScene::MapSize - FVector2D(0.5, 0.5))
				* FShapeScene::MapExtent;
			const float Cover = CoverAt(P);
			float Sum = Cover;
			float Top[3] = { 0.0f, 0.0f, 0.0f };
			for (int32 i = 0; i < 8; ++i)
			{
				const double Angle = UE_TWO_PI * (i + 0.5) / 8.0;
				const float Ring = CoverAt(P + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 800000.0);
				Sum += Ring;
				Top[2] = FMath::Max(Top[2], FMath::Min(Top[1], Ring));
				Top[1] = FMath::Max(Top[1], FMath::Min(Top[0], Ring));
				Top[0] = FMath::Max(Top[0], Ring);
			}
			const float Mean = Sum / 9.0f;
			const FVector3f Paint = Painting.At(P);
			const float Region = FMath::Lerp(bMeanRegion ? Mean : FMath::Max(Mean, Top[2]), Cover, Paint.Y * (1.0f - Paint.Z));
			Scene.Map[I] = FFloat16Color(FLinearColor(Cover, 0.0f, 0.0f, Region));
		});
		return Scene;
	}

	/** A clear sky with a painting over it. */
	FShapeScene DrawPainting(const FPainting& Painting)
	{
		return DrawMap([](const FVector2D&) { return 0.15f; }, Painting);
	}

	/** The columns of cloud over the bank, 100 m apart, 40 samples up each: their tops (cm above the base; 0 where none). */
	struct FColumns
	{
		static constexpr int32 NX = 180;
		static constexpr int32 NY = 380;
		static constexpr int32 NZ = 40;
		TArray<float> Top;

		static FVector2f At(int32 I) { return FVector2f(200000.0f + (I % NX + 0.5f) * 10000.0f, -1900000.0f + (I / NX + 0.5f) * 10000.0f); }

		explicit FColumns(const FShapeScene& Scene)
		{
			TArray<FVector4f> Points;
			Points.Reserve(NX * NY * NZ);
			for (int32 I = 0; I < NX * NY * NZ; ++I)
			{
				const FVector2f P = At(I / NZ);
				Points.Emplace(P.X, P.Y, (I % NZ + 0.5f) * (400000.0f / NZ), 0.0f);
			}
			const FSamples Samples = Sample(Scene, Points);
			Top.Init(0.0f, NX * NY);
			for (int32 I = 0; I < Samples.Shapes.Num(); ++I)
			{
				// (The level the toon surface is drawn at, and up from the bottom: the last one is the top.)
				if (Samples.Shapes[I].X >= 0.06f)
				{
					Top[I / NZ] = Points[I].Z;
				}
			}
		}
	};

	/** The map's cover at each column. */
	TArray<float> ColumnCovers(const FShapeScene& Scene)
	{
		TArray<float> Covers;
		for (int32 I = 0; I < FColumns::NX * FColumns::NY; ++I)
		{
			const FVector2f T = (FColumns::At(I) / FShapeScene::MapExtent + FVector2f(0.5f, 0.5f)) * float(FShapeScene::MapSize) - FVector2f(0.5f, 0.5f);
			const FIntPoint From(FMath::FloorToInt(T.X), FMath::FloorToInt(T.Y));
			const FVector2f Part = T - FVector2f(From);
			float& Cover = Covers.Add_GetRef(0.0f);
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const bool bRight = (Corner & 1) != 0, bDown = (Corner & 2) != 0;
				Cover += Scene.Map[(From.Y + (bDown ? 1 : 0)) * FShapeScene::MapSize + From.X + (bRight ? 1 : 0)].R.GetFloat()
					* (bRight ? Part.X : 1.0f - Part.X) * (bDown ? Part.Y : 1.0f - Part.Y);
			}
		}
		return Covers;
	}

	/** How far each column is from where the covers cross 0.5 (cm). */
	TArray<float> EdgeDistances(const TArray<float>& Covers)
	{
		TArray<FIntPoint> Edge;
		for (int32 I = 0; I < Covers.Num(); ++I)
		{
			const FIntPoint P(I % FColumns::NX, I / FColumns::NX);
			if (P.X + 1 < FColumns::NX && P.Y + 1 < FColumns::NY
				&& ((Covers[I] >= 0.5f) != (Covers[I + 1] >= 0.5f) || (Covers[I] >= 0.5f) != (Covers[I + FColumns::NX] >= 0.5f)))
			{
				Edge.Add(P);
			}
		}
		TArray<float> Distances;
		Distances.Init(0.0f, Covers.Num());
		ParallelFor(Covers.Num(), [&](int32 I)
		{
			int32 Nearest = MAX_int32;
			for (const FIntPoint& E : Edge)
			{
				Nearest = FMath::Min(Nearest, FMath::Square(E.X - I % FColumns::NX) + FMath::Square(E.Y - I / FColumns::NX));
			}
			Distances[I] = FMath::Sqrt(float(Nearest)) * 10000.0f;
		});
		return Distances;
	}

	/** The pieces the columns of cloud fall into (joined at their corners too). */
	TArray<TArray<int32>> Pieces(const FColumns& Columns)
	{
		TArray<TArray<int32>> All;
		TBitArray<> Seen(false, Columns.Top.Num());
		for (int32 First = 0; First < Columns.Top.Num(); ++First)
		{
			if (Seen[First] || Columns.Top[First] <= 0.0f)
			{
				continue;
			}
			TArray<int32>& Piece = All.AddDefaulted_GetRef();
			Piece.Add(First);
			Seen[First] = true;
			for (int32 k = 0; k < Piece.Num(); ++k)
			{
				const int32 X = Piece[k] % FColumns::NX, Y = Piece[k] / FColumns::NX;
				for (int32 NextY = FMath::Max(0, Y - 1); NextY <= FMath::Min(FColumns::NY - 1, Y + 1); ++NextY)
				{
					for (int32 NextX = FMath::Max(0, X - 1); NextX <= FMath::Min(FColumns::NX - 1, X + 1); ++NextX)
					{
						const int32 Next = NextY * FColumns::NX + NextX;
						if (!Seen[Next] && Columns.Top[Next] > 0.0f)
						{
							Seen[Next] = true;
							Piece.Add(Next);
						}
					}
				}
			}
		}
		return All;
	}

	/** The value 95% of them are under. */
	float Percentile95(TArray<float>& Values)
	{
		Values.Sort();
		return Values.Num() > 0 ? Values[FMath::Min(FMath::FloorToInt(0.95f * Values.Num()), Values.Num() - 1)] : 0.0f;
	}

	/** The formation's phases the painted edges are looked at in. */
	constexpr float Phases[] = { 0.05f, 0.25f, 0.45f, 0.65f, 0.85f };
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

// The cloud type that reaches a height is the inverse of the height a type reaches, whatever the constants are, and a
// sheet's edge is kept at the type whose highest cumulus are as high as the deck's highest cells.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeTypeTest, "DreamSky.Shape.Type", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeTypeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	constexpr int32 Num = 4096;
	TArray<FVector4f> Types;
	ENQUEUE_RENDER_COMMAND(DreamSkyShapeTypes)([&Types](FRHICommandListImmediate& RHICmdList)
	{
		constexpr uint32 Bytes = Num * sizeof(FVector4f);
		FRHIGPUBufferReadback Readback(TEXT("DreamSky.ShapeTest.Types"));
		{
			FRDGBuilder GraphBuilder(RHICmdList, RDG_EVENT_NAME("DreamSky.ShapeTypes"));
			FRDGBufferRef OutTypes = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FVector4f), Num), TEXT("DreamSky.ShapeTest.OutTypes"));
			auto* P = GraphBuilder.AllocParameters<FShapeTypeCS::FParameters>();
			P->NumPoints = Num;
			P->OutTypes = GraphBuilder.CreateUAV(OutTypes);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("ShapeTypes"), TShaderMapRef<FShapeTypeCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), P,
				FIntVector(Num / 64, 1, 1));
			AddEnqueueCopyPass(GraphBuilder, &Readback, OutTypes, Bytes);
			GraphBuilder.Execute();
		}
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		if (const FVector4f* Data = static_cast<const FVector4f*>(Readback.Lock(Bytes)))
		{
			Types.Append(Data, Num);
			Readback.Unlock();
		}
	});
	FlushRenderingCommands();
	if (!TestEqual(TEXT("every type read"), Types.Num(), Num))
	{
		return false;
	}
	float Off = 0.0f;
	int32 Falling = 0;
	for (int32 i = 0; i < Num; ++i)
	{
		Off = FMath::Max(Off, FMath::Abs(Types[i].Z - Types[i].X));
		Falling += i > 0 && !(Types[i].Y >= Types[i - 1].Y) ? 1 : 0;
	}
	// (0.001 of the layer is 4 m.)
	TestTrue(FString::Printf(TEXT("a type reaches the top it was asked for, from %.3f to %.3f (off by %g at most)"), Types[0].X, Types.Last().X, Off),
		Off < 0.001f && Types.Last().X - Types[0].X > 0.5f);
	TestEqual(TEXT("types that fall as the top climbs"), Falling, 0);
	TestNearlyEqual(TEXT("the highest cumulus of a sheet's edge are as high as the sheet's highest cells"), Types[0].W, 0.0f, 0.001f);
	return true;
}

// A pale sheet's steep edge is kept as low as the sheet, however the bank is painted, with no more scraps off it than the
// painting leaves; what is written for how far (Cloud2.w) is read as it says; and no other weather is touched by it: not
// an even one, a darker sheet's edge nor a shower.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeEdgeTest, "DreamSky.Shape.Edge", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeEdgeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	auto With = [](FShapeScene Scene, float Written, float Phase)
	{
		Scene.Cloud0.Y = 100000.0f;
		Scene.Cloud1.Z = Phase;
		Scene.Cloud2.W = Written;
		return Scene;
	};
	FPainting Bank;
	Bank.PaintBank();
	const FShapeScene BankScene = DrawPainting(Bank);

	// Its rim no higher than its middle, the clouds it would have unpainted aside; without this (1) a wall, which the
	// measure must see.
	{
		const TArray<float> Covers = ColumnCovers(BankScene);
		const TArray<float> Distances = EdgeDistances(Covers);
		for (const float Written : { 2.0f, 1.0f })
		{
			TArray<float> Rim, Middle;
			for (const float Phase : Phases)
			{
				const FColumns On(With(BankScene, Written, Phase));
				const FColumns Bare(With(FShapeScene::Even(0.15f, 0.0f), Written, Phase));
				for (int32 I = 0; I < On.Top.Num(); ++I)
				{
					if (On.Top[I] > 0.0f && Bare.Top[I] <= 0.0f)
					{
						if (Covers[I] >= 0.95f)
						{
							Middle.Add(On.Top[I]);
						}
						else if (Distances[I] <= 150000.0f)
						{
							Rim.Add(On.Top[I]);
						}
					}
				}
			}
			const float RimTop = Percentile95(Rim), MiddleTop = Percentile95(Middle);
			const FString What = FString::Printf(TEXT("a bank's rim (%.0f m, %d columns) against its middle (%.0f m, %d columns), %.0f written"),
				RimTop * 0.01f, Rim.Num(), MiddleTop * 0.01f, Middle.Num(), Written);
			TestTrue(What + TEXT(": both there"), Rim.Num() > 1000 && Middle.Num() > 1000);
			TestTrue(What + (Written > 1.0f ? TEXT(": no more than 1.2 times as high") : TEXT(": a wall")), (RimTop <= 1.2f * MiddleTop) == (Written > 1.0f));
			AddInfo(What);
		}
	}

	// Painted as the showcase is, its heaps as they are painted there and convective: few scraps, the painting not
	// erased. (A scrap is a piece of cloud under 1 km2 within 3 km of the painting's edge, mostly where no cloud would
	// stand unpainted. The limits are a quarter of the scraps there were when the weather was read folded over itself, 150
	// and 140, and their area, in km2, is a tenth more than where the weather is read where it stands, 4.56 and 4.89.)
	for (const bool bConvective : { false, true })
	{
		const TCHAR* Heaps = bConvective ? TEXT("heaps painted convective") : TEXT("heaps as painted");
		FPainting Painting = Bank;
		Painting.PaintHeaps(bConvective);
		const FShapeScene Painted = DrawPainting(Painting);
		const TArray<float> Covers = ColumnCovers(Painted);
		const TArray<float> Distances = EdgeDistances(Covers);
		int32 Scraps = 0, ScrapColumns = 0, Full = 0, FullCloud = 0;
		for (const float Phase : Phases)
		{
			const FColumns On(With(Painted, 2.0f, Phase));
			const FColumns Bare(With(FShapeScene::Even(0.15f, 0.0f), 2.0f, Phase));
			for (const TArray<int32>& Piece : Pieces(On))
			{
				int32 Unpainted = 0;
				bool bNear = false;
				for (const int32 I : Piece)
				{
					Unpainted += Bare.Top[I] > 0.0f ? 1 : 0;
					bNear |= Distances[I] <= 300000.0f;
				}
				if (Piece.Num() < 100 && bNear && Unpainted * 2 < Piece.Num())
				{
					++Scraps;
					ScrapColumns += Piece.Num();
				}
			}
			for (int32 I = 0; I < On.Top.Num(); ++I)
			{
				Full += Covers[I] >= 0.9f ? 1 : 0;
				FullCloud += Covers[I] >= 0.9f && On.Top[I] > 0.0f ? 1 : 0;
			}
		}
		const float Area = ScrapColumns * 0.01f;
		const float Cloudy = 100.0f * FullCloud / FMath::Max(Full, 1);
		AddInfo(FString::Printf(TEXT("%s: %d scraps of %.2f km2 in all; %.2f%% of what is painted 0.9 and over is cloud"), Heaps, Scraps, Area, Cloudy));
		TestTrue(FString::Printf(TEXT("%s: few scraps (%d)"), Heaps, Scraps), Scraps <= (bConvective ? 35 : 37));
		TestTrue(FString::Printf(TEXT("%s: and small ones (%.2f km2 in all)"), Heaps, Area), Area <= (bConvective ? 5.38f : 5.02f));
		TestTrue(FString::Printf(TEXT("%s: the painting is not erased (%.2f%% of %d columns cloud)"), Heaps, Cloudy, Full), Full > 1000 && Cloudy >= 95.0f);
	}

	// What is written, read: 1 none of it, 2 all of it; 0 and 0.55 (what the collection was made with before) all of it too.
	{
		TArray<FVector4f> Field = Scattered(1 << 19, 1900000.0f);
		const FSamples All = Sample(With(BankScene, 2.0f, 0.25f), Field);
		for (const float Written : { 0.0f, 0.55f, 3.0f })
		{
			const FDifference Same(All, Sample(With(BankScene, Written, 0.25f), Field));
			TestTrue(FString::Printf(TEXT("%.2f is read as 2 -- %s"), Written, *Same.ToString()), Same.Num > 0 && Same.NotBitwise == 0);
		}
		const FSamples None = Sample(With(BankScene, 1.0f, 0.25f), Field);
		const FDifference Some(None, All);
		TestTrue(TEXT("1 is none of it -- ") + Some.ToString(), Some.Num > 0 && Some.Crossed > 100);
		const FDifference Half(None, Sample(With(BankScene, 1.5f, 0.25f), Field));
		TestTrue(TEXT("1.5 is some of it -- ") + Half.ToString(), Half.NotBitwise > 0 && Half.Crossed < Some.Crossed);
	}

	// Where it must not matter it does not, to the bit: an even weather, the edge of a darker sheet, a shower in a clear
	// sky (a pale zone 2.5 km in radius, blended over 3 km more, whose towers must stand).
	{
		const TArray<FVector4f> Field = Scattered(1 << 18, 4000000.0f);
		const TArray<FVector4f> Near = Scattered(1 << 20, 800000.0f);
		auto Untouched = [&](const FString& Name, const FShapeScene& Scene, const TArray<FVector4f>& Points, float Phase)
		{
			const FDifference D(Sample(With(Scene, 1.0f, Phase), Points), Sample(With(Scene, 2.0f, Phase), Points));
			TestTrue(Name + TEXT(" is not touched -- ") + D.ToString(), D.Num > 0 && D.NotBitwise == 0);
		};
		for (const float Cover : { 0.15f, 0.45f, 0.55f, 0.9f })
		{
			for (const float Darkness : { 0.0f, 0.25f, 0.85f })
			{
				Untouched(FString::Printf(TEXT("an even cover of %.2f, darkness %.2f"), Cover, Darkness), FShapeScene::Even(Cover, Darkness), Field, 0.25f);
			}
		}
		for (const float Darkness : { 0.28f, 0.5f, 0.85f })
		{
			FShapeScene Edge = FShapeScene::Closing(150000.0f);
			for (FFloat16Color& Texel : Edge.Map)
			{
				Texel.G = FFloat16(Darkness);
			}
			Edge.CloudLayer.Y = Darkness;
			Untouched(FString::Printf(TEXT("a steep edge of darkness %.2f"), Darkness), Edge, Near, 0.25f);
		}
		const FShapeScene Shower = DrawMap([](const FVector2D& P)
		{
			return FMath::Lerp(0.95f, 0.15f, FMath::SmoothStep(0.0f, 300000.0f, float(P.Size()) - 250000.0f));
		}, FPainting());
		for (const float Phase : Phases)
		{
			Untouched(FString::Printf(TEXT("a shower, phase %.2f,"), Phase), Shower, Near, Phase);
		}
		const FDifference Pale(Sample(With(FShapeScene::Closing(150000.0f), 1.0f, 0.25f), Near), Sample(With(FShapeScene::Closing(150000.0f), 2.0f, 0.25f), Near));
		TestTrue(TEXT("a pale one's steep edge is -- ") + Pale.ToString(), Pale.Crossed > 100);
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
	const FDreamWorldParameterDesc* Cloud2 = All.FindByPredicate([](const FDreamWorldParameterDesc& Desc) { return Desc.Name == MPC_Cloud2; });
	if (TestNotNull(TEXT("the sheet's edge's registration"), Cloud2))
	{
		TestEqual(TEXT("registered as the default style writes it"), float(Cloud2->Default.A), 1.0f + Default->CloudSheetEdge);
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
		auto Written = [&](FName Name, FLinearColor& Out)
		{
			Out = FLinearColor::Transparent;
			Clock->Tick(0.0f);
			const UMaterialParameterCollectionInstance* Instance = World->GetParameterCollectionInstance(Collection);
			return Instance && Instance->GetVectorParameterValue(Name, Out);
		};
		const TPair<float, float> Wanders[] = { { 1.0f, 100000.0f }, { 2.5f, 250000.0f }, { 9.0f, 250000.0f }, { 0.01f, 1000.0f }, { 0.009f, 0.0f }, { 0.0f, 0.0f }, { -1.0f, 0.0f } };
		for (const TPair<float, float>& Wander : Wanders)
		{
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudEdgeWander = Wander.Key;
			Sky->Style = Style;
			FLinearColor Value;
			TestTrue(TEXT("the value is written"), Written(MPC_Cloud0, Value));
			TestNearlyEqual(*FString::Printf(TEXT("%.3f km is written as centimetres"), Wander.Key), Value.G, Wander.Value, 1.0f);
			TestTrue(TEXT("and is 0 or at least 10 m"), Value.G == 0.0f || Value.G >= 1000.0f);
		}
		const TPair<float, float> Edges[] = { { 1.0f, 2.0f }, { 0.0f, 1.0f }, { 0.5f, 1.5f }, { 7.0f, 2.0f }, { -1.0f, 1.0f } };
		for (const TPair<float, float>& Edge : Edges)
		{
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudSheetEdge = Edge.Key;
			Sky->Style = Style;
			FLinearColor Value;
			TestTrue(TEXT("a sheet's edge is written"), Written(MPC_Cloud2, Value));
			// (Exactly: less than 1 would be read as never written.)
			TestEqual(*FString::Printf(TEXT("%.1f of a sheet's edge is written as 1 more"), Edge.Key), Value.A, Edge.Value);
		}
		const TPair<float, float> Towers[] = { { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 0.5f }, { 3.0f, 1.0f }, { -1.0f, 0.0f } };
		for (const TPair<float, float>& Tower : Towers)
		{
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudShowerTowers = Tower.Key;
			Style->CloudEveningCoherence = 0.0f;
			Style->CloudTowerBillow = 0.0f;
			Style->CloudDeckRelief = 0.0f;
			Sky->Style = Style;
			FLinearColor Value;
			TestTrue(TEXT("the clouds' shape is written"), Written(MPC_CloudShape, Value));
			TestEqual(*FString::Printf(TEXT("%.1f of a shower's towers is written as %.1f"), Tower.Key, Tower.Value), Value.G, Tower.Value);
			TestTrue(TEXT("and nothing else in it (the others at 0)"), Value.R == 0.0f && Value.B == 0.0f && Value.A == 0.0f);
		}
		if (IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.ShowerTowers")); TestNotNull(TEXT("the switch"), Forced))
		{
			DreamWorld::Tests::FScopedVariables Variables;
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudShowerTowers = 1.0f;
			Sky->Style = Style;
			FLinearColor Value;
			Variables.Set(Forced, 0.25f);
			TestTrue(TEXT("forced by the switch"), Written(MPC_CloudShape, Value) && Value.G == 0.25f);
			Variables.Set(Forced, 0.0f);
			TestTrue(TEXT("off by the switch"), Written(MPC_CloudShape, Value) && Value.G == 0.0f);
			Variables.Restore();
			TestTrue(TEXT("the style's again"), Written(MPC_CloudShape, Value) && Value.G == 1.0f);
		}
		// A storm tower's turrets (z).
		const TPair<float, float> Billows[] = { { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 0.5f }, { 3.0f, 1.0f }, { -1.0f, 0.0f } };
		for (const TPair<float, float>& Billow : Billows)
		{
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudTowerBillow = Billow.Key;
			Sky->Style = Style;
			FLinearColor Value;
			TestTrue(TEXT("the towers' turrets are written"), Written(MPC_CloudShape, Value));
			TestEqual(*FString::Printf(TEXT("%.1f of a tower's turrets is written as %.1f"), Billow.Key, Billow.Value), Value.B, Billow.Value);
		}
		if (IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.TowerBillow")); TestNotNull(TEXT("the turrets' switch"), Forced))
		{
			DreamWorld::Tests::FScopedVariables Variables;
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudTowerBillow = 1.0f;
			Sky->Style = Style;
			FLinearColor Value;
			Variables.Set(Forced, 0.25f);
			TestTrue(TEXT("turrets forced by the switch"), Written(MPC_CloudShape, Value) && Value.B == 0.25f);
			Variables.Set(Forced, 0.0f);
			TestTrue(TEXT("turrets off by the switch"), Written(MPC_CloudShape, Value) && Value.B == 0.0f);
			Variables.Restore();
			TestTrue(TEXT("the style's turrets again"), Written(MPC_CloudShape, Value) && Value.B == 1.0f);
		}
		// A deck's swells (w).
		const TPair<float, float> Reliefs[] = { { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 0.5f }, { 3.0f, 1.0f }, { -1.0f, 0.0f } };
		for (const TPair<float, float>& Relief : Reliefs)
		{
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudDeckRelief = Relief.Key;
			Sky->Style = Style;
			FLinearColor Value;
			TestTrue(TEXT("the deck's swells are written"), Written(MPC_CloudShape, Value));
			TestEqual(*FString::Printf(TEXT("%.1f of a deck's swells is written as %.1f"), Relief.Key, Relief.Value), Value.A, Relief.Value);
		}
		if (IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.DeckRelief")); TestNotNull(TEXT("the swells' switch"), Forced))
		{
			DreamWorld::Tests::FScopedVariables Variables;
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudDeckRelief = 1.0f;
			Sky->Style = Style;
			FLinearColor Value;
			Variables.Set(Forced, 0.25f);
			TestTrue(TEXT("swells forced by the switch"), Written(MPC_CloudShape, Value) && Value.A == 0.25f);
			Variables.Set(Forced, 0.0f);
			TestTrue(TEXT("swells off by the switch"), Written(MPC_CloudShape, Value) && Value.A == 0.0f);
			Variables.Restore();
			TestTrue(TEXT("the style's swells again"), Written(MPC_CloudShape, Value) && Value.A == 1.0f);
		}
		// The evening's cumulus whole (x): the style's strength by how far into its evening the hour is -- nothing in the
		// morning however strong, at 22:00 (half faded out toward midnight, the sun down) in proportion to it.
		auto Evening = [&](float Strength, float Hour)
		{
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>();
			Style->CloudEveningCoherence = Strength;
			Sky->Style = Style;
			Clock->SetTimeOfDay(Hour);
			FLinearColor Value;
			return Written(MPC_CloudShape, Value) ? Value.R : -1.0f;
		};
		TestEqual(TEXT("the morning's cumulus untouched"), Evening(1.0f, 9.0f), 0.0f);
		const float Full = Evening(1.0f, 22.0f);
		TestTrue(FString::Printf(TEXT("the late evening's (%.3f)"), Full), Full > 0.0f && Full <= 0.5f + 1e-6f);
		TestNearlyEqual(TEXT("in proportion to the style's strength"), Evening(0.5f, 22.0f), 0.5f * Full, 1e-5f);
		TestEqual(TEXT("none at 0"), Evening(0.0f, 22.0f), 0.0f);
		TestNearlyEqual(TEXT("clamped to 1"), Evening(4.0f, 22.0f), Full, 1e-6f);
		if (IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("DreamSky.EveningCoherence")); TestNotNull(TEXT("the evening's switch"), Forced))
		{
			DreamWorld::Tests::FScopedVariables Variables;
			Variables.Set(Forced, 1.0f);
			TestNearlyEqual(TEXT("forced on by the switch"), Evening(0.0f, 22.0f), Full, 1e-6f);
			Variables.Set(Forced, 0.0f);
			TestEqual(TEXT("forced off by the switch"), Evening(1.0f, 22.0f), 0.0f);
			Variables.Restore();
			TestNearlyEqual(TEXT("the style's again"), Evening(1.0f, 22.0f), Full, 1e-6f);
		}
	}
	World->DestroyWorld(false);
	return true;
}

// What the style asks of the clouds' shape reaches it: DDW_CloudShape registered at zero (the shape as it always was), the
// cloud renderer's last parameter, and put into the march's field in DreamSkyCloudRender.usf at that index.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeChannelTest, "DreamSky.Shape.Channel", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeChannelTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::Names;
	const TArray<FDreamWorldParameterDesc> All = FDreamWorldParameters::GetAll();
	const FDreamWorldParameterDesc* Shape = All.FindByPredicate([](const FDreamWorldParameterDesc& Desc) { return Desc.Name == MPC_CloudShape; });
	if (TestNotNull(TEXT("the channel's registration"), Shape))
	{
		TestTrue(TEXT("registered at zero: the shape as it always was"), Shape->Default == FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	}
	constexpr int32 Num = FDreamSkyCloudViewExtension::NumParameters;
	const TArray<FName>& Names = FDreamSkyCloudViewExtension::GetParameterNames();
	const int32 At = Names.IndexOfByKey(MPC_CloudShape);
	TestTrue(TEXT("the cloud renderer reads it"), Names.Num() == Num && At != INDEX_NONE);
	TestEqual(TEXT("listed once"), Names.FilterByPredicate([](const FName Name) { return Name == MPC_CloudShape; }).Num(), 1);
	// (The near rain's channel after it, the renderer's last.)
	TestTrue(TEXT("the near rain's channel last"), Names.Num() == Num && Names.Last() == MPC_RainCurtain);
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("DreamDynamicWorld"));
	FString Usf;
	if (TestTrue(TEXT("the renderer's shader read"), Plugin.IsValid()
		&& FFileHelper::LoadFileToString(Usf, *FPaths::Combine(Plugin->GetBaseDir(), TEXT("Shaders/Private/DreamSkyCloudRender.usf")))))
	{
		TestTrue(TEXT("as many parameters in the shader"), Usf.Contains(FString::Printf(TEXT("float4 Parameters[%d];"), Num)));
		TestTrue(TEXT("the channel at the renderer's index"), Usf.Contains(FString::Printf(TEXT("#define P_CloudShape   Parameters[%d]"), At)));
		TestTrue(TEXT("the near rain's at its own"), Usf.Contains(FString::Printf(TEXT("#define P_RainCurtain  Parameters[%d]"), Num - 1)));
		TestTrue(TEXT("and in the march's field"), Usf.Contains(TEXT("F.CloudShape = P_CloudShape;")));
	}
	return true;
}

// A shower's towers (UDreamSkyStyle::CloudShowerTowers, DDW_CloudShape.y): under one weather everywhere -- a thin cover,
// scattered cumulus, a deck, a storm's -- they change nothing, to the bit; in a shower drifting through a clear sky they
// change its cloud, and nothing outside it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeShowerTest, "DreamSky.Shape.Showers", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeShowerTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	const TArray<FVector4f> Points = Scattered(1 << 18, 1200000.0f);
	for (const FVector2f& Weather : { FVector2f(0.15f, 0.0f), FVector2f(0.55f, 0.0f), FVector2f(0.9f, 0.25f), FVector2f(1.0f, 0.85f) })
	{
		const FShapeScene Off = FShapeScene::Even(Weather.X, Weather.Y);
		FShapeScene On = Off;
		On.CloudShape.Y = 1.0f;
		const FDifference Same(Sample(Off, Points), Sample(On, Points));
		TestTrue(FString::Printf(TEXT("cover %.2f, darkness %.2f: the towers change nothing -- %s"), Weather.X, Weather.Y, *Same.ToString()), Same.Num > 0 && Same.NotBitwise == 0);
	}
	// A shower 3 km round of cover 0.9 in a region of 0.15 round it.
	FShapeScene Off = FShapeScene::Even(0.15f, 0.0f);
	for (int32 I = 0; I < Off.Map.Num(); ++I)
	{
		const float X = ((I % FShapeScene::MapSize + 0.5f) / FShapeScene::MapSize - 0.5f) * FShapeScene::MapExtent;
		const float Y = ((I / FShapeScene::MapSize + 0.5f) / FShapeScene::MapSize - 0.5f) * FShapeScene::MapExtent;
		if (FMath::Sqrt(X * X + Y * Y) < 300000.0f)
		{
			Off.Map[I] = FFloat16Color(FLinearColor(0.9f, 0.0f, 0.0f, 0.15f));
		}
	}
	FShapeScene On = Off;
	On.CloudShape.Y = 1.0f;
	const FSamples A = Sample(Off, Points), B = Sample(On, Points);
	if (!TestTrue(TEXT("every point sampled"), A.Shapes.Num() == Points.Num() && B.Shapes.Num() == Points.Num()))
	{
		return false;
	}
	int32 Inside = 0, Outside = 0, Shower = 0, Before = 0, After = 0;
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		const bool bNear = FMath::Sqrt(Points[i].X * Points[i].X + Points[i].Y * Points[i].Y) < 450000.0f;
		const bool bDiffers = FMemory::Memcmp(&A.Shapes[i], &B.Shapes[i], sizeof(FVector4f)) != 0 || FMemory::Memcmp(&A.Reads[i], &B.Reads[i], sizeof(FVector4f)) != 0;
		(bNear ? Inside : Outside) += bDiffers ? 1 : 0;
		Shower += bNear ? 1 : 0;
		Before += bNear && A.Shapes[i].X > 0.0f ? 1 : 0;
		After += bNear && B.Shapes[i].X > 0.0f ? 1 : 0;
	}
	TestTrue(FString::Printf(TEXT("the shower's cloud changed (%d of %d points near it)"), Inside, Shower), Inside > Shower / 20);
	TestEqual(TEXT("and nothing more than 4.5 km from its middle"), Outside, 0);
	TestTrue(FString::Printf(TEXT("still cloud there (%d points, %d without the towers)"), After, Before), After > 0);
	AddInfo(FString::Printf(TEXT("near the shower: %d of %d points changed; cloud at %d of them with the towers, %d without"), Inside, Shower, After, Before));
	return true;
}

// The evening's cumulus whole (UDreamSkyStyle::CloudEveningCoherence, DDW_CloudShape.x): scattered cumulus pressed down as
// at golden hour change, about as much cloud as before.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeEveningTest, "DreamSky.Shape.Evening", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeEveningTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	const TArray<FVector4f> Points = Scattered(1 << 18, 1200000.0f);
	for (const float Cover : { 0.3f, 0.55f })
	{
		FShapeScene Off = FShapeScene::Even(Cover, 0.0f);
		Off.Cloud2.X = 0.7f;
		FShapeScene On = Off;
		On.CloudShape.X = 1.0f;
		const FSamples A = Sample(Off, Points), B = Sample(On, Points);
		if (!TestTrue(TEXT("every point sampled"), A.Shapes.Num() == Points.Num() && B.Shapes.Num() == Points.Num()))
		{
			return false;
		}
		int32 Changed = 0, Before = 0, After = 0;
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			Changed += FMemory::Memcmp(&A.Shapes[i], &B.Shapes[i], sizeof(FVector4f)) != 0 ? 1 : 0;
			Before += A.Shapes[i].X > 0.0f ? 1 : 0;
			After += B.Shapes[i].X > 0.0f ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("cover %.2f: the evening's cumulus change (%d of %d points)"), Cover, Changed, Points.Num()), Changed > Before / 10);
		TestTrue(FString::Printf(TEXT("cover %.2f: about as much cloud (%d points, %d before)"), Cover, After, Before), Before > 0 && FMath::Abs(After - Before) <= Before / 4);
		AddInfo(FString::Printf(TEXT("cover %.2f, pressed to 0.7: %d of %d points changed; cloud at %d with the evening whole, %d without"), Cover, Changed, Points.Num(), After, Before));
	}
	return true;
}

// The clouds off the weather map (DDW_WeatherFar): where the weather writes the region's, the points off the map take it
// and not the view's -- under a storm, the same to the bit as the view's being the region's; nothing on the map moves.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeOffMapTest, "DreamSky.Shape.OffMap", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeOffMapTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	// Off the map (it reaches 60 km from the origin) and on it, well inside.
	FRandomStream Random(20261208);
	TArray<FVector4f> Off, On;
	for (int32 i = 0; i < (1 << 17); ++i)
	{
		const float Side = Random.FRand() < 0.5f ? -1.0f : 1.0f;
		Off.Emplace(Side * Random.FRandRange(8000000.0f, 12000000.0f), Random.FRandRange(-6000000.0f, 6000000.0f), Random.FRandRange(1000.0f, 399000.0f), 0.0f);
		On.Emplace(Random.FRandRange(-2000000.0f, 2000000.0f), Random.FRandRange(-2000000.0f, 2000000.0f), Random.FRandRange(1000.0f, 399000.0f), 0.0f);
	}
	// A storm at the view and over the whole map; the region's a thin cover.
	const FShapeScene Storm = FShapeScene::Even(0.9f, 0.6f);
	FShapeScene Far = Storm;
	Far.WeatherFar = FVector4f(0.3f, 0.1f, 0.0f, 1.0f);
	FShapeScene Region = Storm;
	Region.Cloud0.X = 0.3f;
	Region.CloudLayer.Y = 0.1f;
	const FSamples A = Sample(Storm, Off), B = Sample(Far, Off), C = Sample(Region, Off);
	if (!TestTrue(TEXT("every point sampled"), A.Shapes.Num() == Off.Num() && B.Shapes.Num() == Off.Num() && C.Shapes.Num() == Off.Num()))
	{
		return false;
	}
	const FDifference Same(B, C);
	TestTrue(TEXT("off the map, the region's weather as if it were the view's -- ") + Same.ToString(), Same.IsNone());
	int32 Before = 0, After = 0;
	for (int32 i = 0; i < Off.Num(); ++i)
	{
		Before += A.Shapes[i].X > 0.0f ? 1 : 0;
		After += B.Shapes[i].X > 0.0f ? 1 : 0;
	}
	TestTrue(FString::Printf(TEXT("the storm's thick cloud gone off the map (%d points of cloud, %d with the view's)"), After, Before), After < Before);
	const FDifference Inside(Sample(Storm, On), Sample(Far, On));
	TestTrue(TEXT("on the map, nothing moves -- ") + Inside.ToString(), Inside.IsNone());
	AddInfo(FString::Printf(TEXT("%d points off the map: cloud at %d with the region's weather, %d with the view's storm"), Off.Num(), After, Before));
	return true;
}

// A storm tower's turrets (UDreamSkyStyle::CloudTowerBillow, DDW_CloudShape.z): under a storm the towers' sides change and
// about as much cloud stands; a fair sky's cumulus, with no storm, are the same to the bit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeTowerTest, "DreamSky.Shape.Towers", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeTowerTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	// (Round the nearest storm cell that stands a tower, at (-8.5, -28.1) km -- the four round the origin stand none --,
	// up through it to 9 km.)
	TArray<FVector4f> Points = Scattered(1 << 18, 600000.0f);
	for (FVector4f& Point : Points)
	{
		Point = FVector4f(Point.X - 850000.0f, Point.Y - 2810000.0f, 100000.0f + Point.Z * 2.0f, 0.0f);
	}
	for (const TPair<float, float>& Weather : { TPair<float, float>(0.7f, 0.9f), TPair<float, float>(0.3f, 0.0f) })
	{
		const FShapeScene Off = FShapeScene::Even(Weather.Key, Weather.Value);
		FShapeScene On = Off;
		On.CloudShape.Z = 1.0f;
		const FSamples A = Sample(Off, Points), B = Sample(On, Points);
		if (!TestTrue(TEXT("every point sampled"), A.Shapes.Num() == Points.Num() && B.Shapes.Num() == Points.Num()))
		{
			return false;
		}
		const FDifference Moved(A, B);
		if (Weather.Value > 0.5f)
		{
			int32 Before = 0, After = 0;
			for (int32 i = 0; i < Points.Num(); ++i)
			{
				Before += A.Shapes[i].X > 0.0f ? 1 : 0;
				After += B.Shapes[i].X > 0.0f ? 1 : 0;
			}
			TestTrue(TEXT("under a storm the towers change -- ") + Moved.ToString(), Moved.NotBitwise > 0);
			TestTrue(FString::Printf(TEXT("about as much cloud (%d points, %d before)"), After, Before), Before > 0 && FMath::Abs(After - Before) <= Before / 4);
			AddInfo(FString::Printf(TEXT("under a storm: %s; cloud at %d with the turrets, %d without"), *Moved.ToString(), After, Before));
		}
		else
		{
			TestTrue(TEXT("a fair sky the same -- ") + Moved.ToString(), Moved.NotBitwise == 0);
		}
	}
	return true;
}

// A deck's swells (UDreamSkyStyle::CloudDeckRelief, DDW_CloudShape.w): under an overcast its top changes, standing higher
// in places (the swells) and never lower: next to no point that was cloud is clear now (one in a thousand at the most, at
// the edges of its cells), so the ground sees no thinner a deck; scattered cumulus, with no deck, are the same to the bit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeDeckReliefTest, "DreamSky.Shape.DeckRelief", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeDeckReliefTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	const TArray<FVector4f> Points = Scattered(1 << 18, 1200000.0f);
	for (const float Cover : { 1.0f, 0.3f })
	{
		const FShapeScene Off = FShapeScene::Even(Cover, 0.0f);
		FShapeScene On = Off;
		On.CloudShape.W = 1.0f;
		const FSamples A = Sample(Off, Points), B = Sample(On, Points);
		if (!TestTrue(TEXT("every point sampled"), A.Shapes.Num() == Points.Num() && B.Shapes.Num() == Points.Num()))
		{
			return false;
		}
		const FDifference Moved(A, B);
		if (Cover > 0.5f)
		{
			// (Over the highest a deck's top reached before: 0.32 of the layer, some 1.3 km.)
			int32 Before = 0, After = 0, HighBefore = 0, HighAfter = 0, Lost = 0;
			for (int32 i = 0; i < Points.Num(); ++i)
			{
				const bool High = Points[i].Z > 0.32f * 400000.0f;
				Before += A.Shapes[i].X > 0.0f ? 1 : 0;
				After += B.Shapes[i].X > 0.0f ? 1 : 0;
				HighBefore += High && A.Shapes[i].X > 0.0f ? 1 : 0;
				HighAfter += High && B.Shapes[i].X > 0.0f ? 1 : 0;
				Lost += A.Shapes[i].X > 0.0f && B.Shapes[i].X <= 0.0f ? 1 : 0;
			}
			TestTrue(TEXT("under an overcast the deck's top changes -- ") + Moved.ToString(), Moved.NotBitwise > 0);
			TestTrue(FString::Printf(TEXT("the swells stand over the old top (%d points, %d before)"), HighAfter, HighBefore), HighAfter > HighBefore);
			TestTrue(FString::Printf(TEXT("next to no cloud is lost (%d points of %d)"), Lost, Before), Before > 0 && Lost <= Before / 1000);
			AddInfo(FString::Printf(TEXT("overcast: %s; cloud at %d with the swells, %d without, %d lost; over 1.3 km %d, %d without"), *Moved.ToString(), After, Before, Lost, HighAfter, HighBefore));
		}
		else
		{
			TestTrue(TEXT("scattered cumulus the same -- ") + Moved.ToString(), Moved.NotBitwise == 0);
		}
	}
	return true;
}

// A wide zone's edge in a clear sky (the zone's cover fading out over its blend distance as the weather draws a zone,
// DWX_ZoneWeight) stands no ring of towers over the zone's deck: its rim (the fade and the first 1.5 km in) no taller
// than the tallest cloud any even weather between the clear sky and the zone's cover stands, and where the fade is
// short, little over the zone's inside (4 km in and further). With the region's cover the mean of its ring, as it was,
// the rim of an overcast's zone stood 2.7 to 2.9 times as tall as its deck, which the measure must see. And a shower
// (a disc of high cover a few kilometres round) still stands as its towers: as tall as with the mean.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSkyShapeWideZoneTest, "DreamSky.Shape.WideZone", DreamSky::ShapeTests::Flags)
bool FDreamSkyShapeWideZoneTest::RunTest(const FString& Parameters)
{
	using namespace DreamSky::ShapeTests;
	if (!CanSample(*this))
	{
		return true;
	}
	// The tops (95% under) of the columns a predicate sorts (0 .. Kinds - 1; others left out), over the phases, with the
	// style's shower towers on (as by default).
	auto Tops = [](FShapeScene Scene, float Cover, TFunctionRef<int32(const FVector2f&)> Kind, int32 Kinds)
	{
		Scene.Cloud0.X = Cover;
		Scene.Cloud0.Y = 100000.0f;
		Scene.CloudShape.Y = 1.0f;
		TArray<TArray<float>> Sets;
		Sets.SetNum(Kinds);
		for (const float Phase : Phases)
		{
			Scene.Cloud1.Z = Phase;
			const FColumns Columns(Scene);
			for (int32 I = 0; I < Columns.Top.Num(); ++I)
			{
				const int32 K = Kind(FColumns::At(I));
				if (K >= 0 && K < Kinds && Columns.Top[I] > 0.0f)
				{
					Sets[K].Add(Columns.Top[I]);
				}
			}
		}
		TArray<float> Out;
		for (TArray<float>& Set : Sets)
		{
			Out.Add(Set.Num() > 1000 ? Percentile95(Set) : -1.0f);
		}
		return Out;
	};
	auto Everywhere = [](const FVector2f&) { return 0; };

	// The tallest even weather from the clear sky up to each zone's cover.
	TMap<int32, float> Tallest;
	{
		float Highest = 0.0f;
		for (int32 Step = 0; Step <= 15; ++Step)
		{
			const float Cover = 0.15f + 0.05f * Step;
			Highest = FMath::Max(Highest, Tops(FShapeScene::Even(Cover, 0.0f), Cover, Everywhere, 1)[0]);
			Tallest.Add(FMath::RoundToInt(Cover * 100.0f), Highest);
		}
	}

	// The zone from x = 8 km east; the columns from 2 km to 20 km.
	constexpr float Edge = 800000.0f;
	for (const bool bMean : { false, true })
	{
		for (const float Cover : { 0.45f, 0.6f, 0.75f, 0.9f })
		{
			for (const float Blend : { 30000.0f, 200000.0f, 600000.0f })
			{
				const FShapeScene Scene = DrawMap([&](const FVector2D& P)
				{
					return FMath::Lerp(0.15f, Cover, 1.0f - FMath::SmoothStep(0.0f, Blend, FMath::Max(0.0f, Edge - float(P.X))));
				}, FPainting(), bMean);
				const TArray<float> T = Tops(Scene, Cover, [&](const FVector2f& P)
				{
					return P.X >= Edge - Blend && P.X < Edge + 150000.0f ? 0 : (P.X >= Edge + 400000.0f ? 1 : -1);
				}, 2);
				const float Rim = T[0], Inside = T[1], Even = Tallest.FindRef(FMath::RoundToInt(Cover * 100.0f));
				const FString What = FString::Printf(TEXT("%s, cover %.2f, blend %.1f km: rim %.0f m, inside %.0f m, the tallest even weather up to it %.0f m"),
					bMean ? TEXT("the mean (as it was)") : TEXT("the region"), Cover, Blend * 1.0e-5f, Rim * 0.01f, Inside * 0.01f, Even * 0.01f);
				AddInfo(What);
				if (!TestTrue(What + TEXT(": both there"), Rim > 0.0f && Inside > 0.0f))
				{
					continue;
				}
				if (!bMean)
				{
					// (Within a sample of the columns, 100 m: a pale zone's rim one over its even weather either way.)
					TestTrue(What + TEXT(": no taller than the even weather"), Rim <= Even + 10000.0f);
					if (Blend <= 200000.0f)
					{
						TestTrue(What + TEXT(": no more than 1.25 times the inside"), Rim <= 1.25f * Inside);
					}
				}
				else if (Cover >= 0.9f && Blend <= 200000.0f)
				{
					TestTrue(What + TEXT(": a ring of towers"), Rim > 2.0f * Inside && Rim > Even);
				}
			}
		}
	}

	// Showers: a disc of 0.9 (radius, fade) at x = 11 km in a clear sky, the tops within it.
	for (const FVector2f& Shower : { FVector2f(150000.0f, 100000.0f), FVector2f(250000.0f, 300000.0f), FVector2f(400000.0f, 200000.0f),
		FVector2f(600000.0f, 200000.0f) })
	{
		float Top[2];
		for (const bool bMean : { false, true })
		{
			const FShapeScene Scene = DrawMap([&](const FVector2D& P)
			{
				const float R = float(FVector2D::Distance(P, FVector2D(1100000.0, 0.0)));
				return FMath::Lerp(0.9f, 0.15f, FMath::SmoothStep(0.0f, Shower.Y, R - Shower.X));
			}, FPainting(), bMean);
			Top[bMean ? 1 : 0] = Tops(Scene, 0.15f, [&](const FVector2f& P)
			{
				return FVector2f::Distance(P, FVector2f(1100000.0f, 0.0f)) < Shower.X + Shower.Y ? 0 : -1;
			}, 1)[0];
		}
		const FString What = FString::Printf(TEXT("a shower %.1f km round, fading over %.1f km: its towers %.0f m, %.0f m with the mean"),
			Shower.X * 1.0e-5f, Shower.Y * 1.0e-5f, Top[0] * 0.01f, Top[1] * 0.01f);
		AddInfo(What);
		TestTrue(What + TEXT(": towers with the mean"), Top[1] > Tallest.FindRef(90));
		TestTrue(What + TEXT(": and still"), Top[0] >= 0.9f * Top[1]);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
