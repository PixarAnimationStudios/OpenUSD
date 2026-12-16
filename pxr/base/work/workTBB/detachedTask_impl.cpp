//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/pxr.h"
#include "pxr/base/arch/hints.h"
#include "pxr/base/arch/process.h"

#include "pxr/base/work/workTBB/detachedTask_impl.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

PXR_NAMESPACE_OPEN_SCOPE

static std::atomic<std::thread *> detachedWaiter { nullptr };
static std::atomic<bool> detachedTasksStopped { false };

// The waiter thread holds this mutex while it waits on the detached
// dispatcher.  At exit, _StopDetachedTasks locks it and never unlocks it.
// Deliberately leaked, since the waiter thread may be blocked on it until the
// process ends.
static std::mutex &
_GetWaiterMutex()
{
    static std::mutex *waiterMutex = new std::mutex;
    return *waiterMutex;
}

WorkImpl_Dispatcher &
WorkTBB_GetDetachedDispatcher()
{
    // Deliberately leak this in case there are tasks still using it after we
    // exit from main().
    static WorkImpl_Dispatcher *theDispatcher = new WorkImpl_Dispatcher;
    return *theDispatcher;
}

bool
WorkTBB_DetachedTasksStopped()
{
    return detachedTasksStopped.load();
}

// Run by exit(), registered when the first detached task is queued.
//
// - Later detached tasks run on the calling thread.
// - Drain the detached tasks.  On Windows, ExitProcess terminates other
//   threads wherever they are; a detached task terminated while holding a C
//   runtime lock (for example the heap or locale lock) leaves it held, and
//   the exiting thread's later attempt to take that lock ends the process
//   before stdout is flushed.
// - Stop the waiter thread.  Otherwise it can call into oneTBB after oneTBB's
//   static objects are destroyed, and crash.
static void
_StopDetachedTasks()
{
    detachedTasksStopped = true;

    // Drain: block until all queued and running detached tasks have finished,
    // including their destructors (oneTBB destroys each task's functor before
    // it counts the task as finished).
    WorkTBB_GetDetachedDispatcher().Wait();

    // Stop the waiter thread: block until it is out of dispatcher.Wait(), and
    // keep the lock so it never calls Wait() again.  Deliberately never
    // unlocked.
    _GetWaiterMutex().lock();
}

void
WorkTBB_EnsureDetachedTaskProgress()
{
    // Check to see if there's a waiter thread already.  If not, try to create
    // one.
    std::thread *c = detachedWaiter.load();
    if (ARCH_UNLIKELY(!c)) {
        std::thread *newThread = new std::thread;
        if (detachedWaiter.compare_exchange_strong(c, newThread)) {
            // We won the race, so arrange to stop detached tasks at exit and
            // start the waiter thread.
            ArchRegisterProcessExitHandler(&_StopDetachedTasks);
            WorkImpl_Dispatcher &dispatcher = WorkTBB_GetDetachedDispatcher();
            *newThread =
                std::thread([&dispatcher]() {
                        while (true) {
                            // Process detached tasks.
                            {
                                std::lock_guard<std::mutex>
                                    lock(_GetWaiterMutex());
                                dispatcher.Wait();
                            }
                            // Now sleep for a bit, and try again.
                            using namespace std::chrono_literals;
                            std::this_thread::sleep_for(50ms);
                        }
                    });
            newThread->detach();
        }
        else {
            // We lost the race, so delete our temporary thread.
            delete newThread;
        }
    }
}

PXR_NAMESPACE_CLOSE_SCOPE
