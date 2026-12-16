//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_BASE_WORK_SINGULAR_TASK_H
#define PXR_BASE_WORK_SINGULAR_TASK_H

/// \file work/singularTask.h

#include "pxr/pxr.h"

#include <atomic>
#include <functional>
#include <type_traits>
#include <utility>

PXR_NAMESPACE_OPEN_SCOPE

/// \class WorkSingularTask
///
/// A WorkSingularTask runs a task in a work dispatcher, but never concurrently
/// with itself.  That is, the function provided to the WorkSingularTask runs
/// concurrently with other tasks in the dispatcher, but never with another
/// invocation of itself.
///
/// This is useful if there is single-threaded work to do that can be overlapped
/// with other parallel tasks in a dispatcher.  For example, a
/// multiple-producer, single-consumer problem can be tackled this way.  Run the
/// producer tasks as usual in a WorkDispatcher and create a WorkSingularTask
/// for the consumer.  When a producer task has generated a result to consume,
/// it invokes Wake() on the consumer task.  This ensures that the consumer runs
/// only when there are results to consume, and it lets the consumer operate
/// single-threaded.  For example, the consumer could populate stl containers
/// without locking.
///
class WorkSingularTask
{
public:

    WorkSingularTask(WorkSingularTask const &) = delete;
    WorkSingularTask &operator=(WorkSingularTask const &) = delete;

#ifdef doxygen

    /// Create a singular task to be run in \p dispatcher.  Callers must ensure
    /// that \p dispatcher lives at least as long as this WorkSingularTask.
    ///
    /// A singular task is one that will not run concurrently with itself.  See
    /// the WorkSingularTask doc for more details.
    ///
    /// The \p Dispatcher type may be WorkDispatcher or
    /// WorkIsolatingDispatcher.
    ///
    /// After constructing a WorkSingularTask, call Wake() to ensure that the
    /// task runs at least once.
    template <class Dispatcher, class Callable, class A1, class A2, ... class AN>
    WorkSingularTask(Dispatcher &dispatcher,
                     Callable &&c, A1 &&a1, A2 &&a2, ... AN &&aN);

#else // doxygen

    template <class Dispatcher, class Callable, class... Args>
    WorkSingularTask(Dispatcher &d, Callable &&c, Args&&... args)
        : _waker(_MakeWaker(d, std::bind(std::forward<Callable>(c),
                                         std::forward<Args>(args)...)))
        , _count(0) {}

#endif // doxygen

    /// Ensure that this task runs at least once after this call.  The task is
    /// not guaranteed to run as many times as Wake() is invoked, only that it
    /// run at least once after a call to Wake().
    ///
    /// The exceptions are when the task function throws, or the dispatcher is
    /// cancelled, in which case pending wakes may be discarded.  An exception
    /// propagates from the dispatcher's Wait(), as for any task.  After that
    /// Wait() returns or throws, Wake() runs the task again as usual.
    inline void Wake() {
        if (++_count == 1)
            _waker(_count);
    }

private:
    template <class Dispatcher, class Fn>
    struct _Waker {
        explicit _Waker(Dispatcher &d, Fn &&fn)
            : _dispatcher(d), _fn(std::move(fn)) {}

        // The task that _Waker runs in the dispatcher.  The dispatcher may
        // destroy it without running it, for example if the dispatcher was
        // cancelled.  In that case take the count to zero, so that a later
        // Wake() runs the task again.
        struct _Task {
            _Task(_Waker const *waker, std::atomic_size_t *count)
                : _waker(waker), _count(count) {}

            _Task(_Task &&other)
                : _waker(other._waker)
                , _count(std::exchange(other._count, nullptr)) {}

            ~_Task() {
                if (_count) {
                    *_count = 0;
                }
            }

            void operator()() const {
                // Once running, this invocation is responsible for the count.
                std::atomic_size_t &count = *std::exchange(_count, nullptr);

                // We read the current refCount into oldCount, then we invoke
                // the task function.  Finally we try to CAS the refCount to
                // zero.  If we fail, it means some other clients have invoked
                // Wake() in the meantime.  In that case we go again to ensure
                // the task can do whatever it was awakened to do.  Once we
                // successfully take the count to zero, we stop.
                //
                // If _fn throws, discard any pending wakes by taking the count
                // to zero, so that a later Wake() runs the task again, then let
                // the dispatcher propagate the exception.
                try {
                    std::size_t old = count;
                    do { _waker->_fn(); } while (
                        !count.compare_exchange_strong(old, 0));
                }
                catch (...) {
                    count = 0;
                    throw;
                }
            }

        private:
            _Waker const *_waker;
            mutable std::atomic_size_t *_count;
        };

        void operator()(std::atomic_size_t &count) const {
            _dispatcher.Run(_Task(this, &count));
        }
        Dispatcher &_dispatcher;
        Fn _fn;
    };

    template <class Dispatcher, class Fn>
    static std::function<void (std::atomic_size_t &)>
    _MakeWaker(Dispatcher &d, Fn &&fn) {
        return std::function<void (std::atomic_size_t &)>(
            _Waker<Dispatcher, typename std::decay<Fn>::type>(
                d, std::forward<Fn>(fn)));
    }

    std::function<void (std::atomic_size_t &)> _waker;
    std::atomic_size_t _count;
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_BASE_WORK_SINGULAR_TASK_H
