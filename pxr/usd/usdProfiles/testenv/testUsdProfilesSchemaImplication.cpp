//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/usd/usdProfiles/claimsAPI.h"
#include "pxr/usd/usdProfiles/profileRegistry.h"
#include "pxr/usd/usdProfiles/tokens.h"
#include "pxr/usd/usd/colorSpaceAPI.h"
#include "pxr/usd/usd/colorSpaceDefinitionAPI.h"
#include "pxr/usd/usd/references.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/sdf/path.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/tf/type.h"
#include "pxr/base/vt/dictionary.h"

#include <cstdio>
#include <set>
#include <string>

PXR_NAMESPACE_USING_DIRECTIVE

//----------------------------------------------------------------------------
// TestSeededCapabilityGraph
//
// Verifies that pxr/usd/usd/plugInfo.json seeds the capability graph with the
// three foundation capabilities introduced by this change.
//----------------------------------------------------------------------------

static void
TestSeededCapabilityGraph()
{
    TF_AXIOM(UsdProfileRegistry::HasCapability(TfToken("usd")));
    TF_AXIOM(UsdProfileRegistry::HasCapability(TfToken("usd.core")));
    TF_AXIOM(UsdProfileRegistry::HasCapability(TfToken("usd.core.colorspace")));

    // usd.core.colorspace transitively depends on usd
    TF_AXIOM(UsdProfileRegistry::HasPredecessor(
        TfToken("usd.core.colorspace"), TfToken("usd"))
        == UsdProfileRegistry::QueryStatus::ValidPath);

    printf("  TestSeededCapabilityGraph passed\n");
}

//----------------------------------------------------------------------------
// TestDirectRegistryQuery
//
// Verifies GetTypeImpliedCapabilities returns the correct capability set
// for each annotated color-space schema, and returns empty for unannotated
// schemas.
//----------------------------------------------------------------------------

static void
TestDirectRegistryQuery()
{
    // UsdColorSpaceAPI (single-apply)
    {
        TfType t = UsdSchemaRegistry::GetTypeFromName(TfToken("ColorSpaceAPI"));
        TF_AXIOM(!t.IsUnknown());
        std::set<TfToken> caps =
            UsdProfileRegistry::GetTypeImpliedCapabilities(t);
        TF_AXIOM(caps.count(TfToken("usd.core.colorspace")) == 1);
    }

    // UsdColorSpaceDefinitionAPI (multi-apply)
    {
        TfType t = UsdSchemaRegistry::GetTypeFromName(
            TfToken("ColorSpaceDefinitionAPI"));
        TF_AXIOM(!t.IsUnknown());
        std::set<TfToken> caps =
            UsdProfileRegistry::GetTypeImpliedCapabilities(t);
        TF_AXIOM(caps.count(TfToken("usd.core.colorspace")) == 1);
    }

    // Unknown TfType → empty
    {
        std::set<TfToken> caps =
            UsdProfileRegistry::GetTypeImpliedCapabilities(TfType());
        TF_AXIOM(caps.empty());
    }

    // Unannotated schema (ClipsAPI) → usd.core.colorspace not present
    {
        TfType t = UsdSchemaRegistry::GetTypeFromName(TfToken("ClipsAPI"));
        TF_AXIOM(!t.IsUnknown());
        std::set<TfToken> caps =
            UsdProfileRegistry::GetTypeImpliedCapabilities(t);
        TF_AXIOM(caps.count(TfToken("usd.core.colorspace")) == 0);
    }

    // Calling twice returns identical results (cache path)
    {
        TfType t = UsdSchemaRegistry::GetTypeFromName(TfToken("ColorSpaceAPI"));
        std::set<TfToken> caps1 =
            UsdProfileRegistry::GetTypeImpliedCapabilities(t);
        std::set<TfToken> caps2 =
            UsdProfileRegistry::GetTypeImpliedCapabilities(t);
        TF_AXIOM(caps1 == caps2);
    }

    printf("  TestDirectRegistryQuery passed\n");
}

//----------------------------------------------------------------------------
// TestMultiApplyDedupe
//
// Applying the same multi-apply schema N times must produce each capability
// exactly once in the aggregated output, defaulted to "hard".
//----------------------------------------------------------------------------

static void
TestMultiApplyDedupe()
{
    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
    UsdPrim leaf = stage->DefinePrim(SdfPath("/Root/Leaf"));

    TF_AXIOM(UsdColorSpaceDefinitionAPI::Apply(leaf, TfToken("foo")));
    TF_AXIOM(UsdColorSpaceDefinitionAPI::Apply(leaf, TfToken("bar")));

    UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
    VtDictionary merged = claims.PopulateCapabilityUsages();

    TF_AXIOM(merged.count("usd.core.colorspace") == 1);
    TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
             == UsdProfilesTokens->hard);

    // No duplicate keys — dictionary entries are unique by definition, but
    // verify the total entry count is exactly what's expected.
    size_t colorspaceEntries = 0;
    for (const auto& entry : merged) {
        if (entry.first.find("colorspace") != std::string::npos) {
            ++colorspaceEntries;
        }
    }
    TF_AXIOM(colorspaceEntries == 1);

    printf("  TestMultiApplyDedupe passed\n");
}

//----------------------------------------------------------------------------
// TestDefaultStrengthIsHard
//
// An implied capability that the user has not declared a strength for should
// default to "hard" in the merged dictionary.
//----------------------------------------------------------------------------

static void
TestDefaultStrengthIsHard()
{
    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
    UsdPrim leaf = stage->DefinePrim(SdfPath("/Root/Leaf"));
    TF_AXIOM(UsdColorSpaceAPI::Apply(leaf));

    UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
    VtDictionary merged = claims.PopulateCapabilityUsages();

    TF_AXIOM(merged.count("usd.core.colorspace") == 1);
    TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
             == UsdProfilesTokens->hard);

    printf("  TestDefaultStrengthIsHard passed\n");
}

//----------------------------------------------------------------------------
// TestAuthoredStrengthsAreRespected
//
// If the user has authored a strength for a capability before Populate is
// called, that authored strength survives. Capabilities the user has not
// declared a strength for default to "hard".
//----------------------------------------------------------------------------

static void
TestAuthoredStrengthsAreRespected()
{
    // User declares enhancement for an implied capability.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim leaf = stage->DefinePrim(SdfPath("/Root/Leaf"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(leaf));

        // User says: "for this application, colorspace is just an
        // enhancement." A class is authored on the prim that implies the
        // capability; one authored on an ancestor doesn't lower it.
        UsdProfilesClaimsAPI::Apply(leaf).SetCapabilityUsage(
            TfToken("usd.core.colorspace"), UsdProfilesTokens->enhancement);
        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);

        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged.count("usd.core.colorspace") == 1);
        TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
                 == UsdProfilesTokens->enhancement);
    }

    // User declares soft for an implied capability.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim leaf = stage->DefinePrim(SdfPath("/Root/Leaf"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(leaf));

        UsdProfilesClaimsAPI::Apply(leaf).SetCapabilityUsage(
            TfToken("usd.core.colorspace"), UsdProfilesTokens->soft);
        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);

        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
                 == UsdProfilesTokens->soft);
    }

    // User explicitly declares hard — round-trips as hard (matches default).
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim leaf = stage->DefinePrim(SdfPath("/Root/Leaf"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(leaf));

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        claims.SetCapabilityUsage(
            TfToken("usd.core.colorspace"), UsdProfilesTokens->hard);

        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
                 == UsdProfilesTokens->hard);
    }

    printf("  TestAuthoredStrengthsAreRespected passed\n");
}

//----------------------------------------------------------------------------
// TestEndToEndAggregator
//----------------------------------------------------------------------------

static void
TestEndToEndAggregator()
{
    // Basic aggregation: schema applied to a deep descendant propagates up.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim leaf = stage->DefinePrim(SdfPath("/Root/A/B"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(leaf));

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();

        TF_AXIOM(merged.size() == 1);
        TF_AXIOM(merged.count("usd.core.colorspace"));
        TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
                 == UsdProfilesTokens->hard);
        // Stored metadata matches the returned dictionary.
        TF_AXIOM(claims.GetCapabilityUsages() == merged);
    }

    // Empty namespace → empty result.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged.empty());
    }

    // Schema applied to the root prim itself is included.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(root));
        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged.count("usd.core.colorspace") == 1);
    }

    // Schemas on multiple siblings are all collected.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim a    = stage->DefinePrim(SdfPath("/Root/A"));
        UsdPrim b    = stage->DefinePrim(SdfPath("/Root/B"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(a));
        TF_AXIOM(UsdColorSpaceDefinitionAPI::Apply(b, TfToken("myCs")));
        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged.count("usd.core.colorspace") == 1);
        TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
                 == UsdProfilesTokens->hard);
    }

    // Pre-authored entries for capabilities still implied by the prim
    // survive verbatim through Populate.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(root));

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        claims.SetCapabilityUsage(
            TfToken("usd.core.colorspace"), UsdProfilesTokens->soft);

        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
                 == UsdProfilesTokens->soft);
    }

    printf("  TestEndToEndAggregator passed\n");
}

//----------------------------------------------------------------------------
// TestDescendantAuthoredStrengths
//
// Authored strengths on descendants contribute to the root aggregate.
// Strongest authored class wins: hard > soft > enhancement. Implied-only
// capabilities default to hard, and authored entries survive even when they
// are not implied.
//----------------------------------------------------------------------------

static void
TestDescendantAuthoredStrengths()
{
    // Descendant soft beats the implied-only hard default.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim leaf = stage->DefinePrim(SdfPath("/Root/Leaf"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(leaf));

        UsdProfilesClaimsAPI leafClaims = UsdProfilesClaimsAPI::Apply(leaf);
        leafClaims.SetCapabilityUsage(
            TfToken("usd.core.colorspace"), UsdProfilesTokens->soft);

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
                 == UsdProfilesTokens->soft);
    }

    // A descendant hard claim upgrades a root enhancement claim.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim leaf = stage->DefinePrim(SdfPath("/Root/Leaf"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(leaf));

        UsdProfilesClaimsAPI rootClaims = UsdProfilesClaimsAPI::Apply(root);
        rootClaims.SetCapabilityUsage(
            TfToken("usd.core.colorspace"), UsdProfilesTokens->enhancement);

        UsdProfilesClaimsAPI leafClaims = UsdProfilesClaimsAPI::Apply(leaf);
        leafClaims.SetCapabilityUsage(
            TfToken("usd.core.colorspace"), UsdProfilesTokens->hard);

        VtDictionary merged = rootClaims.PopulateCapabilityUsages();
        TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
                 == UsdProfilesTokens->hard);
    }

    // Hard from one sibling wins over soft from another.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim softLeaf = stage->DefinePrim(SdfPath("/Root/Soft"));
        UsdPrim hardLeaf = stage->DefinePrim(SdfPath("/Root/Hard"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(softLeaf));
        TF_AXIOM(UsdColorSpaceAPI::Apply(hardLeaf));

        UsdProfilesClaimsAPI softClaims =
            UsdProfilesClaimsAPI::Apply(softLeaf);
        softClaims.SetCapabilityUsage(
            TfToken("usd.core.colorspace"), UsdProfilesTokens->soft);
        UsdProfilesClaimsAPI hardClaims =
            UsdProfilesClaimsAPI::Apply(hardLeaf);
        hardClaims.SetCapabilityUsage(
            TfToken("usd.core.colorspace"), UsdProfilesTokens->hard);

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
                 == UsdProfilesTokens->hard);
    }

    // Authored entries that are not implied still contribute.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim leaf = stage->DefinePrim(SdfPath("/Root/Leaf"));

        UsdProfilesClaimsAPI leafClaims = UsdProfilesClaimsAPI::Apply(leaf);
        leafClaims.SetCapabilityUsage(
            TfToken("vendor.unknown"), UsdProfilesTokens->soft);

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged.count("vendor.unknown") == 1);
        TF_AXIOM(merged["vendor.unknown"].Get<TfToken>()
                 == UsdProfilesTokens->soft);
    }

    printf("  TestDescendantAuthoredStrengths passed\n");
}

//----------------------------------------------------------------------------
// TestPopulateOrderIndependence
//
// Each prim contributes its authored classes, and hard for each capability it
// implies without authoring a class for it; the strongest class wins. So a
// soft claim on an ancestor doesn't lower a descendant's implication, and the
// result doesn't depend on which prims were populated first.
//----------------------------------------------------------------------------

static void
TestPopulateOrderIndependence()
{
    const TfToken cap("usd.core.colorspace");

    // /Asset claims soft; /Asset/Body implies the capability and authors
    // nothing.
    auto build = [&cap](UsdStageRefPtr* stage) {
        *stage = UsdStage::CreateInMemory();
        UsdPrim asset = (*stage)->DefinePrim(SdfPath("/Asset"));
        UsdPrim body = (*stage)->DefinePrim(SdfPath("/Asset/Body"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(body));
        UsdProfilesClaimsAPI::Apply(asset).SetCapabilityUsage(
            cap, UsdProfilesTokens->soft);
        return asset;
    };

    // Populating /Asset alone gives hard: /Body's implication counts.
    {
        UsdStageRefPtr stage;
        UsdPrim asset = build(&stage);
        VtDictionary merged =
            UsdProfilesClaimsAPI(asset).PopulateCapabilityUsages();
        TF_AXIOM(merged[cap.GetString()].Get<TfToken>()
                 == UsdProfilesTokens->hard);
    }

    // Populating /Asset/Body first gives the same result.
    {
        UsdStageRefPtr stage;
        UsdPrim asset = build(&stage);
        UsdProfilesClaimsAPI::Apply(
            stage->GetPrimAtPath(SdfPath("/Asset/Body")))
            .PopulateCapabilityUsages();
        VtDictionary merged =
            UsdProfilesClaimsAPI(asset).PopulateCapabilityUsages();
        TF_AXIOM(merged[cap.GetString()].Get<TfToken>()
                 == UsdProfilesTokens->hard);
    }

    // A soft claim on one implying prim doesn't lower an unclaimed sibling.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim asset = stage->DefinePrim(SdfPath("/Asset"));
        UsdPrim body = stage->DefinePrim(SdfPath("/Asset/Body"));
        UsdPrim arm = stage->DefinePrim(SdfPath("/Asset/Arm"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(body));
        TF_AXIOM(UsdColorSpaceAPI::Apply(arm));
        UsdProfilesClaimsAPI::Apply(body).SetCapabilityUsage(
            cap, UsdProfilesTokens->soft);
        VtDictionary merged =
            UsdProfilesClaimsAPI::Apply(asset).PopulateCapabilityUsages();
        TF_AXIOM(merged[cap.GetString()].Get<TfToken>()
                 == UsdProfilesTokens->hard);
    }

    // Claiming soft on every implying prim lowers the class, and
    // repopulating doesn't change it.
    {
        UsdStageRefPtr stage;
        UsdPrim asset = build(&stage);
        UsdProfilesClaimsAPI::Apply(
            stage->GetPrimAtPath(SdfPath("/Asset/Body")))
            .SetCapabilityUsage(cap, UsdProfilesTokens->soft);
        UsdProfilesClaimsAPI claims(asset);
        TF_AXIOM(claims.PopulateCapabilityUsages()[cap.GetString()]
                 .Get<TfToken>() == UsdProfilesTokens->soft);
        TF_AXIOM(claims.PopulateCapabilityUsages()[cap.GetString()]
                 .Get<TfToken>() == UsdProfilesTokens->soft);
    }

    printf("  TestPopulateOrderIndependence passed\n");
}

//----------------------------------------------------------------------------
// TestInstanceAggregation
//
// Implied capabilities are found inside an instance's prototype. The API
// schema is on a child of the referenced asset, so only the prototype's
// descendants imply it; the instance prim itself doesn't.
//----------------------------------------------------------------------------

static void
TestInstanceAggregation()
{
    UsdStageRefPtr stage = UsdStage::CreateInMemory();

    stage->DefinePrim(SdfPath("/Asset"));
    UsdPrim child = stage->DefinePrim(SdfPath("/Asset/Child"));
    TF_AXIOM(UsdColorSpaceAPI::Apply(child));

    UsdPrim inst = stage->DefinePrim(SdfPath("/Root/Inst"));
    inst.GetReferences().AddInternalReference(SdfPath("/Asset"));
    inst.SetInstanceable(true);
    TF_AXIOM(inst.IsInstance());
    TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(inst).empty());

    UsdProfilesClaimsAPI claims =
        UsdProfilesClaimsAPI::Apply(stage->GetPrimAtPath(SdfPath("/Root")));
    VtDictionary merged = claims.PopulateCapabilityUsages();
    TF_AXIOM(merged.count("usd.core.colorspace") == 1);
    TF_AXIOM(merged["usd.core.colorspace"].Get<TfToken>()
             == UsdProfilesTokens->hard);

    printf("  TestInstanceAggregation passed\n");
}

//----------------------------------------------------------------------------
// TestPrimImpliedCapabilities
//
// GetTypeImpliedCapabilities and GetPrimImpliedCapabilities, with and without
// a caller cache. Prim-type implications are covered in
// testUsdProfilesFileFormatImplication, whose test plugin declares a typed
// schema.
//----------------------------------------------------------------------------

static void
TestPrimImpliedCapabilities()
{
    const TfType csType =
        UsdSchemaRegistry::GetTypeFromName(TfToken("ColorSpaceAPI"));
    TF_AXIOM(!csType.IsUnknown());
    TF_AXIOM(UsdProfileRegistry::GetTypeImpliedCapabilities(csType)
             .count(TfToken("usd.core.colorspace")));

    // The caller's cache is filled on a miss and used on a hit.
    {
        UsdProfileRegistry::TypeCapabilityCache cache;
        TF_AXIOM(UsdProfileRegistry::GetTypeImpliedCapabilities(
                     csType, &cache).count(TfToken("usd.core.colorspace")));
        TF_AXIOM(cache.count(csType) == 1);
        cache[csType] = {TfToken("from.cache")};
        TF_AXIOM(UsdProfileRegistry::GetTypeImpliedCapabilities(csType, &cache)
                 == std::set<TfToken>({TfToken("from.cache")}));
    }

    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
    UsdPrim child = stage->DefinePrim(SdfPath("/Root/Child"));
    TF_AXIOM(UsdColorSpaceDefinitionAPI::Apply(child, TfToken("myCs")));

    // A multiple-apply schema implies by type, without the instance name.
    UsdProfileRegistry::PrimCapabilityCache cache;
    TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(child, &cache)
             == std::set<TfToken>({TfToken("usd.core.colorspace")}));
    TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(child)
             == std::set<TfToken>({TfToken("usd.core.colorspace")}));

    // Implications only: neither descendants nor authored usages count.
    UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
    claims.SetCapabilityUsage(TfToken("vendor.authored"),
                              UsdProfilesTokens->soft);
    TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(root, &cache)
             .empty());

    TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(UsdPrim())
             .empty());

    printf("  TestPrimImpliedCapabilities passed\n");
}

//----------------------------------------------------------------------------
// main
//----------------------------------------------------------------------------

int
main(int argc, char* argv[])
{
    printf("testUsdProfilesSchemaImplication\n");

    TestSeededCapabilityGraph();
    TestDirectRegistryQuery();
    TestMultiApplyDedupe();
    TestDefaultStrengthIsHard();
    TestAuthoredStrengthsAreRespected();
    TestEndToEndAggregator();
    TestDescendantAuthoredStrengths();
    TestPopulateOrderIndependence();
    TestInstanceAggregation();
    TestPrimImpliedCapabilities();

    printf("All tests passed\n");
    return 0;
}
