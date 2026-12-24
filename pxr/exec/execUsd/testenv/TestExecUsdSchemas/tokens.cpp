//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/exec/execUsd/testenv/TestExecUsdSchemas/tokens.h"

PXR_NAMESPACE_OPEN_SCOPE

TestExecUsdSchemasTokensType::TestExecUsdSchemasTokensType() :
    TestAdHocAPI("TestAdHocAPI", TfToken::Immortal),
    TestAdHocTyped("TestAdHocTyped", TfToken::Immortal),
    allTokens({
        TestAdHocAPI,
        TestAdHocTyped
    })
{
}

TfStaticData<TestExecUsdSchemasTokensType> TestExecUsdSchemasTokens;

PXR_NAMESPACE_CLOSE_SCOPE
