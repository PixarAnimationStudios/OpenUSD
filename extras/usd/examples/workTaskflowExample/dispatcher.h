//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_DISPATCHER_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_DISPATCHER_H

#include "workTaskflowExample/api.h"
#include "workTaskflowExample/executor.h"
#include "workTaskflowExample/threadLimits.h"

#include <taskflow/taskflow.hpp>

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>
#include <vector>

class WorkImpl_Dispatcher
{
public:
    /// Construct a new dispatcher.
    WORK_TASKFLOW_EXAMPLE_API
    WorkImpl_Dispatcher();

    /// Wait() for any pending tasks to complete, then destroy the dispatcher.
    WORK_TASKFLOW_EXAMPLE_API
    ~WorkImpl_Dispatcher() noexcept;

    WorkImpl_Dispatcher(WorkImpl_Dispatcher const &) = delete;
    WorkImpl_Dispatcher &operator=(WorkImpl_Dispatcher const &) = delete;

    template <class Callable>
    inline void Run(Callable &&c) {
        if (WorkImpl_GetConcurrencyLimit() == 1) {
            // If executing serially, the task cannot run immediately.  Tasks
            // commonly add more tasks, which could overflow the stack if run
            // recursively.  Queue the task for Wait() to run instead.
            std::lock_guard<std::mutex> lock(_mutex);
            _serialTasks.emplace_back(
                WorkTaskflow_MakeCopyable(std::forward<Callable>(c)));
        }
        else {
            ++_pendingCount;
            WorkTaskflow_GetCurrentExecutor().silent_async(
                [this, fn = std::make_shared<std::decay_t<Callable>>(
                     std::forward<Callable>(c))]() mutable {
                    _Invoke(*fn);
                    // Destroy the callable before signaling completion, so
                    // that it does not outlive Wait().
                    fn.reset();
                    _FinishTask();
                });
        }
    }

    template <class Callable, class A0, class ... Args>
    inline void Run(Callable &&c, A0 &&a0, Args&&... args) {
        Run(std::bind(std::forward<Callable>(c),
                      std::forward<A0>(a0),
                      std::forward<Args>(args)...));
    }

    // Clear any exception thrown by a task and the cancellation state.
    WORK_TASKFLOW_EXAMPLE_API
    void Reset();

    // Block until the work started by Run() completes.  If a task threw,
    // rethrow its exception.
    WORK_TASKFLOW_EXAMPLE_API
    void Wait();

    // Implements WorkDispatcher::Cancel()
    WORK_TASKFLOW_EXAMPLE_API
    void Cancel();

private:
    // Invoke \p fn unless the dispatcher is cancelled.  If it throws, store the
    // exception for Wait() to rethrow.
    template <class Fn>
    void _Invoke(Fn &fn) {
        if (!_isCancelled) {
            try {
                fn();
            }
            catch (...) {
                _StoreException();
            }
        }
    }

    WORK_TASKFLOW_EXAMPLE_API
    void _StoreException();

    WORK_TASKFLOW_EXAMPLE_API
    void _FinishTask();

    // Number of tasks that have been run on an executor but not finished.
    std::atomic<size_t> _pendingCount;

    std::atomic<bool> _isCancelled;

    // Guards the members below.
    std::mutex _mutex;
    // Signaled when _pendingCount reaches zero.
    std::condition_variable _finished;
    // The first exception thrown by a task since the last Reset().
    std::exception_ptr _exception;
    // Tasks that were run while executing serially, for Wait() to invoke.
    std::vector<std::function<void()>> _serialTasks;
};

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_DISPATCHER_H
