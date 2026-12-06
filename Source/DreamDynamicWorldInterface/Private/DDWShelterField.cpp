// Copyright DreamMoon. All Rights Reserved.

#include "DDWShelterField.h"
#include "DreamWindTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DDWShelterField)

void UDDWShelterField::Add(int64 Set, const TArray<FDDWShelterBox>& InBoxes)
{
	Boxes.Reserve(Boxes.Num() + InBoxes.Num());
	for (const FDDWShelterBox& In : InBoxes)
	{
		FShelter& Box = Boxes.AddDefaulted_GetRef();
		Box.Transform = FTransform(In.Transform.GetRotation(), In.Transform.GetLocation());
		Box.Extent = In.Extent.GetAbs().ComponentMax(FVector(1.0));
		Box.FadeDistance = FMath::Max(In.FadeDistance, 0.0f);
		Box.Strength = FMath::Clamp(In.Strength, 0.0f, 1.0f);
		Box.bWeather = In.bWeather;
		Box.bWind = In.bWind;
		Box.Set = Set;
	}
	Rebuild();
}

void UDDWShelterField::Remove(int64 Set)
{
	if (Boxes.RemoveAll([Set](const FShelter& Box) { return Box.Set == Set; }) > 0)
	{
		Rebuild();
	}
}

void UDDWShelterField::Rebuild()
{
	Cells.Reset();
	for (int32 Index = 0; Index < Boxes.Num(); ++Index)
	{
		const FShelter& Box = Boxes[Index];
		if (!Box.bWeather || Box.Strength <= 0.0f)
		{
			continue;
		}
		// The box's footprint on the ground (its turned corners), with the fade round it.
		const FBox Bounds = FBox(-Box.Extent, Box.Extent).TransformBy(Box.Transform).ExpandBy(Box.FadeDistance);
		const FIntPoint Min(FMath::FloorToInt32(Bounds.Min.X / CellSize), FMath::FloorToInt32(Bounds.Min.Y / CellSize));
		const FIntPoint Max(FMath::FloorToInt32(Bounds.Max.X / CellSize), FMath::FloorToInt32(Bounds.Max.Y / CellSize));
		for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
		{
			for (int32 X = Min.X; X <= Max.X; ++X)
			{
				Cells.FindOrAdd(FIntPoint(X, Y)).Add(Index);
			}
		}
	}
}

float UDDWShelterField::ShelterOf(const FShelter& Box, const FVector& Position)
{
	// As UDreamWeatherShelterComponent: whole inside, fading out over FadeDistance round the box.
	const FVector Local = Box.Transform.InverseTransformPositionNoScale(Position);
	const FVector Outside(FMath::Max(FMath::Abs(Local.X) - Box.Extent.X, 0.0), FMath::Max(FMath::Abs(Local.Y) - Box.Extent.Y, 0.0), FMath::Max(FMath::Abs(Local.Z) - Box.Extent.Z, 0.0));
	const double Distance = Outside.Size();
	if (Distance <= 0.0)
	{
		return Box.Strength;
	}
	return Box.FadeDistance > 0.0f ? Box.Strength * (1.0f - FMath::SmoothStep(0.0f, Box.FadeDistance, float(Distance))) : 0.0f;
}

float UDDWShelterField::GetShelterAt(const FVector& Position) const
{
	const TArray<int32>* InCell = Cells.Find(FIntPoint(FMath::FloorToInt32(Position.X / CellSize), FMath::FloorToInt32(Position.Y / CellSize)));
	if (!InCell)
	{
		return 0.0f;
	}
	float Shelter = 0.0f;
	for (const int32 Index : *InCell)
	{
		Shelter = FMath::Max(Shelter, ShelterOf(Boxes[Index], Position));
		if (Shelter >= 1.0f)
		{
			break;
		}
	}
	return Shelter;
}

void UDDWShelterField::GatherWindBoxes(const FVector& Center, float Radius, int32 Max, TArray<FDreamWindSourceDesc>& Out) const
{
	if (Max <= 0)
	{
		return;
	}
	TArray<TPair<double, int32>> Near;
	for (int32 Index = 0; Index < Boxes.Num(); ++Index)
	{
		const FShelter& Box = Boxes[Index];
		if (!Box.bWind)
		{
			continue;
		}
		const double Distance2 = FVector::DistSquared(Box.Transform.GetLocation(), Center);
		if (Distance2 <= FMath::Square(double(Radius) + Box.Extent.Size()))
		{
			Near.Emplace(Distance2, Index);
		}
	}
	Near.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
	for (int32 i = 0; i < FMath::Min(Near.Num(), Max); ++i)
	{
		const FShelter& Box = Boxes[Near[i].Value];
		// Calm inside, as a room's box is to the wind (its walls round it are the level's own).
		FDreamWindSourceDesc Desc;
		Desc.Type = EDreamWindSourceType::Shelter;
		Desc.Position = Box.Transform.GetLocation();
		Desc.BoxExtent = Box.Extent;
		Desc.BoxRotation = Box.Transform.GetRotation().Rotator();
		Desc.Radius = Desc.GetBoundingRadius();
		Desc.Strength = 0.0f;
		Desc.InjectRate = 1.0f;
		Desc.InnerRadiusFraction = 0.8f;
		Out.Add(Desc);
	}
}
