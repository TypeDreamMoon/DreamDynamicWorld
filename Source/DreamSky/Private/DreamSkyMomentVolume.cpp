// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyMomentVolume.h"
#include "DreamSkySubsystem.h"
#include "Components/BoxComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"

namespace DreamSky::MomentVolume
{
	template <typename T>
	T* MakeShape(AActor& Owner, const TCHAR* Name, const FColor& Color)
	{
		T* Shape = Owner.CreateDefaultSubobject<T>(Name);
		Shape->SetupAttachment(Owner.GetRootComponent());
		Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shape->SetGenerateOverlapEvents(false);
		Shape->SetCanEverAffectNavigation(false);
		Shape->SetHiddenInGame(true);
		Shape->ShapeColor = Color;
		return Shape;
	}
}

ADreamSkyMomentVolume::ADreamSkyMomentVolume()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	using DreamSky::MomentVolume::MakeShape;
	BoxInner = MakeShape<UBoxComponent>(*this, TEXT("BoxInner"), FColor(120, 200, 255));
	BoxOuter = MakeShape<UBoxComponent>(*this, TEXT("BoxOuter"), FColor(60, 100, 140));
	SphereInner = MakeShape<USphereComponent>(*this, TEXT("SphereInner"), FColor(120, 200, 255));
	SphereOuter = MakeShape<USphereComponent>(*this, TEXT("SphereOuter"), FColor(60, 100, 140));
}

float ADreamSkyMomentVolume::DistanceOutside(const FVector& Location) const
{
	const FTransform& T = GetActorTransform();
	const FVector Scale = T.GetScale3D().GetAbs();
	const FVector Local = T.InverseTransformPositionNoScale(Location);
	if (Shape == EDreamSkyMomentShape::Sphere)
	{
		return float(FMath::Max(Local.Size() - double(Radius) * Scale.GetMax(), 0.0));
	}
	const FVector Half = Extent.ComponentMax(FVector::ZeroVector) * Scale;
	const FVector Out(FMath::Max(FMath::Abs(Local.X) - Half.X, 0.0), FMath::Max(FMath::Abs(Local.Y) - Half.Y, 0.0), FMath::Max(FMath::Abs(Local.Z) - Half.Z, 0.0));
	return float(Out.Size());
}

float ADreamSkyMomentVolume::WeightAt(const FVector& Location) const
{
	const float Outside = DistanceOutside(Location);
	if (Outside <= 0.0f)
	{
		return 1.0f;
	}
	const float Blend = Trigger == EDreamSkyMomentTrigger::Follow ? BlendDistance : 0.0f;
	return Blend > 0.0f ? 1.0f - FMath::SmoothStep(0.0f, Blend, Outside) : 0.0f;
}

void ADreamSkyMomentVolume::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	if (UDreamSkySubsystem* Sky = UDreamSkySubsystem::Get(this))
	{
		Sky->RegisterMomentVolume(this);
	}
}

void ADreamSkyMomentVolume::UnregisterAllComponents(bool bForReregister)
{
	if (!bForReregister)
	{
		if (UDreamSkySubsystem* Sky = UDreamSkySubsystem::Get(this))
		{
			Sky->UnregisterMomentVolume(this);
		}
	}
	Super::UnregisterAllComponents(bForReregister);
}

void ADreamSkyMomentVolume::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	UpdateShapes();
}

void ADreamSkyMomentVolume::BeginPlay()
{
	Super::BeginPlay();
	bWasIn = false;
	bSpent = false;
}

void ADreamSkyMomentVolume::UpdateShapes()
{
	const bool bBox = Shape == EDreamSkyMomentShape::Box;
	const float Blend = Trigger == EDreamSkyMomentTrigger::Follow ? FMath::Max(BlendDistance, 0.0f) : 0.0f;
	if (BoxInner && BoxOuter)
	{
		BoxInner->SetBoxExtent(Extent.ComponentMax(FVector::ZeroVector), false);
		BoxOuter->SetBoxExtent(Extent.ComponentMax(FVector::ZeroVector) + FVector(Blend), false);
		BoxInner->SetVisibility(bBox);
		BoxOuter->SetVisibility(bBox && Blend > 0.0f);
	}
	if (SphereInner && SphereOuter)
	{
		SphereInner->SetSphereRadius(FMath::Max(Radius, 0.0f), false);
		SphereOuter->SetSphereRadius(FMath::Max(Radius, 0.0f) + Blend, false);
		SphereInner->SetVisibility(!bBox);
		SphereOuter->SetVisibility(!bBox && Blend > 0.0f);
	}
}
