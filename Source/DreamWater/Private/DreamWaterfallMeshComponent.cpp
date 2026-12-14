// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterfallMeshComponent.h"

#include "DynamicMeshBuilder.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialRelevance.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "RenderingThread.h"
#include "SceneInterface.h"
#include "SceneView.h"

namespace DreamWater::Cascade
{
	static float Unit(int32 I)
	{
		uint32 V = 0x45d9f3bu * uint32(I + 11);
		V = 0x7feb352du * (V ^ (V >> 16));
		return float((V ^ (V >> 15)) >> 8) / 16777216.f;
	}

	static int32 Vertex(FDynamicMeshBuilder& Mesh, FVector3f P, float U, float V, float Fade, float Phase)
	{
		FDynamicMeshVertex A(P, FVector2f(U, V), FColor::White);
		A.TextureCoordinate[1] = FVector2f(Fade, Phase);
		return Mesh.AddVertex(A);
	}

	static void Quad(FDynamicMeshBuilder& Mesh, int32 Start, int32 Stride)
	{
		Mesh.AddTriangle(Start, Start + 1, Start + Stride);
		Mesh.AddTriangle(Start + 1, Start + Stride + 1, Start + Stride);
	}

	// Geometry and the material share launch time. A particular crease falls along
	// the gravity arc instead of scrolling at constant speed in world height.
	static FVector3f Path(const FDreamWaterfallFrame& F, float U, float V, float Motion, float Scale)
	{
		const float Rad = 6.2831853f * U;
		const float Fold = FMath::Sin(3.f * Rad + .59f) + .51f * FMath::Cos(7.f * Rad - .74f);
		const float Pulse = FMath::Sin(7.85398f * Motion + 1.86f * Rad) + .41f * FMath::Cos(13.74447f * Motion - 3.f * Rad);
		const float Arc = V * (1.f - V) * 4.f;
		const float X = V * F.Travel() - (1.f - V) * 10.f + Scale * Arc * (.27f * Fold + .13f * Pulse);
		const float Y = F.Width * (U - .5f) * (1.f + .046f * V * V) + Scale * Arc * (.031f * Pulse + .014f * Fold);
		const float Z = -F.Height() * V * V + Scale * Arc * (.027f * Pulse + .018f * Fold) - V * 4.f;
		return FVector3f(X, Y, Z);
	}

	static void Sheet(FDynamicMeshBuilder& Mesh, const FDreamWaterfallFrame& F, int32 Across, int32 Along, float Scale)
	{
		// Clip to the exact wet interval when flow stops or restarts: the falling
		// front should not jump a whole row per frame when viewed from a distance.
		for (int32 J = 0; J <= Along; ++J)
		{
			const float V = FMath::Lerp(F.Youngest, F.Oldest, float(J) / Along);
			const float Motion = V * F.Flight - F.Clock;
			const float Tail = F.Youngest > 0.f ? FMath::SmoothStep(0.f, .043f, V - F.Youngest) : 1.f;
			const float Front = F.Oldest < 1.f ? FMath::SmoothStep(0.f, .034f, F.Oldest - V) : 1.f;
			for (int32 I = 0; I <= Across; ++I)
			{
				const float U = float(I) / Across;
				const float Feed = .86f + .087f * FMath::Sin(36.f * U + .51f) + .059f * FMath::Cos(83.f * U - .3f);
				// Wet slivers curl over the lip before breaking apart.
				const float Neck = 1.f - FMath::SmoothStep(0.f, .11f, V);
				const float Fold = FMath::Cos(44.f * U + 6.2831853f * Motion);
				FVector3f P = Path(F, U, V, Motion, Scale);
				P.X -= Neck * FMath::Min(Scale * .18f, 19.f) * (.78f + .22f * Fold);
				P.Z -= Neck * FMath::Min(Scale * .066f, 4.5f) * (.85f + .15f * Fold);
				const int32 N = Vertex(Mesh, P, 6.f + U, V, F.Discharge * Feed * Tail * Front, Motion);
				if (I && J) { Quad(Mesh, N - Across - 2, Across + 1); }
			}
		}
	}

	static void Forks(FDynamicMeshBuilder& Mesh, const FDreamWaterfallFrame& F, float Scale, bool bNear)
	{
		// Narrow ropes shear off the main sheet. A second full-width sheet would
		// cover its holes, especially when viewed almost face on.
		const int32 Count = bNear ? 9 : 4;
		const int32 Along = bNear ? 20 : 10;
		for (int32 K = 0; K < Count; ++K)
		{
			const float A = Unit(K * 3 + 1501), B = Unit(K * 3 + 1502), C = Unit(K * 3 + 1503);
			const float Lane = FMath::Frac(.036f + K * .618034f);
			const float Start = .09f + A * .38f;
			const float Begin = FMath::Max(Start, F.Youngest);
			if (Begin >= F.Oldest) { continue; }
			for (int32 J = 0; J <= Along; ++J)
			{
				const float V = FMath::Lerp(Begin, F.Oldest, float(J) / Along);
				const float S = (V - Start) / (1.f - Start);
				const float Motion = V * F.Flight - F.Clock;
				const float Pulse = FMath::Sin(10.99557f * Motion + 13.f * C);
				const float Arch = 4.f * S * (1.f - S);
				const float Sign = B > .48f ? 1.f : -1.f;
				const float Width = (.009f + .018f * A) * (.75f + .28f * Pulse) * (1.f - .36f * S);
				const float Split = Arch * Sign * (.027f + .024f * C);
				const float Wet = F.Discharge * FMath::SmoothStep(0.f, .16f, S) * (.72f + .2f * Pulse);
				for (int32 I = 0; I < 3; ++I)
				{
					const float D = float(I - 1);
					FVector3f P = Path(F, Lane, V, Motion, Scale);
					P.Y += F.Width * (D * Width + Split);
					P.X += Scale * Arch * Sign * (.23f + .42f * C + .07f * Pulse + .06f * (1.f - D * D));
					const int32 N = Vertex(Mesh, P, 7.75f + .5f * D, V, Wet, Motion + 13.f * A);
					if (J && I) { Quad(Mesh, N - 4, 3); }
				}
			}
		}
	}

	// Several short, unequal crowns rise from the actual contact strip. Individual
	// sheets flare outward and fall back into the pool, below the detached drops.
	static void Crowns(FDynamicMeshBuilder& Mesh, const FDreamWaterfallFrame& F, const FVector3f& Origin,
		float Radius, float Power, bool bNear)
	{
		const int32 Count = bNear ? 13 : 7;
		const int32 Steps = bNear ? 9 : 5;
		for (int32 K = 0; K < Count; ++K)
		{
			const float A = Unit(2600 + K * 3), B = Unit(2601 + K * 3), C = Unit(2602 + K * 3);
			const float Lane = (K + .22f + .56f * C) / Count - .5f;
			const float Phase = F.Clock * (.71f + .79f * A) + B;
			const float Pulse = .5f + .5f * FMath::Cos(6.2831853f * Phase);
			const float Reach = Radius * (.13f + .29f * B + .15f * Pulse);
			const float Height = Radius * (.044f + .103f * Pulse + .066f * C) * FMath::Min(1.2f, Power);
			const float Span = FMath::Min(.113f * F.Width, Radius * .24f);
			for (int32 J = 0; J <= Steps; ++J)
			{
				const float V = float(J) / Steps;
				const float Arch = 4.f * V * (1.f - V);
				for (int32 I = 0; I <= 4; ++I)
				{
					const float D = .5f * I - 1.f;
					const float Curve = 1.f - .33f * D * D + .13f * FMath::Sin(3.f * D + Phase * 5.7f);
					const FVector3f P = Origin + FVector3f((C < .2f ? -.6f : 1.f) * Reach * V * Curve,
						Lane * F.Width + Span * (D * (.61f + .77f * V) + (A - .5f) * V),
						Height * Arch * Curve - 2.f);
					const int32 N = Vertex(Mesh, P, 13.65f + .5f * D, V, Power * (.55f + .36f * Pulse), V * .48f - Phase);
					if (J && I) { Quad(Mesh, N - 6, 5); }
				}
			}
		}
	}

	// Beads leave a moving fold with the fold's launch time and tangent. Ballistic
	// flight then stretches their shape and steers them away from the curtain.
	// Do not divide the whole clock by the changing fall time at a tidal basin.
	static void Breakup(FDynamicMeshBuilder& Mesh, const FDreamWaterfallFrame& F, FVector3f Eye,
		float Scale, float Focal, float Pixels, bool bNear)
	{
		if (Scale < .5f || F.Flight < .06f || Pixels < 65.f) { return; }
		const int32 Count = bNear ? 360 : 75;
		const float Quality = FMath::SmoothStep(65.f, 157.f, Pixels);
		const float Force = FMath::Min(1.f, F.Discharge) * Quality;
		for (int32 I = 0; I < Count; ++I)
		{
			const int32 Seed = 8416 + I * 7;
			const float Lane = Unit(Seed), Shape = Unit(Seed+1), Jitter = Unit(Seed+2);
			const float Start = .061f + Unit(Seed+3) * .59f;
			const float Span = FMath::Min(.97f, F.Flight * (1.f - Start));
			const float Period = .78f + .44f * Unit(Seed+4);
			const float Elapsed = FMath::Frac(F.Clock / Period + Jitter) * Period;
			const float Age = Elapsed / FMath::Max(.001f, FMath::Min(Span, Period));
			if (Age >= 1.f) { continue; }
			const float V = Start + Elapsed / F.Flight;
			if (V < F.Youngest || V > F.Oldest) { continue; }
			const float Motion = V * F.Flight - F.Clock;
			const float U = FMath::Clamp(.014f + .972f * Lane + .023f * FMath::Sin(Motion * 6.2831853f + Shape * 8.f), 0.f, 1.f);
			const FVector3f Base = Path(F, U, Start, Motion, Scale);
			FVector3f Velocity = (Path(F, U, Start+.006f, Motion, Scale) - Base) / (.006f * F.Flight);
			const float Sign = Shape < .32f ? -1.f : 1.f;
			Velocity.X += Sign * Scale * (.36f + Unit(Seed+5) * .94f);
			Velocity.Y += (Lane - .5f + .59f * (Jitter - .5f)) * Scale;
			const FVector3f P = Base + Velocity * Elapsed + FVector3f(0.f,0.f,-.5f * F.Gravity * Elapsed * Elapsed);
			if (P.Z < -F.Height()) { continue; }
			Velocity.Z -= Elapsed * F.Gravity;
			const FVector3f View = (Eye - P).GetSafeNormal(1.e-6f, FVector3f::XAxisVector);
			const FVector3f Screen = Velocity - View * (Velocity | View);
			const float Size = FMath::Min(Scale * .071f, .51f + 2.18f * FMath::Square(Unit(Seed+6)));
			const float Width = FMath::Max(Size, .82f * (Eye-P).Size() / Focal);
			const float Opacity = Force * FMath::SmoothStep(0.f, .15f, Age) * (1.f-FMath::SmoothStep(.58f, 1.f, Age))
				* FMath::Square(Size / Width) * (I < 75 ? .86f : .63f * FMath::SmoothStep(128.f, 370.f, Pixels));
			if (Opacity < .008f) { continue; }
			const FVector3f Axis = Screen.GetSafeNormal(1.e-6f, FVector3f::ZAxisVector);
			const FVector3f W = (View ^ Axis) * Width;
			const FVector3f H = Axis * (Width + .0055f * Screen.Size());
			const int32 N = Vertex(Mesh, P-W-H, 14.32f, -1.f, Opacity, Jitter);
			Vertex(Mesh, P+W-H, 15.32f, -1.f, Opacity, Jitter);
			Vertex(Mesh, P-W+H, 14.32f, 1.f, Opacity, Jitter);
			Vertex(Mesh, P+W+H, 15.32f, 1.f, Opacity, Jitter);
			Quad(Mesh, N, 2);
		}
	}

	static void Impact(FDynamicMeshBuilder& Mesh, const FDreamWaterfallFrame& F, FVector3f Camera, bool bNear, float PixelSize)
	{
		const float Q = FMath::Min(F.Discharge, 1.55f);
		const float Power = FMath::Min(1.35f, FMath::Sqrt(F.Impact) * Q);
		const FVector3f Origin(F.Travel(), 0.f, -F.Height());
		const float Radius = FMath::Min3(F.Height() * .48f, F.Width * .56f, 470.f);
		const FVector3f View = (Camera - Origin).GetSafeNormal(1.e-6f, FVector3f::XAxisVector);
		const FVector3f Side = (View ^ FVector3f::ZAxisVector).GetSafeNormal(1.e-6f, FVector3f::YAxisVector);
		const FVector3f Up = (Side ^ View).GetSafeNormal();
		if (Power > .01f) { Crowns(Mesh, F, Origin, Radius, Power, bNear); }

		// Mist rises in small intermittent pockets instead of veiling the entire
		// pool. Only the fine fraction drifts appreciably with the wind.
		const int32 MistCount = bNear ? 31 : 9;
		const int32 Count = MistCount + (bNear ? 295 : 55);
		for (int32 I = 0; I < Count; ++I)
		{
			const bool bMist = I < MistCount;
			const int32 Index = bMist ? I + 400 : I - MistCount;
			const float A = Unit(Index * 4), B = Unit(Index * 4 + 1), C = Unit(Index * 4 + 2), D = Unit(Index * 4 + 3);
			const float Launch = FMath::Min(F.Flight * F.Gravity * (.092f + .278f * A), 495.f);
			const float Life = bMist ? (1.07f + C * 1.15f) : 2.f * Launch / F.Gravity;
			const float Age = FMath::Frac(F.Clock / FMath::Max(.04f, Life) + D);
			const float Alpha = FMath::SmoothStep(0.f, .15f, Age) * (1.f - FMath::SmoothStep(.49f, 1.f, Age));
			const float T = Age * Life;
			const float Lane = (B - .5f) * .98f;
			const FVector3f Base = Origin + FVector3f(.16f * Radius * (D - .4f), Lane * F.Width, 3.f);
			const float Rise = bMist ? Radius * Age * (.21f + .61f * A) : (Launch - .5f * F.Gravity * T) * T;
			const float Speed = bMist ? Radius * .36f / Life : Launch * (.35f + .45f * B);
			const float Bearing = (C - .5f) * 4.65f;
			const FVector3f Horizontal(Speed * FMath::Cos(Bearing), Speed * FMath::Sin(Bearing), 0.f);
			const FVector3f Drift = F.Wind * (T * Age * (bMist ? .24f : .016f));
			const FVector3f P = Base + Horizontal * T + FVector3f(0.f, 0.f, Rise) + Drift;
			const float Size = bMist ? Radius * (.108f + .25f * Age) : (.73f + 2.27f * D);
			const float Width = bMist ? Size : FMath::Max(Size, .74f * PixelSize);
			const float Opacity = Alpha * (bMist ? Q * F.Mist * .108f : Power * .79f * FMath::Square(Size / Width));
			if (Opacity < .003f) { continue; }
			FVector3f W = Side * Width;
			FVector3f H = Up * (Width * .83f);
			if (!bMist)
			{
				const FVector3f Velocity = Horizontal + FVector3f(0.f, 0.f, Launch - F.Gravity * T);
				const FVector3f Projected = Velocity - View * (Velocity | View);
				const FVector3f Axis = Projected.GetSafeNormal(1.e-6f, Up);
				W = (View ^ Axis) * Width;
				H = Axis * (Width * 1.14f + .007f * Projected.Size());
			}
			const float X = bMist ? 10.f : 14.82f;
			const float Half = bMist ? 1.f : .5f;
			const int32 N = Vertex(Mesh, P - W - H, X - Half, -1.f, Opacity, A + .08f * Age);
			Vertex(Mesh, P + W - H, X + Half, -1.f, Opacity, A + .08f * Age);
			Vertex(Mesh, P - W + H, X - Half, 1.f, Opacity, A + .08f * Age);
			Vertex(Mesh, P + W + H, X + Half, 1.f, Opacity, A + .08f * Age);
			Quad(Mesh, N, 2);
		}
		if (Power <= .01f) { return; }

		// Low aerated swash follows, widening in the current and losing coherence.
		const int32 Divisions = bNear ? 72 : 28;
		for (int32 K = 0; K < 3; ++K)
		{
			const float Age = FMath::Frac(F.Clock * .52f + float(K) / 3.f);
			const float Alpha = Power * FMath::SmoothStep(0.f, .13f, Age) * (1.f - FMath::SmoothStep(.32f, .99f, Age));
			for (int32 Row = 0; Row <= 3; ++Row)
			{
				const float V = float(Row) / 3.f;
				for (int32 I = 0; I <= Divisions; ++I)
				{
					const float U = float(I) / Divisions;
					const float R = (U - .5f) * 3.83f;
					const float Seed = .73f * FMath::Cos(11.f * R + K) + .5f * FMath::Sin(21.f * R + Age * 5.f)
						+ .49f * FMath::Sin(6.f * R - Age * 2.f + K);
					const float Range = (.06f + Age + V * (.31f + .05f * Seed) + .047f * Seed) * Radius;
					const float Lift = (.5f + V * (1.f - V) * 4.f) * (1.f - Age) * Radius * .027f;
					const FVector3f P = Origin + FVector3f(Range * FMath::Cos(R), (Range + .4f * F.Width) * FMath::Sin(R),
						Lift + 2.7f + Seed * 2.2f);
					const int32 N = Vertex(Mesh, P, 12.f + U, V, Alpha, Age + 3.17f * K);
					if (I && Row) { Quad(Mesh, N - Divisions - 2, Divisions + 1); }
				}
			}
		}
	}

	class FWaterfallProxy final : public FPrimitiveSceneProxy
	{
	public:
		explicit FWaterfallProxy(UDreamWaterfallMeshComponent* Source)
			: FPrimitiveSceneProxy(Source), F(Source->Frame()), Relevance(Source->GetMaterialRelevance(GetScene().GetShaderPlatform())),
			  Material(Source->GetMaterial(0)->GetRenderProxy()) {}
		virtual SIZE_T GetTypeHash() const override
		{
			static uint8 Type;
			return reinterpret_cast<SIZE_T>(&Type);
		}
		virtual uint32 GetMemoryFootprint() const override { return uint32(sizeof(*this) + FPrimitiveSceneProxy::GetAllocatedSize()); }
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
			if (F.Youngest >= F.Oldest || F.Width <= 0.f || F.Discharge < .001f) { return; }
			const FMatrix ToLocal = GetLocalToWorld().InverseFast();
			for (int32 I = 0; I < Views.Num(); ++I)
			{
				if (!(VisibilityMap & (1u << I))) { continue; }
				const FSceneView& View = *Views[I];
				const FVector3f Eye(FVector(ToLocal.TransformPosition(View.ViewMatrices.GetViewOrigin())));
				const FVector3f Landing(F.Travel(), 0.f, -F.Height());
				const float Focal = FMath::Max(1.f, .5f * View.UnscaledViewRect.Width() * float(View.ViewMatrices.GetViewToClip().M[0][0]));
				const float Distance = FMath::Max(1.f, (Eye - Landing * .5f).Size());
				const float Pixels = Focal * FMath::Max(F.Height(), F.Width) / Distance;
				const bool bNear = F.bFine && Pixels > 124.f && View.GetFeatureLevel() >= ERHIFeatureLevel::SM5;
				const float Scale = FMath::Min3(.2f * F.Travel() + .02f * F.Height(), .156f * F.Width, 110.f);
				// Preserve the two full-precision UV pairs, including launch seconds.
				FDynamicMeshBuilder Mesh(View.GetFeatureLevel(), 2, 0, false);
				Sheet(Mesh, F, bNear ? 48 : 24, bNear ? 32 : 16, Scale);
				if (Pixels > 32.f) { Forks(Mesh, F, Scale, bNear); }
				Breakup(Mesh, F, Eye, Scale, Focal, Pixels, bNear);
				if (F.HasImpact() && Pixels > 9.f) { Impact(Mesh, F, Eye, bNear, (Eye - Landing).Size() / Focal); }
				Mesh.GetMesh(GetLocalToWorld(), Material, SDPG_World, true, false, I, Collector);
			}
		}
		FDreamWaterfallFrame F;
	private:
		FMaterialRelevance Relevance;
		const FMaterialRenderProxy* Material;
	};
}

UDreamWaterfallMeshComponent::UDreamWaterfallMeshComponent()
{
	SetCanEverAffectNavigation(false);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetMobility(EComponentMobility::Movable);
	SetCastShadow(false);
	SetReceivesDecals(false);
	SetVisibleInRayTracing(false);
	SetTranslucentSortPriority(-1);
}

FPrimitiveSceneProxy* UDreamWaterfallMeshComponent::CreateSceneProxy()
{
	return IsValid(GetMaterial(0)) ? new DreamWater::Cascade::FWaterfallProxy(this) : nullptr;
}

FBoxSphereBounds UDreamWaterfallMeshComponent::CalcBounds(const FTransform& Transform) const
{
	const FVector Centre(State.Travel() * .5f, 0., -State.Height() * .5f);
	const FVector Extent = Centre.GetAbs() + FVector(1580.f + State.Width * .64f);
	return FBoxSphereBounds(Centre, Extent, Extent.Size()).TransformBy(Transform);
}

void UDreamWaterfallMeshComponent::Publish(const FDreamWaterfallFrame& Value)
{
	const bool bBounds = State.Width != Value.Width || State.Speed != Value.Speed || State.Flight != Value.Flight || State.Gravity != Value.Gravity;
	State = Value;
	if (bBounds) { UpdateBounds(); MarkRenderTransformDirty(); }
	MarkRenderDynamicDataDirty();
}

void UDreamWaterfallMeshComponent::SendRenderDynamicData_Concurrent()
{
	Super::SendRenderDynamicData_Concurrent();
	if (auto* Proxy = static_cast<DreamWater::Cascade::FWaterfallProxy*>(GetSceneProxy()))
	{
		ENQUEUE_RENDER_COMMAND(DreamWaterRefreshWaterfall)(
			[Proxy, Copy = State](FRHICommandListImmediate&) { Proxy->F = Copy; });
	}
}
