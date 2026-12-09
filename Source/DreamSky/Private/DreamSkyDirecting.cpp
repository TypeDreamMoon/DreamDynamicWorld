// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyDirecting.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamSkyDirecting)

float FDreamSkyDirecting::Gate(float Physical) const
{
	const float Raised = FMath::Min(FMath::Clamp(Physical, 0.0f, 1.0f) * FMath::Max(Gain, 1.0f), 1.0f);
	return FMath::Lerp(Raised, FMath::Clamp(Presence, 0.0f, 1.0f), FMath::Clamp(Waive, 0.0f, 1.0f));
}

float FDreamSkyDirecting::Today(float Drawn) const
{
	return Gain > 1.0f || Waive > 0.0f ? 1.0f : Drawn;
}

bool FDreamSkyDirecting::IsPhysical() const
{
	return Gain <= 1.0f && Waive <= 0.0f && bKeepSeeable && Frame == EDreamSkyPlaceFrame::Physical && Size == 1.0f && Strength == 1.0f;
}

FDreamSkyDirecting FDreamSkyDirecting::Resolve(EDreamSkyDirected Effect) const
{
	return Mode == EDreamSkyEffectMode::Custom ? *this : Preset(Effect, Mode);
}

FDreamSkyDirecting FDreamSkyDirecting::Preset(EDreamSkyDirected Effect, EDreamSkyEffectMode Mode)
{
	FDreamSkyDirecting D;
	D.Mode = Mode;
	const bool bEnhanced = Mode == EDreamSkyEffectMode::Enhanced;
	const bool bArt = Mode == EDreamSkyEffectMode::Art;
	switch (Effect)
	{
	case EDreamSkyDirected::Rainbow:
		if (bEnhanced)
		{
			// (A light shower's bow as a heavy one's; brighter.)
			D.Gain = 3.0f;
			D.Strength = 1.5f;
		}
		else if (bArt)
		{
			// (On a clear day as well, its centre held no lower than 10 degrees under the horizon: a noon sun's bow some
			// 32 degrees tall, as a low sun's would be; a little broader and brighter.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Frame = EDreamSkyPlaceFrame::FromLight;
			D.Elevation = -10.0f;
			D.Size = 1.2f;
			D.Strength = 1.2f;
		}
		break;
	case EDreamSkyDirected::Moon:
		if (bEnhanced)
		{
			D.Size = 1.6f;
			D.Strength = 1.3f;
		}
		else if (bArt)
		{
			// (Opposite the sun -- a full moon --, 25 degrees up, six times its size.)
			D.Frame = EDreamSkyPlaceFrame::FromLight;
			D.Azimuth = 180.0f;
			D.Elevation = 25.0f;
			D.Size = 6.0f;
		}
		break;
	case EDreamSkyDirected::Aurora:
		if (bEnhanced)
		{
			// (Where it would show a little, as where it shows well; brighter.)
			D.Gain = 3.0f;
			D.Strength = 1.4f;
		}
		else if (bArt)
		{
			// (Wherever the world lies, through the haze and the cloud as well -- in the dark only; brighter.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Strength = 1.3f;
		}
		break;
	case EDreamSkyDirected::Halos:
		if (bEnhanced)
		{
			// (A thinner veil of high cloud shows them as a sheet would, any day; brighter.)
			D.Gain = 2.5f;
			D.Strength = 1.4f;
		}
		else if (bArt)
		{
			// (Round the light whatever the high cloud; brighter.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Strength = 1.3f;
		}
		break;
	case EDreamSkyDirected::SunPillar:
		if (bEnhanced)
		{
			D.Gain = 2.5f;
			D.Strength = 1.4f;
		}
		else if (bArt)
		{
			// (Over a low light whatever the air's ice; taller and brighter.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Size = 1.3f;
			D.Strength = 1.3f;
		}
		break;
	case EDreamSkyDirected::Meteors:
		if (bEnhanced)
		{
			// (Through a thinner cloud; twice as many.)
			D.Gain = 2.0f;
			D.Strength = 2.0f;
		}
		else if (bArt)
		{
			// (A shower any night, its radiant halfway up the sky away from where the sun went down; thrice as many,
			// their trails longer.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Frame = EDreamSkyPlaceFrame::FromLight;
			D.Azimuth = 180.0f;
			D.Elevation = 50.0f;
			D.Size = 1.3f;
			D.Strength = 3.0f;
		}
		break;
	case EDreamSkyDirected::MilkyWay:
		if (bEnhanced)
		{
			// (Half as washed out by the moon, the city and the air; brighter.)
			D.Gain = 2.0f;
			D.Strength = 1.5f;
		}
		else if (bArt)
		{
			// (Not washed out at all; its core 40 degrees up, a little aside from the bearing away from the sun.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Frame = EDreamSkyPlaceFrame::FromLight;
			D.Azimuth = 150.0f;
			D.Elevation = 40.0f;
			D.Strength = 1.5f;
		}
		break;
	case EDreamSkyDirected::Glory:
		if (bEnhanced)
		{
			// (In thinner fog, through thinner cloud before the light, any day; brighter.)
			D.Gain = 2.0f;
			D.Strength = 1.4f;
		}
		else if (bArt)
		{
			// (Round the point away from the light whatever the fog -- with the light up; wider rings, brighter.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Size = 1.5f;
			D.Strength = 1.3f;
		}
		break;
	case EDreamSkyDirected::Iridescence:
		if (bEnhanced)
		{
			// (Any day the thin cloud is there; brighter.)
			D.Gain = 2.0f;
			D.Strength = 1.4f;
		}
		else if (bArt)
		{
			// (Any day, further from the sun and brighter -- still only in the thin cloud near it.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Size = 1.3f;
			D.Strength = 1.8f;
		}
		break;
	case EDreamSkyDirected::Noctilucent:
		if (bEnhanced)
		{
			// (Where they would show a little, as where they show well; brighter.)
			D.Gain = 3.0f;
			D.Strength = 1.4f;
		}
		else if (bArt)
		{
			// (Whatever the latitude, the season and the air -- in the deep twilight only; brighter.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Strength = 1.5f;
		}
		break;
	case EDreamSkyDirected::GreenFlash:
		if (bEnhanced)
		{
			// (In hazier air; brighter.)
			D.Gain = 2.0f;
			D.Strength = 1.3f;
		}
		else if (bArt)
		{
			// (Whatever the air, on any horizon; a deeper band of green, brighter.)
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.Size = 1.5f;
			D.Strength = 1.5f;
		}
		break;
	case EDreamSkyDirected::Eclipse:
		if (bEnhanced)
		{
			// (Darkening from less of the sun covered, the moon copper from less of it in the umbra; a brighter corona.)
			D.Gain = 2.0f;
			D.Strength = 1.5f;
		}
		else if (bArt)
		{
			D.Gain = 4.0f;
			D.Strength = 2.5f;
		}
		break;
	case EDreamSkyDirected::HeatHaze:
		if (bEnhanced)
		{
			// (On milder days; stronger.)
			D.Gain = 2.0f;
			D.Strength = 1.4f;
		}
		else if (bArt)
		{
			// (On any sunny dry day, however warm; a wider band, stronger.)
			D.Waive = 1.0f;
			D.Presence = 0.7f;
			D.Size = 1.5f;
			D.Strength = 1.5f;
		}
		break;
	case EDreamSkyDirected::LightPillars:
		if (bEnhanced)
		{
			// (In thinner ice; brighter.)
			D.Gain = 2.0f;
			D.Strength = 1.4f;
		}
		else if (bArt)
		{
			// (Over the lamps on any night, ice or none; taller, brighter.)
			D.Waive = 1.0f;
			D.Presence = 0.6f;
			D.Size = 1.4f;
			D.Strength = 1.5f;
		}
		break;
	default:
		break;
	}
	return D;
}

void FDreamSkyDirecting::ShowPreset(EDreamSkyDirected Effect)
{
	if (Mode != EDreamSkyEffectMode::Custom)
	{
		*this = Preset(Effect, Mode);
	}
}

FDreamSkyDirecting FDreamSkyDirecting::Blend(const FDreamSkyDirecting& A, const FDreamSkyDirecting& B, float Alpha)
{
	Alpha = FMath::Clamp(Alpha, 0.0f, 1.0f);
	if (Alpha <= 0.0f)
	{
		return A;
	}
	if (Alpha >= 1.0f)
	{
		return B;
	}
	FDreamSkyDirecting Out = A;
	const bool bHalf = Alpha >= 0.5f;
	Out.Mode = bHalf ? B.Mode : A.Mode;
	Out.Gain = FMath::Lerp(A.Gain, B.Gain, Alpha);
	Out.Waive = FMath::Lerp(A.Waive, B.Waive, Alpha);
	Out.Presence = FMath::Lerp(A.Presence, B.Presence, Alpha);
	Out.bKeepSeeable = bHalf ? B.bKeepSeeable : A.bKeepSeeable;
	if (A.Frame == B.Frame)
	{
		Out.Azimuth = A.Azimuth + FMath::FindDeltaAngleDegrees(A.Azimuth, B.Azimuth) * Alpha;
		Out.Elevation = FMath::Lerp(A.Elevation, B.Elevation, Alpha);
	}
	else
	{
		Out.Frame = bHalf ? B.Frame : A.Frame;
		Out.Azimuth = bHalf ? B.Azimuth : A.Azimuth;
		Out.Elevation = bHalf ? B.Elevation : A.Elevation;
	}
	Out.Size = FMath::Lerp(A.Size, B.Size, Alpha);
	Out.Strength = FMath::Lerp(A.Strength, B.Strength, Alpha);
	return Out;
}
