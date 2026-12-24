//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_USD_USD_GEOM_POINT_INSTANCER_COMPUTE_EXTENT_H
#define PXR_USD_USD_GEOM_POINT_INSTANCER_COMPUTE_EXTENT_H

/// \file usdGeom/pointInstancerComputeExtent.h

#include "pxr/pxr.h"
#include "pxr/usd/usdGeom/api.h"

#include "pxr/base/gf/matrix4d.h"
#include "pxr/base/gf/range3d.h"
#include "pxr/base/tf/type.h"
#include "pxr/base/vt/array.h"
#include "pxr/base/vt/types.h"

#include "pxr/usd/usd/prim.h"
#include "pxr/usd/usd/timeCode.h"

PXR_NAMESPACE_OPEN_SCOPE

class UsdAPISchemaBase;
class UsdGeomPointInstancer;

/// Function registered with #UsdGeomRegisterPointInstancerExtentOverride for
/// computing the extent contribution of all the (unmasked) instances of one
/// prototype, for a UsdGeomPointInstancer to which a particular API schema
/// has been applied.
///
/// \p protoPrim is the prototype at \p protoIndex. \p protoIndices and
/// \p mask are the instancer's per-instance prototype indices and mask
/// (empty if nothing is masked), and \p instanceTransforms are the instance
/// transforms (not culled by the mask), all at \p time, with \p baseTime as
/// the base time used to sample the instancer's per-instance data.
///
/// If the function applies to this prototype, it must set \p outRange to the
/// range, in the space of the instancer (with \p transform applied if it is
/// not null), that bounds every unmasked instance of the prototype, and
/// return true. Otherwise it returns false and \p outRange is ignored.
/// The function must be thread-safe.
using UsdGeomPointInstancerExtentOverrideFunction = bool(*)(
    const UsdGeomPointInstancer& instancer,
    const UsdPrim& protoPrim,
    int protoIndex,
    const VtIntArray& protoIndices,
    const std::vector<bool>& mask,
    const VtMatrix4dArray& instanceTransforms,
    UsdTimeCode time,
    UsdTimeCode baseTime,
    const GfMatrix4d* transform,
    GfRange3d* outRange);

/// Registers \p fn to contribute to the extent computed by
/// UsdGeomPointInstancer for any instancer on which the API schema
/// \p APISchema is applied. \p APISchema must derive from UsdAPISchemaBase.
///
/// When an instancer computes its extent, each prototype is first offered to
/// every registered function whose API schema is applied to the instancer,
/// and the ranges returned by all the functions that handle it are unioned.
/// Only a prototype that no function handles has its extent computed from
/// its untransformed bound.
///
/// It is an error to register more than one function for an API schema.
///
/// Plugins should generally call this function in a
/// TF_REGISTRY_FUNCTION. For example:
///
/// \code
/// TF_REGISTRY_FUNCTION(UsdGeomPointInstancer)
/// {
///     UsdGeomRegisterPointInstancerExtentOverride<MyAPI>(MyExtentFunction);
/// }
/// \endcode
///
/// Plugins must also note that this function is implemented for an API
/// schema in that schema's definition. For example:
///
/// \code
/// class "MyAPI" (
///     ...
///     customData = {
///         dictionary extraPlugInfo = {
///             bool implementsPointInstancerComputeExtent = true
///         }
///     }
///     ...
/// )
/// { ... }
/// \endcode
///
/// This allows the plugin system to discover this function dynamically and
/// load the plugin if needed.
template <class APISchema>
inline void
UsdGeomRegisterPointInstancerExtentOverride(
    const UsdGeomPointInstancerExtentOverrideFunction& fn)
{
    static_assert(
        std::is_base_of<UsdAPISchemaBase, APISchema>::value,
        "API schema type must derive from UsdAPISchemaBase");

    UsdGeomRegisterPointInstancerExtentOverride(TfType::Find<APISchema>(), fn);
}

/// \overload
USDGEOM_API
void
UsdGeomRegisterPointInstancerExtentOverride(
    const TfType& apiSchemaType,
    const UsdGeomPointInstancerExtentOverrideFunction& fn);

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_USD_USD_GEOM_POINT_INSTANCER_COMPUTE_EXTENT_H
