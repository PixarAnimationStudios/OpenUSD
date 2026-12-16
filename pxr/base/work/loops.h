//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_BASE_WORK_LOOPS_H
#define PXR_BASE_WORK_LOOPS_H

/// \file work/loops.h
#include "pxr/pxr.h"
#include "pxr/base/work/api.h"
#include "pxr/base/work/dispatcher.h"
#include "pxr/base/work/impl.h"
#include "pxr/base/work/threadLimits.h"

#include "pxr/base/tf/diagnosticTrap.h"
#include "pxr/base/tf/diagnosticTransport.h"
#include "pxr/base/tf/mallocTag.h"

#include <algorithm>

PXR_NAMESPACE_OPEN_SCOPE

// Holds diagnostics transported from loop tasks, and posts them to the calling
// thread on destruction, so that they are delivered even if a task throws.
class Work_ScopedDiagnosticTransports
{
public:
    Work_ScopedDiagnosticTransports() = default;
    Work_ScopedDiagnosticTransports(
        Work_ScopedDiagnosticTransports const &) = delete;
    Work_ScopedDiagnosticTransports &operator=(
        Work_ScopedDiagnosticTransports const &) = delete;

    ~Work_ScopedDiagnosticTransports() {
        for (auto &dt: _transports) {
            dt.Post();
        }
    }

    Work_DiagnosticTransports *Get() {
        return &_transports;
    }

private:
    Work_DiagnosticTransports _transports;
};

template <class Fn>
class Work_LoopsTaskWrapper
{
public:
    Work_LoopsTaskWrapper(
        Fn &&callback,
        Work_DiagnosticTransports *diagnostics)
    : _callback(callback)
    , _diagnostics(diagnostics) {}

    template <typename ... Args>
    void operator()(Args&&... args) const {
        Work_InvokeAndTransportDiagnostics(
            _diagnostics, _callback, std::forward<Args>(args)...);
    }

private:
    Fn & _callback;
    Work_DiagnosticTransports *_diagnostics;
};

template <class Fn>
class Work_MallocTagsLoopsTaskWrapper
{
public:
    Work_MallocTagsLoopsTaskWrapper(
        Fn &&callback,
        Work_DiagnosticTransports *diagnostics)
    : _callback(callback)
    , _diagnostics(diagnostics)
    , _mallocTagStack(TfMallocTag::GetCurrentStackState()) {}

    template <typename ... Args>
    void operator()(Args&&... args) const {
        TfMallocTag::StackOverride ovr(_mallocTagStack);
        Work_InvokeAndTransportDiagnostics(
            _diagnostics, _callback, std::forward<Args>(args)...);
    }

private:
    Fn & _callback;
    Work_DiagnosticTransports *_diagnostics;
    TfMallocTag::StackState _mallocTagStack;
};

template <class Fn>
class Work_LoopsForEachTaskWrapper
{
public:
    Work_LoopsForEachTaskWrapper(
        Fn &&callback,
        Work_DiagnosticTransports *diagnostics)
    : _callback(callback)
    , _diagnostics(diagnostics) {}

    template <typename Arg>
    void operator()(Arg &&arg) const {
        Work_InvokeAndTransportDiagnostics(
            _diagnostics, _callback, std::forward<Arg>(arg));
    }

private:
    Fn & _callback;
    Work_DiagnosticTransports *_diagnostics;
};

template <class Fn>
class Work_MallocTagsLoopsForEachTaskWrapper
{
public:
    Work_MallocTagsLoopsForEachTaskWrapper(
        Fn &&callback,
        Work_DiagnosticTransports *diagnostics)
    : _callback(callback)
    , _diagnostics(diagnostics)
    , _mallocTagStack(TfMallocTag::GetCurrentStackState()) {}

    template <typename Arg>
    void operator()(Arg &&arg) const {
        TfMallocTag::StackOverride ovr(_mallocTagStack);
        Work_InvokeAndTransportDiagnostics(
            _diagnostics, _callback, std::forward<Arg>(arg));
    }

private:
    Fn & _callback;
    Work_DiagnosticTransports *_diagnostics;
    TfMallocTag::StackState _mallocTagStack;
};

///////////////////////////////////////////////////////////////////////////////
///
/// WorkSerialForN(size_t n, CallbackType callback)
///
/// A serial version of WorkParallelForN as a drop in replacement to
/// selectively turn off multithreading for a single parallel loop for easier
/// debugging.
///
/// Callback must be of the form:
///
///     void LoopCallback(size_t begin, size_t end);
///
template<typename Fn>
void
WorkSerialForN(size_t n, Fn &&fn)
{
    std::forward<Fn>(fn)(0, n);
}

///////////////////////////////////////////////////////////////////////////////
///
/// WorkParallelForN(size_t n, CallbackType callback, size_t grainSize = 1)
///
/// Runs \p callback in parallel over the range 0 to n.
///
/// Callback must be of the form:
///
///     void LoopCallback(size_t begin, size_t end);
///
/// grainSize specifies a minimum amount of work to be done per-thread. There
/// is overhead to launching a thread (or task) and a typical guideline is that
/// you want to have at least 10,000 instructions to count for the overhead of
/// launching a thread.
///
/// If \p callback throws, the exception propagates to the caller.  See
/// \ref work_Exceptions.
///
template <typename Fn>
void
WorkParallelForN(size_t n, Fn &&callback, size_t grainSize)
{
    if (n == 0)
        return;

    // Don't bother with parallel_for, if concurrency is limited to 1.
    if (WorkHasConcurrency()) {
        PXR_WORK_IMPL_NAMESPACE_USING_DIRECTIVE;
        Work_ScopedDiagnosticTransports diagnosticTransports;
        if (TfMallocTag::IsInitialized()) {
            Work_MallocTagsLoopsTaskWrapper<Fn>
                task(std::forward<Fn>(callback), diagnosticTransports.Get());
            WorkImpl_ParallelForN(n, task, grainSize);
        }
        else {
            Work_LoopsTaskWrapper<Fn>
                task(std::forward<Fn>(callback), diagnosticTransports.Get());
            WorkImpl_ParallelForN(n, task, grainSize);
        }
    } else {
        // If concurrency is limited to 1, execute serially.
        WorkSerialForN(n, std::forward<Fn>(callback));
    }
}

///////////////////////////////////////////////////////////////////////////////
///
/// WorkParallelForN(size_t n, CallbackType callback, size_t grainSize = 1)
///
/// Runs \p callback in parallel over the range 0 to n.
///
/// Callback must be of the form:
///
///     void LoopCallback(size_t begin, size_t end);
///
///
/// If \p callback throws, the exception propagates to the caller.  See
/// \ref work_Exceptions.
///
template <typename Fn>
void
WorkParallelForN(size_t n, Fn &&callback)
{
    WorkParallelForN(n, std::forward<Fn>(callback), 1);
}

///////////////////////////////////////////////////////////////////////////////
///
/// WorkParallelForTBBRange(const RangeType &r, Fn &&callback)
///
/// Runs \p callback in parallel over a RangeType that adheres to TBB's
/// splittable range requirements: 
/// https://oneapi-spec.uxlfoundation.org/specifications/oneapi/latest/elements/onetbb/source/named_requirements/algorithms/range
///
/// Callback must be of the form:
///
///     void LoopCallback(RangeType range);
///
///
/// If \p callback throws, the exception propagates to the caller.  See
/// \ref work_Exceptions.  With legacy TBB (before oneTBB), RangeType's
/// splitting constructor must not throw: legacy TBB hangs if it does.
///
template <typename RangeType, typename Fn>
void
WorkParallelForTBBRange(const RangeType &range, Fn &&callback)
{
    // Don't bother with parallel_for, if concurrency is limited to 1.
    if (WorkHasConcurrency()) {
        PXR_WORK_IMPL_NAMESPACE_USING_DIRECTIVE;
        // Use the work backend's ParallelForTBBRange if one exists
        // otherwise use the default implementation below that builds off of the 
        // dispatcher.
#if defined WORK_IMPL_HAS_PARALLEL_FOR_TBB_RANGE
        Work_ScopedDiagnosticTransports diagnosticTransports;
        if (TfMallocTag::IsInitialized()) {
            Work_MallocTagsLoopsTaskWrapper<Fn>
                task(std::forward<Fn>(callback), diagnosticTransports.Get());
            WorkImpl_ParallelForTBBRange(range, task);
        }
        else {
            Work_LoopsTaskWrapper<Fn>
                task(std::forward<Fn>(callback), diagnosticTransports.Get());
            WorkImpl_ParallelForTBBRange(range, task);
        }
#else
        // The parallel task responsible for recursively sub-dividing the range
        // and invoking the callback on the sub-ranges.
        class _RangeTask
        {
        public:
            _RangeTask(
                WorkDispatcher &dispatcher,
                RangeType &&range,
                const Fn &callback)
            : _dispatcher(dispatcher)
            , _range(std::move(range))
            , _callback(callback) {}

            void operator()() const {
                // Subdivide the given range until it is no longer divisible, and
                // recursively spawn _RangeTasks for the right side of the split.
                RangeType &leftRange = _range;
                while (leftRange.is_divisible()) {
                    RangeType rightRange(leftRange, tbb::split());
                    _dispatcher.Run(_RangeTask(
                        _dispatcher, std::move(rightRange), _callback));
                }

                // If there are any more entries remaining in the left-most side
                // of the given range, invoke the callback on the left-most range.
                if (!leftRange.empty()) {
                    std::invoke(_callback, leftRange);
                }
            }

        private:
            WorkDispatcher &_dispatcher;
            mutable RangeType _range;
            const Fn &_callback;
        };

        // Wait() explicitly rather than in the dispatcher's destructor, so
        // that an exception thrown by the callback propagates to the caller.
        WorkDispatcher dispatcher;
        dispatcher.Run(_RangeTask(dispatcher, RangeType(range), callback));
        dispatcher.Wait();
#endif
    } else {
        // If concurrency is limited to 1, execute serially.
        std::forward<Fn>(callback)(range);
    }
}

///////////////////////////////////////////////////////////////////////////////
///
/// WorkParallelForEach(Iterator first, Iterator last, CallbackType callback)
///
/// Callback must be of the form:
///
///     void LoopCallback(T elem);
///
/// where the type T is deduced from the type of the InputIterator template
/// argument.
///
/// If \p fn throws, the exception propagates to the caller.  See
/// \ref work_Exceptions.
///
template <typename InputIterator, typename Fn>
inline void
WorkParallelForEach(
    InputIterator first, InputIterator last, Fn &&fn)
{
    if (WorkHasConcurrency()) {
        PXR_WORK_IMPL_NAMESPACE_USING_DIRECTIVE;
        Work_ScopedDiagnosticTransports diagnosticTransports;
        if (TfMallocTag::IsInitialized()) {
            Work_MallocTagsLoopsForEachTaskWrapper<Fn>
                task(std::forward<Fn>(fn), diagnosticTransports.Get());
            WorkImpl_ParallelForEach(first, last, task);
        }
        else {
            Work_LoopsForEachTaskWrapper<Fn>
                task(std::forward<Fn>(fn), diagnosticTransports.Get());
            WorkImpl_ParallelForEach(first, last, task);
        }
    } else {
        std::for_each(first, last, std::forward<Fn>(fn));
    }
}

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_BASE_WORK_LOOPS_H
