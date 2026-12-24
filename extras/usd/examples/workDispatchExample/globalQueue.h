//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_GLOBAL_QUEUE_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_GLOBAL_QUEUE_H

#include "workDispatchExample/api.h"
#include "workDispatchExample/threadLimits.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <type_traits>

// These functions run work on libdispatch's global concurrent queue.  They
// wrap dispatch_apply_f() and dispatch_async_f() so that this library's
// headers do not include <dispatch/dispatch.h>, which some compilers that can
// build USD cannot parse.  Exceptions must not escape \p fn, since libdispatch
// cannot propagate them.

/// Invoke \p fn(context, i) for each i in [0, count) concurrently, and return
/// when all invocations have finished.  The calling thread runs invocations
/// too, so this makes progress even if all of libdispatch's threads are
/// blocked.
WORK_DISPATCH_EXAMPLE_API
void
WorkDispatch_ApplyF(size_t count, void *context, void (*fn)(void *, size_t));

/// Invoke \p fn(context) asynchronously.
WORK_DISPATCH_EXAMPLE_API
void
WorkDispatch_AsyncF(void *context, void (*fn)(void *));

/// Invoke \p fn(i) for each i in [0, count) concurrently, and return when all
/// invocations have finished.  If an invocation throws, skip those that have
/// not yet started, and rethrow one of the exceptions after the running ones
/// have finished.
template <class Fn>
void
WorkDispatch_Apply(size_t count, Fn &&fn)
{
    struct _Context {
        std::remove_reference_t<Fn> &fn;
        std::atomic<bool> threw;
        std::exception_ptr exception;
    } context { fn, { false }, nullptr };

    WorkDispatch_ApplyF(count, &context, [](void *ctx, size_t i) {
        _Context &context = *static_cast<_Context *>(ctx);
        if (context.threw.load(std::memory_order_relaxed)) {
            return;
        }
        try {
            context.fn(i);
        }
        catch (...) {
            if (!context.threw.exchange(true)) {
                context.exception = std::current_exception();
            }
        }
    });

    if (context.exception) {
        std::rethrow_exception(context.exception);
    }
}

/// Divides [0, n) into contiguous chunks of nearly equal size, for
/// WorkDispatch_Apply() to process.  Chunks are at least about \p grainSize
/// long, and there are at most a small multiple of the concurrency limit, so
/// that the per-chunk overhead stays small while still balancing load.
struct WorkDispatch_Chunks
{
    WorkDispatch_Chunks(size_t n, size_t grainSize)
        : _n(n)
    {
        const size_t grain = std::max<size_t>(grainSize, 1);
        const size_t maxCount = 8 * size_t(WorkImpl_GetConcurrencyLimit());
        count = std::min(n / grain + (n % grain != 0), maxCount);
    }

    /// Return the start of chunk \p i.  Begin(count) is n.
    size_t Begin(size_t i) const {
        return i * (_n / count) + std::min(i, _n % count);
    }

    /// Return the end of chunk \p i.
    size_t End(size_t i) const {
        return Begin(i + 1);
    }

    size_t count;

private:
    size_t _n;
};

/// Combine \p count items in rounds, like a binary tree, preserving their
/// order.  Each round invokes \p fn(i, mid, end) concurrently, which must
/// combine the items in [mid, end) into item i, which already represents the
/// items in [i, mid).
template <class Fn>
void
WorkDispatch_ApplyPairwise(size_t count, Fn &&fn)
{
    for (size_t stride = 1; stride < count; stride *= 2) {
        WorkDispatch_Apply(
            (count + stride - 1) / (2 * stride), [&](size_t pair) {
                const size_t i = 2 * stride * pair;
                fn(i, i + stride, std::min(i + 2 * stride, count));
            });
    }
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_GLOBAL_QUEUE_H
