// TimeShift - propagate the fake time into child processes.
#pragma once

#include "iat_hook.h"

void TsChildInit(HMODULE dllSelf);
const TsApiTarget* TsChildTargets(size_t* count);
