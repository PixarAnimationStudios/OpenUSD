//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_REDUCE_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_REDUCE_H

#include "workDispatchExample/globalQueue.h"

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
    // Compute a result for each chunk, then reduce adjacent results, since the
    // reduction need only be associative, not commutative.  Wrap each result
    // so that it is a separate object even if V is bool, since threads write
    // them concurrently and std::vector<bool> packs its elements into words.
    struct _Result { V value; };
    const WorkDispatch_Chunks chunks(n, grainSize);
    std::vector<_Result> results(chunks.count, _Result { identity });
    WorkDispatch_Apply(chunks.count, [&](size_t i) {
        results[i].value =
            loopCallback(chunks.Begin(i), chunks.End(i), identity);
    });
    WorkDispatch_ApplyPairwise(chunks.count, [&](size_t i, size_t mid, size_t) {
        results[i].value =
            reductionCallback(results[i].value, results[mid].value);
    });
    return results.empty() ? identity : results[0].value;
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_REDUCE_H
