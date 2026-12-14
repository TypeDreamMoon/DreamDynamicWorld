// Copyright DreamMoon. All Rights Reserved.

#include "DreamPlantPatch.h"
#include "DreamSurfaceModule.h"
#include "DreamSurfaceSubsystem.h"
#include "DreamWindPassThroughComponent.h"
#include "DreamWindSubsystem.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamPlantPatch)

namespace DreamSurface::Patch
{
	enum { Grass, Fern, Reed, Shrub, Litter, Count };
	const TCHAR* const Names[Count] = { TEXT("Grass"), TEXT("Fern"), TEXT("Reed"), TEXT("Shrub"), TEXT("Litter") };
	constexpr float Heights[Count] = { 40.f, 54.f, 120.f, 78.f, 10.f };
	constexpr float Responsiveness[Count] = { 1.f, 1.0f, 1.f, 0.74f, 0.f };
	constexpr double Floor = 0.75;
}

ADreamPlantPatch::ADreamPlantPatch()
{
	using namespace DreamSurface::Patch;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	// Wind terrain and cover captures must see the bed beneath the canopy.
	Tags.AddUnique(UDreamWindPassThroughComponent::PassThroughTag);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Parent = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/M_DreamPlant.M_DreamPlant")));
	LowParent = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/MI_DreamPlantLow.MI_DreamPlantLow")));
	for (int32 I = 0; I < Count; ++I)
	{
		const TCHAR* Name = Names[I];
		Species.Emplace(FSoftObjectPath(FString::Printf(TEXT("/DreamDynamicWorld/Surface/Meshes/SM_DreamPlant%s.SM_DreamPlant%s"), Name, Name)));
		UInstancedStaticMeshComponent* Part = CreateDefaultSubobject<UInstancedStaticMeshComponent>(FName(Name));
		Part->SetupAttachment(RootComponent);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->bAffectDynamicIndirectLighting = false;
		Part->bAffectDistanceFieldLighting = false;
		Beds.Add(Part);
	}
}

void ADreamPlantPatch::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	// Actors spawned in play are built once in BeginPlay, after their parameters have been set.
	if (!GetWorld() || !GetWorld()->IsGameWorld() || HasActorBegunPlay())
	{
		Rebuild();
	}
}

void ADreamPlantPatch::BeginPlay()
{
	Super::BeginPlay();
	// Material instances built in the editor are transient.
	Rebuild();
}

void ADreamPlantPatch::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	UWorld* World = GetWorld();
	if (!World || IsTemplate() || IsRunningDedicatedServer() || (!World->IsGameWorld() && World->WorldType != EWorldType::Editor))
	{
		return;
	}
	if (UDreamSurfaceSubsystem* Surface = World->GetSubsystem<UDreamSurfaceSubsystem>())
	{
		Surface->RequestPlantMotion(this);
		if (World->IsGameWorld() && !Surface->OnPlantStep.IsBoundToObject(this))
		{
			Surface->OnPlantStep.AddUObject(this, &ADreamPlantPatch::Kick);
		}
	}
	if (!World->IsGameWorld() && HasAnyFlags(RF_WasLoaded) && !Beds.IsEmpty() && Beds[0]
		&& !Cast<UMaterialInstanceDynamic>(Beds[0]->GetMaterial(0)))
	{
		Rebuild();
	}
}

void ADreamPlantPatch::PostUnregisterAllComponents()
{
	if (UDreamSurfaceSubsystem* Surface = GetWorld() ? GetWorld()->GetSubsystem<UDreamSurfaceSubsystem>() : nullptr)
	{
		Surface->OnPlantStep.RemoveAll(this);
		Surface->RequestPlantMotion(this, false);
	}
	Super::PostUnregisterAllComponents();
}

void ADreamPlantPatch::Rebuild()
{
	using namespace DreamSurface::Patch;
	if (Beds.Num() != Count || Species.Num() != Count || IsRunningDedicatedServer())
	{
		return;
	}
	UMaterialInterface* Material = Parent.LoadSynchronous();
	UMaterialInterface* Short = GetActorScale3D().GetAbsMax() <= 1.f ? LowParent.LoadSynchronous() : nullptr;
	if (!Material)
	{
		UE_LOG(LogDreamSurface, Warning, TEXT("Build M_DreamPlant before placing a Dream Plant Patch."));
		return;
	}
	Flying.Reset();
	SetActorTickEnabled(false);
	Kicks.Initialize(Seed ^ 53);
	FRandomStream Stream(Seed);
	TArray<FTransform> Instances[Count];
	auto Unit = [&Stream]() { return double(Stream.FRand()); };
	auto Place = [&](int32 Part, FVector At, double H)
	{
		const double Width = 0.82 + Unit() * 0.36;
		Instances[Part].Emplace(FRotator(0., Unit() * 360., 0.), At, FVector(Width, Width, H / Heights[Part]));
	};
	for (int32 X = -38; X < 38; ++X)
	{
		for (int32 Y = -19; Y < 14; ++Y)
		{
			const double PX = 11.3 * (X + 0.94 * Unit());
			const double PY = 11.3 * (Y + 0.94 * Unit());
			const double Hue = FMath::Sin(PX * 0.027) * FMath::Cos(PY * 0.021);
			const double H = (29. + 19. * Unit() + 9. * Hue) * (1. - 0.34 * FMath::SmoothStep(40., 145., PY));
			const bool bKeep = Unit() < FMath::Clamp(GrassDensity, 0.0f, 1.0f);
			Place(Grass, FVector(PX, PY, -0.7), H);
			if (!bKeep)
			{
				Instances[Grass].Pop(EAllowShrinking::No);
			}
		}
	}
	const auto Cluster = [&](int32 Part, FVector2D At, int32 Number, double Inner, double Outer, double Height, double Range)
	{
		for (int32 I = 0; I < Number; ++I)
		{
			const double A = I * 2.39996 + Unit();
			const double R = Inner + Unit() * (Outer - Inner);
			const FVector Offset(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.);
			Place(Part, FVector(At, 0.) + Offset, Height + Unit() * Range);
		}
	};
	for (const FVector2D& Site : { FVector2D(-278,-32), FVector2D(-186,41), FVector2D(-42,-12), FVector2D(46,34),
		FVector2D(182,-49), FVector2D(158,61), FVector2D(-147,-92), FVector2D(289,42) })
	{
		Cluster(Fern, Site, 3, 16., 26., 46., 18.);
	}
	for (const FVector2D& Site : { FVector2D(-185,-25), FVector2D(-75,48), FVector2D(72,-29), FVector2D(222,-125),
		FVector2D(227,36), FVector2D(-336,-115), FVector2D(46,-134) })
	{
		Cluster(Shrub, Site, 1, 0., 0., 69., 21.);
	}
	for (const FVector2D& Site : { FVector2D(-290,-4), FVector2D(-107,-68), FVector2D(-10,26), FVector2D(113,-18),
		FVector2D(230,-23), FVector2D(182,-165), FVector2D(-208,-127) })
	{
		Cluster(Reed, Site, 12, 7., 29., 95., 51.);
	}
	for (int32 I = 0; I < FMath::Clamp(LitterCount, 0, 512); ++I)
	{
		const double X = (Unit() - 0.5) * 835.;
		const double Y = (Unit() - 0.5) * (I % 3 == 0 ? 292. : 76.);
		Place(Litter, FVector(X, Y, Floor), 10.);
	}

	for (int32 I = 0; I < Count; ++I)
	{
		UInstancedStaticMeshComponent* Part = Beds[I];
		Part->ClearInstances();
		Part->InstancingRandomSeed = (Seed ^ (17389 * (I + 1))) | 1;
		Part->SetStaticMesh(Species[I].LoadSynchronous());
		if (!Part->GetStaticMesh())
		{
			UE_LOG(LogDreamSurface, Warning, TEXT("Missing %s mesh. Run DreamDynamicWorldSetup -PlantMeshes."), Names[I]);
			continue;
		}
		Part->SetCastShadow(bCastPlantShadows && I != Litter);
		Part->SetWorldPositionOffsetDisableDistance(FMath::Max(0, MotionDistance));
		const bool bLow = I == Grass || I == Fern || I == Litter;
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(bLow && Short ? Short : Material, Part);
		MID->SetFlags(RF_Transient);
		MID->SetScalarParameterValue(TEXT("PlantHeight"), Heights[I]);
		MID->SetScalarParameterValue(TEXT("TallPlant"), (I == Reed || I == Shrub) ? 1.f : 0.f);
		MID->SetScalarParameterValue(TEXT("FrondPress"), I == Fern ? 0.92f : 0.0f);
		MID->SetScalarParameterValue(TEXT("ClusterRoots"), I == Grass ? 1.0f : 0.0f);
		MID->SetScalarParameterValue(TEXT("BendResponse"), Responsiveness[I]);
		MID->SetScalarParameterValue(TEXT("Toon"), bToon ? 1.f : 0.f);
		MID->SetScalarParameterValue(TEXT("BendBands"), float(FMath::Clamp(BendBands, 0, 12)));
		Part->SetMaterial(0, MID);
		Part->AddInstances(Instances[I], false, false, false);
	}
}

void ADreamPlantPatch::Kick(FVector At, FVector Velocity, float Radius, float Strength)
{
	using namespace DreamSurface::Patch;
	if (Flying.Num() >= 48 || !Beds.IsValidIndex(Litter) || !Beds[Litter] || IsHidden())
	{
		return;
	}
	const FVector Local = GetActorTransform().InverseTransformPosition(At);
	if (FMath::Abs(Local.Z) > 32. || FMath::Abs(Local.X) > 600. || FMath::Abs(Local.Y) > 400.)
	{
		return;
	}
	UInstancedStaticMeshComponent* Leaves = Beds[Litter];
	const FVector Travel = GetActorTransform().InverseTransformVectorNoScale(Velocity);
	const double Range = FMath::Clamp(double(Radius) + 27., 32., 110.);
	int32 Kicked = 0;
	for (int32 I = 0; I < Leaves->GetInstanceCount() && Flying.Num() < 48 && Kicked < 8; ++I)
	{
		FTransform T;
		if (!Leaves->GetInstanceTransform(I, T) || FVector::DistSquared2D(T.GetLocation(), Local) > Range * Range
			|| Flying.ContainsByPredicate([I](const FLeaf& Leaf) { return I == Leaf.Index; }))
		{
			continue;
		}
		const FVector Away = (T.GetLocation() - Local).GetSafeNormal2D();
		FVector Speed = Away * Kicks.FRandRange(42.f, 145.f) + Travel.GetClampedToMaxSize(380.) * 0.44;
		Speed.Z = Kicks.FRandRange(245.f, 430.f);
		Flying.Add({ I, Speed * Strength, FVector(Kicks.FRandRange(-8.f, 8.f), 5., Kicks.FRandRange(-7.f, 7.f)), 0.f });
		++Kicked;
	}
	if (Kicked)
	{
		SetActorTickEnabled(true);
	}
}

void ADreamPlantPatch::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	using namespace DreamSurface::Patch;
	UInstancedStaticMeshComponent* Leaves = Beds[Litter];
	const UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(this);
	const float Step = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Step * 90.f));
	const float Dt = Step / Steps;
	for (int32 I = Flying.Num() - 1; I >= 0; --I)
	{
		FLeaf& Leaf = Flying[I];
		const int32 LeafIndex = Leaf.Index;
		FTransform T;
		if (!Leaves->GetInstanceTransform(Leaf.Index, T))
		{
			Flying.RemoveAtSwap(I);
			continue;
		}
		FVector P = T.GetLocation();
		const FTransform& Bed = GetActorTransform();
		const FVector Air = Wind ? Bed.InverseTransformVectorNoScale(Wind->SampleWindVelocity(Bed.TransformPosition(P))).GetClampedToMaxSize(720.) : FVector::ZeroVector;
		for (int32 ISub = 0; ISub < Steps; ++ISub)
		{
			Leaf.Age += Dt;
			const FVector Lift = FVector(0., 0., -980. + 115. * FMath::Sin(Leaf.Index * 0.6 + Leaf.Age * 16.));
			Leaf.Speed += (Lift + (Air * 0.36 - Leaf.Speed) * 1.75) * Dt;
			P += Leaf.Speed * Dt;
			const FQuat Spin = FQuat::MakeFromRotationVector(Leaf.Spin * Dt);
			T.SetRotation((Spin * T.GetRotation()).GetNormalized());
			if (P.Z <= Floor)
			{
				P.Z = Floor;
				T.SetRotation(FRotator(0., T.Rotator().Yaw, 0.).Quaternion());
				Flying.RemoveAtSwap(I);
				break;
			}
		}
		T.SetLocation(P);
		Leaves->UpdateInstanceTransform(LeafIndex, T, false, I == 0, false);
	}
	if (Flying.IsEmpty())
	{
		SetActorTickEnabled(false);
	}
}
