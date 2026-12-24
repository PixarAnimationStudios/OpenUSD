//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_DETACHED_TASK_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_DETACHED_TASK_H

#include "workTaskflowExample/executor.h"

#include <utility>

/// Implements WorkRunDetachedTask
///
/// The global executor always has worker threads, so detached tasks make
/// progress without anyone waiting for them.  The executor is never destroyed,
/// so detached tasks may still run after main() returns.
template <typename Fn>
void
WorkImpl_RunDetachedTask(Fn &&fn)
{
    WorkTaskflow_GetGlobalExecutor().silent_async(
        WorkTaskflow_MakeCopyable(std::forward<Fn>(fn)));
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_DETACHED_TASK_H
