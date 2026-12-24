//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"

#include "pxr/usd/sdf/path.h"
#include "pxr/usd/sdf/pathExpression.h"
#include "pxr/usd/usd/collectionAPI.h"
#include "pxr/usd/usd/collectionMembershipQuery.h"
#include "pxr/usd/usd/prim.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/usd/tokens.h"

#include "pxr/base/tf/diagnosticTrap.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/tf/token.h"

#include <cstdio>
#include <string>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

// Tests of UsdCollectionAPI behavior that the Python bindings cannot observe.
// See testUsdCollectionAPI.py for most collection test cases.

// Erase the warnings in \p trap about referencing a relationship-mode
// collection from an expression, and return how many there were.
static size_t
_EraseRelationshipModeReferenceWarnings(TfDiagnosticTrap &trap)
{
    return trap.EraseMatching([](TfWarning const &warning) {
        return TfStringContains(
            warning.GetCommentary(), "is in relationship-mode");
    });
}

// Erase the warnings in \p trap about including an expression-mode
// collection, and return how many there were.
static size_t
_EraseExpressionModeIncludeWarnings(TfDiagnosticTrap &trap)
{
    return trap.EraseMatching([](TfWarning const &warning) {
        return TfStringContains(
            warning.GetCommentary(), "is in expression-mode");
    });
}

static SdfPathVector
_ComputeIncludedPaths(UsdCollectionAPI const &collection)
{
    const SdfPathSet paths = UsdComputeIncludedPathsFromCollection(
        collection.ComputeMembershipQuery(), collection.GetPrim().GetStage());
    return SdfPathVector(paths.begin(), paths.end());
}

static void
TestReferenceToRelationshipModeCollectionWarns()
{
    printf("TestReferenceToRelationshipModeCollectionWarns...\n");

    const UsdStageRefPtr stage = UsdStage::CreateInMemory();
    stage->DefinePrim(SdfPath("/World/A"));
    stage->DefinePrim(SdfPath("/World/B"));
    const UsdPrim sets = stage->DefinePrim(SdfPath("/Sets"));

    // Relationship-mode, inferred from the includes.
    const UsdCollectionAPI rel = UsdCollectionAPI::Apply(sets, TfToken("rel"));
    TF_AXIOM(rel.CreateIncludesRel().AddTarget(SdfPath("/World/A")));

    // Explicit relationship-mode, with no rules.
    const UsdCollectionAPI emptyRel =
        UsdCollectionAPI::Apply(sets, TfToken("emptyRel"));
    TF_AXIOM(emptyRel.CreateModeAttr(VtValue(UsdTokens->relationship)));

    // Explicit expression-mode, with relationships that are ignored.
    const UsdCollectionAPI expr =
        UsdCollectionAPI::Apply(sets, TfToken("expr"));
    TF_AXIOM(expr.CreateModeAttr(VtValue(UsdTokens->expression)));
    TF_AXIOM(expr.CreateIncludesRel().AddTarget(SdfPath("/World/A")));
    TF_AXIOM(expr.CreateMembershipExpressionAttr().Set(
                 SdfPathExpression("/World/B")));

    const UsdCollectionAPI probe =
        UsdCollectionAPI::Apply(sets, TfToken("probe"));

    // A reference to each relationship-mode collection warns and matches
    // nothing.
    for (const char *refName : { "rel", "emptyRel" }) {
        TF_AXIOM(probe.CreateMembershipExpressionAttr().Set(
                     SdfPathExpression(
                         TfStringPrintf("/World/B %%:%s", refName))));
        TfDiagnosticTrap trap;
        TF_AXIOM(_ComputeIncludedPaths(probe) ==
                 SdfPathVector { SdfPath("/World/B") });
        TF_AXIOM(_EraseRelationshipModeReferenceWarnings(trap) == 1);
        TF_AXIOM(trap.IsClean());
    }

    // A reference to an expression-mode collection resolves without warning.
    {
        TF_AXIOM(probe.CreateMembershipExpressionAttr().Set(
                     SdfPathExpression("%:expr")));
        TfDiagnosticTrap trap;
        TF_AXIOM(_ComputeIncludedPaths(probe) ==
                 SdfPathVector { SdfPath("/World/B") });
        TF_AXIOM(trap.IsClean());
    }
}

static void
TestIgnoredExpressionDoesNotWarn()
{
    printf("TestIgnoredExpressionDoesNotWarn...\n");

    const UsdStageRefPtr stage = UsdStage::CreateInMemory();
    stage->DefinePrim(SdfPath("/World/A"));
    const UsdPrim sets = stage->DefinePrim(SdfPath("/Sets"));

    const UsdCollectionAPI rel = UsdCollectionAPI::Apply(sets, TfToken("rel"));
    TF_AXIOM(rel.CreateIncludesRel().AddTarget(SdfPath("/World/A")));

    // Relationship-mode collections whose membershipExpressions, which are
    // ignored, reference a relationship-mode collection.
    const UsdCollectionAPI autoRel =
        UsdCollectionAPI::Apply(sets, TfToken("autoRel"));
    TF_AXIOM(autoRel.CreateIncludesRel().AddTarget(SdfPath("/World/A")));
    TF_AXIOM(autoRel.CreateMembershipExpressionAttr().Set(
                 SdfPathExpression("%:rel")));

    const UsdCollectionAPI explicitRel =
        UsdCollectionAPI::Apply(sets, TfToken("explicitRel"));
    TF_AXIOM(explicitRel.CreateModeAttr(VtValue(UsdTokens->relationship)));
    TF_AXIOM(explicitRel.CreateMembershipExpressionAttr().Set(
                 SdfPathExpression("%:rel")));

    TfDiagnosticTrap trap;
    TF_AXIOM(_ComputeIncludedPaths(autoRel) ==
             SdfPathVector { SdfPath("/World/A") });
    TF_AXIOM(_ComputeIncludedPaths(explicitRel).empty());
    std::string reason;
    TF_AXIOM(autoRel.Validate(&reason));
    TF_AXIOM(explicitRel.Validate(&reason));
    TF_AXIOM(trap.IsClean());
}

static void
TestIncludeOfExpressionModeCollectionWarns()
{
    printf("TestIncludeOfExpressionModeCollectionWarns...\n");

    const UsdStageRefPtr stage = UsdStage::CreateInMemory();
    stage->DefinePrim(SdfPath("/World/A"));
    stage->DefinePrim(SdfPath("/World/B"));
    const UsdPrim sets = stage->DefinePrim(SdfPath("/Sets"));

    // Expression-mode, inferred from the membershipExpression.
    const UsdCollectionAPI autoExpr =
        UsdCollectionAPI::Apply(sets, TfToken("autoExpr"));
    TF_AXIOM(autoExpr.CreateMembershipExpressionAttr().Set(
                 SdfPathExpression("/World/B")));

    // Explicit expression-mode.
    const UsdCollectionAPI explicitExpr =
        UsdCollectionAPI::Apply(sets, TfToken("explicitExpr"));
    TF_AXIOM(explicitExpr.CreateModeAttr(VtValue(UsdTokens->expression)));
    TF_AXIOM(explicitExpr.CreateMembershipExpressionAttr().Set(
                 SdfPathExpression("/World/B")));

    // No membership opinions at all, and relationship-mode.
    const UsdCollectionAPI empty =
        UsdCollectionAPI::Apply(sets, TfToken("empty"));
    const UsdCollectionAPI rel = UsdCollectionAPI::Apply(sets, TfToken("rel"));
    TF_AXIOM(rel.CreateIncludesRel().AddTarget(SdfPath("/World/B")));

    const UsdCollectionAPI includer =
        UsdCollectionAPI::Apply(sets, TfToken("includer"));

    // Including an expression-mode collection warns and merges nothing from
    // its membershipExpression.
    for (const UsdCollectionAPI &included : { autoExpr, explicitExpr }) {
        TF_AXIOM(includer.CreateIncludesRel().SetTargets(
                     { SdfPath("/World/A"), included.GetCollectionPath() }));
        TfDiagnosticTrap trap;
        TF_AXIOM(_ComputeIncludedPaths(includer) ==
                 SdfPathVector { SdfPath("/World/A") });
        TF_AXIOM(_EraseExpressionModeIncludeWarnings(trap) == 1);
        TF_AXIOM(trap.IsClean());
    }

    // Only computing the membership warns, not querying the mode or
    // validating.
    for (const UsdCollectionAPI &included : { autoExpr, explicitExpr }) {
        TF_AXIOM(includer.CreateIncludesRel().SetTargets(
                     { SdfPath("/World/A"), included.GetCollectionPath() }));
        TfDiagnosticTrap trap;
        TF_AXIOM(includer.IsInRelationshipsMode());
        std::string reason;
        TF_AXIOM(includer.Validate(&reason));
        TF_AXIOM(trap.IsClean());
    }

    // Including a collection with no membershipExpression doesn't warn.
    for (const UsdCollectionAPI &included : { empty, rel }) {
        TF_AXIOM(includer.CreateIncludesRel().SetTargets(
                     { SdfPath("/World/A"), included.GetCollectionPath() }));
        TfDiagnosticTrap trap;
        _ComputeIncludedPaths(includer);
        TF_AXIOM(trap.IsClean());
    }

    // An explicit expression-mode collection ignores its includes, so they
    // don't warn either.
    {
        TF_AXIOM(explicitExpr.CreateIncludesRel().SetTargets(
                     { autoExpr.GetCollectionPath() }));
        TfDiagnosticTrap trap;
        TF_AXIOM(_ComputeIncludedPaths(explicitExpr) ==
                 SdfPathVector { SdfPath("/World/B") });
        std::string reason;
        TF_AXIOM(explicitExpr.Validate(&reason));
        TF_AXIOM(trap.IsClean());
    }
}

int main()
{
    TestReferenceToRelationshipModeCollectionWarns();
    TestIgnoredExpressionDoesNotWarn();
    TestIncludeOfExpressionModeCollectionWarns();

    printf("\n\n>>> Test SUCCEEDED\n");
    return 0;
}
