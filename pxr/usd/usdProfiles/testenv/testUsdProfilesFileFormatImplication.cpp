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
#include "pxr/usd/usd/references.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/sdf/layer.h"
#include "pxr/usd/sdf/path.h"
#include "pxr/usd/sdf/primSpec.h"
#include "pxr/base/arch/systemInfo.h"
#include "pxr/base/plug/plugin.h"
#include "pxr/base/plug/registry.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/tf/type.h"
#include "pxr/base/vt/dictionary.h"

#include <cstdio>
#include <set>
#include <string>

PXR_NAMESPACE_USING_DIRECTIVE

using QS = UsdProfileRegistry::QueryStatus;

//----------------------------------------------------------------------------
// SetupPlugins
//
// Registers the side-installed TestUsdProfilesPhonyFileFormat plugin. The
// build system installs it to UsdProfilesPlugins/lib/... next to this test.
//----------------------------------------------------------------------------

static void
SetupPlugins()
{
    const std::string pluginPath = TfStringCatPaths(
        TfGetPathName(ArchGetExecutablePath()),
        "UsdProfilesPlugins/lib/TestUsdProfilesPhonyFileFormat*/Resources/") + "/";

    PlugPluginPtrVector plugins =
        PlugRegistry::GetInstance().RegisterPlugins(pluginPath);

    TF_AXIOM(plugins.size() == 1);
    TF_AXIOM(plugins[0]->GetName() == "TestUsdProfilesPhonyFileFormat");
}

//----------------------------------------------------------------------------
// TestPhonyCapabilityGraph
//
// Verifies that TestUsdProfilesPhonyFileFormat_plugInfo.json seeds test,
// test.phony, and test.phony.fileformat in the capability graph.
//----------------------------------------------------------------------------

static void
TestPhonyCapabilityGraph()
{
    TF_AXIOM(UsdProfileRegistry::HasCapability(TfToken("test")));
    TF_AXIOM(UsdProfileRegistry::HasCapability(TfToken("test.phony")));
    TF_AXIOM(UsdProfileRegistry::HasCapability(
        TfToken("test.phony.fileformat")));

    // test.phony.fileformat transitively depends on test.
    TF_AXIOM(UsdProfileRegistry::HasPredecessor(
        TfToken("test.phony.fileformat"), TfToken("test"))
        == QS::ValidPath);

    printf("  TestPhonyCapabilityGraph passed\n");
}

//----------------------------------------------------------------------------
// TestFileFormatRegistryQuery
//
// Verifies GetTypeImpliedCapabilities returns the expected capability
// set for UsdProfilesTestPhonyFileFormat, and that unknown types return empty.
//----------------------------------------------------------------------------

static void
TestFileFormatRegistryQuery()
{
    // Unknown type returns empty.
    std::set<TfToken> empty =
        UsdProfileRegistry::GetTypeImpliedCapabilities(
            TfType::GetUnknownType());
    TF_AXIOM(empty.empty());

    // UsdProfilesTestPhonyFileFormat should imply test.phony.fileformat.
    TfType fmt = TfType::FindByName("UsdProfilesTestPhonyFileFormat");
    TF_AXIOM(!fmt.IsUnknown());

    std::set<TfToken> caps =
        UsdProfileRegistry::GetTypeImpliedCapabilities(fmt);
    TF_AXIOM(caps.count(TfToken("test.phony.fileformat")));

    // Cache: second call returns identical result.
    std::set<TfToken> caps2 =
        UsdProfileRegistry::GetTypeImpliedCapabilities(fmt);
    TF_AXIOM(caps == caps2);

    printf("  TestFileFormatRegistryQuery passed\n");
}

//----------------------------------------------------------------------------
// TestFileFormatAggregation
//
// Verifies that PopulateCapabilityUsages() picks up
// test.phony.fileformat when the stage has a .phony sublayer, with a default
// strength of "hard".
//----------------------------------------------------------------------------

static void
TestFileFormatAggregation(const std::string& phonyPath)
{
    // Stage with a .phony sublayer: capability appears at default "hard".
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        stage->GetRootLayer()->GetSubLayerPaths().push_back(phonyPath);
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();

        TF_AXIOM(merged.count("test.phony.fileformat") == 1);
        TF_AXIOM(merged["test.phony.fileformat"].UncheckedGet<TfToken>()
                 == UsdProfilesTokens->hard);
        TF_AXIOM(claims.GetCapabilityUsages() == merged);
    }

    // In-memory stage with no .phony sublayer: capability absent.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();

        TF_AXIOM(merged.count("test.phony.fileformat") == 0);
    }

    // Mixed: schema capability + file format capability in one traversal.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        stage->GetRootLayer()->GetSubLayerPaths().push_back(phonyPath);
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdColorSpaceAPI::Apply(root);

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();

        TF_AXIOM(merged.count("usd.core.colorspace") == 1);
        TF_AXIOM(merged.count("test.phony.fileformat") == 1);
        TF_AXIOM(merged["usd.core.colorspace"].UncheckedGet<TfToken>()
                 == UsdProfilesTokens->hard);
        TF_AXIOM(merged["test.phony.fileformat"].UncheckedGet<TfToken>()
                 == UsdProfilesTokens->hard);
    }

    // Authored strength wins: user declares enhancement for the file-format
    // implied capability before Populate runs.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        stage->GetRootLayer()->GetSubLayerPaths().push_back(phonyPath);
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        claims.SetCapabilityUsage(
            TfToken("test.phony.fileformat"), UsdProfilesTokens->enhancement);

        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged["test.phony.fileformat"].UncheckedGet<TfToken>()
                 == UsdProfilesTokens->enhancement);
    }

    printf("  TestFileFormatAggregation passed\n");
}

//----------------------------------------------------------------------------
// TestFileFormatImpliedByEveryPrim
//
// A sublayer of the root layer is in every prim's index, so every prim
// implies its format. A class authored only on the populated prim doesn't
// lower it; authoring it on every implying prim does.
//----------------------------------------------------------------------------

static void
TestFileFormatImpliedByEveryPrim(const std::string& phonyPath)
{
    const TfToken cap("test.phony.fileformat");

    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    stage->GetRootLayer()->GetSubLayerPaths().push_back(phonyPath);
    UsdPrim asset = stage->DefinePrim(SdfPath("/Asset"));
    UsdPrim body = stage->DefinePrim(SdfPath("/Asset/Body"));
    UsdPrim head = stage->DefinePrim(SdfPath("/Asset/Head"));
    TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(body).count(cap));
    TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(head).count(cap));

    UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(asset);
    claims.SetCapabilityUsage(cap, UsdProfilesTokens->soft);
    TF_AXIOM(claims.ComputeCapabilityUsages()[cap.GetString()]
             .UncheckedGet<TfToken>() == UsdProfilesTokens->hard);

    UsdProfilesClaimsAPI::Apply(body).SetCapabilityUsage(
        cap, UsdProfilesTokens->soft);
    TF_AXIOM(claims.ComputeCapabilityUsages()[cap.GetString()]
             .UncheckedGet<TfToken>() == UsdProfilesTokens->hard);

    UsdProfilesClaimsAPI::Apply(head).SetCapabilityUsage(
        cap, UsdProfilesTokens->soft);
    TF_AXIOM(claims.ComputeCapabilityUsages()[cap.GetString()]
             .UncheckedGet<TfToken>() == UsdProfilesTokens->soft);

    printf("  TestFileFormatImpliedByEveryPrim passed\n");
}

//----------------------------------------------------------------------------
// TestNullCache
//
// GetPrimImpliedCapabilities works without a caller cache, including for
// file-backed layers.
//----------------------------------------------------------------------------

static void
TestNullCache(const std::string& phonyPath)
{
    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    stage->GetRootLayer()->GetSubLayerPaths().push_back(phonyPath);
    UsdPrim root = stage->DefinePrim(SdfPath("/Root"));

    const std::set<TfToken> caps =
        UsdProfileRegistry::GetPrimImpliedCapabilities(root, nullptr);
    TF_AXIOM(caps.count(TfToken("test.phony.fileformat")));

    printf("  TestNullCache passed\n");
}

//----------------------------------------------------------------------------
// TestSharedFormatCache
//
// A cache shared across prims doesn't suppress the second prim's file-format
// implications.
//----------------------------------------------------------------------------

static void
TestSharedFormatCache(const std::string& phonyPath)
{
    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    stage->GetRootLayer()->GetSubLayerPaths().push_back(phonyPath);
    UsdPrim a = stage->DefinePrim(SdfPath("/A"));
    UsdPrim b = stage->DefinePrim(SdfPath("/B"));

    UsdProfileRegistry::PrimCapabilityCache cache;
    const std::set<TfToken> capsA =
        UsdProfileRegistry::GetPrimImpliedCapabilities(a, &cache);
    const std::set<TfToken> capsB =
        UsdProfileRegistry::GetPrimImpliedCapabilities(b, &cache);

    TF_AXIOM(capsA.count(TfToken("test.phony.fileformat")));
    TF_AXIOM(capsB.count(TfToken("test.phony.fileformat")));

    printf("  TestSharedFormatCache passed\n");
}

//----------------------------------------------------------------------------
// TestNullCacheNoFormat
//
// A file-backed stage whose layers do not imply capabilities must traverse
// the null-cache path without crashing and without inventing a capability.
//----------------------------------------------------------------------------

static void
TestNullCacheNoFormat()
{
    UsdStageRefPtr stage = UsdStage::CreateNew("noformat.usda");
    UsdPrim root = stage->DefinePrim(SdfPath("/Root"));

    const std::set<TfToken> caps =
        UsdProfileRegistry::GetPrimImpliedCapabilities(root, nullptr);
    TF_AXIOM(!caps.count(TfToken("test.phony.fileformat")));

    printf("  TestNullCacheNoFormat passed\n");
}

//----------------------------------------------------------------------------
// TestReferencedLayerFormat
//
// The file-format implication must follow a referenced layer whose own layer
// stack contains the file-format layer, including for prims that get no
// opinions from it.
//----------------------------------------------------------------------------

static void
TestReferencedLayerFormat(const std::string& phonyPath)
{
    SdfLayerRefPtr refLayer = SdfLayer::CreateNew("ref-with-phony.usda");
    TF_AXIOM(refLayer);
    refLayer->GetSubLayerPaths().push_back(phonyPath);
    SdfPrimSpec::New(refLayer, "Asset", SdfSpecifierDef);
    TF_AXIOM(refLayer->Save());

    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdPrim ref = stage->DefinePrim(SdfPath("/Ref"));
    ref.GetReferences().AddReference(
        "ref-with-phony.usda", SdfPath("/Asset"));
    TF_AXIOM(ref);

    const std::set<TfToken> caps =
        UsdProfileRegistry::GetPrimImpliedCapabilities(ref, nullptr);
    TF_AXIOM(caps.count(TfToken("test.phony.fileformat")));

    // The next two cases need the expanded prim index; the cached
    // GetPrimIndex() reports none of the referenced layers for them.

    // A child defined only locally has no specs in the referenced layers, so
    // the cached index culls the reference node.
    UsdPrim local = stage->DefinePrim(SdfPath("/Ref/Local"));
    TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(local)
             .count(TfToken("test.phony.fileformat")));

    // The cached index of a prototype's root prim is empty.
    UsdPrim inst = stage->DefinePrim(SdfPath("/Inst"));
    inst.GetReferences().AddReference(
        "ref-with-phony.usda", SdfPath("/Asset"));
    inst.SetInstanceable(true);
    UsdPrim proto = inst.GetPrototype();
    TF_AXIOM(proto);
    TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(proto)
             .count(TfToken("test.phony.fileformat")));

    printf("  TestReferencedLayerFormat passed\n");
}

//----------------------------------------------------------------------------
// TestPrimTypeImplication
//
// A prim's type implies the capabilities its schema declares. The test plugin
// declares the typed schema PhonyTyped, which implies test.phony.typed.
//----------------------------------------------------------------------------

static void
TestPrimTypeImplication(const std::string& phonyPath)
{
    const TfType typedType = TfType::FindByName("UsdProfilesTestPhonyTyped");
    TF_AXIOM(!typedType.IsUnknown());
    TF_AXIOM(UsdProfileRegistry::GetTypeImpliedCapabilities(typedType)
             == std::set<TfToken>({TfToken("test.phony.typed")}));

    // Prim type alone; the stage's only layer is anonymous.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        UsdPrim prim = stage->DefinePrim(SdfPath("/Typed"),
                                         TfToken("PhonyTyped"));
        TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(prim)
                 == std::set<TfToken>({TfToken("test.phony.typed")}));
    }

    // Prim type, an API schema, and a file format together, and the
    // aggregator picks the type's implication up from a descendant.
    {
        UsdStageRefPtr stage = UsdStage::CreateInMemory();
        stage->GetRootLayer()->GetSubLayerPaths().push_back(phonyPath);
        UsdPrim root = stage->DefinePrim(SdfPath("/Root"));
        UsdPrim prim = stage->DefinePrim(SdfPath("/Root/Typed"),
                                         TfToken("PhonyTyped"));
        TF_AXIOM(UsdColorSpaceAPI::Apply(prim));

        UsdProfileRegistry::PrimCapabilityCache cache;
        TF_AXIOM(UsdProfileRegistry::GetPrimImpliedCapabilities(prim, &cache)
                 == std::set<TfToken>({TfToken("test.phony.typed"),
                                       TfToken("usd.core.colorspace"),
                                       TfToken("test.phony.fileformat")}));

        UsdProfilesClaimsAPI claims = UsdProfilesClaimsAPI::Apply(root);
        VtDictionary merged = claims.PopulateCapabilityUsages();
        TF_AXIOM(merged.count("test.phony.typed") == 1);
        TF_AXIOM(merged["test.phony.typed"].UncheckedGet<TfToken>()
                 == UsdProfilesTokens->hard);
    }

    printf("  TestPrimTypeImplication passed\n");
}

int
main(int argc, char* argv[])
{
    SetupPlugins();

    // The TESTENV copies minimal.phony to CWD.
    const std::string phonyPath = "minimal.phony";

    printf("Running testUsdProfilesFileFormatImplication\n");
    TestPhonyCapabilityGraph();
    TestFileFormatRegistryQuery();
    TestFileFormatAggregation(phonyPath);
    TestFileFormatImpliedByEveryPrim(phonyPath);
    TestNullCache(phonyPath);
    TestSharedFormatCache(phonyPath);
    TestNullCacheNoFormat();
    TestReferencedLayerFormat(phonyPath);
    TestPrimTypeImplication(phonyPath);
    printf("All tests passed.\n");
    return 0;
}
