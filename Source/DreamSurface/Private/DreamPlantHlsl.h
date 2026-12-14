// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "DreamWindHlslShim.h"

namespace DreamWind::Hlsl
{
	#define DPL_FN inline
	#include "DreamPlantShared.h"
	#undef DPL_FN
}
