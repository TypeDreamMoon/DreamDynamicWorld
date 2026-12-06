// Copyright DreamMoon. All Rights Reserved.

#include "DreamWorldSeason.h"

namespace DreamWorld::Season
{
	double YearSinceMarch(const FDateTime& Date)
	{
		const int32 Year = Date.GetMonth() >= 3 ? Date.GetYear() : Date.GetYear() - 1;
		const FDateTime March(Year, 3, 1);
		const double Days = (Date - March).GetTotalDays();
		const double DaysInYear = (FDateTime(Year + 1, 3, 1) - March).GetTotalDays();
		return FMath::Clamp(Days / DaysInYear, 0.0, 1.0);
	}

	float FromYearFraction(double Fraction)
	{
		// Each season a quarter of the year from 1 March, its whole number at its middle (an eighth of the year in), in a
		// straight line between: no holding, so whoever uses it shapes the turns as it likes.
		const double Value = FMath::Fmod(Fraction * 4.0 - 0.5 + 8.0, 4.0);
		return Value >= 4.0 || Value < 0.0 ? 0.0f : FMath::Min(float(Value), 3.9999998f);
	}

	float At(const FDateTime& Date, double Latitude)
	{
		const float North = FromYearFraction(YearSinceMarch(Date));
		if (Latitude >= 0.0)
		{
			return North;
		}
		const float South = FMath::Fmod(North + 2.0f, 4.0f);
		return South >= 4.0f || South < 0.0f ? 0.0f : FMath::Min(South, 3.9999998f);
	}
}
