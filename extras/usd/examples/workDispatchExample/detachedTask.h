//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_DETACHED_TASK_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_DETACHED_TASK_H

#include "workDispatchExample/globalQueue.h"

#include <memory>
#include <type_traits>
#include <utility>

/// Implements WorkRunDetachedTask
///
/// libdispatch's threads run tasks on its global queue without anyone waiting
/// for them.  The global queue is never destroyed, so detached tasks may still
/// run after main() returns.
template <typename Fn>
void
WorkImpl_RunDetachedTask(Fn &&fn)
{
    using Task = std::decay_t<Fn>;
    WorkDispatch_AsyncF(new Task(std::forward<Fn>(fn)), [](void *task) {
        const std::unique_ptr<Task> fn(static_cast<Task *>(task));
        (*fn)();
    });
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_DETACHED_TASK_H
