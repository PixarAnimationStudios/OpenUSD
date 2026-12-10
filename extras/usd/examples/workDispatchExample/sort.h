//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_SORT_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_SORT_H

#include "workDispatchExample/globalQueue.h"

#include <algorithm>
#include <cstddef>
#include <functional>

/// Implements WorkParallelSort with a custom comparison functor.
///
/// Sort chunks concurrently, then merge adjacent sorted chunks.
template <typename C, typename Compare>
void 
WorkImpl_ParallelSort(C* container, const Compare& comp)
{
    // Sorting chunks smaller than this is not worth the overhead.
    constexpr size_t grainSize = 512;

    const auto first = container->begin();
    const WorkDispatch_Chunks chunks(container->end() - first, grainSize);
    WorkDispatch_Apply(chunks.count, [&](size_t i) {
        std::sort(first + chunks.Begin(i), first + chunks.End(i), comp);
    });
    WorkDispatch_ApplyPairwise(
        chunks.count, [&](size_t i, size_t mid, size_t end) {
            std::inplace_merge(
                first + chunks.Begin(i),
                first + chunks.Begin(mid),
                first + chunks.Begin(end), comp);
        });
}

/// Implements WorkParallelSort
template <typename C>
void 
WorkImpl_ParallelSort(C* container)
{
    WorkImpl_ParallelSort(container, std::less<>());
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_SORT_H
