// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterSprayComponent.h"
#include "DreamWaterLanding.h"
#include "DreamWaterSpindrift.h"

#include "DynamicMeshBuilder.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialRelevance.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "RenderingThread.h"
#include "SceneInterface.h"
#include "SceneView.h"

namespace DreamWater::Spray
{
	using DreamWater::Landing::Variate;

	static int32 Vertex(FDynamicMeshBuilder& Builder, const FVector3f& P, float U, float V, float Opacity, float Seed)
	{
		FDynamicMeshVertex Point(P, FVector2f(U, V), FColor::White);
		Point.TextureCoordinate[1] = FVector2f(Opacity, Seed);
		return Builder.AddVertex(Point);
	}

	static void Quad(FDynamicMeshBuilder& Builder, int32 A, int32 Stride)
	{
		Builder.AddTriangle(A, A + Stride, A + 1);
		Builder.AddTriangle(A + 1, A + Stride, A + Stride + 1);
	}

	static bool WindJet(FDynamicMeshBuilder& Builder, const FDreamWaterSheet& Jet, FVector3f Camera, float PixelScale)
	{
		using DreamWater::Spindrift::Flight;
		const FDreamWaterCrest& C = Jet.Crest;
		const FVector3f ToEye = Camera - Jet.Foot;
		const float Range = ToEye.Size();
		const float Gain = Jet.Intensity * FMath::SmoothStep(-6.f, 18.f, ToEye.Z)
			* (1.f - FMath::SmoothStep(3780.f, 5350.f, Range)) * FMath::SmoothStep(94.f, 210.f, Range);
		if (Gain <= .012f) { return false; }
		const FVector3f Across(C.Forward, 0.f);
		const FVector3f Up(0.f, 0.f, 1.f);
		const FVector3f Wind(Jet.Air, 0.f);
		bool bDrew = false;

		// At first a thin, irregular veil peels away from the crest. Let it tear off
		// before the moving wave leaves the emission site, then only the drops survive.
		const float Film = Gain * (1.f - FMath::SmoothStep(.073f, .19f, C.Age));
		if (Film > .025f)
		{
			constexpr int32 Columns = 9;
			for (int32 J = 0; J <= 3; ++J)
			{
				const float V = float(J) / 3.f;
				for (int32 I = 0; I <= Columns; ++I)
				{
					const float U = 2.f * float(I) / Columns - 1.f;
					const float Fray = Variate(C.Seed, I + 88) - .5f;
					const float Lift = C.Speed * (.66f - .25f * U * U + .49f * Fray);
					const FVector3f Launch = Wind * (.191f + .11f * Fray) + Lift * Up;
					const auto Drop = Flight(Jet.Air * .57f, Launch, C.Age * V, .16f);
					const FVector3f P = Jet.Foot + Drop.Offset + Across * (U * C.Size * (1.f + .18f * V)) - Up * (2.f * (1.f - V));
					const float Tear = 1.f - V * FMath::SmoothStep(-.11f, .38f, -Fray);
					const int32 Index = Vertex(Builder, P, U, V, Film * .69f * Tear, C.Seed);
					if (I && J) { Quad(Builder, Index - Columns - 2, Columns + 1); }
				}
			}
			bDrew = true;
		}

		// Fine mist follows the wind quickly. Larger drops keep more launch momentum
		// and settle sooner. Reuse the mist and droplet UV bands of the spray material.
		constexpr int32 Wisps = 5;
		const float ExtraBeads = 1.f - FMath::SmoothStep(1570.f, 3050.f, Range);
		for (int32 I = 0; I < Wisps + 32; ++I)
		{
			if (I >= Wisps + 18 && ExtraBeads <= 0.f) { break; }
			const bool bMist = I < Wisps;
			const float A = Variate(C.Seed, I * 4);
			const float B = Variate(C.Seed, I * 4 + 1);
			const float D = Variate(C.Seed, I * 4 + 2);
			const float K = Variate(C.Seed, I * 4 + 3);
			// Spread the release along the lip. Overlapping uprushing mist billboards
			// read as a single smoke puff, especially against a dark hull.
			const float AcrossLip = bMist ? (float(I) + .16f + .68f * D) / Wisps - .5f : D - .5f;
			const float T = C.Age - .103f * B;
			if (T <= 0.f) { continue; }
			const float Response = bMist ? .079f + .038f * K : .17f + .18f * K;
			const float Speed = C.Speed * (bMist ? .76f + .47f * A : .43f + .53f * A);
			const float Slip = bMist ? .21f + .14f * D : .135f + .23f * A;
			const FVector3f Launch = Wind * Slip + Across * (AcrossLip * 95.f) + Speed * Up;
			const auto Drop = Flight(Jet.Air * (.62f + .29f * D), Launch, T, Response);
			const float Z = Drop.Offset.Z;
			if (Z < .4f) { continue; }
			const FVector3f Travel = Drop.Offset + Across * (AcrossLip * C.Size * 1.78f);
			const float Shore = 1.f - FMath::SmoothStep(.54f, .9f, Travel.Size() / Jet.DistanceToBank);
			const FVector3f P = Jet.Foot + Travel;
			const FVector3f Sight = Camera - P;
			const float Distance = Sight.Size();
			const float Fade = Gain * Shore * FMath::SmoothStep(.4f, bMist ? 11.f : 4.f, Z)
				* FMath::SmoothStep(66.f, 193.f, Distance) * (I >= Wisps + 18 ? ExtraBeads : 1.f);
			if (Fade < .014f) { continue; }
			const FVector3f Eye = Sight / Distance;
			// The filament stretches in horizontal shear. Only a bead's short
			// exposure tracks its full vertical velocity.
			const FVector3f Axis = bMist ? Drop.Velocity - Up * (.68f * Drop.Velocity.Z) : Drop.Velocity;
			const FVector3f Projected = Axis - Eye * (Eye | Axis);
			const FVector3f Along = Projected.GetSafeNormal(1.e-5f, (Eye ^ Across).GetSafeNormal(1.e-5f, Up));
			const FVector3f Side = (Eye ^ Along).GetSafeNormal();
			const float Radius = .146f + .56f * K * K;
			const float Width = bMist ? C.Size * (.096f + .10f * K + .175f * T) : FMath::Max(Radius, .69f * Distance / PixelScale);
			const float Stretch = bMist ? (.011f + .066f * T) : (.0022f + .0012f * B);
			const float Length = Width + FMath::Min(bMist ? 58.f : 3.1f, Stretch * Projected.Size());
			const float Vapour = (.31f + .14f * A) * FMath::Lerp(.56f, 1.f, FMath::SmoothStep(240.f, 850.f, Distance));
			const float Alpha = Fade * (bMist ? Vapour : FMath::Min(1.f, Radius * 1.65f / Width));
			if (Alpha < .015f) { continue; }
			const float U = bMist ? 10.f : 3.f;
			const FVector3f H = Along * Length, W = Side * Width;
			const int32 Index = Vertex(Builder, P-W-H, U-1.f, -1.f, Alpha, A);
			Vertex(Builder, P+W-H, U+1.f, -1.f, Alpha, A);
			Vertex(Builder, P-W+H, U-1.f,  1.f, Alpha, A);
			Vertex(Builder, P+W+H, U+1.f,  1.f, Alpha, A);
			Quad(Builder, Index, 2);
			bDrew = true;
		}
		return bDrew;
	}

	// Bubbles enter the top of the disturbed column in the moving crest's frame.
	// Smaller beads rise slowly. Stop each one at the surface or a shallow bed.
	static bool Bubbles(FDynamicMeshBuilder& Builder, const FDreamWaterSheet& Sheet, FVector3f Sight, float Pixels)
	{
		const FDreamWaterCrest& C = Sheet.Crest;
		if (!C.bReturnSpray || C.Age >= 1.05f || Sheet.WaterDepth < 5.f || Pixels < .36f || Sight.Z >= -1.f) return false;
		const float Alpha = Sheet.Intensity * (1.f - FMath::SmoothStep(.61f,1.05f,C.Age))
			* FMath::SmoothStep(1.f,20.f,-Sight.Z) * FMath::SmoothStep(.36f,1.74f,Pixels);
		if (Alpha < .016f) return false;
		const FVector3f Eye = Sight.GetSafeNormal();
		const FVector3f U = (Eye ^ FVector3f::UpVector).GetSafeNormal(1.e-5f,FVector3f::XAxisVector);
		const FVector3f V = (U ^ Eye).GetSafeNormal();
		const FVector3f F(C.Forward, 0.f), N(C.Out, 0.f);
		bool bAny = false;
		for (int32 J = 0; J < 14; ++J)
		{
			const float A = Variate(C.Seed,J * 4 + 147);
			const float B = Variate(C.Seed,J * 4 + 148);
			const float K = Variate(C.Seed,J * 4 + 149);
			const float T = C.Age - .17f * B;
			if (T <= .0f) continue;
			const float Size = .16f + .78f * K*K;
			const float Depth = FMath::Min(Sheet.WaterDepth - 2.f, C.Size * (.15f + .82f*A));
			const float Below = Depth * (1.f - FMath::Exp(-T*23.f)) - T * (10.f + 26.f*Size);
			const float Width = FMath::Max(Size,.78f/Pixels);
			const float Gain = Alpha * FMath::SmoothStep(1.f,4.f,Below) * FMath::Min(1.f,Size / Width);
			if (Gain < .012f) continue;
			const FVector3f P = Sheet.Foot + F * (C.Size * (B - .47f) - T * C.Speed * .092f)
				+ N * (C.Size * (.26f + K*.73f) + 1.4f*FMath::Sin(A*13.f+T*12.f)) - FVector3f(0.f,0.f,Below);
			const FVector3f W = Width * U, H = Width * V * (.88f + .17f*A);
			const int32 Index = Vertex(Builder, P-W-H,18,-1,Gain,A);
			Vertex(Builder, P+W-H,20,-1,Gain,A);
			Vertex(Builder, P-W+H,18, 1,Gain,A);
			Vertex(Builder, P+W+H,20, 1,Gain,A);
			Quad(Builder, Index, 2);
			bAny = true;
		}
		return bAny;
	}

	static bool Draw(FDynamicMeshBuilder& Builder, const FDreamWaterSheet& Sheet, const FVector3f& Camera, float PixelScale)
	{
		if (!Sheet.Air.IsZero()) { return WindJet(Builder, Sheet, Camera, PixelScale); }
		const FDreamWaterCrest& Crest = Sheet.Crest;
		const FVector3f ToEye = Camera - Sheet.Foot;
		const float Distance = ToEye.Size();
		const float Pixels = PixelScale / FMath::Max(1.f, Distance);
		if (ToEye.Z < 0.f) { return Bubbles(Builder,Sheet,ToEye,Pixels); }
		const float Gain = Sheet.Intensity * FMath::SmoothStep(1.f, 5.f, Pixels * Crest.Size)
			* FMath::SmoothStep(3.f, 24.f, ToEye.Z) * (1.f - FMath::SmoothStep(3600.f, 5600.f, Distance));
		if (Gain < .01f) { return false; }
		const FVector3f F(Crest.Forward, 0.f);
		const FVector3f N(Crest.Out, 0.f);
		const FVector3f Up(0, 0, 1);
		const float Age = Crest.Age;
		const float Launch = Crest.EjectionSpeed();
		const float G = Crest.Gravity;
		const float T = Age * G / FMath::Max(1.f, 2.f * Launch);
		const float Rise = (Launch - 0.5f * G * Age) * Age;
		const float Span = FMath::Min(0.74f * Sheet.DistanceToBank, Crest.Size * 4.0f);
		const float Spread = FMath::Min(Span, Age * Launch * (1.04f + 0.24f * Crest.Seed));
		const float Drive = (-0.19f - 0.27f * Crest.Stern) * Spread;
		bool bDrew = false;
		// A folded, perforated sheet. The foot is wet, the lip rolls out,
		// the centre climbs higher than the edges and the whole fan falls.
		if (Rise > 0.22f && Spread > 0.15f)
		{
			constexpr int32 Segments = 10;
			constexpr int32 Rows = 5;
			const float Opacity = 0.62f * Gain * FMath::SmoothStep(0.f, 0.18f, T) * (1.f - FMath::SmoothStep(.55f, 1.f, T));
			for (int32 Row = 0; Row <= Rows; ++Row)
			{
				const float V = float(Row) / Rows;
				const float Roll = FMath::Sin(V * (1.29f + 0.71f * T));
				for (int32 Column = 0; Column <= Segments; ++Column)
				{
					const float U = 2.f * float(Column) / Segments - 1.f;
					const float Edge = 1.f - 0.56f * U * U;
					const float Jitter = 0.35f * FMath::Sin(7.f * U + 11.f * Crest.Seed) + 0.46f * (Variate(Crest.Seed, Column + 1) - 0.5f);
					const float Along = U * Crest.Size * (0.84f + 0.34f * V + T * 0.24f);
					const float Out = Spread * (0.09f + 0.87f * V * V + 0.16f * Jitter - 0.25f * U);
					const float Height = Rise * Roll * Edge * (1.f + 0.57f * V * Jitter) - (1.f - V) * 2.0f;
					const FVector3f P = Sheet.Foot + F * (Drive + Along) + N * Out + Up * Height;
					const int32 I = Vertex(Builder, P, U, V, Opacity, Crest.Seed);
					if (Column && Row) { Quad(Builder, I - Segments - 2, Segments + 1); }
				}
			}
			bDrew = true;
		}

		// Each streak represents the short exposure of a droplet or a small
		// unresolved group. Broaden subpixel beads only with a matching fade.
		const FVector3f Eye = ToEye / Distance;
		for (int32 I = 0; I < 28; ++I)
		{
			const float A = Variate(Crest.Seed, I * 4 + 10);
			const float B = Variate(Crest.Seed, I * 4 + 11);
			const float C = Variate(Crest.Seed, I * 4 + 12);
			const float D = Variate(Crest.Seed, I * 4 + 13);
			const float Duration = Age - 0.046f * B;
			if (Duration <= 0.f) { continue; }
			const float Vz = Launch * (0.78f + 0.76f * A);
			const float Z = Duration * (Vz - 0.5f * G * Duration);
			if (Z <= 0.16f) { continue; }
			const FVector3f Tangent = F * ((B - 0.26f - 0.59f * Crest.Stern) * Launch)
				+ N * ((0.68f + 0.85f * C) * Launch);
			const FVector3f Travel = Tangent * Duration + F * ((D - .5f) * 1.21f * Crest.Size);
			if (Travel.SizeSquared() >= Span * Span) { continue; }
			const FVector3f P = Sheet.Foot + Travel + Z * Up;
			const FVector3f Speed = Tangent + (Vz - G * Duration) * Up;
			const FVector3f Projected = Speed - Eye * (Eye | Speed);
			const FVector3f Y = Projected.GetSafeNormal(1.e-5f, (Eye ^ F).GetSafeNormal(1.e-5f, Up));
			const FVector3f X = (Eye ^ Y).GetSafeNormal();
			const float Radius = (0.073f + 0.34f * D * D) * FMath::Clamp(Crest.Size / 23.f, 0.48f, 1.5f);
			const float Width = FMath::Max(Radius, 0.77f / Pixels);
			const float Length = Width + FMath::Min(1.85f, 0.0038f * Projected.Size());
			const float Alpha = Gain * FMath::SmoothStep(0.15f, 2.5f, Z)
				* FMath::Min(1.f, Radius * 1.52f / Width) * (0.78f + 0.35f * A);
			if (Alpha < 0.025f) { continue; }
			const FVector3f H = Y * Length;
			const FVector3f W = X * Width;
			const int32 Index = Vertex(Builder, P - W - H, 2, -1, Alpha, A);
			Vertex(Builder, P + W - H, 4, -1, Alpha, A);
			Vertex(Builder, P - W + H, 2, 1, Alpha, A);
			Vertex(Builder, P + W + H, 4, 1, Alpha, A);
			Quad(Builder, Index, 2);
			bDrew = true;
		}
		return bDrew;
	}

	class FSheetProxy final : public FPrimitiveSceneProxy
	{
	public:
		FSheetProxy(UDreamWaterSprayComponent* Component, const TArray<FDreamWaterSheet>& Initial)
			: FPrimitiveSceneProxy(Component), Sheets(Initial),
			  Relevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform())),
			  Material(Component->GetMaterial(0)->GetRenderProxy())
		{}

		virtual SIZE_T GetTypeHash() const override
		{
			static uint8 Type;
			return reinterpret_cast<SIZE_T>(&Type);
		}

		virtual uint32 GetMemoryFootprint() const override
		{
			return uint32(sizeof(*this) + FPrimitiveSceneProxy::GetAllocatedSize() + Sheets.GetAllocatedSize());
		}

		virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance Result;
			Result.bDrawRelevance = IsShown(View);
			Result.bDynamicRelevance = true;
			Result.bRenderInMainPass = ShouldRenderInMainPass();
			Relevance.SetPrimitiveViewRelevance(Result);
			return Result;
		}

		virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& Family,
			uint32 VisibilityMap, FMeshElementCollector& Collector) const override
		{
			if (Sheets.IsEmpty()) { return; }
			for (int32 I = 0; I < Views.Num(); ++I)
			{
				if ((VisibilityMap & (1u << I)) == 0) { continue; }
				const FSceneView& View = *Views[I];
				const FVector3f Camera(View.ViewMatrices.GetViewOrigin() - GetLocalToWorld().GetOrigin());
				const float Scale = FMath::Max(1.f, View.UnscaledViewRect.Width() * 0.5f *
					float(FMath::Abs(View.ViewMatrices.GetViewToClip().M[0][0])));
				FDynamicMeshBuilder Builder(View.GetFeatureLevel(), 2);
				bool bDrew = false;
				for (const FDreamWaterSheet& Sheet : Sheets) { bDrew |= Draw(Builder, Sheet, Camera, Scale); }
				if (bDrew) { Builder.GetMesh(GetLocalToWorld(), Material, SDPG_World, true, false, I, Collector); }
			}
		}

		TArray<FDreamWaterSheet> Sheets;

	private:
		FMaterialRelevance Relevance;
		const FMaterialRenderProxy* Material;
	};
}

UDreamWaterSprayComponent::UDreamWaterSprayComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCanEverAffectNavigation(false);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetMobility(EComponentMobility::Movable);
	SetCastShadow(false);
	SetReceivesDecals(false);
	SetVisibleInRayTracing(false);
	SetTranslucentSortPriority(-1);
}

void UDreamWaterSprayComponent::Publish(TArray<FDreamWaterSheet>&& NewSheets)
{
	if (NewSheets.IsEmpty() && Sheets.IsEmpty()) { return; }
	Sheets = MoveTemp(NewSheets);
	LocalBox.Init();
	for (const FDreamWaterSheet& Sheet : Sheets)
	{
		if (!Sheet.Air.IsZero())
		{
			// Sweep to the fastest parcel, including side launch and mist expansion.
			const FVector Tail = FVector(FVector2D(Sheet.Air), 0.) * Sheet.Crest.Age;
			const FVector Margin(360.);
			LocalBox += FVector(Sheet.Foot) - Margin;
			LocalBox += FVector(Sheet.Foot) + Margin;
			LocalBox += FVector(Sheet.Foot) + Tail - Margin;
			LocalBox += FVector(Sheet.Foot) + Tail + Margin;
			continue;
		}
		// Flight and fan extents are explicitly limited in Draw.
		const FVector Radius(5.0 * Sheet.Crest.Size + 30.0);
		LocalBox += FVector(Sheet.Foot) - Radius;
		LocalBox += FVector(Sheet.Foot) + Radius;
	}
	UpdateBounds();
	SetVisibility(!Sheets.IsEmpty());
	MarkRenderTransformDirty();
	MarkRenderDynamicDataDirty();
}

FBoxSphereBounds UDreamWaterSprayComponent::CalcBounds(const FTransform& Transform) const
{
	return LocalBox.IsValid ? FBoxSphereBounds(LocalBox).TransformBy(Transform)
		: FBoxSphereBounds(Transform.GetLocation(), FVector::OneVector, 1.74);
}

FPrimitiveSceneProxy* UDreamWaterSprayComponent::CreateSceneProxy()
{
	return !Sheets.IsEmpty() && IsValid(GetMaterial(0)) ? new DreamWater::Spray::FSheetProxy(this, Sheets) : nullptr;
}

void UDreamWaterSprayComponent::SendRenderDynamicData_Concurrent()
{
	Super::SendRenderDynamicData_Concurrent();
	if (auto* Proxy = static_cast<DreamWater::Spray::FSheetProxy*>(GetSceneProxy()))
	{
		ENQUEUE_RENDER_COMMAND(DreamWaterRefreshSpray)(
			[Proxy, Copy = Sheets](FRHICommandListImmediate&) mutable
			{
				Proxy->Sheets = MoveTemp(Copy);
			});
	}
}
