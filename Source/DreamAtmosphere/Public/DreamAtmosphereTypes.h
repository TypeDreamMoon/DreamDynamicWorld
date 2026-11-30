// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamAtmosphereTypes.generated.h"

class UVolumeTexture;

/**
 * The air the sky is made of (Shaders/Shared/DreamAtmosphereShared.h): an earth-like planet's by default, the values
 * physically based skies use. Coefficients are per megametre (1000 km): 5.8 here is 5.8e-3 per km.
 */
USTRUCT(BlueprintType)
struct DREAMATMOSPHERE_API FDreamAtmosphereParameters
{
	GENERATED_BODY()

	/** The planet's radius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Planet", meta = (ClampMin = "100", Units = "km"))
	float PlanetRadius = 6360.0f;

	/** How high the air reaches. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Planet", meta = (ClampMin = "1", Units = "km"))
	float AtmosphereHeight = 100.0f;

	/** The colour the ground reflects back into the air (it brightens the low sky, most under a low sun). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Planet", meta = (HideAlphaChannel))
	FLinearColor GroundAlbedo = FLinearColor(0.3f, 0.3f, 0.3f);

	/** The gas's scattering per megametre at the ground: what makes the sky blue and the low sun red. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rayleigh", meta = (HideAlphaChannel))
	FLinearColor RayleighScattering = FLinearColor(5.802f, 13.558f, 33.1f);

	/** The height over which the gas thins to a third. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rayleigh", meta = (ClampMin = "0.1", Units = "km"))
	float RayleighScaleHeight = 8.0f;

	/** The haze's scattering per megametre at the ground: the white glow round the sun, the pale horizon. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mie", meta = (ClampMin = "0"))
	float MieScattering = 3.996f;

	/** The haze's absorption per megametre at the ground: it dims and greys the distance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mie", meta = (ClampMin = "0"))
	float MieAbsorption = 0.444f;

	/** How strongly the haze scatters forward (0 evenly, toward 1 into a tight glow round the sun). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mie", meta = (ClampMin = "0", ClampMax = "0.99"))
	float MieAnisotropy = 0.8f;

	/** The height over which the haze thins to a third. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mie", meta = (ClampMin = "0.1", Units = "km"))
	float MieScaleHeight = 1.2f;

	/** The ozone's absorption per megametre at its densest: it keeps the twilight sky blue overhead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ozone", meta = (HideAlphaChannel))
	FLinearColor OzoneAbsorption = FLinearColor(0.650f, 1.881f, 0.085f);

	/** Where the ozone layer is densest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ozone", meta = (ClampMin = "0", Units = "km"))
	float OzoneCentre = 25.0f;

	/** How thick the ozone layer is (it thins linearly to nothing at half this either side of its centre). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ozone", meta = (ClampMin = "0.1", Units = "km"))
	float OzoneWidth = 30.0f;

	/** The light scattered more than once, scaled (1 = physical: it fills the shadows of the sky, lights the twilight). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scattering", meta = (ClampMin = "0", ClampMax = "2"))
	float MultipleScattering = 1.0f;

	/** The five float4s the shared model unpacks (DSA_Unpack), in km and 1/km. */
	void Pack(FVector4f Out[5]) const;

	/** Whether anything that shapes the lookup tables differs (the tables are rebuilt only then). */
	bool Equals(const FDreamAtmosphereParameters& Other) const;
};

/**
 * A sky table baked ahead (Setup, DreamSky.BakeSky) for where the GPU cannot build one: mobile, no Shader Model 5. The
 * table as a volume texture (half floats, its values times Scale, so the deep twilight keeps its digits), and for the
 * CPU's light, ambient and fog the zenith and the horizon all round for each light elevation the table holds.
 */
USTRUCT(BlueprintType)
struct DREAMATMOSPHERE_API FDreamAtmosphereBakedSky
{
	GENERATED_BODY()

	/** The sky table, its values times Scale. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Baked Sky")
	TSoftObjectPtr<UVolumeTexture> Table;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Baked Sky")
	float Scale = 1.0e4f;

	/** Per light elevation (the table's depth slices): the zenith, per unit of the light's illuminance. */
	UPROPERTY(VisibleAnywhere, Category = "Baked Sky")
	TArray<FLinearColor> Zenith;

	/** Per light elevation: the horizon (a little over it) averaged all round, per unit of the light's illuminance. */
	UPROPERTY(VisibleAnywhere, Category = "Baked Sky")
	TArray<FLinearColor> Horizon;

	/** The air it was baked from: it stands only for that air. */
	UPROPERTY(VisibleAnywhere, Category = "Baked Sky")
	FDreamAtmosphereParameters BakedFor;

	/**
	 * Which directions its texels stand for (DSA_SKY_LAYOUT when it was baked; 0: from before there was a number). Only a
	 * bake in the layout the sky is read with now is used: bake it again otherwise.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Baked Sky")
	int32 Layout = 0;

	/** The layout the sky is baked and read with now (DSA_SKY_LAYOUT). */
	static int32 CurrentLayout();

	/** Whether there is a bake here at all, for whatever air and in whatever layout. */
	bool IsBaked() const { return Zenith.Num() > 1 && Zenith.Num() == Horizon.Num(); }

	/** Whether it holds a sky for this air, in the layout it is read with now. */
	bool IsFor(const FDreamAtmosphereParameters& Parameters) const { return IsBaked() && Layout == CurrentLayout() && BakedFor.Equals(Parameters); }
};

/**
 * The weather as the aerial perspective takes it (a sky sets it every frame from its clouds, fog and dust; the default
 * is clear air). Under a cloud deck the air is lit by the grey deck instead of the sun: DirectLight dims the sun's and
 * the moon's share of the light the air scatters, DiffuseLight gives the hidden share back as an even grey skylight
 * (as bright as the clear sky's horizon), and the grade's weather (Saturation, Tint with its exposure) goes over it
 * all as it goes over the sky.
 */
USTRUCT(BlueprintType)
struct DREAMATMOSPHERE_API FDreamAtmosphereWeather
{
	GENERATED_BODY()

	/** The share of the sun's and the moon's light that reaches the air through the clouds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weather", meta = (ClampMin = "0", ClampMax = "1"))
	float DirectLight = 1.0f;

	/** The light the cloud deck gives the air instead, as a share of the clear sky's horizon (grey). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weather", meta = (ClampMin = "0", ClampMax = "1"))
	float DiffuseLight = 0.0f;

	/** The saturation the weather leaves the scattered light (1 as the air has it). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weather", meta = (ClampMin = "0"))
	float Saturation = 1.0f;

	/** A colour over the scattered light, its exposure in (dust's ochre, an overcast's dimming). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weather")
	FLinearColor Tint = FLinearColor::White;

	bool IsClear() const
	{
		return DirectLight >= 1.0f && DiffuseLight <= 0.0f && Saturation == 1.0f && Tint.Equals(FLinearColor::White, 1.0e-6f);
	}
};
