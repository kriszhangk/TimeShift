// TimeShift - the actual time API replacements.
#pragma once

#include "iat_hook.h"

// Reads the stored config, computes the fake-time parameters and grabs the
// original function pointers (must be called after TsIatInit).
void TsTimeInit();

const TsApiTarget* TsTimeTargets(size_t* count);
