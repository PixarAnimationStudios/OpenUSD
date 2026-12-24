//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/usd/usdProfiles/profileRegistry.h"
#include "pxr/usd/usdProfiles/claimsAPI.h"
#include "pxr/usd/usd/references.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/sdf/path.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/diagnosticTrap.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/vt/array.h"
#include "pxr/base/vt/dictionary.h"

#include <cstdio>
#include <string>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE
USDPROFILES_API void Usd_ProfilesRegistryTestClear();
USDPROFILES_API bool Usd_ProfilesRegistryTestLoadFromFile(
    const std::string& filePath,
    std::vector<std::string>* errors = nullptr);
PXR_NAMESPACE_CLOSE_SCOPE

PXR_NAMESPACE_USING_DIRECTIVE

using CR = UsdProfileRegistry::CapabilityResult;
using QS = UsdProfileRegistry::QueryStatus;

// Load a test fixture, dismissing any diagnostics the loader posts. Tests
// check the returned errors instead. Output will show only failing TF_AXIOMS.
static bool
_LoadFixture(const std::string& filePath, std::vector<std::string>* errors)
{
    TfDiagnosticTrap trap;
    const bool ok = Usd_ProfilesRegistryTestLoadFromFile(filePath, errors);
    trap.Clear();
    return ok;
}

static bool
_ResultContains(const std::set<CR>& v, const TfToken& t)
{
    for (const auto& r : v) {
        if (r.capability == t) return true;
    }
    return false;
}

static QS
_ResultStatus(const std::set<CR>& v, const TfToken& t)
{
    for (const auto& r : v) {
        if (r.capability == t) return r.status;
    }
    TF_AXIOM(false);
    return QS::NoPath;
}

//----------------------------------------------------------------------------
// TestIsProfile
//
// Factored from testUsdProfilesRegistry: verifies IsProfile() correctly
// reflects the "isProfile": true flag and leaves non-profile nodes false.
//----------------------------------------------------------------------------

static void
TestIsProfile()
{
    std::vector<std::string> errors;
    bool ok = _LoadFixture("testIsProfile.json", &errors);
    TF_AXIOM(ok);
    TF_AXIOM(errors.empty());

    TF_AXIOM( UsdProfileRegistry::IsProfile(TfToken("usd.core.26.03")));
    TF_AXIOM( UsdProfileRegistry::IsProfile(TfToken("usd.core.26.11")));
    TF_AXIOM(!UsdProfileRegistry::IsProfile(TfToken("usd")));
    TF_AXIOM(!UsdProfileRegistry::IsProfile(TfToken("usd.geom")));
    TF_AXIOM(!UsdProfileRegistry::IsProfile(TfToken("usd.geom.mesh")));
    TF_AXIOM(!UsdProfileRegistry::IsProfile(TfToken("no.such.capability")));
    TF_AXIOM(!UsdProfileRegistry::IsProfile(TfToken()));

    // IsProfile doesn't affect normal capability queries
    TF_AXIOM(UsdProfileRegistry::HasCapability(TfToken("usd.core.26.03")));
    TF_AXIOM(UsdProfileRegistry::HasCapability(TfToken("usd.core.26.11")));
    TF_AXIOM(UsdProfileRegistry::HasPredecessor(
        TfToken("usd.core.26.03"), TfToken("usd")) == QS::ValidPath);
    // Profile supersession: 26.11 deprecates 26.03
    TF_AXIOM(UsdProfileRegistry::HasPredecessor(
        TfToken("usd.core.26.11"), TfToken("usd.core.26.03")) == QS::Deprecated);

    printf("  TestIsProfile passed\n");
}

//----------------------------------------------------------------------------
// TestCoversCapabilities
//
// Factored from testUsdProfilesRegistry: verifies the full contract of
// CoversCapabilities: aggregate status, per-result population, excepted caps.
//
// Graph (testProfileVersions.json):
//   usd <- usd.geom.mesh <- usd.geom.nurbs
//                        <- profile.25.11
//   profile.26.08 <- usd.geom.nurbs (valid)
//                 <- profile.25.11  (deprecated)
//----------------------------------------------------------------------------

static void
TestCoversCapabilities()
{
    std::vector<std::string> errors;
    bool ok = _LoadFixture("testProfileVersions.json", &errors);
    TF_AXIOM(ok);
    TF_AXIOM(errors.empty());

    // All required caps reachable via valid paths
    {
        std::set<TfToken> required = {
            TfToken("usd.geom.mesh"), TfToken("usd"),
        };
        std::set<CR> results;
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.25.11"), required, {}, &results);
        TF_AXIOM(status == QS::ValidPath);
        TF_AXIOM(results.size() == 2);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh")) == QS::ValidPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd")) == QS::ValidPath);
    }

    // Mixed: valid + deprecated -> DeprecationConflict aggregate
    {
        std::set<TfToken> required = {
            TfToken("usd.geom.nurbs"), TfToken("usd.geom.mesh"),
        };
        std::set<CR> results;
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.26.08"), required, {}, &results);
        TF_AXIOM(status == QS::DeprecationConflict);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.nurbs")) == QS::ValidPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh")) == QS::DeprecationConflict);
    }

    // One cap unreachable -> NoPath aggregate, results still fully populated
    {
        std::set<TfToken> required = {
            TfToken("usd.geom.mesh"), TfToken("no.such.cap"),
        };
        std::set<CR> results;
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.25.11"), required, {}, &results);
        TF_AXIOM(status == QS::NoPath);
        TF_AXIOM(results.size() == 2);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh")) == QS::ValidPath);
        TF_AXIOM(_ResultStatus(results, TfToken("no.such.cap")) == QS::NoPath);
    }

    // Empty required -> NoPath
    {
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.25.11"), {});
        TF_AXIOM(status == QS::NoPath);
    }

    // Unknown perspective -> NoPath
    {
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("no.such.profile"), {TfToken("usd.geom.mesh")});
        TF_AXIOM(status == QS::NoPath);
    }

    // Deprecated path only -> Deprecated aggregate
    {
        std::set<TfToken> required = {TfToken("profile.25.11")};
        std::set<CR> results;
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.26.08"), required, {}, &results);
        TF_AXIOM(status == QS::Deprecated);
        TF_AXIOM(_ResultStatus(results, TfToken("profile.25.11")) == QS::Deprecated);
    }

    // profile.25.11 reaches usd.geom.mesh and usd, but not usd.geom.nurbs.

    // Excepted cap the perspective doesn't reach: per-result Excepted,
    // aggregate NoPath
    {
        std::set<TfToken> required = {
            TfToken("usd.geom.nurbs"), TfToken("usd"),
        };
        std::set<TfToken> ex = {TfToken("usd.geom.nurbs")};
        std::set<CR> results;
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.25.11"), required, ex, &results);
        TF_AXIOM(status == QS::NoPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.nurbs")) == QS::Excepted);
        TF_AXIOM(_ResultStatus(results, TfToken("usd")) == QS::ValidPath);
    }

    // Excepted cap the perspective reaches: the exception has no effect
    {
        std::set<TfToken> required = {
            TfToken("usd.geom.mesh"), TfToken("usd"),
        };
        std::set<TfToken> ex = {TfToken("usd.geom.mesh")};
        std::set<CR> results;
        for (bool allow : {false, true}) {
            QS status = UsdProfileRegistry::CoversCapabilities(
                TfToken("profile.25.11"), required, ex, &results, allow);
            TF_AXIOM(status == QS::ValidPath);
            TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh"))
                     == QS::ValidPath);
        }
    }

    // Excepted cap not in required: no effect
    {
        std::set<TfToken> required = {TfToken("usd.geom.mesh")};
        std::set<TfToken> ex = {TfToken("usd.geom.nurbs")};
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.25.11"), required, ex);
        TF_AXIOM(status == QS::ValidPath);
    }

    // allowExceptions: excepted caps are excused, and the aggregate is
    // Excepted
    {
        std::set<TfToken> required = {
            TfToken("usd.geom.nurbs"), TfToken("usd"),
        };
        std::set<TfToken> ex = {TfToken("usd.geom.nurbs")};
        std::set<CR> results;
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.25.11"), required, ex, &results,
            /* allowExceptions */ true);
        TF_AXIOM(status == QS::Excepted);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.nurbs")) == QS::Excepted);
        TF_AXIOM(_ResultStatus(results, TfToken("usd")) == QS::ValidPath);
    }

    // An exception also applies to an unknown capability, which no
    // perspective reaches
    {
        std::set<TfToken> required = {TfToken("no.such.cap"), TfToken("usd")};
        std::set<TfToken> ex = {TfToken("no.such.cap")};
        std::set<CR> results;
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.25.11"), required, ex, &results, true);
        TF_AXIOM(status == QS::Excepted);
        TF_AXIOM(_ResultStatus(results, TfToken("no.such.cap")) == QS::Excepted);
    }

    // allowExceptions doesn't excuse a cap that isn't excepted
    {
        std::set<TfToken> required = {
            TfToken("usd.geom.nurbs"), TfToken("no.such.cap"),
        };
        std::set<TfToken> ex = {TfToken("usd.geom.nurbs")};
        QS status = UsdProfileRegistry::CoversCapabilities(
            TfToken("profile.25.11"), required, ex, nullptr, true);
        TF_AXIOM(status == QS::NoPath);
    }

    printf("  TestCoversCapabilities passed\n");
}

//----------------------------------------------------------------------------
// TestDeprecationPerspective
//
// Factored from testUsdProfilesRegistry: deprecation is perspective-aware.
// profile.26.08 sees usd.geom.mesh as DeprecationConflict because it reaches
// it via both the deprecated profile.25.11 edge and the valid nurbs->mesh path.
//----------------------------------------------------------------------------

static void
TestDeprecationPerspective()
{
    std::vector<std::string> errors;
    bool ok = _LoadFixture("testProfileVersions.json", &errors);
    TF_AXIOM(ok);
    TF_AXIOM(errors.empty());

    TF_AXIOM(UsdProfileRegistry::HasPredecessor(
        TfToken("profile.25.11"), TfToken("usd.geom.mesh")) == QS::ValidPath);
    TF_AXIOM(UsdProfileRegistry::HasPredecessor(
        TfToken("profile.26.08"), TfToken("profile.25.11")) == QS::Deprecated);
    TF_AXIOM(UsdProfileRegistry::HasPredecessor(
        TfToken("profile.26.08"), TfToken("usd.geom.nurbs")) == QS::ValidPath);
    TF_AXIOM(UsdProfileRegistry::HasPredecessor(
        TfToken("profile.26.08"), TfToken("usd.geom.mesh")) == QS::DeprecationConflict);

    printf("  TestDeprecationPerspective passed\n");
}

//----------------------------------------------------------------------------
// TestIsCompatibleWith
//
// End-to-end test of ClaimsAPI::IsCompatibleWith:
//   1. Load a registry (testProfileVersions.json).
//   2. Apply ClaimsAPI to an in-memory prim, record capability usages.
//   3. Declare profile compatibility (with and without exceptions).
//   4. Call IsCompatibleWith and check the QueryStatus and per-cap results.
//----------------------------------------------------------------------------

static void
TestIsCompatibleWith()
{
    std::vector<std::string> errors;
    bool ok = _LoadFixture("testProfileVersions.json", &errors);
    TF_AXIOM(ok);
    TF_AXIOM(errors.empty());

    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdPrim prim = stage->DefinePrim(SdfPath("/TestPrim"));
    UsdProfilesClaimsAPI api = UsdProfilesClaimsAPI::Apply(prim);
    TF_AXIOM(api);

    // Record capability usages
    api.SetCapabilityUsage(TfToken("usd.geom.mesh"), TfToken("hard"));
    api.SetCapabilityUsage(TfToken("usd"),           TfToken("hard"));

    // Profile not declared: NoPath without consulting the registry, and
    // any caller-supplied results are cleared.
    {
        std::set<CR> results = {
            {TfToken("stale.cap"), QS::NoPath},
        };
        TF_AXIOM(api.IsCompatibleWith(
            TfToken("profile.25.11"), &results) == QS::NoPath);
        TF_AXIOM(results.empty());
    }

    // Declare fully compatible; profile.25.11 covers both caps validly
    api.SetProfileCompatible(TfToken("profile.25.11"));
    {
        std::set<CR> results = {
            {TfToken("stale.cap"), QS::NoPath},
        };
        QS status = api.IsCompatibleWith(TfToken("profile.25.11"), &results);
        TF_AXIOM(status == QS::ValidPath);
        TF_AXIOM(results.size() == 2);
        TF_AXIOM(!_ResultContains(results, TfToken("stale.cap")));
        TF_AXIOM(_ResultContains(results, TfToken("usd.geom.mesh")));
        TF_AXIOM(_ResultContains(results, TfToken("usd")));
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh")) == QS::ValidPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd"))           == QS::ValidPath);
    }

    // Satisfies uses the same results contract.
    {
        std::set<CR> results = {
            {TfToken("stale.cap"), QS::NoPath},
        };
        TF_AXIOM(api.Satisfies(TfToken("usd.geom.mesh"), &results)
                 == QS::ValidPath);
        TF_AXIOM(!_ResultContains(results, TfToken("stale.cap")));
        TF_AXIOM(_ResultContains(results, TfToken("usd.geom.mesh")));
        TF_AXIOM(_ResultContains(results, TfToken("usd")));
    }

    // A prim usually claims only leaf capabilities. Claiming usd.geom.nurbs
    // provides usd.geom.mesh and usd too.
    {
        UsdPrim leaf = stage->DefinePrim(SdfPath("/LeafOnly"));
        UsdProfilesClaimsAPI leafApi = UsdProfilesClaimsAPI::Apply(leaf);
        leafApi.SetCapabilityUsage(TfToken("usd.geom.nurbs"), TfToken("hard"));
        std::set<CR> results;
        TF_AXIOM(leafApi.Satisfies(TfToken("usd.geom.nurbs"), &results)
                 == QS::ValidPath);
        TF_AXIOM(results.size() == 3);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh"))
                 == QS::ValidPath);
    }

    // profile.26.08 reaches usd.geom.mesh (through both a valid and a
    // deprecated path), so an exception for it has no effect: mesh keeps its
    // DeprecationConflict status, with or without allowExceptions.
    api.SetProfileCompatibleWithExceptions(
        TfToken("profile.26.08"), VtArray<TfToken>{TfToken("usd.geom.mesh")});
    for (bool allow : {false, true}) {
        std::set<CR> results;
        QS status = api.IsCompatibleWith(
            TfToken("profile.26.08"), &results, allow);
        TF_AXIOM(status == QS::DeprecationConflict);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh"))
                 == QS::DeprecationConflict);
    }

    // profile.25.11 doesn't reach usd.geom.nurbs. With nurbs excepted, a prim
    // that uses it is still incompatible by default, and Excepted with
    // allowExceptions.
    {
        UsdPrim nurbsPrim = stage->DefinePrim(SdfPath("/Nurbs"));
        UsdProfilesClaimsAPI nurbsApi = UsdProfilesClaimsAPI::Apply(nurbsPrim);
        nurbsApi.SetCapabilityUsage(TfToken("usd.geom.nurbs"), TfToken("hard"));
        nurbsApi.SetCapabilityUsage(TfToken("usd.geom.mesh"), TfToken("hard"));
        nurbsApi.SetProfileCompatibleWithExceptions(
            TfToken("profile.25.11"),
            VtArray<TfToken>{TfToken("usd.geom.nurbs")});

        std::set<CR> results;
        TF_AXIOM(nurbsApi.IsCompatibleWith(TfToken("profile.25.11"), &results)
                 == QS::NoPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.nurbs"))
                 == QS::Excepted);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh"))
                 == QS::ValidPath);
        TF_AXIOM(nurbsApi.IsCompatibleWith(
                     TfToken("profile.25.11"), nullptr, true) == QS::Excepted);
    }

    // Prim with no capability usages: IsCompatibleWith returns NoPath and
    // clears any caller-supplied results.
    {
        UsdPrim empty = stage->DefinePrim(SdfPath("/NoCaps"));
        UsdProfilesClaimsAPI api2 = UsdProfilesClaimsAPI::Apply(empty);
        api2.SetProfileCompatible(TfToken("profile.25.11"));
        std::set<CR> results = {
            {TfToken("stale.cap"), QS::NoPath},
        };
        TF_AXIOM(api2.IsCompatibleWith(TfToken("profile.25.11"), &results)
                 == QS::NoPath);
        TF_AXIOM(results.empty());
    }

    printf("  TestIsCompatibleWith passed\n");
}

//----------------------------------------------------------------------------
// TestSatisfiesCapabilitiesResults
//
// SatisfiesCapabilities must clear a caller-supplied results set on every
// path, including an unknown target.
//----------------------------------------------------------------------------

static void
TestSatisfiesCapabilitiesResults()
{
    std::vector<std::string> errors;
    bool ok = _LoadFixture("testProfileVersions.json", &errors);
    TF_AXIOM(ok);
    TF_AXIOM(errors.empty());

    const std::set<TfToken> provided = {
        TfToken("usd.geom.nurbs"),
        TfToken("usd.geom.mesh"),
        TfToken("usd"),
    };

    {
        std::set<CR> results = {
            {TfToken("stale.cap"), QS::NoPath},
        };
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("usd.geom.nurbs"), provided, &results);
        TF_AXIOM(status == QS::ValidPath);
        TF_AXIOM(results.size() == 3);
        TF_AXIOM(!_ResultContains(results, TfToken("stale.cap")));
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.nurbs"))
                 == QS::ValidPath);
    }

    {
        std::set<CR> results = {
            {TfToken("stale.cap"), QS::NoPath},
        };
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("no.such.target"), provided, &results);
        TF_AXIOM(status == QS::NoPath);
        TF_AXIOM(results.empty());
    }

    printf("  TestSatisfiesCapabilitiesResults passed\n");
}

//----------------------------------------------------------------------------
// TestSatisfiesCapabilitiesVersions
//
// SatisfiesCapabilities resolves target and provided tokens like every other
// query: an unversioned name means the latest version, and _v0 means the
// original unversioned node. A provided capability also provides its
// transitive predecessors, through deprecated edges too.
//----------------------------------------------------------------------------

static void
TestSatisfiesCapabilitiesVersions()
{
    std::vector<std::string> errors;
    bool ok = _LoadFixture("testVersioning.json", &errors);
    TF_AXIOM(ok);
    TF_AXIOM(errors.empty());

    // A _v0 target requires the original node and its own predecessors, not
    // those of the latest version.
    {
        std::set<CR> results;
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("usd.physics_v0"),
            {TfToken("usd.physics_v0"), TfToken("usd.geom"), TfToken("usd")},
            &results);
        TF_AXIOM(status == QS::ValidPath);
        TF_AXIOM(results.size() == 3);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.physics")) == QS::ValidPath);
        TF_AXIOM(!_ResultContains(results, TfToken("usd.physics_v2")));
    }

    // A provided capability provides its predecessors: claiming only the
    // original usd.physics provides usd.geom and usd.
    {
        std::set<CR> results;
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("usd.physics_v0"), {TfToken("usd.physics_v0")}, &results);
        TF_AXIOM(status == QS::ValidPath);
        TF_AXIOM(results.size() == 3);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom")) == QS::ValidPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd")) == QS::ValidPath);
    }

    // Unversioned usd.physics means usd.physics_v2, which provides the
    // original through its deprecated edge. The status is the target's path
    // to each requirement, not how it was provided.
    {
        std::set<CR> results;
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("usd.physics_v0"), {TfToken("usd.physics")}, &results);
        TF_AXIOM(status == QS::ValidPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.physics")) == QS::ValidPath);
    }

    // The original doesn't provide usd.physics_v2, so it doesn't satisfy an
    // unversioned target.
    {
        std::set<CR> results;
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("usd.physics"), {TfToken("usd.physics_v0")}, &results);
        TF_AXIOM(status == QS::NoPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.physics_v2"))
                 == QS::NoPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.physics"))
                 == QS::Deprecated);
    }

    // An unversioned target means usd.physics_v2, which also depends on the
    // original through a deprecated edge. usd.geom is reached both directly
    // and through that edge, so the aggregate is DeprecationConflict.
    // Providing usd.physics alone provides all four requirements.
    {
        std::set<CR> results;
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("usd.physics"), {TfToken("usd.physics")}, &results);
        TF_AXIOM(status == QS::DeprecationConflict);
        TF_AXIOM(results.size() == 4);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.physics_v2"))
                 == QS::ValidPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.physics"))
                 == QS::Deprecated);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom"))
                 == QS::DeprecationConflict);
    }

    // A profile isn't itself a requirement.
    {
        std::set<CR> results;
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("profile.sim"), {TfToken("usd.physics")}, &results);
        TF_AXIOM(status == QS::DeprecationConflict);
        TF_AXIOM(!_ResultContains(results, TfToken("profile.sim")));
    }

    // Unknown provided tokens provide nothing else.
    {
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("usd.geom"), {TfToken("no.such.cap")});
        TF_AXIOM(status == QS::NoPath);
    }

    printf("  TestSatisfiesCapabilitiesVersions passed\n");
}

//----------------------------------------------------------------------------
// TestSatisfiesEmptyProfile
//
// A profile with no predecessors has no requirements, so any provided set
// satisfies it, vacuously. CoversCapabilities with an empty required set is
// NoPath instead.
//----------------------------------------------------------------------------

static void
TestSatisfiesEmptyProfile()
{
    std::vector<std::string> errors;
    bool ok = _LoadFixture("testUsageClasses.json", &errors);
    TF_AXIOM(ok);
    TF_AXIOM(errors.empty());

    std::set<CR> results = {
        {TfToken("stale.cap"), QS::NoPath},
    };
    TF_AXIOM(UsdProfileRegistry::SatisfiesCapabilities(
        TfToken("profile.empty"), {}, &results) == QS::ValidPath);
    TF_AXIOM(results.empty());
    TF_AXIOM(UsdProfileRegistry::SatisfiesCapabilities(
        TfToken("profile.empty"), {TfToken("usd.hard")}) == QS::ValidPath);

    TF_AXIOM(UsdProfileRegistry::CoversCapabilities(
        TfToken("profile.empty"), {}) == QS::NoPath);

    printf("  TestSatisfiesEmptyProfile passed\n");
}

//----------------------------------------------------------------------------
// TestSatisfiesProfilesAreNotProvided
//
// Profiles are bundles of requirements, not something an asset provides. A
// profile in the provided set provides nothing, and a profile that a profile
// depends on isn't a requirement, though its own predecessors are.
//----------------------------------------------------------------------------

static void
TestSatisfiesProfilesAreNotProvided()
{
    std::vector<std::string> errors;
    TF_AXIOM(_LoadFixture("testUsageClasses.json", &errors));
    TF_AXIOM(errors.empty());

    // profile.basic depends on usd and usd.hard. Claiming the profile token
    // doesn't provide them.
    {
        std::set<CR> results;
        TF_AXIOM(UsdProfileRegistry::SatisfiesCapabilities(
                     TfToken("profile.basic"), {TfToken("profile.basic")},
                     &results) == QS::NoPath);
        TF_AXIOM(results.size() == 2);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.hard")) == QS::NoPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd")) == QS::NoPath);
    }

    // Profile usd.core.26.11 depends on usd.geom.mesh and, through a
    // deprecated edge, on profile usd.core.26.03, which depends on usd.geom.
    // usd.core.26.03 isn't a requirement, so providing usd.geom.mesh (and
    // through it usd.geom and usd) is enough. usd.geom is reached both
    // through usd.geom.mesh and through the deprecated edge.
    TF_AXIOM(_LoadFixture("testIsProfile.json", &errors));
    TF_AXIOM(errors.empty());
    {
        std::set<CR> results;
        QS status = UsdProfileRegistry::SatisfiesCapabilities(
            TfToken("usd.core.26.11"), {TfToken("usd.geom.mesh")}, &results);
        TF_AXIOM(status == QS::DeprecationConflict);
        TF_AXIOM(results.size() == 3);
        TF_AXIOM(!_ResultContains(results, TfToken("usd.core.26.03")));
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh"))
                 == QS::ValidPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom"))
                 == QS::DeprecationConflict);
    }

    // Providing usd.core.26.03 provides nothing toward usd.core.26.11.
    TF_AXIOM(UsdProfileRegistry::SatisfiesCapabilities(
                 TfToken("usd.core.26.11"), {TfToken("usd.core.26.03")})
             == QS::NoPath);

    printf("  TestSatisfiesProfilesAreNotProvided passed\n");
}

//----------------------------------------------------------------------------
// TestLaterProfilesAndSupport
//
// A declaration for a profile also counts for a later profile that reaches
// it. IsSupportedBy needs no declaration, and rejects capabilities a profile
// doesn't know, such as ones from a later release.
//----------------------------------------------------------------------------

static void
TestLaterProfilesAndSupport()
{
    // usd.core.26.11 depends on usd.geom.mesh and, through a deprecated
    // edge, on usd.core.26.03, which depends on usd.geom.
    std::vector<std::string> errors;
    TF_AXIOM(_LoadFixture("testIsProfile.json", &errors));
    TF_AXIOM(errors.empty());

    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdProfilesClaimsAPI api =
        UsdProfilesClaimsAPI::Apply(stage->DefinePrim(SdfPath("/Asset")));
    api.SetCapabilityUsage(TfToken("usd.geom"), TfToken("hard"));
    api.SetProfileCompatible(TfToken("usd.core.26.03"));

    // The declared profile itself.
    TF_AXIOM(api.IsCompatibleWith(TfToken("usd.core.26.03")) == QS::ValidPath);

    // A later profile that reaches the declared one. usd.geom is reached
    // through usd.geom.mesh and through the deprecated edge.
    TF_AXIOM(api.IsCompatibleWith(TfToken("usd.core.26.11"))
             == QS::DeprecationConflict);

    // A declaration doesn't count for an earlier profile.
    {
        UsdProfilesClaimsAPI later = UsdProfilesClaimsAPI::Apply(
            stage->DefinePrim(SdfPath("/Later")));
        later.SetCapabilityUsage(TfToken("usd.geom"), TfToken("hard"));
        later.SetProfileCompatible(TfToken("usd.core.26.11"));
        TF_AXIOM(later.IsCompatibleWith(TfToken("usd.core.26.03"))
                 == QS::NoPath);
    }

    // The exceptions of a reached declaration apply.
    {
        UsdProfilesClaimsAPI ex = UsdProfilesClaimsAPI::Apply(
            stage->DefinePrim(SdfPath("/Excepted")));
        ex.SetCapabilityUsage(TfToken("usd.geom"), TfToken("hard"));
        ex.SetCapabilityUsage(TfToken("vendor.unsupported"), TfToken("hard"));
        ex.SetProfileCompatibleWithExceptions(
            TfToken("usd.core.26.03"),
            VtArray<TfToken>{TfToken("vendor.unsupported")});
        std::set<CR> results;
        TF_AXIOM(ex.IsCompatibleWith(TfToken("usd.core.26.11"), &results)
                 == QS::NoPath);
        TF_AXIOM(_ResultStatus(results, TfToken("vendor.unsupported"))
                 == QS::Excepted);
        TF_AXIOM(ex.IsCompatibleWith(TfToken("usd.core.26.11"), nullptr, true)
                 == QS::DeprecationConflict);
    }

    // IsSupportedBy needs no declaration.
    {
        UsdProfilesClaimsAPI undeclared = UsdProfilesClaimsAPI::Apply(
            stage->DefinePrim(SdfPath("/Undeclared")));
        undeclared.SetCapabilityUsage(TfToken("usd.geom"), TfToken("hard"));
        TF_AXIOM(undeclared.IsCompatibleWith(TfToken("usd.core.26.03"))
                 == QS::NoPath);
        TF_AXIOM(undeclared.IsSupportedBy(TfToken("usd.core.26.03"))
                 == QS::ValidPath);

        // usd.core.26.03 doesn't reach usd.geom.mesh, and no profile knows a
        // capability from a later release.
        undeclared.SetCapabilityUsage(TfToken("usd.geom.mesh"), TfToken("hard"));
        undeclared.SetCapabilityUsage(
            TfToken("usd.future.feature"), TfToken("hard"));
        std::set<CR> results = {{TfToken("stale.cap"), QS::NoPath}};
        TF_AXIOM(undeclared.IsSupportedBy(TfToken("usd.core.26.03"), &results)
                 == QS::NoPath);
        TF_AXIOM(!_ResultContains(results, TfToken("stale.cap")));
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom.mesh"))
                 == QS::NoPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.future.feature"))
                 == QS::NoPath);
        TF_AXIOM(_ResultStatus(results, TfToken("usd.geom")) == QS::ValidPath);
    }

    // No usages: NoPath.
    UsdProfilesClaimsAPI empty = UsdProfilesClaimsAPI::Apply(
        stage->DefinePrim(SdfPath("/Empty")));
    TF_AXIOM(empty.IsSupportedBy(TfToken("usd.core.26.11")) == QS::NoPath);

    printf("  TestLaterProfilesAndSupport passed\n");
}

//----------------------------------------------------------------------------
// TestUsageClassPolicy
//
// IsCompatibleWith is the strict composition-level check: hard, soft, and
// enhancement usages are all required. The classes remain readable for a
// caller implementing an accommodative policy.
//----------------------------------------------------------------------------

static void
TestUsageClassPolicy()
{
    std::vector<std::string> errors;
    bool ok = _LoadFixture("testUsageClasses.json", &errors);
    TF_AXIOM(ok);
    TF_AXIOM(errors.empty());

    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdPrim prim = stage->DefinePrim(SdfPath("/ClassPrim"));
    UsdProfilesClaimsAPI api = UsdProfilesClaimsAPI::Apply(prim);
    TF_AXIOM(api);

    api.SetCapabilityUsage(TfToken("usd.hard"), TfToken("hard"));
    api.SetCapabilityUsage(TfToken("usd.soft"), TfToken("soft"));
    api.SetCapabilityUsage(
        TfToken("usd.enhancement"), TfToken("enhancement"));
    api.SetProfileCompatible(TfToken("profile.basic"));

    TF_AXIOM(api.GetCapabilityUsage(TfToken("usd.hard")) == TfToken("hard"));
    TF_AXIOM(api.GetCapabilityUsage(TfToken("usd.soft")) == TfToken("soft"));
    TF_AXIOM(api.GetCapabilityUsage(TfToken("usd.enhancement"))
             == TfToken("enhancement"));

    std::set<CR> results = {
        {TfToken("stale.cap"), QS::NoPath},
    };
    QS status = api.IsCompatibleWith(TfToken("profile.basic"), &results);
    TF_AXIOM(status == QS::NoPath);
    TF_AXIOM(results.size() == 3);
    TF_AXIOM(!_ResultContains(results, TfToken("stale.cap")));
    TF_AXIOM(_ResultStatus(results, TfToken("usd.hard")) == QS::ValidPath);
    TF_AXIOM(_ResultStatus(results, TfToken("usd.soft")) == QS::NoPath);
    TF_AXIOM(_ResultStatus(results, TfToken("usd.enhancement"))
             == QS::NoPath);

    // An unknown usage is also required and reported as NoPath.
    UsdPrim unknown = stage->DefinePrim(SdfPath("/Unknown"));
    UsdProfilesClaimsAPI apiUnknown = UsdProfilesClaimsAPI::Apply(unknown);
    apiUnknown.SetCapabilityUsage(TfToken("no.such.cap"), TfToken("soft"));
    apiUnknown.SetProfileCompatible(TfToken("profile.basic"));
    results = {{TfToken("stale.cap"), QS::NoPath}};
    status = apiUnknown.IsCompatibleWith(TfToken("profile.basic"), &results);
    TF_AXIOM(status == QS::NoPath);
    TF_AXIOM(_ResultStatus(results, TfToken("no.such.cap")) == QS::NoPath);

    printf("  TestUsageClassPolicy passed\n");
}

//----------------------------------------------------------------------------
// TestInstanceQueries
//
// ClaimsAPI queries compose through an instance root and an instance proxy.
// PopulateCapabilityUsages writes on an instance prim without breaking
// instancing, and warns without writing on an instance proxy or a prim in a
// prototype, which can't be authored.
//----------------------------------------------------------------------------

static void
TestInstanceQueries()
{
    std::vector<std::string> errors;
    bool ok = _LoadFixture("testProfileVersions.json", &errors);
    TF_AXIOM(ok);
    TF_AXIOM(errors.empty());

    UsdStageRefPtr stage = UsdStage::CreateInMemory();

    UsdPrim ref = stage->DefinePrim(SdfPath("/Ref"));
    UsdProfilesClaimsAPI refApi = UsdProfilesClaimsAPI::Apply(ref);
    refApi.SetCapabilityUsage(TfToken("usd.geom.mesh"), TfToken("hard"));
    refApi.SetCapabilityUsage(TfToken("usd"), TfToken("hard"));
    refApi.SetProfileCompatible(TfToken("profile.25.11"));

    UsdPrim refChild = stage->DefinePrim(SdfPath("/Ref/Child"));
    UsdProfilesClaimsAPI childApi = UsdProfilesClaimsAPI::Apply(refChild);
    childApi.SetCapabilityUsage(TfToken("usd"), TfToken("hard"));
    childApi.SetProfileCompatible(TfToken("profile.25.11"));

    UsdPrim inst = stage->DefinePrim(SdfPath("/Inst"));
    inst.GetReferences().AddInternalReference(SdfPath("/Ref"));
    inst.SetInstanceable(true);
    TF_AXIOM(inst.IsInstance());

    UsdProfilesClaimsAPI instApi(inst);
    TF_AXIOM(instApi);
    TF_AXIOM(instApi.IsCompatibleWith(TfToken("profile.25.11"))
             == QS::ValidPath);

    UsdPrim proxy = stage->GetPrimAtPath(SdfPath("/Inst/Child"));
    TF_AXIOM(proxy);
    UsdProfilesClaimsAPI proxyApi(proxy);
    TF_AXIOM(proxyApi);
    TF_AXIOM(proxyApi.IsCompatibleWith(TfToken("profile.25.11"))
             == QS::ValidPath);

    // Populate writes on an instance prim, and it stays an instance of the
    // same prototype.
    const UsdPrim protoBefore = inst.GetPrototype();
    VtDictionary merged = instApi.PopulateCapabilityUsages();
    TF_AXIOM(!merged.empty());
    TF_AXIOM(instApi.GetCapabilityUsages() == merged);
    inst = stage->GetPrimAtPath(SdfPath("/Inst"));
    TF_AXIOM(inst.IsInstance());
    TF_AXIOM(inst.GetPrototype() == protoBefore);

    // An instance proxy or a prim in a prototype can't be authored: Populate
    // warns, writes nothing, and still returns what it computed.
    auto populateWarns = [](const UsdProfilesClaimsAPI& api) {
        const VtDictionary before = api.GetCapabilityUsages();
        VtDictionary result;
        bool warned = false;
        {
            TfDiagnosticTrap trap;
            result = api.PopulateCapabilityUsages();
            trap.ForEach([&](TfDiagnosticBase const& d) {
                if (d.GetCommentary().find("Cannot populate")
                        != std::string::npos) {
                    warned = true;
                }
            });
            trap.Clear();
        }
        TF_AXIOM(warned);
        TF_AXIOM(!result.empty());
        TF_AXIOM(api.GetCapabilityUsages() == before);
    };
    populateWarns(UsdProfilesClaimsAPI(
        stage->GetPrimAtPath(SdfPath("/Inst/Child"))));
    populateWarns(UsdProfilesClaimsAPI(protoBefore.GetChild(TfToken("Child"))));

    printf("  TestInstanceQueries passed\n");
}

//----------------------------------------------------------------------------
// TestValidationSeverity
//
// Structural/type errors fail the loader; presentation metadata degrades to
// defaults with warnings; unknown metadata is ignored.
//----------------------------------------------------------------------------

static bool
_LoadWithDiagnostics(const char* file,
                     std::vector<std::string>* errors,
                     std::vector<std::string>* warnings)
{
    TfDiagnosticTrap trap;
    const bool ok = Usd_ProfilesRegistryTestLoadFromFile(file, errors);
    if (warnings) {
        trap.ForEach([&](TfDiagnosticBase const& d) {
            warnings->push_back(d.GetCommentary());
        });
    }
    trap.Clear();
    return ok;
}

static bool
_DiagnosticsContain(const std::vector<std::string>& diags,
                    const std::string& needle)
{
    for (const std::string& d : diags) {
        if (d.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

static void
TestValidationSeverity()
{
    const auto expectFail = [](const char* file, const char* expected) {
        std::vector<std::string> errors;
        std::vector<std::string> warnings;
        const bool ok = _LoadWithDiagnostics(file, &errors, &warnings);
        TF_AXIOM(!ok);
        TF_AXIOM(!errors.empty());
        TF_AXIOM(_DiagnosticsContain(errors, expected));
        // A failed load produces no graph.
        TF_AXIOM(UsdProfileRegistry::GetAllCapabilities().empty());
        TF_AXIOM(UsdProfileRegistry::GetCapabilityStyles().empty());
    };

    // Match the specific messages: every per-plugin error starts with
    // "Problems loading Profiles data", so "Profiles" alone matches anything.
    expectFail("testInvalidProfilesType.json",
               "Expected object for 'Profiles'");
    expectFail("testInvalidCapabilitiesType.json",
               "Expected object for 'Capabilities'");
    expectFail("testInvalidStylesType.json",
               "Expected object for 'CapabilityStyles'");
    expectFail("testInvalidCapabilityEntry.json",
               "Expected object for capability");
    expectFail("testInvalidPredecessorsType.json",
               "Expected array for 'predecessors'");
    expectFail("testInvalidPredecessorEntry.json",
               "Invalid predecessor format");
    expectFail("testInvalidPredecessorEntry.json",
               "Predecessor object missing string 'name'");
    expectFail("testInvalidFlagTypes.json", "Expected bool for 'isProfile'");
    expectFail("testInvalidFlagTypes.json", "Expected bool for 'deprecated'");

    // Presentation fields and non-string style values warn and use defaults.
    {
        std::vector<std::string> errors;
        std::vector<std::string> warnings;
        const bool ok =
            _LoadWithDiagnostics("testPresentationWarnings.json",
                                 &errors, &warnings);
        TF_AXIOM(ok);
        TF_AXIOM(errors.empty());
        TF_AXIOM(!warnings.empty());
        TF_AXIOM(_DiagnosticsContain(warnings, "Expected string for"));

        VtDictionary md =
            UsdProfileRegistry::GetCapabilityMetadata(TfToken("warn.cap"));
        TF_AXIOM(md.count("name"));
        TF_AXIOM(md["name"].Get<std::string>() == "warn.cap");
        TF_AXIOM(UsdProfileRegistry::GetStyleForCapability(TfToken("warn.cap"))
                 .IsEmpty());
        TF_AXIOM(
            UsdProfileRegistry::GetCapabilityStyles().count(
                TfToken("badstyle")) == 0);
    }

    // Unknown keys are ignored without warnings.
    {
        std::vector<std::string> errors;
        std::vector<std::string> warnings;
        const bool ok =
            _LoadWithDiagnostics("testUnknownMetadata.json",
                                 &errors, &warnings);
        TF_AXIOM(ok);
        TF_AXIOM(errors.empty());
        TF_AXIOM(warnings.empty());
    }

    // Duplicate capability/style/edge conflicts warn but load deterministically.
    {
        std::vector<std::string> errors;
        std::vector<std::string> warnings;
        const bool ok =
            _LoadWithDiagnostics("testDuplicateWarnings.json",
                                 &errors, &warnings);
        TF_AXIOM(ok);
        TF_AXIOM(errors.empty());
        TF_AXIOM(_DiagnosticsContain(warnings, "Duplicate capability"));
        TF_AXIOM(_DiagnosticsContain(warnings, "Duplicate capability style"));
        TF_AXIOM(_DiagnosticsContain(
            warnings, "Conflicting duplicate predecessor"));

        VtDictionary md =
            UsdProfileRegistry::GetCapabilityMetadata(TfToken("dup.cap"));
        TF_AXIOM(md.count("name"));
        TF_AXIOM(md["name"].Get<std::string>() == "Dup A");

        const auto styles = UsdProfileRegistry::GetCapabilityStyles();
        TF_AXIOM(styles.count(TfToken("shared")));
        TF_AXIOM(styles.at(TfToken("shared")) == "a");

        const auto preds =
            UsdProfileRegistry::GetPredecessors(TfToken("dup.cap"));
        TF_AXIOM(preds.size() == 1);
        TF_AXIOM(preds.begin()->capability == TfToken("usd"));
        TF_AXIOM(preds.begin()->status == QS::DeprecationConflict);
    }

    printf("  TestValidationSeverity passed\n");
}

//----------------------------------------------------------------------------
// main
//----------------------------------------------------------------------------

int
main(int argc, char* argv[])
{
    printf("testUsdProfilesProfiles\n");

    Usd_ProfilesRegistryTestClear();
    TestIsProfile();

    Usd_ProfilesRegistryTestClear();
    TestCoversCapabilities();

    Usd_ProfilesRegistryTestClear();
    TestDeprecationPerspective();

    Usd_ProfilesRegistryTestClear();
    TestIsCompatibleWith();

    Usd_ProfilesRegistryTestClear();
    TestSatisfiesCapabilitiesResults();

    Usd_ProfilesRegistryTestClear();
    TestSatisfiesCapabilitiesVersions();

    Usd_ProfilesRegistryTestClear();
    TestSatisfiesEmptyProfile();

    Usd_ProfilesRegistryTestClear();
    TestSatisfiesProfilesAreNotProvided();

    Usd_ProfilesRegistryTestClear();
    TestLaterProfilesAndSupport();

    Usd_ProfilesRegistryTestClear();
    TestUsageClassPolicy();

    Usd_ProfilesRegistryTestClear();
    TestInstanceQueries();

    Usd_ProfilesRegistryTestClear();
    TestValidationSeverity();


    Usd_ProfilesRegistryTestClear();
    printf("All tests passed\n");
    return 0;
}
