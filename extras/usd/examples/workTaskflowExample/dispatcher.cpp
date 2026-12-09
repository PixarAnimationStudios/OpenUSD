//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "workTaskflowExample/dispatcher.h"

WorkImpl_Dispatcher::WorkImpl_Dispatcher()
    : _pendingCount(0)
    , _isCancelled(false)
{
}

WorkImpl_Dispatcher::~WorkImpl_Dispatcher() noexcept
{
    Wait();
}

void
WorkImpl_Dispatcher::Wait()
{
    while (true) {
        // Invoke serial tasks, including any that they run, most recent first.
        while (true) {
            std::function<void()> task;
            {
                std::lock_guard<std::mutex> lock(_mutex);
                if (_serialTasks.empty()) {
                    break;
                }
                task = std::move(_serialTasks.back());
                _serialTasks.pop_back();
            }
            _Invoke(task);
        }

        tf::Executor &executor = WorkTaskflow_GetCurrentExecutor();
        if (executor.this_worker_id() >= 0) {
            // Blocking a worker would leave it idle, and deadlocks if all the
            // executor's workers are waiting.  Run other tasks while waiting.
            executor.corun_until([this]() { return _pendingCount == 0; });
        }

        // Wait for the tasks on executors.  Even if corun_until() has already
        // seen the count reach zero, acquire _mutex.  The last task holds it
        // until it no longer uses the dispatcher.  See _FinishTask().
        std::unique_lock<std::mutex> lock(_mutex);
        _finished.wait(lock, [this]() { return _pendingCount == 0; });

        // Tasks on executors may have run more serial tasks if the concurrency
        // limit changed.  If so, go again.
        if (_serialTasks.empty()) {
            if (_exception) {
                const std::exception_ptr exception = _exception;
                lock.unlock();
                std::rethrow_exception(exception);
            }
            return;
        }
    }
}

void
WorkImpl_Dispatcher::Reset() 
{
    std::lock_guard<std::mutex> lock(_mutex);
    _exception = nullptr;
    _isCancelled = false;
}

void
WorkImpl_Dispatcher::Cancel()
{
    _isCancelled = true;
}

void
WorkImpl_Dispatcher::_StoreException()
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (!_exception) {
        _exception = std::current_exception();
    }
}

void
WorkImpl_Dispatcher::_FinishTask()
{
    // Decrement the count without locking, unless this may be the last task.
    size_t count = _pendingCount;
    while (count > 1) {
        if (_pendingCount.compare_exchange_weak(count, count - 1)) {
            return;
        }
    }

    // The last task decrements the count and signals while holding _mutex.
    // Wait() acquires _mutex before returning, so it cannot return and let the
    // dispatcher be destroyed until this task no longer uses it.
    std::lock_guard<std::mutex> lock(_mutex);
    if (--_pendingCount == 0) {
        _finished.notify_all();
    }
}
