//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_THREAD_LIMITS_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_THREAD_LIMITS_H

#include "workTaskflowExample/api.h"

/// Taskflow Thread Limit Implementations
///
/// An executor's thread count is fixed when it is created, so this
/// implementation does not support granular thread limits: the limit is either
/// 1, meaning single-threaded, or the physical concurrency limit.

/// Implements WorkGetPhysicalConcurrencyLimit
WORK_TASKFLOW_EXAMPLE_API
unsigned
WorkImpl_GetPhysicalConcurrencyLimit();

/// Helps implement Work_InitializeThreading
WORK_TASKFLOW_EXAMPLE_API
void
WorkImpl_InitializeThreading(unsigned threadLimit);

/// Implements WorkSetConcurrencyLimit
WORK_TASKFLOW_EXAMPLE_API
void
WorkImpl_SetConcurrencyLimit(unsigned threadLimit);

/// Implements WorkGetConcurrencyLimit
WORK_TASKFLOW_EXAMPLE_API
unsigned
WorkImpl_GetConcurrencyLimit();

/// Implements WorkSupportsGranularThreadLimits
inline bool
WorkImpl_SupportsGranularThreadLimits()
{
    return false;
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_THREAD_LIMITS_H
