//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usd/usdSkel/instancedAnimationSourcesAPI.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/usd/typed.h"

#include "pxr/usd/sdf/types.h"
#include "pxr/usd/sdf/assetPath.h"

PXR_NAMESPACE_OPEN_SCOPE

// Register the schema with the TfType system.
TF_REGISTRY_FUNCTION(TfType)
{
    TfType::Define<UsdSkelInstancedAnimationSourcesAPI,
        TfType::Bases< UsdAPISchemaBase > >();
    
}

/* virtual */
UsdSkelInstancedAnimationSourcesAPI::~UsdSkelInstancedAnimationSourcesAPI()
{
}

/* static */
UsdSkelInstancedAnimationSourcesAPI
UsdSkelInstancedAnimationSourcesAPI::Get(const UsdStagePtr &stage, const SdfPath &path)
{
    if (!stage) {
        TF_CODING_ERROR("Invalid stage");
        return UsdSkelInstancedAnimationSourcesAPI();
    }
    return UsdSkelInstancedAnimationSourcesAPI(stage->GetPrimAtPath(path));
}


/* virtual */
UsdSchemaKind UsdSkelInstancedAnimationSourcesAPI::_GetSchemaKind() const
{
    return UsdSkelInstancedAnimationSourcesAPI::schemaKind;
}

/* static */
bool
UsdSkelInstancedAnimationSourcesAPI::CanApply(
    const UsdPrim &prim, std::string *whyNot)
{
    return prim.CanApplyAPI<UsdSkelInstancedAnimationSourcesAPI>(whyNot);
}

/* static */
UsdSkelInstancedAnimationSourcesAPI
UsdSkelInstancedAnimationSourcesAPI::Apply(const UsdPrim &prim)
{
    if (prim.ApplyAPI<UsdSkelInstancedAnimationSourcesAPI>()) {
        return UsdSkelInstancedAnimationSourcesAPI(prim);
    }
    return UsdSkelInstancedAnimationSourcesAPI();
}

/* static */
const TfType &
UsdSkelInstancedAnimationSourcesAPI::_GetStaticTfType()
{
    static TfType tfType = TfType::Find<UsdSkelInstancedAnimationSourcesAPI>();
    return tfType;
}

/* static */
bool 
UsdSkelInstancedAnimationSourcesAPI::_IsTypedSchema()
{
    static bool isTyped = _GetStaticTfType().IsA<UsdTyped>();
    return isTyped;
}

/* virtual */
const TfType &
UsdSkelInstancedAnimationSourcesAPI::_GetTfType() const
{
    return _GetStaticTfType();
}

UsdAttribute
UsdSkelInstancedAnimationSourcesAPI::GetSourceIndicesAttr() const
{
    return GetPrim().GetAttribute(UsdSkelTokens->skelAnimationSourceIndices);
}

UsdAttribute
UsdSkelInstancedAnimationSourcesAPI::CreateSourceIndicesAttr(VtValue const &defaultValue, bool writeSparsely) const
{
    return UsdSchemaBase::_CreateAttr(UsdSkelTokens->skelAnimationSourceIndices,
                       SdfValueTypeNames->IntArray,
                       /* custom = */ false,
                       SdfVariabilityVarying,
                       defaultValue,
                       writeSparsely);
}

UsdAttribute
UsdSkelInstancedAnimationSourcesAPI::GetOffsetsAttr() const
{
    return GetPrim().GetAttribute(UsdSkelTokens->skelAnimationOffsets);
}

UsdAttribute
UsdSkelInstancedAnimationSourcesAPI::CreateOffsetsAttr(VtValue const &defaultValue, bool writeSparsely) const
{
    return UsdSchemaBase::_CreateAttr(UsdSkelTokens->skelAnimationOffsets,
                       SdfValueTypeNames->DurationArray,
                       /* custom = */ false,
                       SdfVariabilityVarying,
                       defaultValue,
                       writeSparsely);
}

UsdRelationship
UsdSkelInstancedAnimationSourcesAPI::GetSourcesRel() const
{
    return GetPrim().GetRelationship(UsdSkelTokens->skelAnimationSources);
}

UsdRelationship
UsdSkelInstancedAnimationSourcesAPI::CreateSourcesRel() const
{
    return GetPrim().CreateRelationship(UsdSkelTokens->skelAnimationSources,
                       /* custom = */ false);
}

namespace {
static inline TfTokenVector
_ConcatenateAttributeNames(const TfTokenVector& left,const TfTokenVector& right)
{
    TfTokenVector result;
    result.reserve(left.size() + right.size());
    result.insert(result.end(), left.begin(), left.end());
    result.insert(result.end(), right.begin(), right.end());
    return result;
}
}

/*static*/
const TfTokenVector&
UsdSkelInstancedAnimationSourcesAPI::GetSchemaAttributeNames(bool includeInherited)
{
    static TfTokenVector localNames = {
        UsdSkelTokens->skelAnimationSourceIndices,
        UsdSkelTokens->skelAnimationOffsets,
    };
    static TfTokenVector allNames =
        _ConcatenateAttributeNames(
            UsdAPISchemaBase::GetSchemaAttributeNames(true),
            localNames);

    if (includeInherited)
        return allNames;
    else
        return localNames;
}

PXR_NAMESPACE_CLOSE_SCOPE

// ===================================================================== //
// Feel free to add custom code below this line. It will be preserved by
// the code generator.
//
// Just remember to wrap code in the appropriate delimiters:
// 'PXR_NAMESPACE_OPEN_SCOPE', 'PXR_NAMESPACE_CLOSE_SCOPE'.
// ===================================================================== //
// --(BEGIN CUSTOM CODE)--

#include "pxr/usd/usd/attributeQuery.h"
#include "pxr/usd/usd/primRange.h"
#include "pxr/usd/usdGeom/pointInstancer.h"
#include "pxr/usd/usdGeom/pointInstancerComputeExtent.h"
#include "pxr/usd/usdSkel/cache.h"
#include "pxr/usd/usdSkel/root.h"
#include "pxr/usd/usdSkel/rootExtentImpl.h"

#include "pxr/base/gf/duration.h"
#include "pxr/base/tf/registryManager.h"

#include <map>
#include <utility>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

// Extent override provider for UsdGeomPointInstancer. Computes the union of
// the extents of all the instances of the SkelRoot prototype \p protoPrim,
// each posed by the animation source (and time offset) that the instance is
// assigned through UsdSkelInstancedAnimationSourcesAPI. The extent that is
// computed from the prototype alone would only reflect its own animation.
static bool
_ComputeInstancerExtentOverride(
    const UsdGeomPointInstancer& instancer,
    const UsdPrim& protoPrim,
    int protoIndex,
    const VtIntArray& protoIndices,
    const std::vector<bool>& mask,
    const VtMatrix4dArray& instanceTransforms,
    UsdTimeCode time,
    UsdTimeCode baseTime,
    const GfMatrix4d* transform,
    GfRange3d* outRange)
{
    const UsdSkelRoot skelRoot(protoPrim);
    if (!skelRoot) {
        return false;
    }

    // As in UsdGeomBoundable::ComputeExtent, an authored extent takes
    // precedence over the computed one. It is expected to bound the whole
    // prototype, including its geometry, so leave it to the default path.
    {
        UsdAttributeQuery extentQuery(skelRoot.GetExtentAttr());
        VtVec3fArray authoredExtent;
        if (extentQuery.HasAuthoredValue() &&
            extentQuery.Get(&authoredExtent, time) &&
            authoredExtent.size() == 2) {
            return false;
        }
    }

    const UsdSkelInstancedAnimationSourcesAPI api(instancer.GetPrim());

    // The overrides only replace the prototypes' animation bindings when both
    // the sources and the indices are authored.
    SdfPathVector sources;
    VtIntArray sourceIndices;
    if (!api.GetSourcesRel().GetForwardedTargets(&sources) ||
        sources.empty() ||
        !api.GetSourceIndicesAttr().Get(&sourceIndices, baseTime)) {
        return false;
    }

    if (sourceIndices.size() != protoIndices.size()) {
        TF_WARN("%s -- skel:animationSourceIndices size [%zu] != "
                "protoIndices size [%zu]; ignoring animation overrides when "
                "computing the extent.",
                instancer.GetPrim().GetPath().GetText(),
                sourceIndices.size(), protoIndices.size());
        return false;
    }

    VtArray<GfDuration> offsets;
    if (api.GetOffsetsAttr().Get(&offsets, baseTime) && !offsets.empty() &&
        offsets.size() != protoIndices.size()) {
        TF_WARN("%s -- skel:animationOffsets size [%zu] != protoIndices size "
                "[%zu]; ignoring animation offsets when computing the extent.",
                instancer.GetPrim().GetPath().GetText(),
                offsets.size(), protoIndices.size());
        offsets.clear();
    }

    // Group the instances of this prototype by animation source and offset,
    // so that each pose is only evaluated once. An instance whose index does
    // not refer to a source is posed at rest, which is keyed by an empty path.
    using _GroupKey = std::pair<SdfPath, double>;
    std::map<_GroupKey, std::vector<GfMatrix4d>> groups;
    const int numSources = static_cast<int>(sources.size());
    for (size_t i = 0; i < protoIndices.size(); ++i) {
        if (protoIndices[i] != protoIndex || (!mask.empty() && !mask[i])) {
            continue;
        }

        const int sourceIndex = sourceIndices[i];
        const SdfPath& source = (sourceIndex >= 0 && sourceIndex < numSources) ?
            sources[sourceIndex] : SdfPath::EmptyPath();
        const double offset = offsets.empty() ? 0.0 : offsets[i].GetValue();

        GfMatrix4d xform = instanceTransforms[i];
        if (transform) {
            xform *= *transform;
        }
        groups[_GroupKey(source, offset)].push_back(xform);
    }

    if (groups.empty()) {
        return false;
    }

    UsdSkelCache skelCache;
    skelCache.Populate(skelRoot, UsdTraverseInstanceProxies());

    const UsdStagePtr stage = instancer.GetPrim().GetStage();
    for (const auto& group : groups) {
        const UsdPrim animPrim = stage->GetPrimAtPath(group.first.first);

        // An offset acts like a layer offset on the animation source, so the
        // animation is sampled at time - offset.
        UsdTimeCode animTime = time;
        if (time.IsNumeric()) {
            animTime = UsdTimeCode(time.GetValue() - group.first.second);
        }

        if (!UsdSkel_ComputeSkelRootExtent(
                skelRoot, skelCache, animTime, &animPrim, &group.second,
                outRange)) {
            return false;
        }
    }
    return true;
}

TF_REGISTRY_FUNCTION(UsdGeomPointInstancer)
{
    UsdGeomRegisterPointInstancerExtentOverride<
        UsdSkelInstancedAnimationSourcesAPI>(_ComputeInstancerExtentOverride);
}

PXR_NAMESPACE_CLOSE_SCOPE
