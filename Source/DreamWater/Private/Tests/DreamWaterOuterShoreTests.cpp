// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterFlow.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "DreamWaterBody.h"
#include "DreamWaterCoast.h"
#include "DreamWaterCoastRuntime.h"
#include "DreamWaterSurface.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterOuterShoreTest, "DreamWater.Hydro.OuterShore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamWaterOuterShoreTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	const FTransform Pose(FRotator(0., 28., 0.), FVector(8240123., -7300567., 314.), FVector(1.3, .75, 1.));
	auto* Sea = World->SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(), Pose);
	if (!TestNotNull(TEXT("sea"), Sea) || !Sea->Coast || !Sea->WaterBody) { return false; }
	Sea->WaterBody->bHold = true;
	Sea->WaterBody->Depth = 420.f;
	Sea->WeatherInfluence = 0.f;
	Sea->Extent = FVector2D(500000., 500000.);
	Sea->GridSpacing = 16000.f;
	auto& Coast = *Sea->Coast;
	Coast.bOcean = true;
	Coast.Resolution = 48;
	Coast.RegionExtent = FVector2D(1000., 1000.);
	Coast.Shore.AddDefaulted_GetRef().Position = FVector2D(-490000., -8191.);
	Coast.Shore.AddDefaulted_GetRef().Position = FVector2D(-487572., -1800.);
	Coast.Shore.Last().Slope = .21f;
	Coast.Shore.Last().Hardness = .88f;
	Coast.Shore.AddDefaulted_GetRef().Position = FVector2D(-488020., 9550.);
	Sea->FinishSpawning(Pose);
	const FTransform Frame = Sea->GetActorTransform();

	FDreamWaterChannel Atlas;
	TObjectPtr<UTexture2D> Texture = nullptr;
	Atlas.Rasterize(*Sea, Texture);
	if (!TestTrue(TEXT("a whole coast outside the local patch needs one row only"),
		Atlas.Size == FIntPoint(2048, 1) && Atlas.Pixels.Num() == 2048 && Atlas.Mapping.B == -1.f)) { return false; }

	// Decode the half values prepared for upload with the shader's bilinear coordinates.
	// Include the vertical extensions and both end normals, away from the swash map.
	const FLinearColor Map = Atlas.Mapping;
	float Worst = 0.f;
	int32 WrongSide = 0, Samples = 0;
	for (int32 Row = -14; Row <= 172; ++Row)
	{
		const double Y = FMath::Lerp(Coast.Shore[0].Position.Y, Coast.Shore.Last().Position.Y, Row / 158.);
		const float PackedY = float(Y * .01) * 100.f;
		const float V = (PackedY - Map.G) * Map.A;
		const float Pad = 4.768372e-7f * (1.f + FMath::Abs(PackedY) + FMath::Abs(Map.G));
		const float Index = PackedY - Map.G < -Pad ? 0.f : V > 1.f + Pad * Map.A ? 2047.f : 1.f + FMath::Clamp(V, 0.f, 1.f) * 2045.f;
		const int32 A = FMath::FloorToInt(Index);
		const FLinearColor Curve = FMath::Lerp(FLinearColor(Atlas.Pixels[A]), FLinearColor(Atlas.Pixels[FMath::Min(A + 1, 2047)]), Index - A);
		const float X = Curve.R * 1024.f + Curve.G;
		for (float Offset : { -1100.f, -123.f, -2.f, 2.f, 125.f, 1520.f })
		{
			const FVector2f P(float((Map.R + X + Offset) * .01) * 100.f, PackedY);
			float Rise = -(P.X - Map.R - X) * Curve.B;
			const float Shape = FMath::Sin(P.Y * .021f + FMath::Sin(P.X * .012f)) + .48f * FMath::Sin(P.X * .044f + P.Y * .029f);
			Rise += Shape * (.93f + 3.7f * Curve.A) * FMath::SmoothStep(0.f, 13.f, FMath::Abs(Rise))
				* (1.f - FMath::SmoothStep(55.f, 270.f, FMath::Abs(Rise)));
			const float Encoded = FMath::Clamp(Rise, -Sea->WaterBody->Depth, 3000.f);
			const float Query = Coast.ShoreHeight(Frame.TransformPosition(FVector(Map.R + X + Offset, Y, 0.))) - float(Frame.GetLocation().Z);
			Worst = FMath::Max(Worst, FMath::Abs(Encoded - Query));
			WrongSide += int32((Encoded > 0.f) != (Query > 0.f));
			++Samples;
		}
	}
	AddInfo(FString::Printf(TEXT("OuterShore samples=%d wrongSide=%d maxBedErrorCm=%.5f"), Samples, WrongSide, Worst));
	TestEqual(TEXT("a dry bank is never on the wet side of the table"), WrongSide, 0);
	TestTrue(TEXT("bed agrees within 3 mm"), Worst <= .3f);

	const uint32 Before = Atlas.Revision;
	auto State = Sea->WaterBody->GetState();
	State.LevelOffset = 14.f;
	Sea->WaterBody->SetState(State);
	Atlas.Rasterize(*Sea, Texture);
	TestEqual(TEXT("level is dynamic and never baked"), Atlas.Revision, Before);
	Coast.Shore[1].Position.X -= 84.;
	Atlas.Rasterize(*Sea, Texture);
	TestTrue(TEXT("in-place shore edit invalidates the table"), Atlas.Revision != Before);
	auto& Pool = Coast.Pools.AddDefaulted_GetRef();
	Pool.Center = FVector2D(-488120., 5700.);
	Pool.Radius = 174.f;
	Pool.Floor = -62.f;
	Atlas.Rasterize(*Sea, Texture);
	if (!TestTrue(TEXT("off-grid basin has a separate descriptor"),
		Atlas.RemotePools == 1 && Atlas.Pixels.Num() == 4096 && Atlas.Mapping.B == -2.f)) { return false; }
	const FLinearColor Centre(Atlas.Pixels[2048]), Bowl(Atlas.Pixels[2049]);
	TestNearlyEqual(TEXT("remote basin X"), Map.R + Centre.R * 1024.f + Centre.G, float(Pool.Center.X), .05f);
	TestNearlyEqual(TEXT("remote basin Y"), Map.G + Centre.B * 1024.f + Centre.A, float(Pool.Center.Y), .05f);
	TestNearlyEqual(TEXT("remote floor agrees with gameplay"), Bowl.B,
		Coast.ShoreHeight(Frame.TransformPosition(FVector(Pool.Center, 0.))) - float(Frame.GetLocation().Z), .05f);
	// Five knots over ten kilometres. The two nearest uniform samples are
	// both outside this metre-wide headland and call its dry side wet.
	Coast.Shore.Reset();
	Coast.Pools.Reset();
	for (FVector2D K : { FVector2D(0., -500000.), FVector2D(0., -50.), FVector2D(100., 0.),
		FVector2D(0., 50.), FVector2D(0., 500000.) })
	{
		Coast.Shore.AddDefaulted_GetRef().Position = K;
	}
	Coast.Pools.AddDefaulted_GetRef().Center = FVector2D(0., 5000.);
	Atlas.Rasterize(*Sea, Texture);
	if (!TestTrue(TEXT("narrow feature keeps all knots and the remote pool"),
		Atlas.Mapping.A == -5.f && Atlas.Mapping.R == 14.f && Atlas.Precise.Num() == 14
		&& Atlas.Pixels.IsEmpty() && Atlas.RemotePools == 1)) { return false; }
	const auto& Data = Atlas.Precise;
	TestEqual(TEXT("remote pool follows the last knot"), Data[12].A, 5000.f);
	const FLinearColor Axes = Data[0];
	for (int32 Row = -50; Row <= 50; ++Row)
	{
		const int32 Right = Row <= 0 ? 6 : 8;
		const FLinearColor L = Data[Right - 2], R = Data[Right];
		const float W = R.G - L.G, T = (Row - L.G) / W, D = (R.R - L.R) / W;
		const float C2 = 3.f * D - R.B - 2.f * L.B, C3 = L.B + R.B - 2.f * D;
		const float X = L.R + W * T * (L.B + T * (C2 + T * C3));
		const float K = L.B + T * (2.f * C2 + 3.f * T * C3);
		const FVector2f Across(Axes.R, Axes.G);
		const FVector2f Along = Across * K + FVector2f(Axes.B, Axes.A);
		const float Project = (Across.X * Along.Y - Across.Y * Along.X) / Along.Size();
		for (float Offset : { -50.f, 50.f })
		{
			const FVector Here = Frame.TransformPosition(FVector(X + Offset, Row, 0.));
			const float Bed = Coast.ShoreHeight(Here) - float(Frame.GetLocation().Z);
			const float Rise = -Offset * Project * L.A;
			if (!TestTrue(TEXT("sub-texel cape keeps both sides of its waterline"), Rise * Bed > 0.f)) { return false; }
		}
	}
	AddInfo(TEXT("OuterShore sparse 10km, 1m headland, 202 signed probes agree"));
	Coast.Shore.Reset();
	Coast.Pools.Reset();
	Atlas.Rasterize(*Sea, Texture);
	TestTrue(TEXT("removing the last feature restores the plain sheet"), Atlas.Mapping == FLinearColor::Transparent);
	return true;
}
#endif
