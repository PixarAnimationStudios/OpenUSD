//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_BASE_WORK_TBB_SORT_IMPL_H
#define PXR_BASE_WORK_TBB_SORT_IMPL_H

#include "pxr/pxr.h"
#include "pxr/base/work/api.h"
#include "pxr/base/work/workTBB/tbb_version.h"

#include <tbb/parallel_sort.h>
#include <algorithm>
#include <functional>

PXR_NAMESPACE_OPEN_SCOPE

#if TBB_INTERFACE_VERSION_MAJOR < 12
// Legacy TBB's parallel_sort calls the comparator in its range splitting
// constructor, and legacy TBB's parallel_for hangs if that constructor throws.
// Issue a fatal error instead of hanging.
WORK_API void WorkTBB_SortComparatorThrew();

template <typename Compare>
struct WorkTBB_NoThrowCompare
{
    template <typename T, typename U>
    bool operator()(const T &lhs, const U &rhs) const {
        try {
            return comp(lhs, rhs);
        }
        catch (...) {
            // This does not return.
            WorkTBB_SortComparatorThrew();
            return false;
        }
    }

    const Compare &comp;
};
#endif

/// TBB Sort Implementation
///
/// Implements WorkParallelSort with custom comparator
///
template <typename C, typename Compare>
void 
WorkImpl_ParallelSort(C* container, const Compare& comp)
{
#if TBB_INTERFACE_VERSION_MAJOR < 12
    const WorkTBB_NoThrowCompare<Compare> noThrowComp { comp };
    tbb::parallel_sort(container->begin(), container->end(), noThrowComp);
#else
    tbb::parallel_sort(container->begin(), container->end(), comp);
#endif
}

/// Implements WorkParallelSort
///
template <typename C>
void 
WorkImpl_ParallelSort(C* container)
{
#if TBB_INTERFACE_VERSION_MAJOR < 12
    WorkImpl_ParallelSort(container, std::less<>());
#else
    tbb::parallel_sort(container->begin(), container->end());
#endif
}

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_BASE_WORK_TBB_SORT_IMPL_H
