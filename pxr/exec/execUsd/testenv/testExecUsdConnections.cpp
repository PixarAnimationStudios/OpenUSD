//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/pxr.h"

#include "pxr/exec/execUsd/testenv/testExecUsd/fixture.h"
#include "pxr/exec/execUsd/testenv/testExecUsd/request.h"
#include "pxr/exec/execUsd/testenv/TestExecUsdSchemas/adHocTyped.h"
#include "pxr/exec/execUsd/testenv/TestExecUsdSchemas/registerPlugin.h"

#include "pxr/exec/execUsd/cacheView.h"
#include "pxr/exec/execUsd/request.h"
#include "pxr/exec/execUsd/system.h"
#include "pxr/exec/execUsd/valueKey.h"

#include "pxr/base/tf/diagnosticLite.h"
#include "pxr/base/tf/diagnosticTrap.h"
#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/pathUtils.h"
#include "pxr/base/tf/staticTokens.h"
#include "pxr/base/tf/token.h"
#include "pxr/exec/exec/builtinComputations.h"
#include "pxr/exec/exec/registerSchema.h"
#include "pxr/exec/exec/validationError.h"
#include "pxr/exec/vdf/context.h"
#include "pxr/exec/vdf/readIterator.h"
#include "pxr/exec/vdf/readIteratorRange.h"
#include "pxr/usd/sdf/layer.h"
#include "pxr/usd/sdf/types.h"
#include "pxr/usd/usd/attribute.h"
#include "pxr/usd/usd/prim.h"
#include "pxr/usd/usd/stage.h"

#include <iostream>
#include <numeric>
#include <string>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

#define ASSERT_EQ(expr, expected)                                              \
    [&] {                                                                      \
        std::cout << std::flush;                                               \
        std::cerr << std::flush;                                               \
        auto&& expr_ = expr;                                                   \
        if (expr_ != expected) {                                               \
            TF_FATAL_ERROR(                                                    \
                "Expected " TF_PP_STRINGIZE(expr) " == '%s'; got '%s'",        \
                TfStringify(expected).c_str(),                                 \
                TfStringify(expr_).c_str());                                   \
        }                                                                      \
    }()

TF_DEFINE_PRIVATE_TOKENS(
    _tokens,

    (attr)
    (attrWithBuiltinExpression)
    (emptyAttr)
    (computeViaIncomingConnections)
    (computeConnectedConstants)
    (computeConstant)
);

EXEC_REGISTER_COMPUTATIONS_FOR_SCHEMA(TestExecUsdSchemasAdHocTyped)
{
    // A prim computation that computes the values of the string-valued
    // attributes that target the prim with attribute connections.
    self.PrimComputation(
        _tokens->computeViaIncomingConnections)
        .Callback(+[](const VdfContext &ctx) -> std::string {
            std::string result;
            for (VdfReadIterator<std::string> it(
                     ctx, ExecBuiltinComputations->computeResolvedValue);
                 !it.IsAtEnd(); ++it) {
                if (!result.empty()) {
                    result += " ";
                }
                result += "'" + *it + "'";
            }
            return result.empty() ? "(no value)" : result;
        })
        .Inputs(
            IncomingConnections<std::string>(
                ExecBuiltinComputations->computeResolvedValue)
        );

    // An attribute computation that always returns the constant value 1.
    self.AttributeComputation(_tokens->attr, _tokens->computeConstant)
        .Callback(+[](const VdfContext &) { return 1; });

    // An attribute computation that sums computeConstant on all targeted
    // objects.
    self.AttributeComputation(_tokens->attr, _tokens->computeConnectedConstants)
        .Callback(+[](const VdfContext &ctx) -> int {
            const VdfReadIteratorRange<int> range(
                ctx, _tokens->computeConstant);
            return std::accumulate(range.begin(), range.end(), 0);
        })
        .Inputs(
            Connections<int>(_tokens->computeConstant)
        );

    // 'emptyAttr' has a builtin expression that always yields an empty value.
    self.AttributeExpression(_tokens->emptyAttr)
        .Callback<std::string>([](const VdfContext &ctx) -> void {
            ctx.SetEmptyOutput();
        });

    // 'attrWithBuiltinExpression' has an expression that returns a constant
    // value.
    self.AttributeExpression(_tokens->attrWithBuiltinExpression)
        .Callback(+[](const VdfContext &ctx) -> std::string {
            return "built-in expression";
        });
}

// If an attribute does not have an expression, then its computed value depends
// on the number of *valid* connections owned by that attribute. A connection is
// *invalid* and not counted among the number of valid connections if any of the
// following are true:
//
//   1. The target does not exist.
//   2. The target is inactive.
//   3. The target is abstract.
//   4. The target undefined.
//   5. The target is unloaded.

// When an attribute's only connection targets a non-existent object, then the
// connection is invalid and ignored, and the attribute's computed value is its
// authored value, since it owns no valid connections.
//
static void
TestInvalidConnectionToNonExistentTargetIsIgnored()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "authored value"
            string attr.connect = </NonExistentPrim.target>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    ASSERT_EQ(fixture.Compute(attr), "authored value");
}

// When an attribute's only connection targets an inactive object, then the
// connection is invalid and ignored, and the attribute's computed value is its
// authored value, since it owns no valid connections.
//
static void
TestInvalidConnectionToInactiveTargetIsIgnored()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "InactivePrim" (active = false) {}
        def "Prim" {
            string attr = "authored value"
            string attr.connect = </InactivePrim>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    ASSERT_EQ(fixture.Compute(attr), "authored value");
}

// When an attribute's only connection targets an abstract object, then the
// connection is invalid and ignored, and the attribute's computed value is its
// authored value, since it owns no valid connections.
//
static void
TestInvalidConnectionToAbstractTargetIsIgnored()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        class "AbstractPrim" {}
        def "Prim" {
            string attr = "authored value"
            string attr.connect = </AbstractPrim>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    ASSERT_EQ(fixture.Compute(attr), "authored value");
}

// When an attribute's only connection targets an undefined object, then the
// connection is invalid and ignored, and the attribute's computed value is its
// authored value, since it owns no valid connections.
//
static void
TestInvalidConnectionToUndefinedTargetIsIgnored()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        over "UndefinedPrim" {}
        def "Prim" {
            string attr = "authored value"
            string attr.connect = </UndefinedPrim>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    ASSERT_EQ(fixture.Compute(attr), "authored value");
}

// When an attribute's only connection targets an unloaded object, then the
// connection is invalid and ignored, and the attribute's computed value is its
// authored value, since it owns no valid connections.
//
static void
TestInvalidConnectionToUnloadedTargetIsIgnored()
{
    // Define another layer to be loaded by a payload.
    const SdfLayerRefPtr payloadLayer = SdfLayer::CreateAnonymous(".usda");
    payloadLayer->ImportFromString(R"usd(#usda 1.0
            def "PayloadPrim" {}
        )usd");

    // The stage references the payload without loading it.
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "UnloadedPrim" (
            payload = @)usd" + payloadLayer->GetIdentifier() +
            R"usd(@</PayloadPrim> ) {
        }
        def "Prim" {
            string attr = "authored value"
            string attr.connect = </UnloadedPrim>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    ASSERT_EQ(fixture.Compute(attr), "authored value");
}

// An attribute with a built-in expression always computes its value from that
// expression, even if the attribute has a valid connection to another attribute
// of the same type.
//
static void
TestBuiltinExpressionStrongerThanConnection()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def TestAdHocTyped "Prim" {
            string attrWithBuiltinExpression = "authored value"
            string target = "target"

            string attrWithBuiltinExpression.connect = </Prim.target>
        }
        )usd");
    
    const UsdAttribute attr = fixture.GetStage().GetAttributeAtPath(
        SdfPath("/Prim.attrWithBuiltinExpression"));
    const VtValue value = fixture.Compute(attr);
    TF_AXIOM(value.IsHolding<std::string>());
    ASSERT_EQ(value.Get<std::string>(), "built-in expression");
}

// When an attribute's computed value comes from a built-in expression that does
// not consume the attribute's connections, then the computed value is NOT
// invalidated when the attribute's connections change.
//
static void
TestBuiltinExpressionNotInvalidatedByConnections()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def TestAdHocTyped "Prim" {
            string attrWithBuiltinExpression = "authored value"
            string target = "target"
        }
        )usd");

    const UsdAttribute attr = fixture.GetStage().GetAttributeAtPath(
        SdfPath("/Prim.attrWithBuiltinExpression"));
    TestExecUsdRequest request = fixture.BuildRequest({ExecUsdValueKey{attr}});
    const ExecUsdCacheView cacheView = request.Compute();
    const VtValue value = cacheView.Get(0);
    TF_AXIOM(value.IsHolding<std::string>());
    ASSERT_EQ(value.Get<std::string>(), "built-in expression");

    attr.AddConnection(SdfPath("/Prim.target"));
    TF_AXIOM(request.invalidIndices.empty());
}

// An attribute with a single connection to a target attribute of the same type
// should compute a value equal to that of the targeted attribute.
//
static void
TestSingleConnectionToSameType()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "attr"
            string target = "target"

            string attr.connect = </Prim.target>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    const VtValue value = fixture.Compute(attr);
    TF_AXIOM(value.IsHolding<std::string>());
    ASSERT_EQ(value.Get<std::string>(), "target");
}

// When an attribute owns a single connection to another valid attribute of a
// different type, then the connection is ambiguous, and the attribute's
// computed value is empty.
//
static void
TestSingleConnectionToDifferentType()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "attr"
            int target = 1

            string attr.connect = </Prim.target>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    const VtValue value = fixture.Compute(attr);
    TF_AXIOM(value.IsEmpty());
}

// When an attribute owns a single connection to another valid attribute of a
// different typename (with the same C++ type), then the connection is
// ambiguous, and the attribute's computed value is empty.
//
static void
TestSingleConnectionToDifferentTypeName()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            double3 attr = (1, 1, 1)
            point3d target = (2, 2, 2)

            double3 attr.connect = </Prim.target>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    const VtValue value = fixture.Compute(attr);
    TF_AXIOM(value.IsEmpty());
}

// When an attribute owns exactly one valid connection, then changing the
// *target* attribute's type should invalidate the owning attribute's computed
// value.
//
// If the owning attribute's type matches the target attribute's type, then the
// connection represents dataflow; if not, then the connection is ambiguous.
// This is why changing the type of the target attribute should cause
// invalidation.
//
static void
TestChangingConnectionTargetTypeInvalidatesComputedValue()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "authored value"
            string target = "target value"

            string attr.connect = </Prim.target>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    const UsdAttribute target =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.target"));
    TestExecUsdRequest request = fixture.BuildRequest({ExecUsdValueKey{attr}});
    {
        // Computed value initially provided by single-connection dataflow.
        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsHolding<std::string>());
        ASSERT_EQ(value.Get<std::string>(), "target value");
    }
    {
        // Changing the type of /Prim.target means single-connection dataflow
        // no longer applies, and the computed value of /Prim.attr should be
        // invalidated. It's value is now empty because the connection is
        // ambiguous.

        target.SetTypeName(SdfValueTypeNames->Double);
        ASSERT_EQ(request.invalidIndices.size(), 1);
        TF_AXIOM(request.invalidIndices.contains(0));

        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsEmpty());
    }
    {
        // Changing the type of /Prim.target back to 'string' restores
        // single-connection dataflow. The computed value should be invalidated,
        // and re-computing the value should produce the target's value.
        
        request.ClearInvalidation();
        target.SetTypeName(SdfValueTypeNames->String);
        ASSERT_EQ(request.invalidIndices.size(), 1);
        TF_AXIOM(request.invalidIndices.contains(0));

        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsHolding<std::string>());
        ASSERT_EQ(value.Get<std::string>(), "target value");
    }
}

// When an attribute owns exactly one valid connection, then changing the
// *owning* attribute's type should invalidate the owning attribute's computed
// value.
//
// If the owning attribute's type matches the target attribute's type, then the
// connection represents dataflow; if not, then the connection is ambiguous.
// This is why changing the type of the owning attribute should cause
// invalidation.
//
static void
TestChangingConnectionOwnerTypeInvalidatesComputedValue()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "authored value"
            string target = "target value"

            string attr.connect = </Prim.target>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    TestExecUsdRequest request = fixture.BuildRequest({ExecUsdValueKey{attr}});
    {
        // Computed value initially provided by single-connection dataflow.
        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsHolding<std::string>());
        ASSERT_EQ(value.Get<std::string>(), "target value");
    }
    {
        // /Prim.attr's computed value initially comes from single-connection
        // dataflow. Changing the type of /Prim.attr makes its connection
        // ambiguous, because /Prim.attr and /Prim.target no longer have the
        // same type. This should invalidate /Prim.attr's computed value, and
        // the new computed value should be empty.

        attr.SetTypeName(SdfValueTypeNames->Double);
        ASSERT_EQ(request.invalidIndices.size(), 1);
        TF_AXIOM(request.invalidIndices.contains(0));

        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsEmpty());
    }
    {
        // Changing /Prim.attr's type back to 'string' restores single-
        // connection dataflow. It's computed value should be invalidated and
        // its new computed value should be that of the target.

        request.ClearInvalidation();
        attr.SetTypeName(SdfValueTypeNames->String);
        ASSERT_EQ(request.invalidIndices.size(), 1);
        TF_AXIOM(request.invalidIndices.contains(0));

        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsHolding<std::string>());
        ASSERT_EQ(value.Get<std::string>(), "target value");
    }
}

// When a scalar-valued attribute owns a single connection to an array-valued
// attribute, then the connection is ambiguous, and the scalar attribute's
// computed value is empty.
//
static void
TestSingleConnectionFromScalarToArray()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "attr"
            string[] target = ["target1", "target2", "target3"]

            string attr.connect = </Prim.target>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    TF_AXIOM(fixture.Compute(attr).IsEmpty());
}

// When an array-valued attribute owns a single connection to another array-
// valued attribute of the same type, then single-connection dataflow applies.
// The computed value of the connection owner is that of the connection target.
//
static void
TestSingleConnectionFromArrayToArray()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string[] attr = ["attr0", "attr1", "attr2"]
            string[] target = ["target1", "target2", "target3"]

            string[] attr.connect = </Prim.target>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    const VtValue value = fixture.Compute(attr);
    TF_AXIOM(value.IsHolding<VtArray<std::string>>());
    const VtArray<std::string> &array = value.Get<VtArray<std::string>>();
    ASSERT_EQ(array.size(), 3);
    ASSERT_EQ(array[0], "target1");
    ASSERT_EQ(array[1], "target2");
    ASSERT_EQ(array[2], "target3");
}

// When an array-valued attribute owns a single connection to a scalar-valued
// attribute of the same element type, then the connection is ambiguous, and
// the computed value of the owner should be an empty value, NOT an empty array.
//
static void
TestSingleConnectionFromArrayToScalar()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string[] attr = ["attr0", "attr1", "attr2"]
            string target = "target"

            string[] attr.connect = </Prim.target>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    TF_AXIOM(fixture.Compute(attr).IsEmpty());
}

// When an attribute owns a single connection to a valid prim, the connection
// is ambiguous, and the computed value is empty.
//
static void
TestSingleConnectionToValidPrim()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "TargetPrim" {}
        def "Prim" {
            string attr = "authored value"
            string attr.connect = </TargetPrim>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    TF_AXIOM(fixture.Compute(attr).IsEmpty());
}

// When an attribute has multiple valid connections to attributes of the same
// type, then the connections are ambiguous, and the attribute's computed value
// is empty.
//
static void
TestMultipleConnectionsToSameType()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "attr"
            string target1 = "target1"
            string target2 = "target2"

            string attr.connect = [
                </Prim.target1>,
                </Prim.target2>
            ]
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    TF_AXIOM(fixture.Compute(attr).IsEmpty());
}

// When an attribute has multiple valid connections to attributes of different
// types, then those connections are ambiguous, and the attribute's computed
// value is empty.
//
static void
TestMultipleConnectionsToDifferentTypes()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "attr"
            int target1 = 1
            int target2 = 2

            string attr.connect = [
                </Prim.target1>,
                </Prim.target2>
            ]
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    TF_AXIOM(fixture.Compute(attr).IsEmpty());
}

// When an attribute's computed value is ambiguous due to its authored
// connections, then exec emits a validation error for
// `AmbiguousAttributeConnections` when that attribute's computed value is
// first compiled.
//
static void
TestAmbiguousConnectionsCauseValidationError()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "authored value"
            double target1 = 1.0

            string attr.connect = </Prim.target1>
        }
        )usd");

    const TfDiagnosticTrap diagnosticTrap;
    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    TF_AXIOM(fixture.Compute(attr).IsEmpty());
    
    // The compilation of attr's computeValue should have emitted a validation
    // error because its computed value is ambiguous due to its connections.
    const size_t numMatchingErrors = diagnosticTrap.CountMatching(
        [](const TfError &error) {
            return error.GetErrorCode() ==
                ExecValidationErrorType::AmbiguousAttributeConnections;
        });
    ASSERT_EQ(numMatchingErrors, 1);
}

// When an attribute with no built-in expression gains its first connection,
// then its computed value is invalidated as it changes from the attribute's
// resolved value to the target's value.
//
static void
TestAddingFirstConnectionInvalidatesComputedValue()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "authored value"
            string target = "target"
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    TestExecUsdRequest request = fixture.BuildRequest({ExecUsdValueKey{attr}});
    {
        // No connections. Attr's computed value is its resolved value.
        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsHolding<std::string>());
        ASSERT_EQ(value.Get<std::string>(), "authored value");
    }
    {
        // Add first connection. Attr's computed value is invalidated and
        // changes to the target's computed value.

        attr.AddConnection(SdfPath("/Prim.target"));
        ASSERT_EQ(request.invalidIndices.size(), 1);
        TF_AXIOM(request.invalidIndices.contains(0));

        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsHolding<std::string>());
        ASSERT_EQ(value.Get<std::string>(), "target");
    }
}

// When an attribute with no built-in expression and one connection gains a
// second connection, then its computed value is invalidated as it changes from
// the first target's value to the empty value, since the connections became
// ambiguous.
//
static void
TestAddingSecondConnectionInvalidatesComputedValue()
{
    TestExecUsdFixture fixture(R"usd(#usda 1.0
        def "Prim" {
            string attr = "authored value"
            string target1 = "target1"
            string target2 = "target2"

            string attr.connect = </Prim.target1>
        }
        )usd");

    const UsdAttribute attr =
        fixture.GetStage().GetAttributeAtPath(SdfPath("/Prim.attr"));
    TestExecUsdRequest request = fixture.BuildRequest({ExecUsdValueKey{attr}});
    {
        // Attr has one connection. Attr's computed value is the target's
        // computed value.
        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsHolding<std::string>());
        ASSERT_EQ(value.Get<std::string>(), "target1");
    }
    {
        // Add a second connection. The connections become ambiguous, so
        // attr's computed value becomes empty.

        request.ClearInvalidation();
        attr.AddConnection(SdfPath("/Prim.target2"));
        ASSERT_EQ(request.invalidIndices.size(), 1);
        TF_AXIOM(request.invalidIndices.contains(0));

        const ExecUsdCacheView cacheView = request.Compute();
        const VtValue value = cacheView.Get(0);
        TF_AXIOM(value.IsEmpty());
    }
}

// Tests that Connections inputs omit input values from targeted objects if
// those objects don't provide the requested computation.
//
static void
TestConnectionsComputationNotFound()
{
    const TfErrorMark errorMark;

    const SdfLayerRefPtr layer = SdfLayer::CreateAnonymous(".usda");
    layer->ImportFromString(R"usd(#usda 1.0
        def TestAdHocTyped "Prim" {
            string attr = "Prim.attr"
            string attr.connect = [
                </Target1.attr>,
                </Target2.otherAttr>,
                </Target3.attr>
            ]
        }
        def TestAdHocTyped "Target1" {
            # This attribute has the computeConstant computation.
            string attr = "Target1.attr"
        }
        def TestAdHocTyped "Target2" {
            # This attribute does not have the computeConstant computation,
            # because the attribute has a different name.
            string otherAttr = "Target2.otherAttr"
        }
        def "Target3" {
            # This attribute does not have the computeConstant computation,
            # because the prim is not a TestAdHocTyped.
            string attr = "Target3.attr"
        }
    )usd");
    const UsdStageConstRefPtr usdStage = UsdStage::Open(layer);
    TF_AXIOM(usdStage);

    ExecUsdSystem execSystem(usdStage);

    const UsdAttribute attr =
        usdStage->GetAttributeAtPath(SdfPath("/Prim.attr"));
    TF_AXIOM(attr.IsValid());

    const ExecUsdRequest request = execSystem.BuildRequest({
        {attr, _tokens->computeConnectedConstants}});
    TF_AXIOM(request.IsValid());

    execSystem.PrepareRequest(request);
    TF_AXIOM(request.IsValid());

    const ExecUsdCacheView view = execSystem.Compute(request);
    TF_AXIOM(view.Get(0).IsHolding<int>());
    ASSERT_EQ(view.Get(0).Get<int>(), 1);

    // There was previously a bug where composing the exec prim definition of
    // typeless prims (e.g. Target3) would emit a coding error. This error mark
    // verifies that no such coding errors were emitted.
    TF_AXIOM(errorMark.IsClean());
}

static void
TestIncomingConnections()
{
    const SdfLayerRefPtr layer = SdfLayer::CreateAnonymous(".usda");
    layer->ImportFromString(R"usd(#usda 1.0
        def TestAdHocTyped "Prim" {
            string attr = "attr value"
            string attr.connect = [</Prim>]
            string attr3 = "attr3 value"
        }
    )usd");
    const UsdStageConstRefPtr usdStage = UsdStage::Open(layer);
    TF_AXIOM(usdStage);

    ExecUsdSystem execSystem(usdStage);

    UsdPrim prim = usdStage->GetPrimAtPath(SdfPath("/Prim"));
    TF_AXIOM(prim.IsValid());

    ExecUsdRequest request = execSystem.BuildRequest({
        {prim, _tokens->computeViaIncomingConnections}});
    TF_AXIOM(request.IsValid());

    execSystem.PrepareRequest(request);
    TF_AXIOM(request.IsValid());

    {
        ExecUsdCacheView view = execSystem.Compute(request);
        VtValue v = view.Get(0);
        TF_AXIOM(v.IsHolding<std::string>());
        ASSERT_EQ(
            v.Get<std::string>(),
            "'attr value'");
    }

    UsdAttribute attr3 = usdStage->GetAttributeAtPath(SdfPath("/Prim.attr3"));
    TF_AXIOM(attr3.IsValid());

    // Add another connection
    attr3.AddConnection(SdfPath("/Prim"));

    {
        ExecUsdCacheView view = execSystem.Compute(request);
        VtValue v = view.Get(0);
        TF_AXIOM(v.IsHolding<std::string>());
        ASSERT_EQ(
            v.Get<std::string>(),
            "'attr value' "
            "'attr3 value'");
    }
}

// Test that a request's schedule is properly invalidated when the leaf node 
// for one of the request's value keys becomes disconnected. 
//
// Note that the deletion of any non-leaf node in the schedule would invalidate 
// the schedule. This test carefully constructs a situation in which the leaf 
// node is disconnected, but the node feeding that leaf node remains in the 
// network. 
//
static void TestDisconnectedValueKeys()
{
    const SdfLayerRefPtr layer = SdfLayer::CreateAnonymous(".usda");
    layer->ImportFromString(R"usd(#usda 1.0
        def TestAdHocTyped "Prim" {
            int attr = 1
            int attrTarget = 2
        }
    )usd");
    const UsdStageConstRefPtr usdStage = UsdStage::Open(layer);
    TF_AXIOM(usdStage);

    ExecUsdSystem execSystem(usdStage);

    UsdPrim prim = usdStage->GetPrimAtPath(SdfPath("/Prim"));
    TF_AXIOM(prim.IsValid());

    UsdAttribute attr = usdStage->GetAttributeAtPath(SdfPath("/Prim.attr"));
    TF_AXIOM(attr.IsValid());

    // Request the resolved value and computed value of the attribute provider. 
    // The compiled network contains a leaf node for each requested  
    // computation, both of which source their input from the resolved value of 
    // the provider, as the provider does not own any connections nor an 
    // expression. 
    ExecUsdRequest request = execSystem.BuildRequest({
        {attr, ExecBuiltinComputations->computeResolvedValue},
        {attr, ExecBuiltinComputations->computeValue}});
    TF_AXIOM(request.IsValid());

    execSystem.PrepareRequest(request);
    TF_AXIOM(request.IsValid());

    // The provider does not own any connections, so the computed result falls 
    // back to its resolved value. 
    {
        ExecUsdCacheView view = execSystem.Compute(request);
        VtValue v = view.Get(1);
        TF_AXIOM(v.IsHolding<int>());
        ASSERT_EQ(v.Get<int>(), 1);
    }

    // Add a connection s.t. the computed value of the provider is sourced 
    // across the connection. This will disconnect the leaf input representing  
    // 'computeValue' and reconnect it to the result of 
    // 'computeConnectedValue'. 
    //
    // Note that the node providing 'computeResolvedValue' is still feeding the 
    // leaf node for the value key at index 0. Although no nodes in the 
    // schedule were modified, the request schedule is still invalidated since 
    // a leaf node corresponding to a value key in the request was 
    // disconnected. 
    //
    attr.AddConnection(SdfPath("/Prim.attrTarget"));
    {
        ExecUsdCacheView view = execSystem.Compute(request);
        VtValue v = view.Get(1);
        TF_AXIOM(v.IsHolding<int>());
        ASSERT_EQ(v.Get<int>(), 2);
    }

    // Remove the connection and verify that the computed value is the resolved 
    // value of the owner. This will disconnect the leaf input representing 
    // 'computeValue' and reconnect it to the output that is providing 
    // 'computeResolvedValue'. 
    attr.RemoveConnection(SdfPath("/Prim.attrTarget"));
    {
        ExecUsdCacheView view = execSystem.Compute(request);
        VtValue v = view.Get(1);
        TF_AXIOM(v.IsHolding<int>());
        ASSERT_EQ(v.Get<int>(), 1);
    }
}

int main()
{
    // Load test custom schemas.
    TestExecUsdSchemasRegisterPlugin();

    TestInvalidConnectionToNonExistentTargetIsIgnored();
    TestInvalidConnectionToInactiveTargetIsIgnored();
    TestInvalidConnectionToAbstractTargetIsIgnored();
    TestInvalidConnectionToUndefinedTargetIsIgnored();
    TestInvalidConnectionToUnloadedTargetIsIgnored();
    TestBuiltinExpressionStrongerThanConnection();
    TestBuiltinExpressionNotInvalidatedByConnections();
    TestSingleConnectionToSameType();
    TestSingleConnectionToDifferentType();
    TestSingleConnectionToDifferentTypeName();
    TestChangingConnectionTargetTypeInvalidatesComputedValue();
    TestChangingConnectionOwnerTypeInvalidatesComputedValue();
    TestSingleConnectionFromScalarToArray();
    TestSingleConnectionFromArrayToArray();
    TestSingleConnectionFromArrayToScalar();
    TestSingleConnectionToValidPrim();
    TestMultipleConnectionsToSameType();
    TestMultipleConnectionsToDifferentTypes();
    TestAmbiguousConnectionsCauseValidationError();
    TestAddingFirstConnectionInvalidatesComputedValue();
    TestAddingSecondConnectionInvalidatesComputedValue();
    TestConnectionsComputationNotFound();
    TestIncomingConnections();
    TestDisconnectedValueKeys();

    return 0;
}
