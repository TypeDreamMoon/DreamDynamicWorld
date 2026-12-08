// Copyright DreamMoon. All Rights Reserved.

#pragma once

// Where the lens passes read the picture (the shared HLSL) compiled as C++, on the wind's HLSL-subset types:
//   #include "DreamSkyLensShim.h"   ->   DreamWind::Hlsl::DSL_InsideRect(...)

#include "DreamWindHlslShim.h"

namespace DreamWind
{
namespace Hlsl
{
	#define DSL_FN inline
	#include "DreamSkyLensShared.h"
	#undef DSL_FN
} // namespace Hlsl
} // namespace DreamWind
