// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "ProfilingDebugging/CsvProfiler.h"

// CSV timings are inclusive across all bodies in the view's world. Keep the
// scopes outside the per-cell solvers and never instrument individual probes.
CSV_DECLARE_CATEGORY_EXTERN(DreamWater);
