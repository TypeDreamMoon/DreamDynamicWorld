// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterBody.h"

#include "DreamWaterMesh.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSurface.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

// ---- The model --------------------------------------------------------------------------------------------------

namespace DreamWater::Model
{
	FDreamWaterState Advance(const FDreamWaterState& State, const FDreamWaterRules& Rules, const FDreamWaterWeather& Weather, float Hours)
	{
		FDreamWaterState Next = State;
		if (Hours <= 0.0f)
		{
			return Next;
		}
		// The rain on the water and on the ground running off into it: mm on the catchment, cm on the water.
		const float Inflow = FMath::Max(Weather.Rain, 0.0f) * Rules.RainAtFull * 0.1f * (1.0f + Rules.CatchmentRatio) * Hours;
		float Level = State.LevelOffset + Inflow;
		// Back toward the usual level: a rise drains out over its outlet (half of it each DrainHours), a fall fills back
		// from the ground water, slowly (RefillHours).
		const float Half = FMath::Max(Level < 0.0f ? Rules.RefillHours : Rules.DrainHours, 0.1f);
		Level *= FMath::Exp(-Hours * UE_LN2 / Half);
		// Evaporation: warm, clear days draw it down.
		const float Warmth = FMath::Clamp((Weather.Temperature + 5.0f) / 25.0f, 0.0f, 1.0f);
		Level -= Rules.EvaporationPerDay * Warmth * (1.0f - 0.67f * FMath::Clamp(Weather.Cloud, 0.0f, 1.0f)) * Hours / 24.0f;
		Next.LevelOffset = FMath::Clamp(Level, -Rules.MaxDrop, Rules.MaxRise);
		// What the rain brings in muddies it; the mud settles.
		const float Turbid = FMath::Min(State.Turbidity + Inflow * Rules.TurbidityPerCm, 1.0f);
		Next.Turbidity = FMath::Clamp(Turbid * FMath::Exp(-Hours * UE_LN2 / FMath::Max(Rules.ClearHours, 0.1f)), 0.0f, 1.0f);
		return Next;
	}

	EDreamWaterBand BandOf(float LevelOffset, const FDreamWaterRules& Rules, EDreamWaterBand Current)
	{
		// A band is left only a couple of cm past its edge, so a level hovering at one does not flicker.
		constexpr float Margin = 2.0f;
		auto Raw = [&Rules](float Offset)
		{
			if (Offset >= Rules.MaxRise - 0.5f)
			{
				return EDreamWaterBand::Overflow;
			}
			if (Offset > Rules.HighAbove)
			{
				return EDreamWaterBand::High;
			}
			return Offset < -Rules.LowBelow ? EDreamWaterBand::Low : EDreamWaterBand::Normal;
		};
		const EDreamWaterBand Here = Raw(LevelOffset);
		if (Here == Current)
		{
			return Current;
		}
		// Moving to a band only once well inside it: the same test a margin further on.
		const float Toward = uint8(Here) > uint8(Current) ? LevelOffset - Margin : LevelOffset + Margin;
		return Raw(Toward) == Here || Here == EDreamWaterBand::Overflow ? Here : Current;
	}
}

namespace DreamWater::Footprint
{
	// A second component on the same actor remains an ordinary rectangular body.
	static const ADreamWaterSurface* OwnerOf(const UDreamWaterBodyComponent& Body)
	{
		const ADreamWaterSurface* Owner = Cast<ADreamWaterSurface>(Body.GetOwner());
		return Owner && Owner->WaterBody.Get() == &Body ? Owner : nullptr;
	}

	struct FReach
	{
		int32 First, Last;
		FVector4f Axes = FVector4f::Zero();
		FVector4f Size = FVector4f::Zero();
		double Error = 0.0;
	};

	// A flood record has neither a slope nor a bank mask. Fit *inside* the strip. In the frame of its chord,
	// keep only the interval common to every pair of banks, between the inside edges of the two end caps.
	// All vertices on a bank are then on the same side of the rectangle, so the straight edges between them
	// cannot cross it either. A bend with no such interval must be split, never filled by its bounding box.
	static FReach Fit(const TArray<DreamWaterMesh::FRow>& Rows, const FTransform& Transform, int32 First, int32 Last)
	{
		FReach Reach{First, Last};
		Reach.Error = 1.0e9 + (Last - First); // split failed fits first, longest first
		const FVector Origin = Transform.TransformPosition(Rows[First].Center);
		const FVector2D Chord(Transform.TransformVector(Rows[Last].Center - Rows[First].Center));
		const double Length = Chord.Size();
		if (Length < UE_KINDA_SMALL_NUMBER)
		{
			return Reach;
		}
		const FVector2D X = Chord / Length;
		FVector2D Y(-X.Y, X.X);
		if ((FVector2D(Transform.TransformVector(Rows[First].Right)) | Y) < 0.0)
		{
			Y = -Y;
		}
		double Start = 0.0, End = Length;
		double Left = -TNumericLimits<double>::Max(), Right = TNumericLimits<double>::Max();
		double Lowest = TNumericLimits<double>::Max(), Highest = -TNumericLimits<double>::Max();
		double Widest = 0.0;
		for (int32 Index = First; Index <= Last; ++Index)
		{
			const DreamWaterMesh::FRow& Row = Rows[Index];
			const FVector Center = Transform.TransformPosition(Row.Center);
			const FVector Side = Transform.TransformVector(Row.Right * Row.HalfWidth);
			const double Across = FVector2D(Center - Origin) | Y;
			const double Radius = FVector2D(Side) | Y;
			Left = FMath::Max(Left, Across - Radius);
			Right = FMath::Min(Right, Across + Radius);
			if (Right <= Left)
			{
				return Reach;
			}
			if (Index == First)
			{
				Start += FMath::Abs(FVector2D(Side) | X);
			}
			if (Index == Last)
			{
				End -= FMath::Abs(FVector2D(Side) | X);
			}
			Widest = FMath::Max(Widest, Radius * 2.0);
			Lowest = FMath::Min(Lowest, Center.Z - FMath::Abs(Side.Z));
			Highest = FMath::Max(Highest, Center.Z + FMath::Abs(Side.Z));
		}
		const FVector2D Middle = FVector2D(Origin) + X * (0.5 * (Start + End)) + Y * (0.5 * (Left + Right));
		// Leave room for the conversion to float in the shared map. Adjacent straight reaches meet at their joint.
		const double Inset = 4.0 * FLT_EPSILON * (Middle.GetAbsMax() + Length + Widest);
		const double Front = First == 0 ? Inset : 0.0;
		const double Back = Last == Rows.Num() - 1 ? Inset : 0.0;
		const FVector2D Center = Middle + X * (0.5 * (Front - Back));
		const double HalfLength = 0.5 * (End - Start - Front - Back);
		const double HalfWidth = 0.5 * (Right - Left) - Inset;
		if (HalfLength <= 0.0 || HalfWidth <= 0.0)
		{
			return Reach;
		}
		Reach.Axes = FVector4f(float(Center.X), float(Center.Y), float(X.X), float(X.Y));
		Reach.Size = FVector4f(float(HalfLength), float(HalfWidth), float(Lowest), 0.0f);
		// Spend the remaining records where the waterline drops over 5 cm or more than a tenth of the strip is lost.
		const double Fraction = ((End - Start) / Length) * ((Right - Left) / Widest);
		Reach.Error = FMath::Max((Highest - Lowest) / 5.0, (1.0 - Fraction) * 10.0);
		return Reach;
	}

	static void FitSurface(const DreamWaterMesh::FGeometry& Geometry, const FTransform& Transform, int32 Budget, TArray<FVector4f>& Out)
	{
		const TArray<DreamWaterMesh::FRow>& Rows = Geometry.Rows;
		TArray<FReach, TInlineAllocator<8>> Parts;
		Parts.Add(Fit(Rows, Transform, 0, Rows.Num() - 1));
		while (Parts.Num() < Budget)
		{
			int32 Worst = INDEX_NONE;
			double Error = 1.0;
			for (int32 Index = 0; Index < Parts.Num(); ++Index)
			{
				const FReach& Part = Parts[Index];
				if (Part.Last - Part.First > 1 && Part.Error > Error)
				{
					Worst = Index;
					Error = Part.Error;
				}
			}
			if (Worst == INDEX_NONE)
			{
				break;
			}
			const int32 First = Parts[Worst].First, Last = Parts[Worst].Last;
			const int32 Middle = First + (Last - First) / 2;
			Parts[Worst] = Fit(Rows, Transform, First, Middle);
			Parts.Add(Fit(Rows, Transform, Middle, Last));
		}
		for (const FReach& Part : Parts)
		{
			if (Part.Size.X > 0.0f)
			{
				Out.Add(Part.Axes);
				Out.Add(Part.Size);
			}
		}
	}
}

// ---- The component ----------------------------------------------------------------------------------------------

UDreamWaterBodyComponent::UDreamWaterBodyComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UDreamWaterBodyComponent::ApplyWorldOffset(const FVector& InOffset, bool bWorldShift)
{
	Super::ApplyWorldOffset(InOffset, bWorldShift);
	if (bBaseKnown)
	{
		BaseHeight += float(InOffset.Z);
		OwnerBaseZ += float(InOffset.Z);
		CausticsDrawn = FVector4f(-1.0e9f);
		InvalidateFloodFootprint();
	}
}

void UDreamWaterBodyComponent::OnRegister()
{
	Super::OnRegister();
	// The usual level: where the component stands, less what it has been lifted by.
	const float Lifted = bMoveOwner && bBaseKnown ? State.LevelOffset : 0.0f;
	BaseHeight = float(GetComponentLocation().Z) - Lifted;
	if (const AActor* Owner = GetOwner())
	{
		OwnerBaseZ = float(Owner->GetActorLocation().Z) - Lifted;
	}
	bBaseKnown = true;
	UpdateCaustics();
	if (UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(GetWorld()))
	{
		Water->RegisterBody(this);
	}
}

#if WITH_EDITOR
void UDreamWaterBodyComponent::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	CausticsDrawn = FVector4f(-1.0e9f);
	UpdateCaustics();
}
#endif

void UDreamWaterBodyComponent::UpdateCaustics()
{
	if (!IsRegistered()) { return; }
	UWorld* World = GetWorld();
	if (!bCaustics || !World || World->IsNetMode(NM_DedicatedServer))
	{
		if (CausticsDecal)
		{
			CausticsDecal->SetVisibility(false);
			CausticsDrawn = FVector4f(-1.0e9f);
		}
		return;
	}
	if (!CausticsDecal)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/DreamDynamicWorld/Water/M_DreamWaterCaustics.M_DreamWaterCaustics"));
		if (!Base || !GetOwner())
		{
			return;
		}
		CausticsMaterial = UMaterialInstanceDynamic::Create(Base, this);
		CausticsDecal = NewObject<UDecalComponent>(GetOwner(), NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
		CausticsDecal->SetupAttachment(this);
		CausticsDecal->SetUsingAbsoluteLocation(true);
		CausticsDecal->SetUsingAbsoluteRotation(true);
		CausticsDecal->SetUsingAbsoluteScale(true);
		CausticsDecal->SetDecalMaterial(CausticsMaterial);
		CausticsDecal->SetFadeScreenSize(0.0f);
		CausticsDecal->RegisterComponent();
	}
	// From just above the surface down past the bottom, over the water's area (the decal's X is its depth, pointing down);
	// again only when the level has moved half a cm or the water's look changed.
	const float Surface = GetSurfaceHeight();
	const float Bottom = GetBottomHeight();
	const FVector4f Now(Surface, State.Turbidity, CausticStrength, Bottom);
	const FLinearColor Look(CausticSize, CausticSpeed, CausticFadeDepth, CausticDispersion);
	if (FMath::Abs(Now.X - CausticsDrawn.X) < 0.5f && FMath::Abs(Now.Y - CausticsDrawn.Y) < 0.01f
		&& Now.Z == CausticsDrawn.Z && Now.W == CausticsDrawn.W && Look == CausticsLookDrawn)
	{
		return;
	}
	CausticsDrawn = Now;
	CausticsLookDrawn = Look;
	const FVector At = GetComponentLocation();
	CausticsDecal->SetWorldLocationAndRotation(FVector(At.X, At.Y, 0.5 * (Surface + Bottom)), FRotator(-90.0, GetComponentRotation().Yaw, 0.0));
	CausticsDecal->DecalSize = FVector(0.5 * (Surface - Bottom) + 30.0, Extent.Y, Extent.X);
	CausticsDecal->MarkRenderStateDirty();
	CausticsDecal->SetVisibility(true);
	CausticsMaterial->SetVectorParameterValue(TEXT("WaterSurface"), FLinearColor(Surface, State.Turbidity, CausticStrength, Bottom));
	CausticsMaterial->SetVectorParameterValue(TEXT("CausticLook"), Look);
}

void UDreamWaterBodyComponent::OnUnregister()
{
	if (CausticsDecal)
	{
		CausticsDecal->DestroyComponent();
		CausticsDecal = nullptr;
		CausticsMaterial = nullptr;
		CausticsDrawn = FVector4f(-1.0e9f);
	}
	if (UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(GetWorld()))
	{
		Water->UnregisterBody(this);
	}
	Super::OnUnregister();
}

void UDreamWaterBodyComponent::SetState(const FDreamWaterState& NewState)
{
	State.LevelOffset = FMath::Clamp(NewState.LevelOffset, -Rules.MaxDrop, Rules.MaxRise);
	State.Turbidity = FMath::Clamp(NewState.Turbidity, 0.0f, 1.0f);
	ApplyLevel();
}

void UDreamWaterBodyComponent::Advance(const FDreamWaterWeather& Weather, float Hours)
{
	if (bHold)
	{
		return;
	}
	State = DreamWater::Model::Advance(State, Rules, Weather, Hours);
	ApplyLevel();
}

void UDreamWaterBodyComponent::ApplyLevel()
{
	const EDreamWaterBand Was = Band;
	Band = DreamWater::Model::BandOf(State.LevelOffset, Rules, Band);
	if (Band != Was)
	{
		// Either callback may unload this body. Do not recreate its decal or move its owner afterwards.
		const TWeakObjectPtr<UDreamWaterBodyComponent> Self(this);
		const bool bWasRegistered = IsRegistered();
		auto Removed = [&]()
		{
			return !Self.IsValid() || IsBeingDestroyed() || (bWasRegistered && !IsRegistered())
				|| (GetOwner() && GetOwner()->IsActorBeingDestroyed());
		};
		OnBandChangedNative.Broadcast(this, Was, Band);
		if (Removed()) { return; }
		OnBandChanged.Broadcast(this, Was, Band);
		if (Removed()) { return; }
	}
	UpdateCaustics();
	// The actor it is on rides on the level (not by less than half a cm a move).
	AActor* Owner = bMoveOwner && IsRegistered() ? GetOwner() : nullptr;
	if (Owner && bBaseKnown)
	{
		FVector At = Owner->GetActorLocation();
		const double Want = OwnerBaseZ + State.LevelOffset;
		if (FMath::Abs(At.Z - Want) > 0.5)
		{
			At.Z = Want;
			Owner->SetActorLocation(At);
		}
	}
}

bool UDreamWaterBodyComponent::QueryHeightsAt(FVector Position, double& OutSurfaceHeight, double& OutBottomHeight, float* OutDepth,
	const AActor* Hull, float* OutTurbidity) const
{
	if (OutDepth)
	{
		*OutDepth = 0.0f;
	}
	if (const ADreamWaterSurface* Owner = DreamWater::Footprint::OwnerOf(*this))
	{
		FDreamWaterHydroSample Column;
		if (!Owner->QueryWetColumn(Position, Column, Hull)) { return false; }
		OutSurfaceHeight = Column.RestHeight;
		OutBottomHeight = Column.BottomHeight;
		if (OutTurbidity) { *OutTurbidity = Column.Turbidity; }
		if (OutDepth && Position.Z >= OutBottomHeight)
		{
			*OutDepth = float(FMath::Max(OutSurfaceHeight - Position.Z, 0.0));
		}
		return true;
	}

	// The original body keeps its unscaled rectangle, as-placed height and float depth arithmetic.
	if (const UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(this); Water && Water->IsDryAt(Position, Hull)) { return false; }
	if (OutTurbidity) { *OutTurbidity = GetTurbidity(); }
	const FVector Local = GetComponentTransform().InverseTransformPositionNoScale(Position);
	if (!(FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y))
	{
		return false;
	}
	OutSurfaceHeight = GetSurfaceHeight();
	OutBottomHeight = GetBottomHeight();
	if (OutDepth && Position.Z >= OutBottomHeight)
	{
		*OutDepth = FMath::Max(GetSurfaceHeight() - float(Position.Z), 0.0f);
	}
	return true;
}

bool UDreamWaterBodyComponent::IsConnectedTo(const UDreamWaterBodyComponent* Other) const
{
	if (!IsValid(Other)) { return false; }
	if (Other == this) { return true; }
	const ADreamWaterSurface* A = DreamWater::Footprint::OwnerOf(*this);
	const ADreamWaterSurface* B = DreamWater::Footprint::OwnerOf(*Other);
	if (!A || !B || A->GetWorld() != B->GetWorld()) { return false; }
	auto Connects = [](const ADreamWaterSurface* From, const ADreamWaterSurface* To)
	{
		const ADreamWaterRiver* River = Cast<ADreamWaterRiver>(From);
		return From->ConfluenceTarget.Get() == To || (River && River->InletTarget.Get() == To);
	};
	return Connects(A, B) || Connects(B, A);
}

bool UDreamWaterBodyComponent::Covers(FVector Position) const
{
	double Surface, Bottom;
	return QueryHeightsAt(Position, Surface, Bottom);
}

float UDreamWaterBodyComponent::GetDepthBelowSurface(FVector Position) const
{
	double Surface, Bottom;
	float Below = 0.0f;
	QueryHeightsAt(Position, Surface, Bottom, &Below);
	return Below;
}

TArray<FVector4f> UDreamWaterBodyComponent::BuildFloodRecords(const TArray<UDreamWaterBodyComponent*>& Bodies, int32 MaxRecords)
{
	TArray<FVector4f> Out;
	TArray<const ADreamWaterSurface*, TInlineAllocator<8>> Sheets, Rivers;
	for (const UDreamWaterBodyComponent* Body : Bodies)
	{
		if (Out.Num() / 2 >= MaxRecords)
		{
			return Out;
		}
		if (!IsValid(Body))
		{
			continue;
		}
		if (const ADreamWaterSurface* Owner = DreamWater::Footprint::OwnerOf(*Body))
		{
			// Never substitute the water body's bounding rectangle, even during a failed rebuild.
			if (const DreamWaterMesh::FGeometry* Geometry = Owner->GetRestGeometry(); Geometry && Geometry->IsValid() && Owner->HasWater())
			{
				(Geometry->bRiver ? Rivers : Sheets).Add(Owner);
			}
			continue;
		}
		const FVector At = Body->GetComponentLocation();
		const double Yaw = FMath::DegreesToRadians(Body->GetComponentRotation().Yaw);
		Out.Add(FVector4f(float(At.X), float(At.Y), float(FMath::Cos(Yaw)), float(FMath::Sin(Yaw))));
		Out.Add(FVector4f(float(Body->Extent.X), float(Body->Extent.Y), Body->GetSurfaceHeight(), Body->GetTurbidity()));
	}

	auto Append = [&Out](const ADreamWaterSurface& Owner, int32 Budget)
	{
		UDreamWaterBodyComponent* Body = Owner.WaterBody.Get();
		const FTransform& Transform = Owner.GetActorTransform();
		if (Body->FloodBudget != Budget || !Body->FloodTransform.Equals(Transform, 0.0))
		{
			Body->FloodFootprint.Reset();
			DreamWater::Footprint::FitSurface(*Owner.GetRestGeometry(), Transform, Budget, Body->FloodFootprint);
			Body->FloodBudget = Budget;
			Body->FloodTransform = Transform;
		}
		for (int32 I = 0; I + 1 < Body->FloodFootprint.Num(); I += 2)
		{
			FVector4f Level = Body->FloodFootprint[I + 1];
			if (!Body->bMoveOwner) { Level.Z += Body->GetLevelOffset(); }
			Level.W = Body->GetTurbidity();
			Out.Add(Body->FloodFootprint[I]);
			Out.Add(Level);
		}
	};
	for (const ADreamWaterSurface* Sheet : Sheets)
	{
		if (Out.Num() / 2 >= MaxRecords)
		{
			return Out;
		}
		Append(*Sheet, 1);
	}
	// Share the remaining slots without letting a long river evict the ponds already in play.
	for (int32 I = 0; I < Rivers.Num() && Out.Num() / 2 < MaxRecords; ++I)
	{
		Append(*Rivers[I], FMath::DivideAndRoundUp(MaxRecords - Out.Num() / 2, Rivers.Num() - I));
	}
	return Out;
}
