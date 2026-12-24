//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_USD_USD_SKEL_ROOT_EXTENT_IMPL_H
#define PXR_USD_USD_SKEL_ROOT_EXTENT_IMPL_H

/// \file usdSkel/rootExtentImpl.h

#include "pxr/pxr.h"

#include "pxr/base/gf/matrix4d.h"
#include "pxr/base/gf/range3d.h"
#include "pxr/usd/usd/prim.h"
#include "pxr/usd/usd/timeCode.h"

#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

class UsdSkelCache;
class UsdSkelRoot;

/// Internal: compute the extent of \p skelRoot at \p time, and union it into
/// \p range.
///
/// \p skelCache must already be populated for \p skelRoot, using a predicate
/// that traverses instance proxies.
///
/// If \p animOverride is not null, the skeletons of \p skelRoot are posed by
/// the animation source that it points to (which may be an invalid prim to
/// pose them at rest) rather than by their bound animation sources.
///
/// If \p xforms is null or empty, the extent is computed in the space of
/// \p skelRoot. Otherwise the extent is computed once for each matrix in
/// \p xforms, as if that matrix were applied to \p skelRoot, and all of the
/// results are unioned into \p range.
bool
UsdSkel_ComputeSkelRootExtent(
    const UsdSkelRoot& skelRoot,
    const UsdSkelCache& skelCache,
    UsdTimeCode time,
    const UsdPrim* animOverride,
    const std::vector<GfMatrix4d>* xforms,
    GfRange3d* range);

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_USD_USD_SKEL_ROOT_EXTENT_IMPL_H
