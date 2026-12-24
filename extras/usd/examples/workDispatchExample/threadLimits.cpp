//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "workDispatchExample/threadLimits.h"

#include <algorithm>
#include <atomic>
#include <thread>

// The current concurrency limit, or 0 if it has not been set, which means the
// physical concurrency limit.
static std::atomic<unsigned> _concurrencyLimit { 0 };

unsigned
WorkImpl_GetPhysicalConcurrencyLimit()
{
    // hardware_concurrency() returns 0 if the value is not computable.
    return std::max(1u, std::thread::hardware_concurrency());
}

void
WorkImpl_InitializeThreading(unsigned threadLimit)
{
    WorkImpl_SetConcurrencyLimit(threadLimit);
}

void
WorkImpl_SetConcurrencyLimit(unsigned threadLimit)
{
    _concurrencyLimit =
        threadLimit == 1 ? 1 : WorkImpl_GetPhysicalConcurrencyLimit();
}

unsigned
WorkImpl_GetConcurrencyLimit()
{
    const unsigned limit = _concurrencyLimit;
    return limit ? limit : WorkImpl_GetPhysicalConcurrencyLimit();
}
