//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXEC_EXEC_PRIVATE_BUILTIN_COMPUTATIONS_H
#define PXR_EXEC_EXEC_PRIVATE_BUILTIN_COMPUTATIONS_H

#include "pxr/pxr.h"

#include "pxr/exec/exec/api.h"

#include "pxr/base/tf/staticData.h"
#include "pxr/base/tf/token.h"

#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

class Exec_BuiltinComputationRegistry;

/// Tokens representing built-in computations that are used internally by the
/// execution system.
///
class Exec_PrivateBuiltinComputationTokens
{
public:
    EXEC_API
    Exec_PrivateBuiltinComputationTokens();

    // Computes a constant value.
    //
    // The computation provider must be the stage.
    //
    const TfToken computeConstant;

    // Computes a given metadatum on the computation provider.
    //
    // NOTE: The computation provider can be any type of scene object *except*
    // the pseudo-root (which represents the stage).
    // 
    const TfToken computeMetadata;

    // Clients register an attribute computation by this name when they define
    // an attribute expression.
    //
    // While this computation can be defined by clients via the
    // `.AttributeExpression` builder, inputs are not allowed to pull on this
    // computation directly. Instead, clients pull on `computeValue`, which
    // may be an alias for this computation if it has been defined for the
    // attribute. 
    //
    const TfToken computeExpression;

    // Computes the value received across a single connection that is owned by 
    // the provider attribute and targets another attribute of the same type  
    // that is valid, i.e. it is active, loaded, defined, and non-abstract (see 
    // EsfAttribute::IsValid()).
    //
    // By design, this computation should only be used to compute dataflow
    // across a single valid connection. It should not be invoked on provider
    // attributes with multiple valid connections.
    //
    const TfToken computeConnectedValue;

    // Computes an empty value of the provider attribute's type.
    // 
    // This is the definition of computeValue for attributes whose connections
    // are ambiguous: more than one connection targets a valid object, or the
    // sole valid target is not an attribute of the same type.
    //
    const TfToken computeAmbiguousConnectedValue;

private:
    Exec_PrivateBuiltinComputationTokens(
        Exec_BuiltinComputationRegistry &registry);
};

// Used to publicly access builtin computation tokens.
EXEC_API
extern TfStaticData<Exec_PrivateBuiltinComputationTokens>
Exec_PrivateBuiltinComputations;

PXR_NAMESPACE_CLOSE_SCOPE

#endif
