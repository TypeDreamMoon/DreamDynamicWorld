// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace DreamWorld::Season
{
	/**
	 * The season as one continuous number, 0 to 4 and round again: 0 the middle of spring, 1 of summer, 2 of autumn, 3 of
	 * winter. The seasons are the meteorological ones (spring March to May in the north), each a quarter of the year from
	 * 1 March, and the number runs in a straight line with the date: whole at each season's middle (an eighth of the year
	 * after its first day), 3.5 on 1 March. It does not hold at the whole numbers: shaping the turns is the user's. South
	 * of the equator (Latitude below 0) it is half a year on. Always in [0, 4), never 4.
	 */
	DREAMDYNAMICWORLD_API float At(const FDateTime& Date, double Latitude);

	/** The same from the year's fraction since 1 March (0..1), north of the equator. */
	DREAMDYNAMICWORLD_API float FromYearFraction(double YearSinceMarch);

	/** The fraction of the year since 1 March (0 on 1 March, 1 a year later; the days of that year, 365 or 366). */
	DREAMDYNAMICWORLD_API double YearSinceMarch(const FDateTime& Date);
}
