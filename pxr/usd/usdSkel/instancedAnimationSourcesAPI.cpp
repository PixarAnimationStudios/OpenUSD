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
