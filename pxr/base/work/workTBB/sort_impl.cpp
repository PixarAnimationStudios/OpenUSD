//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/work/workTBB/sort_impl.h"

#include "pxr/base/tf/diagnostic.h"

PXR_NAMESPACE_OPEN_SCOPE

#if TBB_INTERFACE_VERSION_MAJOR < 12
void
WorkTBB_SortComparatorThrew()
{
    TF_FATAL_ERROR("WorkParallelSort() comparator threw an exception; this "
                   "is not supported with legacy TBB (before oneTBB)");
}
#endif

PXR_NAMESPACE_CLOSE_SCOPE
