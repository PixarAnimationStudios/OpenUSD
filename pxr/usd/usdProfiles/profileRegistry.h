//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_USD_PROFILE_REGISTRY_H
#define PXR_USD_PROFILE_REGISTRY_H

/// \file usdProfiles/profileRegistry.h

#include "pxr/usd/usdProfiles/api.h"
#include "pxr/base/tf/type.h"
#include "pxr/base/tf/weakBase.h"
#include "pxr/base/tf/singleton.h"
#include "pxr/base/tf/staticTokens.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/vt/dictionary.h"
#include "pxr/base/js/types.h"

#include <memory>
#include <set>
#include <string>
#include <utility>

PXR_NAMESPACE_OPEN_SCOPE

/// \class UsdProfileRegistry
///
/// A singleton that manages profile capabilities and their relationships.
/// The profile registry collects capability information from plugins and
/// provides methods to query capabilities and their relationships.
///
/// \section profile_versioning Capability Versioning
///
/// A capability can have several versions. Version 1 and later are
/// registered with a \c _vN suffix, such as \c usd.physics_v2. The original
/// capability, \c usd.physics, is registered without a suffix and is
/// version 0. A capability can't be registered with a \c _v0 suffix; the
/// registry reports that as an error when it loads the plugin.
///
/// When you ask the registry about a capability, it first works out which
/// registered version you mean:
///
/// - \c usd.physics means the latest version. The registry uses the
///   registered version with the highest number. If only \c usd.physics is
///   registered, it uses \c usd.physics.
/// - \c usd.physics_v0 means version 0, the original \c usd.physics. The
///   registry uses \c usd.physics if it is registered, even when a later
///   version such as \c usd.physics_v2 also exists.
/// - \c usd.physics_v2 (or any \c _vN with N of 1 or more) means that
///   version only. The registry uses \c usd.physics_v2 if it is registered,
///   and never substitutes another version.
///
/// If no registered version matches, the registry treats the capability as
/// unknown. For example, with \c usd.physics and \c usd.physics_v2
/// registered:
///
/// \li asking about \c usd.physics    uses \c usd.physics_v2
/// \li asking about \c usd.physics_v0 uses \c usd.physics
/// \li asking about \c usd.physics_v2 uses \c usd.physics_v2
/// \li asking about \c usd.physics_v1 matches nothing
///
/// Every query in this class follows these rules. To see which version the
/// registry will use for a capability, call \c ResolveCapability.
///
/// \section profile_threadsafety UsdProfileRegistry Threadsafety
///
/// UsdProfileRegistry serves performance-critical clients that operate under the
/// STL threading model, and therefore itself follows that model in order
/// to avoid locking during queries.
///
class UsdProfileRegistry : public TfSingleton<UsdProfileRegistry>
{
    UsdProfileRegistry(const UsdProfileRegistry&) = delete;
    UsdProfileRegistry& operator=(const UsdProfileRegistry&) = delete;
    public:
    /// Result of a predecessor reachability query.
    /// \see HasPredecessor
    enum class QueryStatus {
        /// No path exists from \p capability to the candidate.
        NoPath,
        /// A non-deprecated path exists.
        ValidPath,
        /// All paths to the candidate pass through at least one deprecated edge.
        Deprecated,
        /// Both deprecated and non-deprecated paths exist.
        DeprecationConflict,
        /// The capability is reachable but was explicitly excluded by the caller
        /// via the \p excepted parameter of \c CoversCapabilities.
        /// Treated as \c NoPath for aggregate coverage purposes, but reported
        /// distinctly so callers can distinguish "not present" from "present but
        /// intentionally excluded".
        Excepted,
        /// A cycle was detected in the graph (indicates malformed data).
        CycleFound,
    };

    /// Return true if a version of \p capability is registered. For example,
    /// \c usd.physics is known if any version of it is registered, while
    /// \c usd.physics_v2 is known only if that version is registered.
    /// \sa \ref profile_versioning
    USDPROFILES_API static bool HasCapability(const TfToken& capability);

    /// Return true if \p capability is tagged as a profile node (i.e.,
    /// declared with \c "isProfile": true in plugInfo.json). For example,
    /// \c studio.vfx means its latest registered version.
    /// Returns false for unknown capabilities.
    /// \sa \ref profile_versioning
    USDPROFILES_API static bool IsProfile(const TfToken& capability);

    /// Return the metadata of \p capability as a \c VtDictionary with keys
    /// \c name, \c docstring, \c style, \c subgraph, and \c isProfile.
    /// For example, \c usd.physics returns the metadata of its latest
    /// registered version.
    /// Returns an empty dictionary if the capability is unknown.
    /// \sa \ref profile_versioning
    USDPROFILES_API
    static VtDictionary GetCapabilityMetadata(const TfToken& capability);

    /// Per-capability query result.
    /// Ordered by capability token only; status is payload, not identity.
    struct CapabilityResult {
        TfToken capability;
        QueryStatus status;

        bool operator<(const CapabilityResult& rhs) const {
            return capability < rhs.capability;
        }
    };

    /// Return all direct predecessors (incoming edges) of \p capability.
    /// For example, \c usd.physics returns the predecessors of its latest
    /// registered version; use \c usd.physics_v0 for the predecessors of the
    /// original \c usd.physics.
    /// Each entry carries the predecessor capability and \c ValidPath or
    /// \c Deprecated reflecting whether that edge is deprecated.
    /// Returns an empty set if \p capability is unknown or has no predecessors.
    /// \sa \ref profile_versioning
    USDPROFILES_API static
    std::set<CapabilityResult> GetPredecessors(const TfToken& capability);

    /// Return the full transitive closure of all ancestors of \p capability.
    /// As with \c GetPredecessors, \c usd.physics means its latest registered
    /// version.
    /// Each entry carries the ancestor capability and the best \c QueryStatus
    /// of any path from \p capability to that ancestor (\c ValidPath,
    /// \c Deprecated, or \c DeprecationConflict).
    /// Does not include \p capability itself.
    /// Returns an empty set if \p capability is unknown or has no predecessors.
    /// \sa \ref profile_versioning
    USDPROFILES_API static
    std::set<CapabilityResult> GetTransitivePredecessors(const TfToken& capability);

    /// Parse the \c _vN version suffix from a capability token.
    /// Returns the base name and the version number. A name without a suffix
    /// is version 0, so \c usd.physics and \c usd.physics_v0 both return 0.
    /// This only parses the token; it doesn't check the registry.
    /// Examples:
    /// \li \c usd.physics      → {usd.physics, 0}
    /// \li \c usd.physics_v0   → {usd.physics, 0}
    /// \li \c usd.physics_v2   → {usd.physics, 2}
    /// \li \c yoyo.foo_v10     → {yoyo.foo, 10}
    USDPROFILES_API static 
    std::pair<TfToken, int> ParseCapabilityVersion(const TfToken& capability);

    /// Return the registered version of \p capability that the registry
    /// uses, following the rules in \ref profile_versioning. Every other
    /// query in this class uses the same version.
    ///
    /// Returns an empty \c TfToken if no registered version matches.
    USDPROFILES_API static TfToken ResolveCapability(const TfToken& capability);

    /// Return whether \p capabilityA has \p capabilityB anywhere in its
    /// predecessor DAG (i.e., A transitively depends on B).
    /// Each capability's version is chosen as described in
    /// \ref profile_versioning.
    /// Returns \c NoPath if either capability is unknown or if A == B.
    /// \sa \ref profile_versioning
    USDPROFILES_API static QueryStatus HasPredecessor(const TfToken& capabilityA,
                                                      const TfToken& capabilityB);

    /// Return whether \p perspective transitively reaches every capability in
    /// \p required, and with what deprecation status.
    ///
    /// The version of \p perspective and of each capability in \p required
    /// and \p excepted is chosen as described in \ref profile_versioning.
    /// For example, requiring \c usd.physics means requiring its latest
    /// registered version.
    ///
    /// \p excepted is an optional caller-supplied set of capabilities to
    /// exclude from coverage. A required capability whose chosen version
    /// appears in \p excepted is reported with status \c Excepted rather than
    /// its DAG-derived status, and is treated as \c NoPath for the aggregate.
    /// This allows callers to express "profile X is satisfied under these
    /// known exclusions" without modifying the registry.
    ///
    /// The aggregate \c QueryStatus precedence is:
    /// \c NoPath > \c DeprecationConflict > \c Excepted > \c Deprecated > \c ValidPath.
    /// \c CycleFound is treated as \c NoPath in the aggregate.
    ///
    /// If \p results is non-null it is populated with one entry per required
    /// capability. Each entry's \c capability field holds the registered
    /// version that was used (which may differ from what was asked for, e.g.
    /// \c usd.physics_v2 for \c usd.physics),
    /// and \c status holds that capability's individual \c QueryStatus.
    ///
    /// Returns \c NoPath (with an empty \p results) if \p perspective is
    /// unknown, or if \p required is empty.
    /// \sa \ref profile_versioning
    USDPROFILES_API static QueryStatus CoversCapabilities(
                                    const TfToken& perspective,
                                    const std::set<TfToken>& required,
                                    const std::set<TfToken>& excepted = {},
                                    std::set<CapabilityResult>* results = nullptr);

    /// Return the union of \c impliesCapabilities declared on \p schemaType
    /// and all of its ancestor types, as a set of capability tokens.
    ///
    /// Implications carry only the capability identity; the application's
    /// usage strength (\c hard / \c soft / \c enhancement) is recorded by
    /// the consumer on its \c UsdProfilesClaimsAPI, not at the schema
    /// declaration site.
    ///
    /// Returns an empty set if \p schemaType is unknown or no ancestor
    /// declares any implied capabilities.
    ///
    /// Results are cached on first call per \c TfType.
    USDPROFILES_API
    static std::set<TfToken>
    GetSchemaImpliedCapabilities(const TfType& schemaType);

    /// Return the union of \c impliesCapabilities declared on \p formatType
    /// and all of its ancestor types, using the same rules as
    /// \c GetSchemaImpliedCapabilities. Intended for \c SdfFileFormat-derived
    /// types: obtain the \c TfType via \c TfType::Find(*fileFormatPtr) or
    /// \c TfType::FindByName.
    ///
    /// Returns an empty set if \p formatType is unknown or no ancestor
    /// declares any implied capabilities.
    ///
    /// Results are cached on first call per \c TfType.
    USDPROFILES_API
    static std::set<TfToken>
    GetFileFormatImpliedCapabilities(const TfType& formatType);

    /// Return the set of all capabilities known to the registry.
    USDPROFILES_API static std::set<TfToken> GetAllCapabilities();

    /// Return the set of all profiles known to the registry. Profiles are
    /// capabilities declared with \c "isProfile": true in plugInfo.json.
    USDPROFILES_API static std::set<TfToken> GetAllProfiles();

    /// Extract just the capability tokens from a \c CapabilityResult set,
    /// discarding the per-entry status.
    static std::set<TfToken>
    CapabilityResultsToTokens(const std::set<CapabilityResult>& results) {
        std::set<TfToken> tokens;
        for (const auto& r : results) {
            tokens.insert(r.capability);
        }
        return tokens;
    }

    // Style, Subgraph, DocString, and DisplayName are all meant for 
    // visualization purposes. Styles can be used to give a capability a distinct
    // appearance, subgraph can be used to group capabilities into a box.

    /// Get the style token for a given capability.
    /// \sa \ref profile_versioning
    USDPROFILES_API static TfToken GetStyleForCapability(const TfToken& capability);

    /// Get the subgraph name for a given capability.
    /// \sa \ref profile_versioning
    USDPROFILES_API static TfToken GetSubgraphForCapability(const TfToken& capability);

    /// Get docstring for a given capability.
    /// \sa \ref profile_versioning
    USDPROFILES_API static std::string GetDocString(const TfToken& capability);

    /// Get display name for a given capability. For example,
    /// \c usd.physics returns the display name of its latest registered
    /// version.
    /// \sa \ref profile_versioning
    USDPROFILES_API static std::string GetDisplayName(const TfToken& capability);

    /// Get all capability styles
    USDPROFILES_API static std::map<TfToken, std::string> GetCapabilityStyles();

private:
    friend class Usd_ProfilesRegistryTestAccess;
    friend class TfSingleton<UsdProfileRegistry>;

    UsdProfileRegistry();
    ~UsdProfileRegistry();
    
    /// Return the single \c UsdProfileRegistry instance.
    static UsdProfileRegistry& GetInstance();

    void _RegisterFromPlugins();

    /// Shared helper: parse Capabilities, CapabilityStyles, and
    /// Subgraphs from a "Profiles" JsObject into the graph.
    /// Called by both _RegisterFromPlugins and _TestLoadFromFile.
    bool _LoadCapabilitiesFromProfileData(const JsObject& profileData);
    
    class _CapabilityGraph;
    std::unique_ptr<_CapabilityGraph> _capabilityGraph;

    // Store styles defined in plugins
    std::map<TfToken, std::string> _capabilityStyles;
};

USDPROFILES_API_TEMPLATE_CLASS(TfSingleton<UsdProfileRegistry>);

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_USD_PROFILE_REGISTRY_H

