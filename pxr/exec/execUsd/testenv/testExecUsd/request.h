//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXEC_EXEC_USD_TESTENV_TEST_EXEC_USD_REQUEST_H
#define PXR_EXEC_EXEC_USD_TESTENV_TEST_EXEC_USD_REQUEST_H

#include "pxr/pxr.h"

#include "pxr/exec/execUsd/system.h"
#include "pxr/exec/execUsd/request.h"
#include "pxr/exec/execUsd/cacheView.h"

#include "pxr/exec/ef/timeInterval.h"

#include <memory>
#include <optional>
#include <vector>
#include <utility>

PXR_NAMESPACE_OPEN_SCOPE

/// A wrapper around an ExecUsdRequest that tracks the invalidation state of its
/// value key indices.
///
class TestExecUsdRequest
{
public:
    /// Builds an exec request in \p system for the provided \p valueKeys.
    ///
    /// \p system must be non-null.
    ///
    /// The request is set to update the `invalidIndices` and `invalidInterval`
    /// members in its invalidation callbacks.
    ///
    TestExecUsdRequest(
        std::shared_ptr<ExecUsdSystem> system, 
        std::vector<ExecUsdValueKey> &&valueKeys);

    bool IsValid() const {
        return _request->IsValid();
    }

    ExecUsdCacheView Compute() const {
        return _system->Compute(*_request);
    }

    /// Resets all invalidation state.
    void ClearInvalidation();

public:
    // These members are modified by the invalidation callbacks.

    ExecRequestIndexSet invalidIndices;
    EfTimeInterval invalidInterval;

private:
    std::shared_ptr<ExecUsdSystem> _system;
    std::optional<ExecUsdRequest> _request;
};


inline
TestExecUsdRequest::TestExecUsdRequest(
    std::shared_ptr<ExecUsdSystem> system, 
    std::vector<ExecUsdValueKey> &&valueKeys)
{
    // Other methods do not have to re-check nullness of _system or _request,
    // because the system is guaranteed non-null by the constructor.
    TF_AXIOM(system);

    _system = std::move(system);
    _request = _system->BuildRequest(
        std::move(valueKeys),
        [this](
            const ExecRequestIndexSet &invalidIndices_,
            const EfTimeInterval &invalidInterval_) {
            invalidIndices.insert(
                invalidIndices_.begin(), invalidIndices_.end());
            invalidInterval |= invalidInterval_;
        },
        [this](const ExecRequestIndexSet &invalidIndices_) {
            invalidIndices.insert(
                invalidIndices_.begin(), invalidIndices_.end());
        });
}

inline void
TestExecUsdRequest::ClearInvalidation()
{
    invalidIndices.clear();
    invalidInterval.Clear();
}

PXR_NAMESPACE_CLOSE_SCOPE

#endif