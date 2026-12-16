//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXEC_EXEC_USD_TESTENV_TEST_EXEC_USD_FIXTURE_H
#define PXR_EXEC_EXEC_USD_TESTENV_TEST_EXEC_USD_FIXTURE_H

#include "pxr/pxr.h"

#include "pxr/exec/execUsd/testenv/testExecUsd/request.h"

#include "pxr/exec/execUsd/cacheView.h"
#include "pxr/exec/execUsd/request.h"
#include "pxr/exec/execUsd/system.h"
#include "pxr/exec/execUsd/valueKey.h"

#include "pxr/exec/ef/time.h"
#include "pxr/exec/ef/timeInterval.h"
#include "pxr/exec/exec/builtinComputations.h"
#include "pxr/exec/exec/systemDiagnostics.h"
#include "pxr/usd/usd/attribute.h"
#include "pxr/usd/usd/common.h"
#include "pxr/usd/sdf/layer.h"
#include "pxr/usd/usd/stage.h"

#include <memory>
#include <optional>
#include <string>

PXR_NAMESPACE_OPEN_SCOPE

/// A common test fixure to facilitate unit tests that open a stage, compute
/// values on that stage, and check for invalidation of those computed values.
///
class TestExecUsdFixture
{
public:
    TestExecUsdFixture() = default;

    /// Initializes the stage from the contents of a new anonymous layer.
    TestExecUsdFixture(const std::string &layerContents) {
        OpenStageFromLayerContents(layerContents);
    }

    /// Gets the stage held by the fixture.
    UsdStage &GetStage() const;

    /// Gets the system held by the fixture.
    ExecUsdSystem &GetSystem() const;

    /// Initializes the stage from the contents of a new anonymous layer.
    void OpenStageFromLayerContents(const std::string &layerContents);

    /// Evaluates a single prim computation.
    VtValue Compute(
        const UsdPrim &providerPrim,
        const TfToken &computationName);

    /// Evaluates a single attribute computation.
    VtValue Compute(
        const UsdAttribute &providerAttribute,
        const TfToken &computationName);

    /// Evaluates an attribute's computed value.
    VtValue Compute(const UsdAttribute &providerAttribute) {
        return Compute(
            providerAttribute, ExecBuiltinComputations->computeValue);
    }

    /// Builds an exec request that records its own invalidation state.
    TestExecUsdRequest BuildRequest(std::vector<ExecUsdValueKey> &&valueKeys);

private:
    UsdStageRefPtr _stage;
    std::shared_ptr<ExecUsdSystem> _system;
};


inline UsdStage &
TestExecUsdFixture::GetStage() const
{
    TF_AXIOM(_stage);
    return *_stage;
}

inline ExecUsdSystem &
TestExecUsdFixture::GetSystem() const
{
    TF_AXIOM(_system);
    return *_system;
}

inline void
TestExecUsdFixture::OpenStageFromLayerContents(const std::string &layerContents)
{
    const SdfLayerRefPtr layer = SdfLayer::CreateAnonymous(".usda");
    layer->ImportFromString(layerContents);
    _stage = UsdStage::Open(layer, UsdStage::InitialLoadSet::LoadNone);
    TF_AXIOM(_stage);
    _system = std::make_shared<ExecUsdSystem>(_stage);
}

inline VtValue
TestExecUsdFixture::Compute(
    const UsdPrim &providerPrim,
    const TfToken &computationName)
{
    TF_AXIOM(_system);
    const ExecUsdRequest request = _system->BuildRequest({
        ExecUsdValueKey{providerPrim, computationName},
    });
    TF_AXIOM(request.IsValid());
    return _system->Compute(request).Get(0);
}

inline VtValue
TestExecUsdFixture::Compute(
    const UsdAttribute &providerAttribute,
    const TfToken &computationName)
{
    TF_AXIOM(_system);
    auto request = _system->BuildRequest({
        ExecUsdValueKey{providerAttribute, computationName},
    });
    TF_AXIOM(request.IsValid());
    return _system->Compute(request).Get(0);
}

inline TestExecUsdRequest
TestExecUsdFixture::BuildRequest(std::vector<ExecUsdValueKey> &&valueKeys)
{
    TF_AXIOM(_system);
    return TestExecUsdRequest(_system, std::move(valueKeys));
}

PXR_NAMESPACE_CLOSE_SCOPE

#endif