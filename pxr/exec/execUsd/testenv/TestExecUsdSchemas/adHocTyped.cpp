//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/exec/execUsd/testenv/TestExecUsdSchemas/adHocTyped.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/usd/typed.h"

#include "pxr/usd/sdf/types.h"
#include "pxr/usd/sdf/assetPath.h"

PXR_NAMESPACE_OPEN_SCOPE

// Register the schema with the TfType system.
TF_REGISTRY_FUNCTION(TfType)
{
    TfType::Define<TestExecUsdSchemasAdHocTyped,
        TfType::Bases< UsdTyped > >();
    
    // Register the usd prim typename as an alias under UsdSchemaBase. This
    // enables one to call
    // TfType::Find<UsdSchemaBase>().FindDerivedByName("TestAdHocTyped")
    // to find TfType<TestExecUsdSchemasAdHocTyped>, which is how IsA queries are
    // answered.
    TfType::AddAlias<UsdSchemaBase, TestExecUsdSchemasAdHocTyped>("TestAdHocTyped");
}

/* virtual */
TestExecUsdSchemasAdHocTyped::~TestExecUsdSchemasAdHocTyped()
{
}

/* static */
TestExecUsdSchemasAdHocTyped
TestExecUsdSchemasAdHocTyped::Get(const UsdStagePtr &stage, const SdfPath &path)
{
    if (!stage) {
        TF_CODING_ERROR("Invalid stage");
        return TestExecUsdSchemasAdHocTyped();
    }
    return TestExecUsdSchemasAdHocTyped(stage->GetPrimAtPath(path));
}

/* static */
TestExecUsdSchemasAdHocTyped
TestExecUsdSchemasAdHocTyped::Define(
    const UsdStagePtr &stage, const SdfPath &path)
{
    static TfToken usdPrimTypeName("TestAdHocTyped");
    if (!stage) {
        TF_CODING_ERROR("Invalid stage");
        return TestExecUsdSchemasAdHocTyped();
    }
    return TestExecUsdSchemasAdHocTyped(
        stage->DefinePrim(path, usdPrimTypeName));
}

/* virtual */
UsdSchemaKind TestExecUsdSchemasAdHocTyped::_GetSchemaKind() const
{
    return TestExecUsdSchemasAdHocTyped::schemaKind;
}

/* static */
const TfType &
TestExecUsdSchemasAdHocTyped::_GetStaticTfType()
{
    static TfType tfType = TfType::Find<TestExecUsdSchemasAdHocTyped>();
    return tfType;
}

/* static */
bool 
TestExecUsdSchemasAdHocTyped::_IsTypedSchema()
{
    static bool isTyped = _GetStaticTfType().IsA<UsdTyped>();
    return isTyped;
}

/* virtual */
const TfType &
TestExecUsdSchemasAdHocTyped::_GetTfType() const
{
    return _GetStaticTfType();
}

/*static*/
const TfTokenVector&
TestExecUsdSchemasAdHocTyped::GetSchemaAttributeNames(bool includeInherited)
{
    static TfTokenVector localNames;
    static TfTokenVector allNames =
        UsdTyped::GetSchemaAttributeNames(true);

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
