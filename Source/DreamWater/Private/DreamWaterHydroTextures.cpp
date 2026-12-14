// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterHydroTextures.h"

#include "DreamWaterHydro.h"
#include "DreamWaterMesh.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSurface.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "PixelFormat.h"
#include "RHI.h"
#include "TextureResource.h"
#include "UObject/Package.h"

bool UDreamWaterDryVolumeComponent::IsUsable() const
{
	const AActor* Owner = GetOwner();
	const FTransform& Frame = GetComponentTransform();
	return bEnabled && IsRegistered() && !IsBeingDestroyed() && (!Owner || !Owner->IsActorBeingDestroyed())
		&& !Extent.ContainsNaN() && Extent.GetMin() > 0. && Frame.IsValid()
		&& (Extent * Frame.GetScale3D().GetAbs()).GetMin() > UE_KINDA_SMALL_NUMBER;
}

bool UDreamWaterDryVolumeComponent::ContainsPosition(FVector Position) const
{
	if (!IsUsable() || Position.ContainsNaN()) { return false; }
	const FVector Local = GetComponentTransform().InverseTransformPosition(Position).GetAbs();
	return Local.X <= Extent.X && Local.Y <= Extent.Y && Local.Z <= Extent.Z;
}

void UDreamWaterDryVolumeComponent::OnRegister()
{
	Super::OnRegister();
	if (UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(this)) { Water->RegisterDryVolume(this); }
}

void UDreamWaterDryVolumeComponent::OnUnregister()
{
	if (UDreamWaterSubsystem* Water = UDreamWaterSubsystem::Get(this)) { Water->UnregisterDryVolume(this); }
	Super::OnUnregister();
}

namespace DreamWater::Hydro
{
	static bool Publish(TObjectPtr<UTexture2D>& Texture, FIntPoint Size, EPixelFormat Format, const void* Pixels, const FIntRect* Dirty)
	{
		if (!FApp::CanEverRender() || GUsingNullRHI || Size.X < 1 || Size.Y < 1 || !Pixels
			|| !UE::PixelFormat::HasCapabilities(Format, EPixelFormatCapabilities::Texture2D)) { return false; }
		const uint32 Bytes = Format == PF_FloatRGBA ? sizeof(FFloat16Color) : sizeof(FLinearColor);
		const int32 Pitch = int32(Bytes) * Size.X;
		if (!Texture || Texture->GetSizeX() != Size.X || Texture->GetSizeY() != Size.Y || Texture->GetPixelFormat() != Format)
		{
			Texture = UTexture2D::CreateTransient(Size.X, Size.Y, Format,
				MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), TEXT("DreamWaterHydro")));
			if (!Texture) { return false; }
			Texture->SRGB = false;
			Texture->NeverStream = true;
			Texture->Filter = Format == PF_FloatRGBA ? TF_Bilinear : TF_Nearest;
			Texture->AddressX = TA_Clamp;
			Texture->AddressY = TA_Clamp;
			FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
			FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Pixels, Pitch * Size.Y);
			Mip.BulkData.Unlock();
			Texture->UpdateResource();
			return true;
		}
		if (!Texture->GetResource()) { return false; }
		const FIntRect Box = Dirty ? *Dirty : FIntRect(FIntPoint::ZeroValue, Size);
		if (Box.Width() <= 0 || Box.Height() <= 0) { return true; }
		struct FUpdate
		{
			FUpdateTextureRegion2D Region;
			TArray<uint8> Data;
			explicit FUpdate(const FIntRect& Rect)
				: Region(Rect.Min.X, Rect.Min.Y, 0, 0, Rect.Width(), Rect.Height()) {}
		};
		FUpdate* Packet = new FUpdate(Box);
		const uint32 RowSize = Bytes * Box.Width();
		Packet->Data.SetNumUninitialized(RowSize * Box.Height());
		const uint8* From = static_cast<const uint8*>(Pixels) + Box.Min.Y * Pitch + Bytes * Box.Min.X;
		for (int32 Row = 0; Row < Box.Height(); ++Row)
		{
			FMemory::Memcpy(Packet->Data.GetData() + RowSize * Row, From + Row * Pitch, RowSize);
		}
		Texture->UpdateTextureRegions(0, 1, &Packet->Region, RowSize, Bytes, Packet->Data.GetData(),
			[Packet](uint8*, const FUpdateTextureRegion2D*) { delete Packet; });
		return true;
	}

	bool Upload(TObjectPtr<UTexture2D>& Texture, FIntPoint Size, TConstArrayView<FFloat16Color> Values, const FIntRect* Dirty)
	{
		return Size.X * Size.Y == Values.Num() && Publish(Texture, Size, PF_FloatRGBA, Values.GetData(), Dirty);
	}

	bool UploadPrecise(TObjectPtr<UTexture2D>& Texture, FIntPoint Size, TConstArrayView<FLinearColor> Values)
	{
		return Size.X * Size.Y == Values.Num() && Publish(Texture, Size, PF_A32B32G32R32F, Values.GetData(), nullptr);
	}

	void FDryMap::Update(const ADreamWaterSurface& Sheet, TObjectPtr<UTexture2D>& Boxes)
	{
		Info = FLinearColor::Transparent;
		if (!Sheet.GetRestGeometry()) { return; }
		Update(UDreamWaterSubsystem::Get(&Sheet), Sheet.GetRestGeometry()->Bounds.TransformBy(Sheet.GetActorTransform()), Boxes);
	}

	void FDryMap::Update(const UDreamWaterSubsystem* Water, const FBox& World, TObjectPtr<UTexture2D>& Boxes)
	{
		Info = FLinearColor::Transparent;
		if (!Water || Water->GetDryVolumes().IsEmpty()) { return; }
		FBox2D Footprint(ForceInit);
		TArray<FLinearColor> Next;
		for (const auto& Entry : Water->GetDryVolumes())
		{
			const UDreamWaterDryVolumeComponent* V = Entry.Get();
			if (!V || !V->IsUsable()) { continue; }
			const FTransform& Frame = V->GetComponentTransform();
			const FVector Extent = V->Extent * Frame.GetScale3D().GetAbs();
			const FVector At = Frame.GetTranslation();
			const FBox Bounds = FBox(-V->Extent, V->Extent).TransformBy(Frame);
			if (World.IsValid && (Bounds.Max.X < World.Min.X || Bounds.Min.X > World.Max.X
				|| Bounds.Max.Y < World.Min.Y || Bounds.Min.Y > World.Max.Y)) { continue; }
			Footprint += FVector2D(Bounds.Min);
			Footprint += FVector2D(Bounds.Max);
			Next.Emplace(float(At.X), float(At.Y), float(At.Z), float(Extent.Size()) + .1f);
			auto Axis = [&](EAxis::Type Dimension, double Radius)
			{
				const FVector N = Frame.GetUnitAxis(Dimension) / Radius;
				Next.Emplace(float(N.X), float(N.Y), float(N.Z), 0.f);
			};
			Axis(EAxis::X, Extent.X);
			Axis(EAxis::Y, Extent.Y);
			Axis(EAxis::Z, Extent.Z);
		}
		if (Next.IsEmpty()) { return; }
		const FVector2D Centre = Footprint.GetCenter();
		for (int32 I = 0; I < Next.Num(); I += 4)
		{
			Next[I].R -= float(Centre.X);
			Next[I].G -= float(Centre.Y);
		}
		const int32 Count = Next.Num() / 4;
		if (Next != Pixels || !Boxes)
		{
			if (!Publish(Boxes, FIntPoint(4, Count), PF_A32B32G32R32F, Next.GetData(), nullptr)) { return; }
			Pixels = MoveTemp(Next);
		}
		Info = FLinearColor(float(Centre.X), float(Centre.Y), float(Footprint.GetExtent().GetMax()) + .1f, float(Count));
	}
}
