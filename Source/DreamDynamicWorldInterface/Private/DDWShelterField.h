// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "DreamWeatherShelter.h"
#include "DDWInterfaceTypes.h"
#include "DDWShelterField.generated.h"

struct FDreamWindSourceDesc;

/**
 * Every shelter box registered through the interface: to the weather one shelter provider (a grid of cells over the boxes,
 * so thousands are cheap to ask), to the wind fluid the nearest calm boxes each frame.
 */
UCLASS(Transient)
class UDDWShelterField : public UObject, public IDreamWeatherShelterProvider
{
	GENERATED_BODY()

public:
	void Add(int64 Set, const TArray<FDDWShelterBox>& Boxes);
	void Remove(int64 Set);
	bool IsEmpty() const { return Boxes.Num() == 0; }
	int32 Num() const { return Boxes.Num(); }

	//~ IDreamWeatherShelterProvider
	virtual float GetShelterAt(const FVector& Position) const override;

	/** The calm boxes (bWind) nearest Center within Radius, at most Max, appended to Out. */
	void GatherWindBoxes(const FVector& Center, float Radius, int32 Max, TArray<FDreamWindSourceDesc>& Out) const;

	/** cm: the grid's cells. */
	static constexpr double CellSize = 2000.0;

private:
	struct FShelter
	{
		FTransform Transform;
		FVector Extent;
		float FadeDistance;
		float Strength;
		bool bWeather;
		bool bWind;
		int64 Set;
	};

	void Rebuild();
	static float ShelterOf(const FShelter& Box, const FVector& Position);

	TArray<FShelter> Boxes;
	/** Cell (x, y) to the weather boxes reaching into it. */
	TMap<FIntPoint, TArray<int32>> Cells;
};
