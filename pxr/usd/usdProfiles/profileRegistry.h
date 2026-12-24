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
#include "pxr/usd/sdf/declareHandles.h"
#include "pxr/base/tf/hash.h"
#include "pxr/base/tf/type.h"
#include "pxr/base/tf/weakBase.h"
#include "pxr/base/tf/singleton.h"
#include "pxr/base/tf/staticTokens.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/vt/dictionary.h"
#include "pxr/base/js/types.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

SDF_DECLARE_HANDLES(SdfLayer);
class UsdPrim;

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
/// \section profile_loading Loading and Errors
///
/// The registry reads the \c Profiles metadata of every plugin the first
/// time it is used, in plugin-name order. It reports each of these problems
/// with \c TF_RUNTIME_ERROR:
///
/// - A plugin's \c Profiles value is not an object.
/// - A plugin's \c Profiles data is malformed. All of one plugin's problems
///   are reported in a single error that names the plugin and its path:
///   - \c CapabilityStyles is not an object. None of its styles are loaded.
///   - \c Capabilities is not an object. None of its capabilities are
///     loaded.
///   - A capability entry is not an object. That entry is skipped.
///   - A capability's \c predecessors is not an array, or one of its
///     entries is neither a string nor an object with a string \c name.
///     That capability is rejected.
///   - A predecessor's \c deprecated or a capability's \c isProfile is not
///     a bool. That capability is rejected.
/// - The merged graph is invalid: a predecessor names an unregistered
///   capability, the graph has a cycle, no root is named \c usd, or a
///   capability is registered with a \c _v0 suffix. Each problem is a
///   separate error.
///
/// Loading continues after an error, so that one load reports every problem.
/// If there was any error, a final error says that the registry is empty,
/// and the registry is left with no capabilities and no styles.
///
/// Problems that leave the data usable are reported with \c TF_WARN
/// instead, one warning per plugin, and don't empty the registry:
///
/// - A capability id is defined more than once. The first definition in
///   plugin-name order (then path) is kept whole, and the others are ignored.
/// - A \c CapabilityStyles key is defined again with a different value. Styles
///   from all plugins merge into one map key by key; the first value is kept.
///   A repeat with the same value is accepted silently.
/// - A predecessor entry is repeated on one capability. An identical repeat
///   is dropped. One that differs only in \c deprecated is kept, so queries
///   report \c DeprecationConflict.
/// - A capability's \c name, \c docstring, \c style or \c subgraph is not
///   a string. The default is used.
/// - A \c CapabilityStyles value is not a string. That style is ignored.
///
/// Unknown keys are ignored.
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
    /// Each entry carries the predecessor capability and a \c QueryStatus:
    /// \c ValidPath or \c Deprecated for a single edge. If duplicate edges
    /// name the same predecessor with conflicting deprecation, the entry is
    /// reported as \c DeprecationConflict, matching \c HasPredecessor.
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
    /// \p excepted is an optional caller-supplied set of capabilities that
    /// \p perspective is known not to support. An exception applies only to a
    /// required capability that \p perspective doesn't reach, including an
    /// unknown one: it is reported as \c Excepted instead of \c NoPath. A
    /// required capability that \p perspective reaches keeps its own status,
    /// even if it's in \p excepted, so a stale exception (for example one
    /// recorded before the profile gained support) has no effect.
    ///
    /// By default an \c Excepted capability is treated as \c NoPath for the
    /// aggregate: an exception records that a capability is unsupported, it
    /// does not excuse it. If \p allowExceptions is true, \c Excepted
    /// capabilities are excused instead, and a query that passes only because
    /// of them returns \c Excepted. This allows callers to express "profile X
    /// is satisfied under these known exclusions" without modifying the
    /// registry.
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
    /// \p results is cleared at entry, including on early \c NoPath returns.
    ///
    /// Degradation classes are not consulted here; \p required is a capability
    /// set. Callers that need class-sensitive behavior should construct it
    /// from \c UsdProfilesClaimsAPI::GetCapabilityUsages().
    ///
    /// Returns \c NoPath (with an empty \p results) if \p perspective is
    /// unknown, or if \p required is empty.
    /// \sa \ref profile_versioning, SatisfiesCapabilities
    USDPROFILES_API static QueryStatus CoversCapabilities(
                                    const TfToken& perspective,
                                    const std::set<TfToken>& required,
                                    const std::set<TfToken>& excepted = {},
                                    std::set<CapabilityResult>* results = nullptr,
                                    bool allowExceptions = false);

    /// Return whether the capabilities in \p provided satisfy everything
    /// \p capability requires, and with what deprecation status.
    ///
    /// \p capability is the token of a registered capability, such as
    /// \c usd.physics, or of a profile, which is a capability declared with
    /// \c "isProfile": true, such as \c studio.vfx.26.08.
    ///
    /// This is the converse of \c CoversCapabilities. \c CoversCapabilities
    /// asks "does perspective support everything in required?" (a
    /// consumer-side question: can this runtime handle this asset?).
    /// \c SatisfiesCapabilities asks "does \p provided include everything
    /// \p capability depends on?" (a producer-side question: does this asset
    /// have every prerequisite for this capability or profile?).
    ///
    /// A provided capability also provides everything it depends on: its
    /// transitive predecessors, including those reached through deprecated
    /// edges. So providing just \c usd.physics, without \c usd.geom or
    /// \c usd, satisfies \c usd.physics. Claims are usually written this
    /// way: \c UsdProfilesClaimsAPI::PopulateCapabilityUsages() records the
    /// capabilities that schemas and file formats imply, not their
    /// predecessors. \c CoversCapabilities reads claims the same way, since
    /// reaching a capability means reaching its predecessors.
    ///
    /// The requirements of \p capability are its full transitive predecessor
    /// set (see \c GetTransitivePredecessors), plus \p capability itself,
    /// leaving out profiles. Profiles are bundles of requirements, not
    /// something an asset provides: a profile is never a requirement (a
    /// profile among the predecessors still contributes its own
    /// predecessors), and a profile in \p provided provides nothing. A
    /// profile with no predecessors therefore has no requirements, and any
    /// \p provided set satisfies it with \c ValidPath. Compare
    /// \c CoversCapabilities, which returns \c NoPath for an empty
    /// \p required.
    ///
    /// The version of \p capability and of each capability in \p provided is
    /// chosen as described in \ref profile_versioning. An unversioned name in
    /// \p provided means its latest registered version. For example, with
    /// \c usd.physics and \c usd.physics_v2 registered, where
    /// \c usd.physics_v2 has a deprecated edge to \c usd.physics:
    ///
    /// \li providing \c usd.physics provides \c usd.physics_v2, and through
    ///     its deprecated edge the original \c usd.physics too;
    /// \li providing \c usd.physics_v0 provides only the original, so it
    ///     doesn't satisfy \c usd.physics, which means
    ///     \c usd.physics_v2.
    ///
    /// If \p results is non-null it is populated with one entry per
    /// requirement. Provided requirements carry the status of the best path
    /// from \p capability to them (\c ValidPath, \c Deprecated, or
    /// \c DeprecationConflict), whether they were provided directly or
    /// through another provided capability; \p capability itself is reported as
    /// \c ValidPath. Requirements that aren't provided are reported as
    /// \c NoPath. \p results is cleared at entry, including on early
    /// \c NoPath returns.
    ///
    /// Degradation classes are not consulted here; \p provided is a
    /// capability set.
    ///
    /// The aggregate follows the same precedence as \c CoversCapabilities:
    /// \c NoPath > \c DeprecationConflict > \c Deprecated > \c ValidPath.
    ///
    /// Returns \c NoPath (with an empty \p results) if \p capability is
    /// unknown.
    /// \sa \ref profile_versioning, CoversCapabilities
    USDPROFILES_API static QueryStatus SatisfiesCapabilities(
                                    const TfToken& capability,
                                    const std::set<TfToken>& provided,
                                    std::set<CapabilityResult>* results = nullptr);

    /// A caller-owned cache of \c impliesCapabilities lookups, keyed by
    /// \c TfType. Pass one to the implication queries below when making many
    /// calls, such as when traversing a large scene.
    using TypeCapabilityCache =
        std::unordered_map<TfType, std::set<TfToken>, TfHash>;

    /// Return the union of \c impliesCapabilities declared on \p type and all
    /// of its ancestor types, as a set of capability tokens. \p type is
    /// usually a schema type or an \c SdfFileFormat-derived type; for a file
    /// format, obtain the \c TfType via \c TfType::Find(*fileFormatPtr) or
    /// \c TfType::FindByName.
    ///
    /// Implications carry only the capability identity; the application's
    /// usage strength (\c hard / \c soft / \c enhancement) is recorded by
    /// the consumer on its \c UsdProfilesClaimsAPI, not at the schema
    /// declaration site.
    ///
    /// A non-array \c impliesCapabilities value is ignored, and non-string
    /// entries are skipped. The returned tokens are as declared: they are not
    /// resolved as described in \ref profile_versioning, and tokens that the
    /// registry doesn't know are kept.
    ///
    /// Results are always cached per \c TfType in a registry-wide cache, so
    /// plugin metadata is read once per type. If \p cache is non-null, it is
    /// checked before the registry-wide cache and filled on misses, which
    /// avoids taking the registry-wide cache's lock.
    ///
    /// Returns an empty set if \p type is unknown or no ancestor declares any
    /// implied capabilities.
    USDPROFILES_API
    static std::set<TfToken>
    GetTypeImpliedCapabilities(const TfType& type,
                               TypeCapabilityCache* cache = nullptr);

    /// A caller-owned cache for \c GetPrimImpliedCapabilities. Share one
    /// across all the prims of a traversal.
    struct PrimCapabilityCache {
        /// Implications per schema or file-format type.
        TypeCapabilityCache typeCache;

        /// The file-format type of each layer already seen. Layers are held
        /// by handle, so the cache doesn't keep them open.
        std::map<SdfLayerHandle, TfType> layerCache;
    };

    /// Return the capabilities implied by \p prim, as declared with
    /// \c impliesCapabilities (see \c GetTypeImpliedCapabilities). This is
    /// the union of the capabilities implied by:
    ///
    /// - each API schema applied to \p prim (multiple-apply schemas by their
    ///   type, without the instance name),
    /// - the concrete type of \p prim, and
    /// - the file format of every non-anonymous layer that contributes to
    ///   \p prim, found by walking its expanded prim index.
    ///
    /// Explicit Capabilities authored on \p prim with \c UsdProfilesClaimsAPI 
    /// are not included. The returned tokens are not resolved.
    ///
    /// If \p cache is non-null, it is checked first and filled on misses.
    ///
    /// Returns an empty set if \p prim is invalid.
    USDPROFILES_API
    static std::set<TfToken>
    GetPrimImpliedCapabilities(const UsdPrim& prim,
                               PrimCapabilityCache* cache = nullptr);

    /// Return the set of all capabilities known to the registry.
    USDPROFILES_API static std::set<TfToken> GetAllCapabilities();

    /// Return the set of all profiles known to the registry. Profiles are
    /// capabilities declared with \c "isProfile": true in plugInfo.json.
    USDPROFILES_API static std::set<TfToken> GetAllProfiles();

    /// Extract just the capability tokens from a \c CapabilityResult set,
    /// discarding the per-entry status.
    USDPROFILES_API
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

    /// Merge the \c Capabilities and \c CapabilityStyles of one plugin's
    /// \c Profiles object into the registry. The errors and warnings it
    /// posts, and how each problem is resolved, are listed in
    /// \ref profile_loading. Returns false after any error; everything valid
    /// in \p profileData is still merged. This doesn't validate the merged
    /// graph or clear it after an error; \c _LoadProfiles does both.
    ///
    /// Not thread safe: it mutates the singleton. Only \c _LoadProfiles and
    /// friends call it.
    bool _MergeProfileData(const JsObject& profileData);

    /// One plugin's \c Profiles value, with the plugin's name and path.
    struct _ProfilesSource;

    /// Load \p sources into the registry as described in
    /// \ref profile_loading: merge them in plugin-name order (path breaks
    /// ties, then the order given), then validate the graph. Each error is
    /// appended to \p errors; warnings are posted, one per plugin. If
    /// \p errors is non-empty at the end, including errors the caller added
    /// beforehand, the registry is cleared and this returns false.
    /// Used by both plugin loading and the test loader.
    bool _LoadProfiles(std::vector<_ProfilesSource>* sources,
                       std::vector<std::string>* errors);

    class _CapabilityGraph;
    std::unique_ptr<_CapabilityGraph> _capabilityGraph;

    // Store styles defined in plugins
    std::map<TfToken, std::string> _capabilityStyles;
};

USDPROFILES_API_TEMPLATE_CLASS(TfSingleton<UsdProfileRegistry>);

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_USD_PROFILE_REGISTRY_H

