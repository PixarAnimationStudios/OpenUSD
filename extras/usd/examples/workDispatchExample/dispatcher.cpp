//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "workDispatchExample/dispatcher.h"
#include "workDispatchExample/globalQueue.h"
#include "workDispatchExample/threadLimits.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <mutex>
#include <vector>

struct WorkImpl_Dispatcher::_Core
{
    // If the list has a task, remove it and invoke it with lock released, and
    // return true.  Otherwise return false.
    bool RunOneTask(std::unique_lock<std::mutex> &lock);

    // The dispatcher and each posted job hold a reference.
    std::atomic<size_t> refCount { 1 };

    std::atomic<bool> isCancelled { false };

    // Guards the members below.
    std::mutex mutex;
    // Signaled when a task is added while there are waiters, and when the last
    // task finishes.
    std::condition_variable changed;
    // Tasks that have not started, most recent last.
    std::vector<_Task> tasks;
    // Number of tasks that have started but not finished.
    size_t numRunning = 0;
    // Number of threads in Wait().
    size_t numWaiters = 0;
    // The first exception thrown by a task since the last Reset().
    std::exception_ptr exception;
};

void
WorkImpl_Dispatcher::_Release(_Core *core)
{
    if (--core->refCount == 0) {
        delete core;
    }
}

bool
WorkImpl_Dispatcher::_Core::RunOneTask(std::unique_lock<std::mutex> &lock)
{
    if (tasks.empty()) {
        return false;
    }
    const _Task task = tasks.back();
    tasks.pop_back();
    ++numRunning;
    lock.unlock();

    // The task's callable is destroyed before it is counted as finished, so
    // that it does not outlive Wait().
    std::exception_ptr thrown;
    try {
        task.invoke(task.fn, !isCancelled);
    }
    catch (...) {
        thrown = std::current_exception();
    }

    lock.lock();
    if (thrown && !exception) {
        exception = std::move(thrown);
    }
    if (--numRunning == 0 && tasks.empty() && numWaiters) {
        changed.notify_all();
    }
    return true;
}

WorkImpl_Dispatcher::WorkImpl_Dispatcher()
    : _core(new _Core)
{
}

WorkImpl_Dispatcher::~WorkImpl_Dispatcher() noexcept
{
    Wait();
    _Release(_core);
}

void
WorkImpl_Dispatcher::_Run(_Task task)
{
    _Core *const core = _core;
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        try {
            core->tasks.push_back(task);
        }
        catch (...) {
            task.invoke(task.fn, false);
            throw;
        }
        if (core->numWaiters) {
            core->changed.notify_one();
        }
    }

    // If executing serially, leave the task for Wait() to run.  Tasks commonly
    // add more tasks, so running it here could overflow the stack.
    if (WorkImpl_GetConcurrencyLimit() > 1) {
        ++core->refCount;
        WorkDispatch_AsyncF(core, [](void *c) {
            _Core *const core = static_cast<_Core *>(c);
            {
                std::unique_lock<std::mutex> lock(core->mutex);
                core->RunOneTask(lock);
            }
            _Release(core);
        });
    }
}

void
WorkImpl_Dispatcher::Wait()
{
    _Core *const core = _core;
    std::unique_lock<std::mutex> lock(core->mutex);
    ++core->numWaiters;
    while (true) {
        if (core->RunOneTask(lock)) {
            continue;
        }
        if (core->numRunning == 0) {
            break;
        }
        core->changed.wait(lock);
    }
    --core->numWaiters;

    if (core->exception) {
        const std::exception_ptr exception = core->exception;
        lock.unlock();
        std::rethrow_exception(exception);
    }
}

void
WorkImpl_Dispatcher::Reset() 
{
    std::lock_guard<std::mutex> lock(_core->mutex);
    _core->exception = nullptr;
    _core->isCancelled = false;
}

void
WorkImpl_Dispatcher::Cancel()
{
    _core->isCancelled = true;
}
