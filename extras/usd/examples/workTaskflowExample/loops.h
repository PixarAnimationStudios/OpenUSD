//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_LOOPS_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_LOOPS_H

#include "workTaskflowExample/executor.h"

#include <taskflow/taskflow.hpp> 
#include <taskflow/algorithm/for_each.hpp>
#include <taskflow/utility/iterator.hpp>

#include <utility>

/// Implements WorkParallelForN
template <typename Fn>
void
WorkImpl_ParallelForN(size_t n, Fn &&callback, size_t grainSize)
{
    tf::Taskflow taskflow;
    taskflow.for_each_by_index(
        tf::IndexRange<size_t>(0, n, 1),
        [&callback](tf::IndexRange<size_t> subrange) {
            callback(subrange.begin(), subrange.end());
        },
        tf::GuidedPartitioner(grainSize));
    WorkTaskflow_RunAndWait(taskflow);
}

/// Implements WorkParallelForEach
template <typename InputIterator, typename Fn>
void
WorkImpl_ParallelForEach(
    InputIterator first, InputIterator last, Fn &&fn)
{
    tf::Taskflow taskflow;
    taskflow.for_each(first, last, [&fn](auto &&elem) {
        fn(std::forward<decltype(elem)>(elem));
    });
    WorkTaskflow_RunAndWait(taskflow);
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_TASKFLOW_EXAMPLE_LOOPS_H
