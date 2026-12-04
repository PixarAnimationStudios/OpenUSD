//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef TESTEXECUSDSCHEMAS_TOKENS_H
#define TESTEXECUSDSCHEMAS_TOKENS_H

/// \file TestExecUsdSchemas/tokens.h

// XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX
// 
// This is an automatically generated file (by usdGenSchema.py).
// Do not hand-edit!
// 
// XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX

#include "pxr/pxr.h"
#include "pxr/exec/execUsd/testenv/TestExecUsdSchemas/api.h"
#include "pxr/base/tf/staticData.h"
#include "pxr/base/tf/token.h"
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE


/// \class TestExecUsdSchemasTokensType
///
/// \link TestExecUsdSchemasTokens \endlink provides static, efficient
/// \link TfToken TfTokens\endlink for use in all public USD API.
///
/// These tokens are auto-generated from the module's schema, representing
/// property names, for when you need to fetch an attribute or relationship
/// directly by name, e.g. UsdPrim::GetAttribute(), in the most efficient
/// manner, and allow the compiler to verify that you spelled the name
/// correctly.
///
/// TestExecUsdSchemasTokens also contains all of the \em allowedTokens values
/// declared for schema builtin attributes of 'token' scene description type.
/// Use TestExecUsdSchemasTokens like so:
///
/// \code
///     gprim.GetMyTokenValuedAttr().Set(TestExecUsdSchemasTokens->TestAdHocAPI);
/// \endcode
struct TestExecUsdSchemasTokensType {
    TESTEXECUSDSCHEMAS_API TestExecUsdSchemasTokensType();
    /// \brief "TestAdHocAPI"
    /// 
    /// Schema identifier and family for TestExecUsdSchemasAdHocAPI
    const TfToken TestAdHocAPI;
    /// \brief "TestAdHocTyped"
    /// 
    /// Schema identifier and family for TestExecUsdSchemasAdHocTyped
    const TfToken TestAdHocTyped;
    /// A vector of all of the tokens listed above.
    const std::vector<TfToken> allTokens;
};

/// \var TestExecUsdSchemasTokens
///
/// A global variable with static, efficient \link TfToken TfTokens\endlink
/// for use in all public USD API.  \sa TestExecUsdSchemasTokensType
extern TESTEXECUSDSCHEMAS_API TfStaticData<TestExecUsdSchemasTokensType> TestExecUsdSchemasTokens;

PXR_NAMESPACE_CLOSE_SCOPE

#endif
