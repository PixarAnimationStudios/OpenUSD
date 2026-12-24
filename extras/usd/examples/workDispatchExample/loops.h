//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_LOOPS_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_LOOPS_H

#include "workDispatchExample/globalQueue.h"

#include <cstddef>
#include <iterator>
#include <type_traits>
#include <vector>

/// Implements WorkParallelForN
template <typename Fn>
void
WorkImpl_ParallelForN(size_t n, Fn &&callback, size_t grainSize)
{
    const WorkDispatch_Chunks chunks(n, grainSize);
    WorkDispatch_Apply(chunks.count, [&](size_t i) {
        callback(chunks.Begin(i), chunks.End(i));
    });
}

/// Implements WorkParallelForEach
///
/// The iterators must be forward iterators, since this copies them.
template <typename InputIterator, typename Fn>
void
WorkImpl_ParallelForEach(
    InputIterator first, InputIterator last, Fn &&fn)
{
    using Category =
        typename std::iterator_traits<InputIterator>::iterator_category;
    if constexpr (std::is_base_of_v<std::random_access_iterator_tag, Category>) {
        const WorkDispatch_Chunks chunks(std::distance(first, last), 1);
        WorkDispatch_Apply(chunks.count, [&](size_t i) {
            const InputIterator end = first + chunks.End(i);
            for (InputIterator it = first + chunks.Begin(i); it != end; ++it) {
                fn(*it);
            }
        });
    }
    else {
        // Collect the iterators so that each chunk can find its elements.
        std::vector<InputIterator> iters;
        for (; first != last; ++first) {
            iters.push_back(first);
        }
        const WorkDispatch_Chunks chunks(iters.size(), 1);
        WorkDispatch_Apply(chunks.count, [&](size_t i) {
            for (size_t j = chunks.Begin(i), end = chunks.End(i); j != end; ++j) {
                fn(*iters[j]);
            }
        });
    }
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_LOOPS_H
