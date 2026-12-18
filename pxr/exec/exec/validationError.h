//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXEC_EXEC_VALIDATION_ERROR_H
#define PXR_EXEC_EXEC_VALIDATION_ERROR_H

/// \file

#include "pxr/pxr.h"

PXR_NAMESPACE_OPEN_SCOPE

/// Types of errors reported by exec compilation.
///
/// Errors are reported by the TF_ERROR macro, for example:
/// \code
///     TF_ERROR(ExecValidationErrorType::DataDependencyCycle, "Message...");
/// \endcode
///
/// Clients can check if an Exec API reported an error by using a TfErrorMark.
///
enum class ExecValidationErrorType
{
    /// Exec compilation encountered a computation that depends on itself.
    DataDependencyCycle,

    /// An attribute's computed value is ambiguous due to its authored
    /// connections.
    ///
    /// If an attribute does not define an expression and it owns multiple valid
    /// connections, or if the attribute owns a single valid connection to a
    /// target with a different value type, then it is ambiguous how those
    /// connections should be used for the attribute's computed value. The
    /// computed value of an attribute with ambiguous connections is an empty
    /// value.
    ///
    /// A user can resolve the ambiguity by either defining an expression for
    /// that attribute, or by removing the connections that are causing the
    /// ambiguity.
    ///
    /// \note A _valid connection_ is one where the targeted object is valid,
    /// active, loaded, defined, and non-abstract.
    ///
    AmbiguousAttributeConnections,
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif