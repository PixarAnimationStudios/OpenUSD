//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_EXECUTOR_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_EXECUTOR_H

#include "workTaskflowExample/api.h"

#include <taskflow/taskflow.hpp>

#include <memory>
#include <type_traits>
#include <utility>

/// Return the global executor.  Detached tasks run here, as does other work
/// that is not started within WorkImpl_WithScopedParallelism().
WORK_TASKFLOW_EXAMPLE_API
tf::Executor &
WorkTaskflow_GetGlobalExecutor();

/// Return the executor that runs work started on this thread.  On a worker
/// thread this is the worker's executor.  Otherwise it is the executor of the
/// innermost WorkImpl_WithScopedParallelism() on this thread if there is one,
/// or the global executor.
WORK_TASKFLOW_EXAMPLE_API
tf::Executor &
WorkTaskflow_GetCurrentExecutor();

/// Run \p taskflow on the current executor and wait for it to finish.  If a
/// task throws, rethrow its exception.
WORK_TASKFLOW_EXAMPLE_API
void
WorkTaskflow_RunAndWait(tf::Taskflow &taskflow);

/// Taskflow cannot isolate work within an executor, so this gives each scope
/// of WorkImpl_WithScopedParallelism() its own executor, taken from a pool to
/// avoid the cost of creating threads.  For the lifetime of this object, the
/// executor is this thread's current executor.  The destructor waits for all of
/// the executor's tasks, restores the previous current executor, and returns
/// the executor to the pool.
class WorkTaskflow_ScopedExecutor
{
public:
    WORK_TASKFLOW_EXAMPLE_API
    WorkTaskflow_ScopedExecutor();

    WORK_TASKFLOW_EXAMPLE_API
    ~WorkTaskflow_ScopedExecutor();

    WorkTaskflow_ScopedExecutor(WorkTaskflow_ScopedExecutor const &) = delete;
    WorkTaskflow_ScopedExecutor &
    operator=(WorkTaskflow_ScopedExecutor const &) = delete;

private:
    tf::Executor *_executor;
    tf::Executor *_previous;
};

/// Return a copyable callable that invokes \p fn.  Taskflow stores tasks in
/// std::function, which requires a copyable callable, but work's callables may
/// be move-only.
template <class Fn>
auto
WorkTaskflow_MakeCopyable(Fn &&fn)
{
    return [fn = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn))]() {
        (*fn)();
    };
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_EXECUTOR_H
