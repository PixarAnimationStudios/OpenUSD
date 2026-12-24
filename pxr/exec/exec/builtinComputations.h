//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXEC_EXEC_BUILTIN_COMPUTATIONS_H
#define PXR_EXEC_EXEC_BUILTIN_COMPUTATIONS_H

#include "pxr/pxr.h"

#include "pxr/exec/exec/api.h"

#include "pxr/base/tf/staticData.h"
#include "pxr/base/tf/token.h"

PXR_NAMESPACE_OPEN_SCOPE

class Exec_BuiltinComputationRegistry;

/// Tokens representing the built-in computations available on various provider
/// types.
///
/// \defgroup group_Exec_Builtin_Computations Builtin Exec Computations
///
/// These tokens can all be used in [input
/// registrations](#group_Exec_InputRegistrations) to request input values for
/// plugin computations. They can also be passed to compute APIs to request
/// computed values.
///
/// These computation tokens are publicly accessible by dereferencing the
/// `ExecBuiltinComputationTokens` static data.
///
class Exec_BuiltinComputationTokens
{
public:
    EXEC_API
    Exec_BuiltinComputationTokens();

    /// \defgroup group_Mf_ExecBuiltinComputations_Stage Stage Computations
    /// 
    /// Builtin computations for computing information about the provider's
    /// stage.
    /// 
    /// \ingroup group_Exec_Builtin_Computations
    /// @{

    /// Computes the current time on the stage.
    ///
    /// \returns an EfTime value.
    ///
    /// \note
    /// The computation provider must be the stage.
    ///
    /// # Example
    /// 
    /// ```{.cpp}
    /// self.PrimComputation(_tokens->myComputation)
    ///     .Callback<EfTime>(&_MyCallback)
    ///     .Inputs(
    ///         Stage()
    ///             .Computation<EfTime>(ExecBuiltinComputations->computeTime)
    ///     );
    /// ```
    ///
    /// \hideinitializer
    const TfToken computeTime;

    /// @} // Stage computations


    /// \defgroup group_Exec_Attribute_Comptuations Attribute Computations
    /// 
    /// Builtin computations for computing information about attributes.
    /// 
    /// \ingroup group_Exec_Builtin_Computations
    /// @{

    /// Computes the provider attribute's value. 
    ///
    /// The computed value of an attribute is produced as follows:
    ///
    ///     1. If an 
    ///        [attribute expression](#ExecComputationBuilder::AttributeExpression), 
    ///        is registered, it provides the attribute's computed value.
    ///     2. Otherwise, if the provider owns exactly one connection that
    ///        targets another valid attribute of the same type (i.e. the target
    ///        attribute is active, loaded, defined, and non-abstract), then the
    ///        provider's computed value is that of the targeted attribute.
    ///     3. Otherwise, if the provider owns any valid connections, then the
    ///        semantics of those connections is ambiguous, and the provider's
    ///        computed value is empty.
    ///     4. Otherwise, the computed value is the resolved value of the 
    ///        provider. 
    /// 
    /// \returns a value whose type is the provider attribute's scalar value
    /// type. If the attribute has registered an
    /// [attribute expression](#ExecComputationBuilder::AttributeExpression),
    /// this may produce a value of any type.
    ///
    /// \note
    /// The computation provider must be an attribute.
    ///
    /// \note 
    /// When considering attribute connections, invalid connections (those that
    /// target inactive, unloaded, undefined, or abstract objects) are ignored.
    /// For example, if attribute `a` owns 2 connections: one to attribute `b`
    /// of the same type, and another to attribute `c` which does not exist,
    /// then `a` has exactly one connection to a valid attribute, and its
    /// computed value is that of `b`.
    ///
    /// # Example
    /// 
    /// ```{.cpp}
    /// self.PrimComputation(_tokens->myComputation)
    ///     .Callback<double>(&_MyCallback)
    ///     .Inputs(
    ///         // Explicitly request `computeValue` for an attribute.
    ///         Attribute(_tokens->myAttribute)
    ///             .Computation<double>(ExecBuiltinComputations->computeValue),
    ///
    ///         // Alternatively, use the `AttributeValue` alias.
    ///         AttributeValue<double>(_tokens->myAttribute)
    ///     );
    /// ```
    ///
    /// \hideinitializer
    const TfToken computeValue;

    /// Computes the provider attribute's resolved value as authored in scene
    /// description.
    ///
    /// This computation always produces the resolved value of an attribute,
    /// even if an attribute has registered an
    /// [attribute expression](#ExecComputationBuilder::AttributeExpression).
    ///
    /// \returns a value whose type is the provider attribute's scalar value
    /// type.
    ///
    /// # Example
    ///
    /// ```{.cpp}
    /// self.PrimComputation(_tokens->myComputation)
    ///     .Callback<double>(&_MyCallback)
    ///     .Inputs(
    ///         Attribute(_tokens->myAttribute)
    ///             .Computation(ExecBuiltinComputations->computeResolvedValue)
    ///     );
    /// ```
    ///
    /// \hideinitializer
    const TfToken computeResolvedValue;

    /// Computes the provider's scene path.
    ///
    /// \returns the path of the provider object, as an SdfPath.
    ///
    /// # Example
    ///
    /// ```{.cpp}
    /// self.PrimComputation(_tokens->pathAsString)
    ///     .Callback<std::string>(+[](const VdfContext &ctx) {
    ///         return ctx.GetInputValue<SdfPath>(
    ///             ExecBuiltinComputations->computePath).GetString();
    ///     })
    ///     .Inputs(
    ///         Computation(ExecBuiltinComputations->computePath)
    ///     );
    /// ```
    ///
    /// \hideinitializer
    const TfToken computePath;

    /// @} // Attribute computations

private:
    Exec_BuiltinComputationTokens(Exec_BuiltinComputationRegistry &registry);
};

// Used to publicly access builtin computation tokens.
EXEC_API
extern TfStaticData<Exec_BuiltinComputationTokens> ExecBuiltinComputations;

PXR_NAMESPACE_CLOSE_SCOPE

#endif
