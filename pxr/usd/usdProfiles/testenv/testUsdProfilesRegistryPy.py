#!/pxrpythonsubst
#
# Copyright 2026 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

import unittest
from pxr import UsdProfiles

QS = UsdProfiles.ProfileRegistry.QueryStatus
PR = UsdProfiles.ProfileRegistry


def _load(filename):
    return PR._TestLoadFromFile(filename)

def _resultContains(results, cap):
    return any(r.capability == cap for r in results)

def _resultStatus(results, cap):
    for r in results:
        if r.capability == cap:
            return r.status
    raise AssertionError(f"Token '{cap}' not found in results")

def _resultTokensWithStatus(results, status):
    return [r.capability for r in results if r.status == status]


class TestBasicDAG(unittest.TestCase):
    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testBasicDAG.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_HasCapability(self):
        self.assertTrue(PR.HasCapability("usd"))
        self.assertTrue(PR.HasCapability("chain.a"))
        self.assertTrue(PR.HasCapability("merge.point"))
        self.assertFalse(PR.HasCapability("nonexistent"))

    def test_GetAllCapabilities(self):
        all_caps = PR.GetAllCapabilities()
        self.assertEqual(len(all_caps), 6)
        self.assertIn("usd", all_caps)
        self.assertIn("merge.point", all_caps)

    def test_GetPredecessors(self):
        self.assertEqual(PR.GetPredecessors("usd"), [])

        chainAPreds = PR.GetPredecessors("chain.a")
        self.assertEqual(len(chainAPreds), 1)
        self.assertEqual(chainAPreds[0].capability, "usd")
        self.assertEqual(chainAPreds[0].status, QS.ValidPath)

        mergePreds = PR.GetPredecessors("merge.point")
        self.assertEqual(len(mergePreds), 3)
        self.assertTrue(_resultContains(mergePreds, "chain.b"))
        self.assertTrue(_resultContains(mergePreds, "branch.left"))
        self.assertTrue(_resultContains(mergePreds, "branch.right"))
        self.assertEqual(_resultTokensWithStatus(mergePreds, QS.Deprecated), [])

    def test_Metadata(self):
        self.assertEqual(PR.GetDocString("usd"), "Root capability")
        self.assertEqual(PR.GetDocString("merge.point"),
                         "Merges chain and both branches")
        self.assertEqual(PR.GetDisplayName("chain.a"), "Chain A")
        self.assertEqual(PR.GetDisplayName("merge.point"), "Merge Point")
        self.assertEqual(PR.GetStyleForCapability("usd"), "core")
        self.assertEqual(PR.GetStyleForCapability("branch.left"), "extra")
        self.assertEqual(PR.GetSubgraphForCapability("usd"), "Foundation")
        self.assertEqual(PR.GetSubgraphForCapability("merge.point"), "Extensions")
        self.assertFalse(PR.IsProfile("usd"))

    def test_GetCapabilityMetadata(self):
        md = PR.GetCapabilityMetadata("chain.b")
        self.assertIn("docstring", md)
        self.assertEqual(md["docstring"], "Second link in chain")
        self.assertEqual(md["style"], "core")

    def test_GetCapabilityStyles(self):
        styles = PR.GetCapabilityStyles()
        self.assertEqual(len(styles), 2)
        self.assertIn("core", styles)
        self.assertIn("extra", styles)
        # (styles is a list of key names)


class TestDeprecation(unittest.TestCase):
    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testDeprecation.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_HydraV2(self):
        preds = PR.GetPredecessors("hydra.v2")
        self.assertEqual(len(preds), 2)
        self.assertTrue(_resultContains(preds, "hydra.base"))
        self.assertTrue(_resultContains(preds, "hydra.v1"))
        self.assertEqual(_resultStatus(preds, "hydra.base"), QS.ValidPath)
        self.assertEqual(_resultStatus(preds, "hydra.v1"), QS.Deprecated)

    def test_ShadeMaterial(self):
        preds = PR.GetPredecessors("shade.material")
        self.assertEqual(_resultStatus(preds, "shade.look"), QS.Deprecated)
        self.assertEqual(_resultStatus(preds, "shade.base"), QS.ValidPath)

    def test_PipelineMultiDeprecated(self):
        preds = PR.GetPredecessors("pipeline.v3")
        self.assertEqual(len(preds), 3)
        self.assertEqual(_resultStatus(preds, "hydra.base"), QS.ValidPath)
        self.assertEqual(_resultStatus(preds, "pipeline.v1"), QS.Deprecated)
        self.assertEqual(_resultStatus(preds, "pipeline.v2"), QS.Deprecated)
        self.assertEqual(len(_resultTokensWithStatus(preds, QS.Deprecated)), 2)

    def test_CleanLeaf(self):
        preds = PR.GetPredecessors("clean.leaf")
        self.assertEqual(_resultTokensWithStatus(preds, QS.Deprecated), [])


class TestValidation(unittest.TestCase):
    def setUp(self):
        PR._TestClear()

    def test_CycleDetection(self):
        ok, errors = _load("testCycleDetection.json")
        self.assertFalse(ok)
        self.assertTrue(any("cycle" in e for e in errors))

    def test_MissingPredecessor(self):
        ok, errors = _load("testMissingPredecessor.json")
        self.assertFalse(ok)
        self.assertTrue(any("nonexistent.capability" in e for e in errors))

    def test_NoUsdRoot(self):
        ok, errors = _load("testNoUsdRoot.json")
        self.assertFalse(ok)
        self.assertTrue(any("usd" in e for e in errors))

    def test_VersionZeroRejected(self):
        # Version 0 is implicit, so a registered _v0 name is a load error.
        ok, errors = _load("testVersionZero.json")
        self.assertFalse(ok)
        self.assertTrue(any("_v0" in e for e in errors))

    def test_FileNotFound(self):
        ok, errors = PR._TestLoadFromFile("this_file_does_not_exist.json")
        self.assertFalse(ok)
        self.assertTrue(any("Failed to open" in e for e in errors))


class TestEmptyGraph(unittest.TestCase):
    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testEmpty.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_Empty(self):
        self.assertEqual(PR.GetAllCapabilities(), set())
        self.assertFalse(PR.HasCapability("anything"))
        self.assertEqual(len(PR.GetCapabilityStyles()), 0)


class TestClear(unittest.TestCase):
    def test_Clear(self):
        PR._TestClear()
        ok, _ = _load("testBasicDAG.json")
        self.assertTrue(ok)
        self.assertNotEqual(PR.GetAllCapabilities(), set())
        PR._TestClear()
        self.assertEqual(PR.GetAllCapabilities(), set())
        self.assertFalse(PR.HasCapability("usd"))
        self.assertEqual(len(PR.GetCapabilityStyles()), 0)


class TestMultiPluginMerge(unittest.TestCase):
    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testMultiPluginMerged.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_CrossPluginEdges(self):
        geomPreds = PR.GetPredecessors("vendor.geom")
        self.assertEqual(len(geomPreds), 1)
        self.assertEqual(geomPreds[0].capability, "core.module")
        self.assertEqual(geomPreds[0].status, QS.ValidPath)

        renderPreds = PR.GetPredecessors("vendor.render")
        self.assertEqual(len(renderPreds), 2)
        self.assertTrue(_resultContains(renderPreds, "core.module"))
        self.assertTrue(_resultContains(renderPreds, "vendor.geom"))

    def test_StylesMerged(self):
        styles = PR.GetCapabilityStyles()  # list of key names
        self.assertIn("plugA", styles)
        self.assertIn("plugB", styles)
        self.assertEqual(PR.GetStyleForCapability("core.module"),
                         "plugA")
        self.assertEqual(PR.GetStyleForCapability("vendor.geom"),
                         "plugB")


class TestTransitivePredecessors(unittest.TestCase):
    def setUp(self):
        PR._TestClear()
        ok, _ = _load("testBasicDAG.json")
        self.assertTrue(ok)

    def test_Root(self):
        self.assertEqual(PR.GetTransitivePredecessors("usd"), [])

    def test_ChainA(self):
        trans = PR.GetTransitivePredecessors("chain.a")
        self.assertEqual(len(trans), 1)
        self.assertTrue(_resultContains(trans, "usd"))
        self.assertEqual(_resultStatus(trans, "usd"), QS.ValidPath)

    def test_ChainB(self):
        trans = PR.GetTransitivePredecessors("chain.b")
        self.assertEqual(len(trans), 2)
        self.assertEqual(_resultStatus(trans, "chain.a"), QS.ValidPath)
        self.assertEqual(_resultStatus(trans, "usd"), QS.ValidPath)

    def test_MergePoint(self):
        trans = PR.GetTransitivePredecessors("merge.point")
        self.assertEqual(len(trans), 5)
        for cap in ["chain.b", "chain.a", "usd", "branch.left", "branch.right"]:
            self.assertTrue(_resultContains(trans, cap))
        self.assertEqual(_resultTokensWithStatus(trans, QS.Deprecated), [])

    def test_Unknown(self):
        self.assertEqual(
            PR.GetTransitivePredecessors("nonexistent"), [])


class TestHasPredecessor(unittest.TestCase):
    def setUp(self):
        PR._TestClear()

    def test_BasicDAG(self):
        ok, _ = _load("testBasicDAG.json")
        self.assertTrue(ok)
        self.assertEqual(PR.HasPredecessor("chain.a", "usd"), QS.ValidPath)
        self.assertEqual(PR.HasPredecessor("chain.b", "usd"), QS.ValidPath)
        self.assertEqual(PR.HasPredecessor("merge.point", "usd"), QS.ValidPath)
        self.assertEqual(PR.HasPredecessor("usd", "chain.a"), QS.NoPath)
        self.assertEqual(PR.HasPredecessor("usd", "usd"), QS.NoPath)
        self.assertEqual(PR.HasPredecessor("nonexistent", "usd"), QS.NoPath)

    def test_Deprecation(self):
        ok, _ = _load("testDeprecation.json")
        self.assertTrue(ok)
        self.assertEqual(PR.HasPredecessor("hydra.v1", "hydra.base"), QS.ValidPath)
        self.assertEqual(PR.HasPredecessor("hydra.v2", "hydra.v1"), QS.Deprecated)
        self.assertEqual(PR.HasPredecessor("hydra.v2", "hydra.base"), QS.DeprecationConflict)
        self.assertEqual(PR.HasPredecessor("clean.leaf", "hydra.v1"), QS.Deprecated)
        self.assertEqual(PR.HasPredecessor("clean.leaf", "hydra.base"), QS.DeprecationConflict)



class TestUnknownCapabilityQueries(unittest.TestCase):
    def setUp(self):
        PR._TestClear()
        ok, _ = _load("testBasicDAG.json")
        self.assertTrue(ok)

    def _assertAllEmpty(self):
        bogus = "no.such.capability"
        empty = ""
        for tok in (bogus, empty):
            self.assertFalse(PR.HasCapability(tok))
            self.assertEqual(PR.GetPredecessors(tok), [])
            self.assertEqual(PR.GetTransitivePredecessors(tok), [])
            self.assertEqual(PR.HasPredecessor(tok, "usd"), QS.NoPath)
            self.assertEqual(PR.HasPredecessor("chain.b", tok), QS.NoPath)
            self.assertEqual(PR.GetDocString(tok), "")
            self.assertEqual(PR.GetDisplayName(tok), "")
            self.assertEqual(PR.GetStyleForCapability(tok), "")
            self.assertEqual(PR.GetSubgraphForCapability(tok), "")
            self.assertEqual(len(PR.GetCapabilityMetadata(tok)), 0)

    def test_WithLoadedGraph(self):
        self._assertAllEmpty()

    def test_AfterClear(self):
        PR._TestClear()
        self._assertAllEmpty()


class TestParseCapabilityVersion(unittest.TestCase):
    def setUp(self):
        PR._TestClear()

    def test_Unversioned(self):
        base, ver = PR.ParseCapabilityVersion("usd.physics")
        self.assertEqual(base, "usd.physics")
        self.assertEqual(ver, 0)

    def test_VersionZero(self):
        base, ver = PR.ParseCapabilityVersion("usd.physics_v0")
        self.assertEqual(base, "usd.physics")
        self.assertEqual(ver, 0)

    def test_StandardSuffix(self):
        base, ver = PR.ParseCapabilityVersion("usd.physics_v2")
        self.assertEqual(base, "usd.physics")
        self.assertEqual(ver, 2)

    def test_HigherVersion(self):
        base, ver = PR.ParseCapabilityVersion("yoyo.tool_v10")
        self.assertEqual(base, "yoyo.tool")
        self.assertEqual(ver, 10)

    def test_VInMiddle(self):
        base, ver = PR.ParseCapabilityVersion("usd._v2.geom")
        self.assertEqual(base, "usd._v2.geom")
        self.assertEqual(ver, 0)

    def test_VNoDigits(self):
        base, ver = PR.ParseCapabilityVersion("usd.foo_v")
        self.assertEqual(base, "usd.foo_v")
        self.assertEqual(ver, 0)

    def test_Empty(self):
        base, ver = PR.ParseCapabilityVersion("")
        self.assertEqual(base, "")
        self.assertEqual(ver, 0)

    def test_VFollowedByNonDigit(self):
        base, ver = PR.ParseCapabilityVersion("usd.foo_v2x")
        self.assertEqual(base, "usd.foo_v2x")
        self.assertEqual(ver, 0)


class TestResolveCapability(unittest.TestCase):
    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testVersioning.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_Resolve(self):
        # Unversioned name means any version: resolves to the highest form.
        self.assertEqual(PR.ResolveCapability("usd.physics"),
                         "usd.physics_v2")
        # _v0 names the unversioned node exactly.
        self.assertEqual(PR.ResolveCapability("usd.physics_v0"),
                         "usd.physics")
        # Versioned names are exact.
        self.assertEqual(PR.ResolveCapability("usd.physics_v2"),
                         "usd.physics_v2")
        self.assertEqual(PR.ResolveCapability("usd.physics_v1"), "")
        self.assertEqual(PR.ResolveCapability("usd.physics_v9"), "")
        self.assertEqual(PR.ResolveCapability("yoyo.tool"),
                         "yoyo.tool_v5")
        self.assertEqual(PR.ResolveCapability("yoyo.tool_v2"),
                         "yoyo.tool_v2")
        self.assertEqual(PR.ResolveCapability("yoyo.tool_v5"),
                         "yoyo.tool_v5")
        # No unversioned node, so _v0 matches nothing.
        self.assertEqual(PR.ResolveCapability("yoyo.tool_v0"), "")
        self.assertEqual(PR.ResolveCapability("usd.geom"),
                         "usd.geom")
        self.assertEqual(PR.ResolveCapability("usd.geom_v0"),
                         "usd.geom")
        self.assertEqual(PR.ResolveCapability("usd.geom_v9"), "")
        self.assertEqual(PR.ResolveCapability("usd"), "usd")
        self.assertEqual(PR.ResolveCapability("no.such_v9"), "")
        self.assertEqual(PR.ResolveCapability("no.such.cap"), "")
        self.assertEqual(PR.ResolveCapability(""), "")

    def test_HasCapabilityVersioned(self):
        self.assertTrue(PR.HasCapability("usd.physics"))
        self.assertTrue(PR.HasCapability("usd.physics_v0"))
        self.assertTrue(PR.HasCapability("usd.geom_v0"))
        self.assertTrue(PR.HasCapability("yoyo.tool"))
        self.assertTrue(PR.HasCapability("yoyo.tool_v2"))
        self.assertFalse(PR.HasCapability("yoyo.tool_v0"))
        self.assertFalse(PR.HasCapability("yoyo.tool_v3"))
        self.assertFalse(PR.HasCapability("usd.geom_v1"))
        self.assertFalse(PR.HasCapability("no.such"))


class TestVersioningQueries(unittest.TestCase):
    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testVersioning.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_HasPredecessorVersioned(self):
        self.assertEqual(PR.HasPredecessor("profile.sim", "usd.physics"), QS.ValidPath)
        self.assertEqual(PR.HasPredecessor("profile.sim", "yoyo.tool_v2"), QS.NoPath)
        self.assertEqual(PR.HasPredecessor("yoyo.tool", "yoyo.tool_v2"), QS.Deprecated)
        self.assertEqual(PR.HasPredecessor("usd.physics", "usd.geom"), QS.DeprecationConflict)
        self.assertEqual(PR.HasPredecessor("usd.physics", "usd"), QS.DeprecationConflict)
        # _v0 reaches the literal unversioned node, via the deprecated edge
        # from usd.physics_v2.
        self.assertEqual(PR.HasPredecessor("profile.sim", "usd.physics_v0"), QS.Deprecated)

    def test_CoversCapabilitiesVersioned(self):
        required = ["usd.geom", "usd.physics"]
        status, results = PR.CoversCapabilities("profile.sim", required)
        self.assertEqual(status, QS.DeprecationConflict)
        self.assertEqual(len(results), 2)
        self.assertEqual(results[0].capability, "usd.geom")
        self.assertEqual(results[0].status, QS.DeprecationConflict)
        self.assertEqual(results[1].capability, "usd.physics_v2")
        self.assertEqual(results[1].status, QS.ValidPath)

    def test_LookupQueriesResolve(self):
        # "usd.physics" finds usd.physics_v2.
        preds = PR.GetPredecessors("usd.physics")
        self.assertEqual({(r.capability, r.status) for r in preds},
                         {("usd.geom", QS.ValidPath),
                          ("usd.physics", QS.Deprecated)})
        # "usd.physics_v0" finds the unversioned node.
        preds = PR.GetPredecessors("usd.physics_v0")
        self.assertEqual({(r.capability, r.status) for r in preds},
                         {("usd.geom", QS.ValidPath)})
        self.assertEqual(len(PR.GetPredecessors("usd.physics_v1")), 0)

        self.assertEqual(len(PR.GetTransitivePredecessors("usd.physics")), 3)
        self.assertEqual(len(PR.GetTransitivePredecessors("usd.physics_v0")), 2)
        self.assertEqual(len(PR.GetTransitivePredecessors("usd.physics_v1")), 0)

        self.assertEqual(PR.GetCapabilityMetadata("usd.physics")["name"],
                         "USD Physics v2")
        self.assertEqual(PR.GetCapabilityMetadata("usd.physics_v0")["name"],
                         "USD Physics")
        self.assertEqual(PR.GetCapabilityMetadata("usd.physics_v1"), {})

        self.assertEqual(PR.GetDisplayName("usd.physics"), "USD Physics v2")
        self.assertEqual(PR.GetDisplayName("usd.physics_v0"), "USD Physics")
        self.assertEqual(PR.GetDocString("usd.physics_v1"), "")

        self.assertTrue(PR.IsProfile("profile.sim"))
        self.assertTrue(PR.IsProfile("profile.sim_v0"))
        self.assertFalse(PR.IsProfile("profile.sim_v1"))

    def test_DocGenerationUsesAuthoredNodes(self):
        # The doc generator describes each registered node as authored, so
        # usd.physics keeps its own name and edges.
        dot = UsdProfiles.ProfilesDot()
        self.assertIn('label="USD Physics\\nusd.physics"', dot)
        self.assertIn("usd_physics -> usd_geom;", dot)
        self.assertNotIn("usd_physics -> usd_physics", dot)
        self.assertIn("usd_physics_v2 -> usd_physics [style=dashed];", dot)

    def test_UnversionedPerspective(self):
        status, _ = PR.CoversCapabilities("usd.physics", ["usd.geom"])
        self.assertEqual(status, QS.DeprecationConflict)



if __name__ == '__main__':
    unittest.main()


