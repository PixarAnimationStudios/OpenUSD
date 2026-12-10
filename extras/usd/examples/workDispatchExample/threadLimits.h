//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_THREAD_LIMITS_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_THREAD_LIMITS_H

#include "workDispatchExample/api.h"

/// libdispatch Thread Limit Implementations
///
/// libdispatch manages its own thread pool and does not let clients limit its
/// size, so this implementation does not support granular thread limits: the
/// limit is either 1, meaning single-threaded, or the physical concurrency
/// limit.

/// Implements WorkGetPhysicalConcurrencyLimit
WORK_DISPATCH_EXAMPLE_API
unsigned
WorkImpl_GetPhysicalConcurrencyLimit();

/// Helps implement Work_InitializeThreading
WORK_DISPATCH_EXAMPLE_API
void
WorkImpl_InitializeThreading(unsigned threadLimit);

/// Implements WorkSetConcurrencyLimit
WORK_DISPATCH_EXAMPLE_API
void
WorkImpl_SetConcurrencyLimit(unsigned threadLimit);

/// Implements WorkGetConcurrencyLimit
WORK_DISPATCH_EXAMPLE_API
unsigned
WorkImpl_GetConcurrencyLimit();

/// Implements WorkSupportsGranularThreadLimits
inline bool
WorkImpl_SupportsGranularThreadLimits()
{
    return false;
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_THREAD_LIMITS_H
