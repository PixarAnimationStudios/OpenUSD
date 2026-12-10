//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_REDUCE_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_REDUCE_H

#include "workTaskflowExample/executor.h"
#include "workTaskflowExample/threadLimits.h"

#include <taskflow/taskflow.hpp> 

#include <algorithm>
#include <cstddef>
#include <vector>

/// Implements WorkParallelReduceN
template <typename Fn, typename Rn, typename V>
V
WorkImpl_ParallelReduceN(
    const V &identity,
    size_t n,
    Fn &&loopCallback,
    Rn &&reductionCallback,
    size_t grainSize)
{
    // Taskflow's reduce algorithms join results in whatever order workers
    // finish, which requires a commutative reduction.  The reduction need only
    // be associative, so instead build a graph that computes a result for each
    // contiguous chunk of the range, then joins adjacent results like a binary
    // tree.  Wrap each result so that it is a separate object even if V is
    // bool, since tasks write them concurrently and std::vector<bool> packs its
    // elements into words.
    struct _Result { V value; };

    // Make chunks at least about grainSize long, but at most a small multiple
    // of the concurrency limit, to bound the size of the graph.
    const size_t grain = std::max<size_t>(grainSize, 1);
    const size_t maxCount = 8 * size_t(WorkImpl_GetConcurrencyLimit());
    const size_t count = std::min(n / grain + (n % grain != 0), maxCount);
    const auto chunkBegin = [n, count](size_t i) {
        return i * (n / count) + std::min(i, n % count);
    };

    std::vector<_Result> results(count, _Result { identity });
    tf::Taskflow taskflow;

    // tasks[i] produces results[i].
    std::vector<tf::Task> tasks(count);
    for (size_t i = 0; i != count; ++i) {
        tasks[i] = taskflow.emplace([&, i]() {
            results[i].value =
                loopCallback(chunkBegin(i), chunkBegin(i + 1), identity);
        });
    }

    // Each round joins pairs of adjacent results, each of which represents
    // stride chunks, into the first of the pair.
    for (size_t stride = 1; stride < count; stride *= 2) {
        for (size_t i = 0; i + stride < count; i += 2 * stride) {
            const size_t mid = i + stride;
            tf::Task join = taskflow.emplace([&, i, mid]() {
                results[i].value =
                    reductionCallback(results[i].value, results[mid].value);
            });
            join.succeed(tasks[i], tasks[mid]);
            tasks[i] = join;
        }
    }

    WorkTaskflow_RunAndWait(taskflow);
    return results[0].value;
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_REDUCE_H
