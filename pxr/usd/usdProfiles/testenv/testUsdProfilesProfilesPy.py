#!/pxrpythonsubst
#
# Copyright 2026 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

import unittest
from pxr import Usd, UsdProfiles

QS = UsdProfiles.ProfileRegistry.QueryStatus
PR = UsdProfiles.ProfileRegistry
CA = UsdProfiles.ClaimsAPI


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


class TestGetAllProfiles(unittest.TestCase):
    """GetAllProfiles() returns only capabilities tagged isProfile=true."""

    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testIsProfile.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_ReturnsOnlyProfileNodes(self):
        profiles = PR.GetAllProfiles()
        self.assertEqual(len(profiles), 2)
        self.assertIn("usd.core.26.03", profiles)
        self.assertIn("usd.core.26.11", profiles)

    def test_NonProfilesExcluded(self):
        profiles = PR.GetAllProfiles()
        self.assertNotIn("usd", profiles)
        self.assertNotIn("usd.geom", profiles)
        self.assertNotIn("usd.geom.mesh", profiles)

    def test_EmptyRegistry(self):
        PR._TestClear()
        ok, errors = _load("testEmpty.json")
        self.assertTrue(ok)
        self.assertEqual(PR.GetAllProfiles(), set())

    def test_SubsetOfAllCapabilities(self):
        profiles = PR.GetAllProfiles()
        all_caps = PR.GetAllCapabilities()
        self.assertTrue(profiles.issubset(all_caps))
        self.assertLess(len(profiles), len(all_caps))


class TestIsProfile(unittest.TestCase):
    """Factored from testUsdProfilesRegistry: IsProfile() reflects isProfile flag."""

    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testIsProfile.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_ProfileNodes(self):
        self.assertTrue(PR.IsProfile("usd.core.26.03"))
        self.assertTrue(PR.IsProfile("usd.core.26.11"))

    def test_NonProfileNodes(self):
        self.assertFalse(PR.IsProfile("usd"))
        self.assertFalse(PR.IsProfile("usd.geom"))
        self.assertFalse(PR.IsProfile("usd.geom.mesh"))
        self.assertFalse(PR.IsProfile("no.such.capability"))
        self.assertFalse(PR.IsProfile(""))

    def test_NormalQueriesUnaffected(self):
        self.assertTrue(PR.HasCapability("usd.core.26.03"))
        self.assertTrue(PR.HasCapability("usd.core.26.11"))
        self.assertEqual(PR.HasPredecessor("usd.core.26.03", "usd"), QS.ValidPath)
        self.assertEqual(
            PR.HasPredecessor("usd.core.26.11", "usd.core.26.03"), QS.Deprecated)


class TestCoversCapabilities(unittest.TestCase):
    """Factored from testUsdProfilesRegistry: full CoversCapabilities contract."""

    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testProfileVersions.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_AllValid(self):
        required = ["usd.geom.mesh", "usd"]
        status, results = PR.CoversCapabilities("profile.25.11", required)
        self.assertEqual(status, QS.ValidPath)
        self.assertEqual(len(results), 2)
        self.assertEqual(_resultStatus(results, "usd.geom.mesh"), QS.ValidPath)
        self.assertEqual(_resultStatus(results, "usd"), QS.ValidPath)

    def test_MixedDeprecation(self):
        required = ["usd.geom.nurbs", "usd.geom.mesh"]
        status, results = PR.CoversCapabilities("profile.26.08", required)
        self.assertEqual(status, QS.DeprecationConflict)
        self.assertEqual(_resultStatus(results, "usd.geom.nurbs"), QS.ValidPath)
        self.assertEqual(_resultStatus(results, "usd.geom.mesh"), QS.DeprecationConflict)

    def test_Unreachable(self):
        required = ["usd.geom.mesh", "no.such.cap"]
        status, results = PR.CoversCapabilities("profile.25.11", required)
        self.assertEqual(status, QS.NoPath)
        self.assertEqual(len(results), 2)
        self.assertEqual(_resultStatus(results, "usd.geom.mesh"), QS.ValidPath)
        self.assertEqual(_resultStatus(results, "no.such.cap"), QS.NoPath)

    def test_EmptyRequired(self):
        status, _ = PR.CoversCapabilities("profile.25.11", [])
        self.assertEqual(status, QS.NoPath)

    def test_UnknownPerspective(self):
        status, _ = PR.CoversCapabilities("no.such.profile", ["usd.geom.mesh"])
        self.assertEqual(status, QS.NoPath)

    def test_DeprecatedOnly(self):
        required = ["profile.25.11"]
        status, results = PR.CoversCapabilities("profile.26.08", required)
        self.assertEqual(status, QS.Deprecated)
        self.assertEqual(results[0].status, QS.Deprecated)

    # profile.25.11 reaches usd.geom.mesh and usd, but not usd.geom.nurbs.

    def test_Excepted(self):
        required = ["usd.geom.nurbs", "usd"]
        excepted = ["usd.geom.nurbs"]
        status, results = PR.CoversCapabilities("profile.25.11", required, excepted)
        self.assertEqual(status, QS.NoPath)
        self.assertEqual(_resultStatus(results, "usd.geom.nurbs"), QS.Excepted)
        self.assertEqual(_resultStatus(results, "usd"), QS.ValidPath)

    def test_ExceptedAllowed(self):
        required = ["usd.geom.nurbs", "usd"]
        excepted = ["usd.geom.nurbs"]
        status, results = PR.CoversCapabilities(
            "profile.25.11", required, excepted, allowExceptions=True)
        self.assertEqual(status, QS.Excepted)
        self.assertEqual(_resultStatus(results, "usd.geom.nurbs"), QS.Excepted)
        self.assertEqual(_resultStatus(results, "usd"), QS.ValidPath)

    def test_ExceptionOnReachedCapabilityHasNoEffect(self):
        required = ["usd.geom.mesh", "usd"]
        excepted = ["usd.geom.mesh"]
        for allow in (False, True):
            status, results = PR.CoversCapabilities(
                "profile.25.11", required, excepted, allowExceptions=allow)
            self.assertEqual(status, QS.ValidPath)
            self.assertEqual(_resultStatus(results, "usd.geom.mesh"),
                             QS.ValidPath)

    def test_ExceptedNotInRequired(self):
        required = ["usd.geom.mesh"]
        excepted = ["usd.geom.nurbs"]
        status, _ = PR.CoversCapabilities("profile.25.11", required, excepted)
        self.assertEqual(status, QS.ValidPath)


class TestSatisfiesCapabilities(unittest.TestCase):
    """SatisfiesCapabilities: does a provided set meet a target's needs?"""

    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testVersioning.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_Satisfied(self):
        status, results = PR.SatisfiesCapabilities(
            "usd.physics_v0", ["usd.physics_v0", "usd.geom", "usd"])
        self.assertEqual(status, QS.ValidPath)
        self.assertEqual(sorted(r.capability for r in results),
                         ["usd", "usd.geom", "usd.physics"])

    def test_PredecessorsProvided(self):
        # Claiming only the original usd.physics provides usd.geom and usd.
        status, results = PR.SatisfiesCapabilities(
            "usd.physics_v0", ["usd.physics_v0"])
        self.assertEqual(status, QS.ValidPath)
        self.assertEqual(sorted(r.capability for r in results),
                         ["usd", "usd.geom", "usd.physics"])

    def test_UnversionedProvidedIsLatest(self):
        # usd.physics means usd.physics_v2, whose deprecated edge provides
        # the original.
        status, _ = PR.SatisfiesCapabilities("usd.physics_v0", ["usd.physics"])
        self.assertEqual(status, QS.ValidPath)
        # The original doesn't provide usd.physics_v2.
        status, results = PR.SatisfiesCapabilities(
            "usd.physics", ["usd.physics_v0"])
        self.assertEqual(status, QS.NoPath)
        self.assertEqual(_resultStatus(results, "usd.physics_v2"), QS.NoPath)

    def test_ProfileProvidesNothing(self):
        ok, errors = _load("testUsageClasses.json")
        self.assertTrue(ok, errors)
        status, results = PR.SatisfiesCapabilities(
            "profile.basic", ["profile.basic"])
        self.assertEqual(status, QS.NoPath)
        self.assertEqual(sorted(r.capability for r in results),
                         ["usd", "usd.hard"])

    def test_UnknownTarget(self):
        status, results = PR.SatisfiesCapabilities("no.such.cap", ["usd"])
        self.assertEqual(status, QS.NoPath)
        self.assertEqual(results, [])


class TestDeprecationPerspective(unittest.TestCase):
    """Factored from testUsdProfilesRegistry: deprecation is perspective-aware."""

    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testProfileVersions.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])

    def test_Perspective(self):
        self.assertEqual(
            PR.HasPredecessor("profile.25.11", "usd.geom.mesh"), QS.ValidPath)
        self.assertEqual(
            PR.HasPredecessor("profile.26.08", "profile.25.11"), QS.Deprecated)
        self.assertEqual(
            PR.HasPredecessor("profile.26.08", "usd.geom.nurbs"), QS.ValidPath)
        self.assertEqual(
            PR.HasPredecessor("profile.26.08", "usd.geom.mesh"), QS.DeprecationConflict)


class TestIsCompatibleWith(unittest.TestCase):
    """End-to-end ClaimsAPI.IsCompatibleWith via in-memory stage + loaded registry."""

    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testProfileVersions.json")
        self.assertTrue(ok)
        self.assertEqual(errors, [])
        self.stage = Usd.Stage.CreateInMemory()
        prim = self.stage.DefinePrim("/TestPrim")
        self.api = CA.Apply(prim)
        self.api.SetCapabilityUsage("usd.geom.mesh", "hard")
        self.api.SetCapabilityUsage("usd", "hard")

    def test_ProfileNotDeclared(self):
        status, _ = self.api.IsCompatibleWith("profile.25.11")
        self.assertEqual(status, QS.NoPath)

    def test_ValidPath(self):
        self.api.SetProfileCompatible("profile.25.11")
        status, results = self.api.IsCompatibleWith("profile.25.11")
        self.assertEqual(status, QS.ValidPath)
        self.assertEqual(len(results), 2)
        caps = [r.capability for r in results]
        self.assertIn("usd.geom.mesh", caps)
        self.assertIn("usd", caps)
        self.assertTrue(all(r.status == QS.ValidPath for r in results))

    def test_WithExceptions(self):
        # profile.25.11 doesn't reach usd.geom.nurbs.
        self.api.SetCapabilityUsage("usd.geom.nurbs", "hard")
        self.api.SetProfileCompatibleWithExceptions(
            "profile.25.11", ["usd.geom.nurbs"])
        status, results = self.api.IsCompatibleWith("profile.25.11")
        self.assertEqual(status, QS.NoPath)
        self.assertEqual(_resultStatus(results, "usd.geom.nurbs"), QS.Excepted)

    def test_WithExceptionsAllowed(self):
        self.api.SetCapabilityUsage("usd.geom.nurbs", "hard")
        self.api.SetProfileCompatibleWithExceptions(
            "profile.25.11", ["usd.geom.nurbs"])
        status, results = self.api.IsCompatibleWith(
            "profile.25.11", allowExceptions=True)
        self.assertEqual(status, QS.Excepted)
        self.assertEqual(_resultStatus(results, "usd.geom.nurbs"), QS.Excepted)
        self.assertEqual(_resultStatus(results, "usd.geom.mesh"), QS.ValidPath)

    def test_StaleExceptionHasNoEffect(self):
        # profile.26.08 reaches usd.geom.mesh, so the exception doesn't apply.
        self.api.SetProfileCompatibleWithExceptions(
            "profile.26.08", ["usd.geom.mesh"])
        for allow in (False, True):
            status, results = self.api.IsCompatibleWith(
                "profile.26.08", allowExceptions=allow)
            self.assertEqual(status, QS.DeprecationConflict)
            self.assertEqual(_resultStatus(results, "usd.geom.mesh"),
                             QS.DeprecationConflict)

    def test_Satisfies(self):
        # No compatibility entry is needed.
        status, results = self.api.Satisfies("usd.geom.mesh")
        self.assertEqual(status, QS.ValidPath)
        self.assertEqual(sorted(r.capability for r in results),
                         ["usd", "usd.geom.mesh"])
        status, results = self.api.Satisfies("usd.geom.nurbs")
        self.assertEqual(status, QS.NoPath)
        self.assertEqual(_resultStatus(results, "usd.geom.nurbs"), QS.NoPath)

    def test_SatisfiesLeafClaim(self):
        prim = self.stage.DefinePrim("/LeafOnly")
        api = CA.Apply(prim)
        api.SetCapabilityUsage("usd.geom.nurbs", "hard")
        status, results = api.Satisfies("usd.geom.nurbs")
        self.assertEqual(status, QS.ValidPath)
        self.assertEqual(sorted(r.capability for r in results),
                         ["usd", "usd.geom.mesh", "usd.geom.nurbs"])

    def test_NoCaps_NoPath(self):
        prim2 = self.stage.DefinePrim("/NoCaps")
        api2 = CA.Apply(prim2)
        api2.SetProfileCompatible("profile.25.11")
        status, _ = api2.IsCompatibleWith("profile.25.11")
        self.assertEqual(status, QS.NoPath)


class TestLaterProfilesAndSupport(unittest.TestCase):
    """A declaration counts for later profiles; IsSupportedBy needs none."""

    def setUp(self):
        PR._TestClear()
        ok, errors = _load("testIsProfile.json")
        self.assertTrue(ok, errors)
        self.stage = Usd.Stage.CreateInMemory()
        self.api = CA.Apply(self.stage.DefinePrim("/Asset"))
        self.api.SetCapabilityUsage("usd.geom", "hard")

    def test_DeclarationCountsForLaterProfile(self):
        self.api.SetProfileCompatible("usd.core.26.03")
        status, _ = self.api.IsCompatibleWith("usd.core.26.11")
        self.assertEqual(status, QS.DeprecationConflict)

    def test_DeclarationDoesNotCountForEarlierProfile(self):
        self.api.SetProfileCompatible("usd.core.26.11")
        status, _ = self.api.IsCompatibleWith("usd.core.26.03")
        self.assertEqual(status, QS.NoPath)

    def test_IsSupportedBy(self):
        status, _ = self.api.IsSupportedBy("usd.core.26.03")
        self.assertEqual(status, QS.ValidPath)
        self.api.SetCapabilityUsage("usd.future.feature", "hard")
        status, results = self.api.IsSupportedBy("usd.core.26.03")
        self.assertEqual(status, QS.NoPath)
        self.assertEqual(_resultStatus(results, "usd.future.feature"),
                         QS.NoPath)


if __name__ == '__main__':
    unittest.main()
