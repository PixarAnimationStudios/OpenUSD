//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usd/usdContrived/testReflectedMultipleAPI.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/usd/typed.h"

#include "pxr/usd/sdf/types.h"
#include "pxr/usd/sdf/assetPath.h"

PXR_NAMESPACE_OPEN_SCOPE

// Register the schema with the TfType system.
TF_REGISTRY_FUNCTION(TfType)
{
    TfType::Define<UsdContrivedTestReflectedMultipleAPI,
        TfType::Bases< UsdAPISchemaBase > >();
    
}

/* virtual */
UsdContrivedTestReflectedMultipleAPI::~UsdContrivedTestReflectedMultipleAPI()
{
}

/* static */
UsdContrivedTestReflectedMultipleAPI
UsdContrivedTestReflectedMultipleAPI::Get(const UsdStagePtr &stage, const SdfPath &path)
{
    if (!stage) {
        TF_CODING_ERROR("Invalid stage");
        return UsdContrivedTestReflectedMultipleAPI();
    }
    TfToken name;
    if (!IsTestReflectedMultipleAPIPath(path, &name)) {
        TF_CODING_ERROR("Invalid test path <%s>.", path.GetText());
        return UsdContrivedTestReflectedMultipleAPI();
    }
    return UsdContrivedTestReflectedMultipleAPI(stage->GetPrimAtPath(path.GetPrimPath()), name);
}

UsdContrivedTestReflectedMultipleAPI
UsdContrivedTestReflectedMultipleAPI::Get(const UsdPrim &prim, const TfToken &name)
{
    return UsdContrivedTestReflectedMultipleAPI(prim, name);
}

/* static */
std::vector<UsdContrivedTestReflectedMultipleAPI>
UsdContrivedTestReflectedMultipleAPI::GetAll(const UsdPrim &prim)
{
    std::vector<UsdContrivedTestReflectedMultipleAPI> schemas;
    
    for (const auto &schemaName :
         UsdAPISchemaBase::_GetMultipleApplyInstanceNames(prim, _GetStaticTfType())) {
        schemas.emplace_back(prim, schemaName);
    }

    return schemas;
}


/* static */
bool 
UsdContrivedTestReflectedMultipleAPI::IsSchemaPropertyBaseName(const TfToken &baseName)
{
    static TfTokenVector attrsAndRels = {
        UsdSchemaRegistry::GetMultipleApplyNameTemplateBaseName(
            UsdContrivedTokens->test_MultipleApplyTemplate_TestAttrMultiple),
        UsdSchemaRegistry::GetMultipleApplyNameTemplateBaseName(
            UsdContrivedTokens->test_MultipleApplyTemplate_TestRelInternalMultiple),
    };

    return find(attrsAndRels.begin(), attrsAndRels.end(), baseName)
            != attrsAndRels.end();
}

/* static */
bool
UsdContrivedTestReflectedMultipleAPI::IsTestReflectedMultipleAPIPath(
    const SdfPath &path, TfToken *name)
{
    if (!path.IsPropertyPath()) {
        return false;
    }

    std::string propertyName = path.GetName();
    TfTokenVector tokens = SdfPath::TokenizeIdentifierAsTokens(propertyName);

    // The baseName of the  path can't be one of the 
    // schema properties. We should validate this in the creation (or apply)
    // API.
    TfToken baseName = *tokens.rbegin();
    if (IsSchemaPropertyBaseName(baseName)) {
        return false;
    }

    if (tokens.size() >= 2
        && tokens[0] == UsdContrivedTokens->test) {
        *name = TfToken(propertyName.substr(
           UsdContrivedTokens->test.GetString().size() + 1));
        return true;
    }

    return false;
}

/* virtual */
UsdSchemaKind UsdContrivedTestReflectedMultipleAPI::_GetSchemaKind() const
{
    return UsdContrivedTestReflectedMultipleAPI::schemaKind;
}

/* static */
bool
UsdContrivedTestReflectedMultipleAPI::CanApply(
    const UsdPrim &prim, const TfToken &name, std::string *whyNot)
{
    return prim.CanApplyAPI<UsdContrivedTestReflectedMultipleAPI>(name, whyNot);
}

/* static */
UsdContrivedTestReflectedMultipleAPI
UsdContrivedTestReflectedMultipleAPI::Apply(const UsdPrim &prim, const TfToken &name)
{
    if (prim.ApplyAPI<UsdContrivedTestReflectedMultipleAPI>(name)) {
        return UsdContrivedTestReflectedMultipleAPI(prim, name);
    }
    return UsdContrivedTestReflectedMultipleAPI();
}

/* static */
const TfType &
UsdContrivedTestReflectedMultipleAPI::_GetStaticTfType()
{
    static TfType tfType = TfType::Find<UsdContrivedTestReflectedMultipleAPI>();
    return tfType;
}

/* static */
bool 
UsdContrivedTestReflectedMultipleAPI::_IsTypedSchema()
{
    static bool isTyped = _GetStaticTfType().IsA<UsdTyped>();
    return isTyped;
}

/* virtual */
const TfType &
UsdContrivedTestReflectedMultipleAPI::_GetTfType() const
{
    return _GetStaticTfType();
}

/// Returns the property name prefixed with the correct namespace prefix, which
/// is composed of the the API's propertyNamespacePrefix metadata and the
/// instance name of the API.
static inline
TfToken
_GetNamespacedPropertyName(const TfToken instanceName, const TfToken propName)
{
    return UsdSchemaRegistry::MakeMultipleApplyNameInstance(propName, instanceName);
}

UsdAttribute
UsdContrivedTestReflectedMultipleAPI::GetTestAttrMultipleAttr() const
{
    return GetPrim().GetAttribute(
        _GetNamespacedPropertyName(
            GetName(),
            UsdContrivedTokens->test_MultipleApplyTemplate_TestAttrMultiple));
}

UsdAttribute
UsdContrivedTestReflectedMultipleAPI::CreateTestAttrMultipleAttr(VtValue const &defaultValue, bool writeSparsely) const
{
    return UsdSchemaBase::_CreateAttr(
                       _GetNamespacedPropertyName(
                            GetName(),
                           UsdContrivedTokens->test_MultipleApplyTemplate_TestAttrMultiple),
                       SdfValueTypeNames->Int,
                       /* custom = */ false,
                       SdfVariabilityVarying,
                       defaultValue,
                       writeSparsely);
}

UsdRelationship
UsdContrivedTestReflectedMultipleAPI::GetTestRelInternalMultipleRel() const
{
    return GetPrim().GetRelationship(
        _GetNamespacedPropertyName(
            GetName(),
            UsdContrivedTokens->test_MultipleApplyTemplate_TestRelInternalMultiple));
}

UsdRelationship
UsdContrivedTestReflectedMultipleAPI::CreateTestRelInternalMultipleRel() const
{
    return GetPrim().CreateRelationship(
                       _GetNamespacedPropertyName(
                           GetName(),
                           UsdContrivedTokens->test_MultipleApplyTemplate_TestRelInternalMultiple),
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
UsdContrivedTestReflectedMultipleAPI::GetSchemaAttributeNames(bool includeInherited)
{
    static TfTokenVector localNames = {
        UsdContrivedTokens->test_MultipleApplyTemplate_TestAttrMultiple,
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

/*static*/
TfTokenVector
UsdContrivedTestReflectedMultipleAPI::GetSchemaAttributeNames(
    bool includeInherited, const TfToken &instanceName)
{
    const TfTokenVector &attrNames = GetSchemaAttributeNames(includeInherited);
    if (instanceName.IsEmpty()) {
        return attrNames;
    }
    TfTokenVector result;
    result.reserve(attrNames.size());
    for (const TfToken &attrName : attrNames) {
        result.push_back(
            UsdSchemaRegistry::MakeMultipleApplyNameInstance(attrName, instanceName));
    }
    return result;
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
