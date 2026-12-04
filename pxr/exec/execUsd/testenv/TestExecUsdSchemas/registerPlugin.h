//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXEC_EXEC_USD_TESTENV_TEST_EXEC_USD_SCHEMAS_REGISTER_PLUGIN_H
#define PXR_EXEC_EXEC_USD_TESTENV_TEST_EXEC_USD_SCHEMAS_REGISTER_PLUGIN_H

/// \file

#include "pxr/pxr.h"

#include "pxr/base/arch/systemInfo.h"
#include "pxr/base/plug/plugin.h"
#include "pxr/base/plug/registry.h"
#include "pxr/base/tf/diagnosticLite.h"
#include "pxr/base/tf/stringUtils.h"

#include <string>

PXR_NAMESPACE_OPEN_SCOPE

/// Registers the TestExecUsdSchemas plugin from a unit-test.
///
/// This function is intentionally implemented as header-only, so that a
/// unit-test can call this function without linking to the plugin at build
/// time.
///
inline void
TestExecUsdSchemasRegisterPlugin()
{
    // We assume the build system will install it to the ExecUsdPlugins
    // subdirectory in the same location as this test.
    const std::string pluginPath =
        TfStringCatPaths(
            TfGetPathName(ArchGetExecutablePath()),
            "ExecUsdPlugins/lib/TestExecUsdSchemas*/Resources/plugInfo.json");

    const PlugPluginPtrVector plugins =
        PlugRegistry::GetInstance().RegisterPlugins(pluginPath);
    
    TF_AXIOM(plugins.size() == 1);
    TF_AXIOM(plugins[0]->GetName() == "TestExecUsdSchemas");
}

PXR_NAMESPACE_CLOSE_SCOPE

#endif