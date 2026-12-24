//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usd/usdShade/coordSysAPI.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/usd/typed.h"

#include "pxr/usd/sdf/types.h"
#include "pxr/usd/sdf/assetPath.h"

PXR_NAMESPACE_OPEN_SCOPE

// Register the schema with the TfType system.
TF_REGISTRY_FUNCTION(TfType)
{
    TfType::Define<UsdShadeCoordSysAPI,
        TfType::Bases< UsdAPISchemaBase > >();
    
}

/* virtual */
UsdShadeCoordSysAPI::~UsdShadeCoordSysAPI()
{
}

/* static */
UsdShadeCoordSysAPI
UsdShadeCoordSysAPI::Get(const UsdStagePtr &stage, const SdfPath &path)
{
    if (!stage) {
        TF_CODING_ERROR("Invalid stage");
        return UsdShadeCoordSysAPI();
    }
    TfToken name;
    if (!IsCoordSysAPIPath(path, &name)) {
        TF_CODING_ERROR("Invalid coordSys path <%s>.", path.GetText());
        return UsdShadeCoordSysAPI();
    }
    return UsdShadeCoordSysAPI(stage->GetPrimAtPath(path.GetPrimPath()), name);
}

UsdShadeCoordSysAPI
UsdShadeCoordSysAPI::Get(const UsdPrim &prim, const TfToken &name)
{
    return UsdShadeCoordSysAPI(prim, name);
}

/* static */
std::vector<UsdShadeCoordSysAPI>
UsdShadeCoordSysAPI::GetAll(const UsdPrim &prim)
{
    std::vector<UsdShadeCoordSysAPI> schemas;
    
    for (const auto &schemaName :
         UsdAPISchemaBase::_GetMultipleApplyInstanceNames(prim, _GetStaticTfType())) {
        schemas.emplace_back(prim, schemaName);
    }

    return schemas;
}


/* static */
bool 
UsdShadeCoordSysAPI::IsSchemaPropertyBaseName(const TfToken &baseName)
{
    static TfTokenVector attrsAndRels = {
        UsdSchemaRegistry::GetMultipleApplyNameTemplateBaseName(
            UsdShadeTokens->coordSys_MultipleApplyTemplate_Binding),
    };

    return find(attrsAndRels.begin(), attrsAndRels.end(), baseName)
            != attrsAndRels.end();
}

/* static */
bool
UsdShadeCoordSysAPI::IsCoordSysAPIPath(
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
        && tokens[0] == UsdShadeTokens->coordSys) {
        *name = TfToken(propertyName.substr(
           UsdShadeTokens->coordSys.GetString().size() + 1));
        return true;
    }

    return false;
}

/* virtual */
UsdSchemaKind UsdShadeCoordSysAPI::_GetSchemaKind() const
{
    return UsdShadeCoordSysAPI::schemaKind;
}

/* static */
bool
UsdShadeCoordSysAPI::CanApply(
    const UsdPrim &prim, const TfToken &name, std::string *whyNot)
{
    return prim.CanApplyAPI<UsdShadeCoordSysAPI>(name, whyNot);
}

/* static */
UsdShadeCoordSysAPI
UsdShadeCoordSysAPI::Apply(const UsdPrim &prim, const TfToken &name)
{
    if (prim.ApplyAPI<UsdShadeCoordSysAPI>(name)) {
        return UsdShadeCoordSysAPI(prim, name);
    }
    return UsdShadeCoordSysAPI();
}

/* static */
const TfType &
UsdShadeCoordSysAPI::_GetStaticTfType()
{
    static TfType tfType = TfType::Find<UsdShadeCoordSysAPI>();
    return tfType;
}

/* static */
bool 
UsdShadeCoordSysAPI::_IsTypedSchema()
{
    static bool isTyped = _GetStaticTfType().IsA<UsdTyped>();
    return isTyped;
}

/* virtual */
const TfType &
UsdShadeCoordSysAPI::_GetTfType() const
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

UsdRelationship
UsdShadeCoordSysAPI::GetBindingRel() const
{
    return GetPrim().GetRelationship(
        _GetNamespacedPropertyName(
            GetName(),
            UsdShadeTokens->coordSys_MultipleApplyTemplate_Binding));
}

UsdRelationship
UsdShadeCoordSysAPI::CreateBindingRel() const
{
    return GetPrim().CreateRelationship(
                       _GetNamespacedPropertyName(
                           GetName(),
                           UsdShadeTokens->coordSys_MultipleApplyTemplate_Binding),
                       /* custom = */ false);
}

/*static*/
const TfTokenVector&
UsdShadeCoordSysAPI::GetSchemaAttributeNames(bool includeInherited)
{
    static TfTokenVector localNames;
    static TfTokenVector allNames =
        UsdAPISchemaBase::GetSchemaAttributeNames(true);

    if (includeInherited)
        return allNames;
    else
        return localNames;
}

/*static*/
TfTokenVector
UsdShadeCoordSysAPI::GetSchemaAttributeNames(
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

PXR_NAMESPACE_OPEN_SCOPE

/* static */
void
UsdShadeCoordSysAPI::_GetBindingsForPrim(const UsdPrim &prim,
        std::vector<Binding> &result, bool checkExistingBindings)
{
    if (!prim.HasAPI<UsdShadeCoordSysAPI>()) {
        return;
    }

    SdfPathVector targets;
    // only get binding relationship with specific instances applied on the
    // prim.
    for (const TfToken &schemaName : 
            UsdAPISchemaBase::_GetMultipleApplyInstanceNames(prim, 
                _GetStaticTfType())) {
        const TfToken &relName = _GetNamespacedPropertyName(schemaName,
                UsdShadeTokens->coordSys_MultipleApplyTemplate_Binding);

        if (UsdRelationship rel = prim.GetRelationship(relName)) {
            bool nameIsAlreadyBound = false;
            if (checkExistingBindings) {
                for (Binding const& existing : result) {
                    if (existing.name == 
                            UsdShadeCoordSysAPI::GetBindingBaseName(
                                rel.GetName())) {
                        nameIsAlreadyBound = true;
                        break;
                    }
                }
            }
            if (!checkExistingBindings || !nameIsAlreadyBound) {
                targets.clear();
                if (rel.GetForwardedTargets(&targets) && !targets.empty()) {
                    Binding b = {UsdShadeCoordSysAPI::GetBindingBaseName(
                            rel.GetName()), rel.GetPath(),
                        targets.front()};
                    result.push_back(b);
                }
            }
        }
    }
}

/* static */
std::vector<UsdShadeCoordSysAPI::Binding>
UsdShadeCoordSysAPI::GetLocalBindingsForPrim(const UsdPrim &prim)
{
    std::vector<Binding> result;

    _GetBindingsForPrim(prim, result, false);

    return result;
}

UsdShadeCoordSysAPI::Binding
UsdShadeCoordSysAPI::GetLocalBinding() const
{
    Binding result;
    SdfPathVector targets;
    const UsdRelationship &rel = GetBindingRel();
    if (rel) {
        if (rel.GetForwardedTargets(&targets) && !targets.empty()) {
            result = {UsdShadeCoordSysAPI::GetBindingBaseName(rel.GetName()), 
                rel.GetPath(), targets.front()};
        }
    }
    return result;
}

/* static */
std::vector<UsdShadeCoordSysAPI::Binding> 
UsdShadeCoordSysAPI::FindBindingsWithInheritanceForPrim(const UsdPrim &prim)
{
    std::vector<Binding> result;
    
    for (UsdPrim p = prim; p; p = p.GetParent()) {
        _GetBindingsForPrim(p, result, true);
    }
    
    return result;
}

UsdShadeCoordSysAPI::Binding
UsdShadeCoordSysAPI::FindBindingWithInheritance() const
{
    SdfPathVector targets;
    UsdShadeCoordSysAPI::Binding binding;
    const TfToken &relName = _GetNamespacedPropertyName(GetName(),
            UsdShadeTokens->coordSys_MultipleApplyTemplate_Binding);

    for (UsdPrim p = GetPrim(); p; p = p.GetParent()) {
        if (!p.HasAPI<UsdShadeCoordSysAPI>(GetName())) {
            continue;
        }
        
        if (UsdRelationship rel = p.GetRelationship(relName)) {
            if (rel.GetForwardedTargets(&targets) && !targets.empty()) {
                binding = {UsdShadeCoordSysAPI::GetBindingBaseName(
                        rel.GetName()), rel.GetPath(),
                    targets.front()};
                break;
            }
        }
    }

    return binding;
}

/* static */
bool
UsdShadeCoordSysAPI::HasLocalBindingsForPrim(const UsdPrim &prim)
{
    return prim.HasAPI<UsdShadeCoordSysAPI>();
}

bool
UsdShadeCoordSysAPI::Bind(const SdfPath &path) const
{
    UsdRelationship rel = CreateBindingRel();
    if (rel) {
        return rel.SetTargets(SdfPathVector(1, path));
    }
    return false;
}

bool
UsdShadeCoordSysAPI::ClearBinding(bool removeSpec) const
{
    UsdRelationship rel = GetBindingRel();
    if (rel) {
        return rel.ClearTargets(removeSpec);
    }
    return false;
}

bool
UsdShadeCoordSysAPI::BlockBinding() const
{
    UsdRelationship rel = CreateBindingRel();
    if (rel) {
        return rel.SetTargets({});
    }
    return false;
}

/* static */
bool
UsdShadeCoordSysAPI::CanContainPropertyName(const TfToken &name)
{
    return TfStringStartsWith(name, UsdShadeTokens->coordSys);
}

/* static */
TfToken
UsdShadeCoordSysAPI::GetBindingBaseName(const TfToken &bindingName)
{
    return TfToken(
            SdfPath::StripPrefixNamespace(
                bindingName, UsdShadeTokens->coordSys).first);
}

TfToken
UsdShadeCoordSysAPI::GetBindingBaseName() const
{
    const TfToken &relName = _GetNamespacedPropertyName(GetName(),
            UsdShadeTokens->coordSys_MultipleApplyTemplate_Binding);
    return UsdShadeCoordSysAPI::GetBindingBaseName(relName);
}

PXR_NAMESPACE_CLOSE_SCOPE
