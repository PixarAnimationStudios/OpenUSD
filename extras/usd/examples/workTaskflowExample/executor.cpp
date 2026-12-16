//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "workTaskflowExample/executor.h"
#include "workTaskflowExample/threadLimits.h"

#include <mutex>
#include <vector>

namespace {

// The executor that work started on this thread uses, or null for the global
// executor.
thread_local tf::Executor *_currentExecutor = nullptr;

// Make each worker's own executor its current executor, so that work started
// by tasks stays in the executor that runs them.
class _WorkerInterface : public tf::WorkerInterface
{
public:
    void scheduler_prologue(tf::Worker &worker) override {
        _currentExecutor = worker.executor();
    }
    void scheduler_epilogue(tf::Worker &, std::exception_ptr) override {}
};

tf::Executor *
_NewExecutor()
{
    return new tf::Executor(
        WorkImpl_GetPhysicalConcurrencyLimit(),
        std::make_shared<_WorkerInterface>());
}

// Idle executors for WorkTaskflow_ScopedExecutor.
struct _ExecutorPool
{
    std::mutex mutex;
    std::vector<tf::Executor *> executors;
};

_ExecutorPool &
_GetExecutorPool()
{
    // Deliberately leak this and its executors, like the global executor.
    static _ExecutorPool *pool = new _ExecutorPool;
    return *pool;
}

} // anon

tf::Executor &
WorkTaskflow_GetGlobalExecutor()
{
    // Deliberately leak this in case there are tasks still using it after we
    // exit from main().
    static tf::Executor *executor = _NewExecutor();
    return *executor;
}

tf::Executor &
WorkTaskflow_GetCurrentExecutor()
{
    return _currentExecutor ? *_currentExecutor :
        WorkTaskflow_GetGlobalExecutor();
}

void
WorkTaskflow_RunAndWait(tf::Taskflow &taskflow)
{
    tf::Executor &executor = WorkTaskflow_GetCurrentExecutor();
    if (executor.this_worker_id() >= 0) {
        // Blocking a worker would leave it idle, and could deadlock if all the
        // executor's workers were waiting.  Run other tasks while waiting.
        executor.corun(taskflow);
    }
    else {
        executor.run(taskflow).get();
    }
}

WorkTaskflow_ScopedExecutor::WorkTaskflow_ScopedExecutor()
    : _executor(nullptr)
    , _previous(_currentExecutor)
{
    _ExecutorPool &pool = _GetExecutorPool();
    {
        std::lock_guard<std::mutex> lock(pool.mutex);
        if (!pool.executors.empty()) {
            _executor = pool.executors.back();
            pool.executors.pop_back();
        }
    }
    if (!_executor) {
        _executor = _NewExecutor();
    }
    _currentExecutor = _executor;
}

WorkTaskflow_ScopedExecutor::~WorkTaskflow_ScopedExecutor()
{
    _executor->wait_for_all();
    _currentExecutor = _previous;

    _ExecutorPool &pool = _GetExecutorPool();
    std::lock_guard<std::mutex> lock(pool.mutex);
    pool.executors.push_back(_executor);
}
