//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_SCOPED_PARALLELISM_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_SCOPED_PARALLELISM_H

#include "workTaskflowExample/executor.h"
#include "workTaskflowExample/threadLimits.h"

#include <utility>

/// Implements WorkWithScopedParallelism
template <class Fn>
auto
WorkImpl_WithScopedParallelism(Fn &&fn)
{
    // When executing serially, dispatchers run their tasks in Wait() on the
    // calling thread, so there is no other work to isolate from.
    if (WorkImpl_GetConcurrencyLimit() == 1) {
        return std::forward<Fn>(fn)();
    }

    // Work that fn starts runs on the scoped executor, isolated from other
    // work.  Its destructor waits for that work, whether fn returns or throws.
    WorkTaskflow_ScopedExecutor scopedExecutor;
    return std::forward<Fn>(fn)();
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_SCOPED_PARALLELISM_H
