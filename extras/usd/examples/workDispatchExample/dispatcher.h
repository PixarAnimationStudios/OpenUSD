//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_DISPATCHER_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_DISPATCHER_H

#include "workDispatchExample/api.h"

#include <memory>
#include <type_traits>
#include <utility>

/// Implements WorkDispatcher
///
/// The dispatcher keeps its own list of tasks that have not started.  For each
/// task, Run() posts a job to libdispatch's global queue that runs one task
/// from the list, if any remain.  Wait() runs tasks from the list on the
/// calling thread, and blocks only for tasks that are already running
/// elsewhere.  So Wait() never depends on libdispatch providing another thread,
/// which it may not do promptly when its threads are blocked, and never runs
/// another dispatcher's tasks.
class WorkImpl_Dispatcher
{
public:
    /// Construct a new dispatcher.
    WORK_DISPATCH_EXAMPLE_API
    WorkImpl_Dispatcher();

    /// Wait() for any pending tasks to complete, then destroy the dispatcher.
    WORK_DISPATCH_EXAMPLE_API
    ~WorkImpl_Dispatcher() noexcept;

    WorkImpl_Dispatcher(WorkImpl_Dispatcher const &) = delete;
    WorkImpl_Dispatcher &operator=(WorkImpl_Dispatcher const &) = delete;

    template <class Callable>
    inline void Run(Callable &&c) {
        using Fn = std::decay_t<Callable>;
        _Run({ &_InvokeAndDestroy<Fn>, new Fn(std::forward<Callable>(c)) });
    }

    // Clear any exception thrown by a task and the cancellation state.
    WORK_DISPATCH_EXAMPLE_API
    void Reset();

    // Block until the work started by Run() completes.  If a task threw,
    // rethrow its exception.
    WORK_DISPATCH_EXAMPLE_API
    void Wait();

    // Implements WorkDispatcher::Cancel()
    WORK_DISPATCH_EXAMPLE_API
    void Cancel();

private:
    // A type-erased task: invoke(fn, run) invokes the callable fn if run is
    // true, then destroys it.
    struct _Task {
        void (*invoke)(void *fn, bool run);
        void *fn;
    };

    // State shared with the jobs that Run() posts, which may outlive the
    // dispatcher.
    struct _Core;

    template <class Fn>
    static void _InvokeAndDestroy(void *fn, bool run) {
        const std::unique_ptr<Fn> f(static_cast<Fn *>(fn));
        if (run) {
            (*f)();
        }
    }

    WORK_DISPATCH_EXAMPLE_API
    void _Run(_Task task);

    // Drop a reference to core, and destroy it if that was the last one.
    static void _Release(_Core *core);

    _Core *_core;
};

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_DISPATCHER_H
