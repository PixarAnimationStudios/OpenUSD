//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/work/detachedTask.h"
#include "pxr/base/work/dispatcher.h"
#include "pxr/base/work/isolatingDispatcher.h"
#include "pxr/base/work/loops.h"
#include "pxr/base/work/reduce.h"
#include "pxr/base/work/singularTask.h"
#include "pxr/base/work/sort.h"
#include "pxr/base/work/threadLimits.h"
#include "pxr/base/work/withScopedParallelism.h"

#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/diagnosticTrap.h"

#include <tbb/blocked_range.h>
#if __has_include(<tbb/tbb_stddef.h>)
// Legacy TBB (before oneTBB) defines TBB_INTERFACE_VERSION_MAJOR here.
#include <tbb/tbb_stddef.h>
#endif

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

struct _TestException
{
    int value;
};

// Counts the warnings issued by tasks, so tests can check that every one of
// them is delivered to the waiting thread, including those issued by the task
// that throws.
std::atomic<size_t> _numWarningsIssued;

void
_Warn()
{
    ++_numWarningsIssued;
    TF_WARN("task warning");
}

void
_WarnAndThrow(int value)
{
    _Warn();
    throw _TestException { value };
}

// Wait until some other task has issued a warning, so that tests exercise
// delivery of diagnostics from tasks that complete before another throws.
// Otherwise the throwing task may run first and cancel all the others.
void
_WaitForOtherWarning()
{
    if (!WorkHasConcurrency()) {
        return;
    }
    for (int i = 0; i != 2000 && _numWarningsIssued == 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    TF_AXIOM(_numWarningsIssued > 0);
}

// Run \p fn, which is expected to throw _TestException with \p value.  Verify
// that it does, and that all warnings issued by tasks arrive on this thread.
template <class Fn>
void
_ExpectThrow(const char *label, int value, Fn &&fn)
{
    printf("%s\n", label);
    TfDiagnosticTrap trap;
    _numWarningsIssued = 0;
    bool caught = false;
    try {
        fn();
    }
    catch (const _TestException &e) {
        caught = true;
        TF_AXIOM(e.value == value);
    }
    TF_AXIOM(caught);
    TF_AXIOM(_numWarningsIssued > 0);
    TF_AXIOM(trap.GetWarnings().size() == _numWarningsIssued);
    trap.Clear();
}

void
_TestLoops()
{
    constexpr size_t n = 1000;

    _ExpectThrow("WorkParallelForN", 1, []() {
        WorkParallelForN(n, [](size_t begin, size_t end) {
            if (end == n) {
                _WaitForOtherWarning();
                _WarnAndThrow(1);
            }
            _Warn();
        });
    });

    _ExpectThrow("WorkParallelForTBBRange", 2, []() {
        WorkParallelForTBBRange(tbb::blocked_range<size_t>(0, n),
            [](const tbb::blocked_range<size_t> &r) {
                if (r.end() == n) {
                    _WaitForOtherWarning();
                    _WarnAndThrow(2);
                }
                _Warn();
            });
    });

    _ExpectThrow("WorkParallelForEach", 3, []() {
        std::vector<int> elems(n);
        for (size_t i = 0; i != n; ++i) {
            elems[i] = int(i);
        }
        WorkParallelForEach(elems.begin(), elems.end(), [](int elem) {
            if (size_t(elem) == n - 1) {
                _WaitForOtherWarning();
                _WarnAndThrow(3);
            }
            _Warn();
        });
    });

    printf("WorkParallelReduceN\n");
    try {
        WorkParallelReduceN(0, n,
            [](size_t begin, size_t end, int identity) {
                if (begin == 0) {
                    throw _TestException { 4 };
                }
                return identity + int(end - begin);
            },
            [](int lhs, int rhs) { return lhs + rhs; });
        TF_FATAL_ERROR("Expected exception");
    }
    catch (const _TestException &e) {
        TF_AXIOM(e.value == 4);
    }

    // Legacy TBB hangs if a comparator throws during parallel sort, so
    // WorkParallelSort() issues a fatal error instead.
#if defined(TBB_INTERFACE_VERSION_MAJOR) && TBB_INTERFACE_VERSION_MAJOR < 12
    printf("WorkParallelSort skipped with legacy TBB\n");
#else
    printf("WorkParallelSort\n");
    try {
        std::vector<int> elems(n);
        for (size_t i = 0; i != n; ++i) {
            elems[i] = int(n - i);
        }
        WorkParallelSort(&elems, [](int lhs, int rhs) {
            if (lhs == 1 || rhs == 1) {
                throw _TestException { 5 };
            }
            return lhs < rhs;
        });
        TF_FATAL_ERROR("Expected exception");
    }
    catch (const _TestException &e) {
        TF_AXIOM(e.value == 5);
    }
#endif
}

template <class Dispatcher>
void
_TestDispatcher(const char *label)
{
    printf("%s\n", label);
    Dispatcher dispatcher;

    _ExpectThrow("  Wait() rethrows", 6, [&dispatcher]() {
        for (int i = 0; i != 100; ++i) {
            dispatcher.Run([]() { _Warn(); });
        }
        dispatcher.Run([]() {
            _WaitForOtherWarning();
            _WarnAndThrow(6);
        });
        dispatcher.Wait();
    });

    // After Wait() throws, the dispatcher must be reusable.
    printf("  reuse after Wait() rethrows\n");
    TF_AXIOM(!dispatcher.IsCancelled());
    std::atomic<int> numRan { 0 };
    for (int i = 0; i != 100; ++i) {
        dispatcher.Run([&numRan]() { ++numRan; });
    }
    dispatcher.Wait();
    TF_AXIOM(numRan == 100);

    // Destroying the dispatcher here must not terminate.
}

void
_TestSingularTask()
{
    printf("WorkSingularTask\n");
    WorkDispatcher dispatcher;
    std::atomic<int> numCalls { 0 };
    WorkSingularTask task(dispatcher, [&numCalls]() {
        if (numCalls++ == 0) {
            throw _TestException { 7 };
        }
    });

    task.Wake();
    try {
        dispatcher.Wait();
        TF_FATAL_ERROR("Expected exception");
    }
    catch (const _TestException &e) {
        TF_AXIOM(e.value == 7);
    }
    TF_AXIOM(numCalls == 1);

    // The task must run again after a throw.
    task.Wake();
    dispatcher.Wait();
    TF_AXIOM(numCalls == 2);

    // A task in the dispatcher throwing cancels it, which may skip a woken
    // singular task.  Test that via Cancel(), which skips deterministically.
    printf("WorkSingularTask skipped by cancellation\n");
    dispatcher.Cancel();
    task.Wake();
    dispatcher.Wait();
    const int numCallsBefore = numCalls;

    // The task must run again after being skipped.
    task.Wake();
    dispatcher.Wait();
    TF_AXIOM(numCalls == numCallsBefore + 1);
}

void
_TestScoped()
{
    printf("WorkWithScopedParallelism\n");
    try {
        WorkWithScopedParallelism([]() {
            WorkParallelForN(100, [](size_t begin, size_t) {
                if (begin == 0) {
                    throw _TestException { 8 };
                }
            });
        });
        TF_FATAL_ERROR("Expected exception");
    }
    catch (const _TestException &e) {
        TF_AXIOM(e.value == 8);
    }

    _ExpectThrow("WorkWithScopedDispatcher task throws", 9, []() {
        WorkWithScopedDispatcher([](WorkDispatcher &dispatcher) {
            dispatcher.Run([]() { _WarnAndThrow(9); });
        });
    });

    _ExpectThrow("WorkWithScopedDispatcher task throws, value result", 10,
                 []() {
        const int result = WorkWithScopedDispatcher(
            [](WorkDispatcher &dispatcher) {
                dispatcher.Run([]() { _WarnAndThrow(10); });
                return 1;
            });
        TF_FATAL_ERROR("Expected exception, got result %d", result);
    });

    printf("WorkWithScopedDispatcher value result\n");
    const int result = WorkWithScopedDispatcher(
        [](WorkDispatcher &dispatcher) {
            dispatcher.Run([]() {});
            return 11;
        });
    TF_AXIOM(result == 11);

    // When fn itself throws, its exception propagates, not the task's.
    _ExpectThrow("WorkWithScopedDispatcher fn and task throw", 12, []() {
        WorkWithScopedDispatcher([](WorkDispatcher &dispatcher) {
            dispatcher.Run([]() { _WarnAndThrow(13); });
            _WarnAndThrow(12);
        });
    });
}

void
_TestDetachedTask()
{
    printf("WorkRunDetachedTask\n");
    WorkRunDetachedTask([]() { throw _TestException { 14 }; });

    // The exception must be discarded, and must not prevent later detached
    // tasks from running.
    std::atomic<bool> ran { false };
    WorkRunDetachedTask([&ran]() { ran = true; });
    for (int i = 0; i != 1000 && !ran; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    TF_AXIOM(ran);
}

} // anon

int
main()
{
    printf("Concurrency limit: %u\n", WorkGetConcurrencyLimit());

    _TestLoops();
    _TestDispatcher<WorkDispatcher>("WorkDispatcher");
    _TestDispatcher<WorkIsolatingDispatcher>("WorkIsolatingDispatcher");
    _TestSingularTask();
    _TestScoped();
    _TestDetachedTask();

    printf("OK\n");
    return 0;
}
