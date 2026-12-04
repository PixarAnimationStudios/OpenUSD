//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/exec/execUsd/testenv/TestExecUsdSchemas/adHocAPI.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/usd/typed.h"

#include "pxr/usd/sdf/types.h"
#include "pxr/usd/sdf/assetPath.h"

PXR_NAMESPACE_OPEN_SCOPE

// Register the schema with the TfType system.
TF_REGISTRY_FUNCTION(TfType)
{
    TfType::Define<TestExecUsdSchemasAdHocAPI,
        TfType::Bases< UsdAPISchemaBase > >();
    
}

/* virtual */
TestExecUsdSchemasAdHocAPI::~TestExecUsdSchemasAdHocAPI()
{
}

/* static */
TestExecUsdSchemasAdHocAPI
TestExecUsdSchemasAdHocAPI::Get(const UsdStagePtr &stage, const SdfPath &path)
{
    if (!stage) {
        TF_CODING_ERROR("Invalid stage");
        return TestExecUsdSchemasAdHocAPI();
    }
    return TestExecUsdSchemasAdHocAPI(stage->GetPrimAtPath(path));
}


/* virtual */
UsdSchemaKind TestExecUsdSchemasAdHocAPI::_GetSchemaKind() const
{
    return TestExecUsdSchemasAdHocAPI::schemaKind;
}

/* static */
bool
TestExecUsdSchemasAdHocAPI::CanApply(
    const UsdPrim &prim, std::string *whyNot)
{
    return prim.CanApplyAPI<TestExecUsdSchemasAdHocAPI>(whyNot);
}

/* static */
TestExecUsdSchemasAdHocAPI
TestExecUsdSchemasAdHocAPI::Apply(const UsdPrim &prim)
{
    if (prim.ApplyAPI<TestExecUsdSchemasAdHocAPI>()) {
        return TestExecUsdSchemasAdHocAPI(prim);
    }
    return TestExecUsdSchemasAdHocAPI();
}

/* static */
const TfType &
TestExecUsdSchemasAdHocAPI::_GetStaticTfType()
{
    static TfType tfType = TfType::Find<TestExecUsdSchemasAdHocAPI>();
    return tfType;
}

/* static */
bool 
TestExecUsdSchemasAdHocAPI::_IsTypedSchema()
{
    static bool isTyped = _GetStaticTfType().IsA<UsdTyped>();
    return isTyped;
}

/* virtual */
const TfType &
TestExecUsdSchemasAdHocAPI::_GetTfType() const
{
    return _GetStaticTfType();
}

/*static*/
const TfTokenVector&
TestExecUsdSchemasAdHocAPI::GetSchemaAttributeNames(bool includeInherited)
{
    static TfTokenVector localNames;
    static TfTokenVector allNames =
        UsdAPISchemaBase::GetSchemaAttributeNames(true);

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
