//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/usd/usdProfiles/api.h"
#include "pxr/usd/usdProfiles/profileRegistry.h"
#include "pxr/usd/usdProfiles/tokens.h"
#include "pxr/usd/usd/prim.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/pcp/layerStack.h"
#include "pxr/usd/pcp/node.h"
#include "pxr/usd/pcp/primIndex.h"
#include "pxr/usd/sdf/fileFormat.h"
#include "pxr/usd/sdf/layer.h"
#include "pxr/base/plug/plugin.h"
#include "pxr/base/plug/registry.h"
#include "pxr/base/js/json.h"
#include "pxr/base/js/types.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/diagnosticTrap.h"
#include "pxr/base/tf/hash.h"
#include "pxr/base/tf/instantiateSingleton.h"
#include "pxr/base/tf/iterator.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/trace/trace.h"
#include "pxr/base/vt/value.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

TF_INSTANTIATE_SINGLETON(UsdProfileRegistry);
TF_DEFINE_PRIVATE_TOKENS(_tokens,
    ((PluginProfilesKey, "Profiles"))
    ((CapabilitiesKey, "Capabilities"))
    ((CapabilityStylesKey, "CapabilityStyles"))
    ((PredecessorsKey, "predecessors"))
    ((SubgraphKey, "subgraph"))
    ((StyleKey, "style"))
    ((NameKey, "name"))
    ((DocstringKey, "docstring"))
    ((IsProfileKey, "isProfile"))
    );

namespace {

/// \class Capability
///
/// Represents a single capability node within the capability DAG.
/// Maps directly to a plugInfo.json capability entry.
///
/// Names use reverse domain notation (e.g., "usd.geom.mesh").
/// Deprecation is expressed as an edge property (Edge::deprecated).
///
/// IsProfile indicates the node is tagged as a profile — a capability
/// that names a coherent set of capabilities for a specific use case
/// (e.g., a versioned OpenUSD release).
///
class Capability {
public:
    Capability()
        : _isProfile(false)
    {}

    Capability(const TfToken& id)
        : _id(id)
        , _name(id)
        , _isProfile(false)
    {}

    Capability(const TfToken& id,
                const TfToken& name,
                const std::string& docstring,
                bool isProfile = false)
        : _id(id)
        , _name(name)
        , _docstring(docstring)
        , _isProfile(isProfile)
    {}

    const TfToken& GetId() const { return _id; }
    const TfToken& GetName() const { return _name; }
    const TfToken& GetStyle() const { return _style; }
    const TfToken& GetSubgraph() const { return _subgraph; }
    const std::string& GetDocString() const { return _docstring; }
    bool IsProfile() const { return _isProfile; }

    void SetStyle(const TfToken& style) { _style = style; }
    void SetSubgraph(const TfToken& subgraph) { _subgraph = subgraph; }

private:
    TfToken _id;            // The id of the capability
    TfToken _name;          // The name of the capability
    TfToken _style;         // Style hint to be applied in visualization
    TfToken _subgraph;      // Grouping for this capability for visualization
    std::string _docstring; // Documentation
    bool _isProfile;        // True if capability is a profile
};

} // anon

class UsdProfileRegistry::_CapabilityGraph {
public:
    /// Construct empty capability graph
    _CapabilityGraph();
    ~_CapabilityGraph();

    // querying for a capability must be made from a perspective, as a 
    // capability may be deprecated, but a deprecation can only be known 
    // at a certain point in the graph. Simply querying for a capability will
    // not determine whether or not the capability is viable.
    UsdProfileRegistry::QueryStatus HasPredecessor(const TfToken& capability, 
                                                const TfToken& candidate) const;

    struct Edge {
        TfToken name;
        bool deprecated;
    };

    bool AddCapability(const TfToken& capId,
                       const std::vector<Edge>& incomingEdges,
                       const Capability& cap);

    void Clear();
    bool ValidateAcyclic(std::vector<std::string>* errors = nullptr) const;
    bool ValidateEdges(std::vector<std::string>* errors = nullptr) const;
    std::set<TfToken> GetAllCapabilities() const;
    std::set<TfToken> GetAllProfiles() const;
    std::optional<Capability> GetMetadata(const TfToken& cap) const;
    bool HasCapability(const TfToken& cap) const;

    UsdProfileRegistry::QueryStatus DepthFirstSearch(
                                        const TfToken& current,
                                        const TfToken& target,
                                        std::unordered_set<TfToken,
                                        TfToken::HashFunctor>& visited) const;

    std::set<UsdProfileRegistry::CapabilityResult>
        GetPredecessors(const TfToken& cap) const;

    std::set<UsdProfileRegistry::CapabilityResult>
        GetTransitivePredecessors(const TfToken& cap) const;

    bool ValidateRoot(std::vector<std::string>* errors = nullptr) const;
    bool ValidateVersionSuffixes(
                    std::vector<std::string>* errors = nullptr) const;

    // Single-pass DFS helper for GetTransitivePredecessors.
    void _DFSTransitive(
        const TfToken& node,
        bool pathDeprecated,
        std::unordered_map<TfToken, UsdProfileRegistry::QueryStatus,
                           TfToken::HashFunctor>& status,
        std::unordered_set<TfToken, TfToken::HashFunctor>& inPath) const;

    // The graph is represented as a set of nodes and their incoming edges.
    std::unordered_map<TfToken, 
                       std::vector<Edge>, TfToken::HashFunctor> incomingEdgeMap;

    // Metadata discovered from the initialization is tracked here.
    std::unordered_map<TfToken, Capability, TfToken::HashFunctor> metadata;
};

void UsdProfileRegistry::_CapabilityGraph::Clear() {
    incomingEdgeMap.clear();
    metadata.clear();
}

/// Add a single capability with its edges and metadata.
/// Returns false if the capability already exists (duplicate).
bool UsdProfileRegistry::_CapabilityGraph::AddCapability(
                    const TfToken& capId,
                    const std::vector<Edge>& incomingEdges,
                    const Capability& cap)
{
    if (incomingEdgeMap.find(capId) != incomingEdgeMap.end()) {
        TF_WARN("Duplicate capability '%s' - ignoring", capId.GetText());
        return false;
    }
    incomingEdgeMap[capId] = incomingEdges;
    metadata[capId] = cap;
    return true;
}

/// Validate that the graph is a DAG (no cycles).
/// Uses Kahn's algorithm (topological sort via in-degree counting).
/// Returns true if acyclic, false if cycles exist.
bool UsdProfileRegistry::_CapabilityGraph::ValidateAcyclic(
                    std::vector<std::string>* errors) const
{
    std::unordered_map<TfToken, int, TfToken::HashFunctor> incomingDegree;
    std::unordered_map<TfToken, std::vector<TfToken>, TfToken::HashFunctor> dependents;

    // Initialize all nodes and build forward adjacency
    for (const auto& [id, edges] : incomingEdgeMap) {
        // Ensure the node itself is tracked
        if (incomingDegree.find(id) == incomingDegree.end()) {
            incomingDegree[id] = 0;
        }

        // record the predecessor count for this node
        incomingDegree[id] = static_cast<int>(edges.size());

        for (const auto& edge : edges) {
            dependents[edge.name].push_back(id);
            // Ensure the predecessor is also tracked in incomingDegree
            if (incomingDegree.find(edge.name) == incomingDegree.end()) {
                incomingDegree[edge.name] = 0;
            }
        }
    }

    // Seed Kahn's algorithm with all zero-in-degree nodes
    std::vector<TfToken> queue;
    for (const auto& [id, degree] : incomingDegree) {
        if (degree == 0) {
            queue.push_back(id);
        }
    }

    // Traverse dependents, decrementing in-degree as we go.
    size_t processedCount = 0;
    while (!queue.empty()) {
        TfToken current = queue.back();
        queue.pop_back();
        processedCount++;

        auto depsIt = dependents.find(current);
        if (depsIt != dependents.end()) {
            for (const TfToken& dep : depsIt->second) {
                if (--incomingDegree[dep] == 0) {
                    queue.push_back(dep);
                }
            }
        }
    }

    // If there were less processed nodes than the number of nodes with
    // incoming edges, there was a cycle. Although the cycle could be
    // reported, a list of implicated nodes should be enough to debug with.
    if (processedCount != incomingDegree.size()) {
        if (errors) {
            std::vector<std::string> cycleNodes;
            for (const auto& [id, degree] : incomingDegree) {
                if (degree > 0) {
                    cycleNodes.push_back(id.GetString());
                }
            }
            std::sort(cycleNodes.begin(), cycleNodes.end());
            errors->push_back(TfStringPrintf(
                "Graph contains a cycle involving nodes: %s",
                TfStringJoin(cycleNodes, ", ").c_str()));
        }
        return false;
    }
    return true;
}

/// Validate that all predecessor references point to existing capabilities.
bool UsdProfileRegistry::_CapabilityGraph::ValidateEdges(
                    std::vector<std::string>* errors) const
{
    bool valid = true;
    for (const auto& [id, edges] : incomingEdgeMap) {
        for (const auto& edge : edges) {
            if (incomingEdgeMap.find(edge.name) == incomingEdgeMap.end()) {
                if (errors) {
                    errors->push_back(TfStringPrintf(
                        "Capability '%s' has unknown predecessor '%s'",
                        id.GetText(), edge.name.GetText()));
                }
                valid = false;
            }
        }
    }
    return valid;
}

/// Validate that no capability is registered with the "_v0" suffix.
/// Version 0 is implicit: the unversioned node is v0, so "usd.foo_v0" must
/// be registered as "usd.foo".
bool UsdProfileRegistry::_CapabilityGraph::ValidateVersionSuffixes(
                    std::vector<std::string>* errors) const
{
    bool valid = true;
    for (const auto& [id, edges] : incomingEdgeMap) {
        auto [base, ver] = UsdProfileRegistry::ParseCapabilityVersion(id);
        if (ver == 0 && base != id) {
            if (errors) {
                errors->push_back(TfStringPrintf(
                    "Capability '%s' uses the implicit '_v0' suffix; "
                    "register it as '%s'",
                    id.GetText(), base.GetText()));
            }
            valid = false;
        }
    }
    return valid;
}

/// Validate that the graph contains a root node named "usd". Other, disjunct
/// roots are allowed. A repeated root name never reaches the graph:
/// AddCapability keeps the first definition and warns about the rest, as for
/// any duplicate capability. Skipped for empty graphs.
/// Returns true if valid (or empty), false otherwise.
bool UsdProfileRegistry::_CapabilityGraph::ValidateRoot(
                    std::vector<std::string>* errors) const
{
    if (incomingEdgeMap.empty()) {
        return true;
    }

    // Sorted, so the error message is deterministic.
    std::set<TfToken> roots;
    for (const auto& [id, edges] : incomingEdgeMap) {
        if (edges.empty()) {
            roots.insert(id);
        }
    }

    static const TfToken usdRoot("usd");
    if (roots.count(usdRoot) != 1) {
        if (errors) {
            std::vector<std::string> rootNames;
            for (const TfToken& r : roots) {
                rootNames.push_back(r.GetString());
            }
            errors->push_back(TfStringPrintf(
                "Graph must contain a root node named 'usd', "
                "but found %zu root(s): %s",
                roots.size(),
                roots.empty() ? "(none)" :
                    TfStringJoin(rootNames, ", ").c_str()));
        }
        return false;
    }

    return true;
}

/// Get all capability IDs in the graph.
std::set<TfToken> UsdProfileRegistry::_CapabilityGraph::GetAllCapabilities() const {
    std::set<TfToken> result;
    for (const auto& [id, edges] : incomingEdgeMap) {
        result.insert(id);
    }
    return result;
}

/// Get all capability IDs tagged as profiles (isProfile=true).
std::set<TfToken> UsdProfileRegistry::_CapabilityGraph::GetAllProfiles() const {
    std::set<TfToken> result;
    for (const auto& [id, cap] : metadata) {
        if (cap.IsProfile()) {
            result.insert(id);
        }
    }
    return result;
}

std::optional<Capability> UsdProfileRegistry::_CapabilityGraph::GetMetadata(
                    const TfToken& cap) const {
    auto it = metadata.find(cap);
    if (it == metadata.end()) {
        return {};
    }
    return it->second;
}

bool UsdProfileRegistry::_CapabilityGraph::HasCapability(const TfToken& cap) const {
    return incomingEdgeMap.find(cap) != incomingEdgeMap.end();
}

// visited is the cycle detecting set for the recurrence.
UsdProfileRegistry::QueryStatus
UsdProfileRegistry::_CapabilityGraph::DepthFirstSearch(
                    const TfToken& current,
                    const TfToken& target,
                    std::unordered_set<TfToken,
                    TfToken::HashFunctor>& visited) const
{
    if (current == target) {
        return UsdProfileRegistry::QueryStatus::ValidPath; // from a to a is valid.
    }
    if (!visited.insert(current).second) {
        return UsdProfileRegistry::QueryStatus::CycleFound; // safety, reject a cycle
    }

    UsdProfileRegistry::QueryStatus result = UsdProfileRegistry::QueryStatus::NoPath;

    // iterate predecessors of current
    auto it = incomingEdgeMap.find(current);
    if (it == incomingEdgeMap.end()) {
        visited.erase(current);
        return UsdProfileRegistry::QueryStatus::NoPath;
    }
    for (const auto& edge : it->second) {
        UsdProfileRegistry::QueryStatus subGraphStatus = DepthFirstSearch(edge.name, target, visited);
        if (subGraphStatus == UsdProfileRegistry::QueryStatus::NoPath) {
            continue;
        }

        if (edge.deprecated) {
            subGraphStatus = UsdProfileRegistry::QueryStatus::Deprecated;
        }

        if (result == UsdProfileRegistry::QueryStatus::NoPath) {
            result = subGraphStatus;
        }
        else if (result != subGraphStatus) {
            result = UsdProfileRegistry::QueryStatus::DeprecationConflict;
        }
    }
    
    visited.erase(current);
    return result;
}

std::set<UsdProfileRegistry::CapabilityResult>
UsdProfileRegistry::_CapabilityGraph::GetPredecessors(const TfToken& cap) const {
    // Collapse duplicate edges for the same predecessor. A valid and a
    // deprecated edge to the same node are a DeprecationConflict, matching
    // HasPredecessor's path semantics.
    std::map<TfToken, UsdProfileRegistry::QueryStatus> statuses;
    auto it = incomingEdgeMap.find(cap);
    if (it != incomingEdgeMap.end()) {
        for (const auto& edge : it->second) {
            UsdProfileRegistry::QueryStatus status = edge.deprecated
                ? UsdProfileRegistry::QueryStatus::Deprecated
                : UsdProfileRegistry::QueryStatus::ValidPath;
            auto [sit, inserted] = statuses.emplace(edge.name, status);
            if (!inserted && sit->second != status) {
                sit->second =
                    UsdProfileRegistry::QueryStatus::DeprecationConflict;
            }
        }
    }

    std::set<UsdProfileRegistry::CapabilityResult> result;
    for (const auto& [name, status] : statuses) {
        result.insert({name, status});
    }
    return result;
}

/// Return the full transitive closure of all ancestors of \p cap, each with
/// the best QueryStatus of any path from \p cap to that ancestor.
/// Single-pass O(V+E): each node's status can escalate at most once
/// (ValidPath → DeprecationConflict or Deprecated → DeprecationConflict),
/// so each edge is traversed at most twice. Does not include \p cap itself.
std::set<UsdProfileRegistry::CapabilityResult>
UsdProfileRegistry::_CapabilityGraph::GetTransitivePredecessors(const TfToken& cap) const {
    std::unordered_map<TfToken, UsdProfileRegistry::QueryStatus,
                       TfToken::HashFunctor> status;
    std::unordered_set<TfToken, TfToken::HashFunctor> inPath;

    auto seedIt = incomingEdgeMap.find(cap);
    if (seedIt != incomingEdgeMap.end()) {
        for (const auto& edge : seedIt->second) {
            _DFSTransitive(edge.name, edge.deprecated, status, inPath);
        }
    }

    std::set<UsdProfileRegistry::CapabilityResult> result;
    for (const auto& [node, s] : status) {
        result.insert({node, s});
    }
    return result;
}

void
UsdProfileRegistry::_CapabilityGraph::_DFSTransitive(
    const TfToken& node,
    bool pathDeprecated,
    std::unordered_map<TfToken, UsdProfileRegistry::QueryStatus,
                       TfToken::HashFunctor>& status,
    std::unordered_set<TfToken, TfToken::HashFunctor>& inPath) const
{
    using QS = UsdProfileRegistry::QueryStatus;

    if (!inPath.insert(node).second) {
        return;  // cycle in current DFS path
    }

    QS incoming = pathDeprecated ? QS::Deprecated : QS::ValidPath;
    auto [it, inserted] = status.try_emplace(node, incoming);

    bool propagate = inserted;
    if (!inserted) {
        QS prior = it->second;
        if (prior != QS::DeprecationConflict && prior != incoming) {
            // New path with different deprecation status: escalate and re-propagate
            // so descendants also receive the new context.
            it->second = QS::DeprecationConflict;
            propagate = true;
        }
        // If same status or already DeprecationConflict: no update, no re-propagation.
    }

    if (propagate) {
        auto edgesIt = incomingEdgeMap.find(node);
        if (edgesIt != incomingEdgeMap.end()) {
            for (const auto& edge : edgesIt->second) {
                _DFSTransitive(edge.name, pathDeprecated || edge.deprecated,
                               status, inPath);
            }
        }
    }

    inPath.erase(node);
}

UsdProfileRegistry::_CapabilityGraph::_CapabilityGraph() = default;
UsdProfileRegistry::_CapabilityGraph::~_CapabilityGraph() = default;

UsdProfileRegistry::QueryStatus
UsdProfileRegistry::_CapabilityGraph::HasPredecessor(const TfToken& capability,
                                const TfToken& target) const
{
    if (capability == target) {
        return UsdProfileRegistry::QueryStatus::NoPath; // reject self-cycles.
    }
    std::unordered_set<TfToken, TfToken::HashFunctor> visited;
    return DepthFirstSearch(capability, target, visited);
}

UsdProfileRegistry::UsdProfileRegistry()
: _capabilityGraph(new _CapabilityGraph())
{
    _RegisterFromPlugins();
}

UsdProfileRegistry::~UsdProfileRegistry() = default;

/* static */
UsdProfileRegistry&
UsdProfileRegistry::GetInstance()
{
    return TfSingleton<UsdProfileRegistry>::GetInstance();
}

/* static */
bool
UsdProfileRegistry::HasCapability(const TfToken& capability)
{
    return !ResolveCapability(capability).IsEmpty();
}

/* static */
UsdProfileRegistry::QueryStatus
UsdProfileRegistry::CoversCapabilities(
    const TfToken& perspective,
    const std::set<TfToken>& required,
    const std::set<TfToken>& excepted,
    std::set<CapabilityResult>* results,
    bool allowExceptions)
{
    if (results) {
        results->clear();
    }

    if (required.empty()) {
        return QueryStatus::NoPath;
    }

    // Resolve perspective through the versioning rules.
    TfToken resolvedPerspective = ResolveCapability(perspective);
    if (resolvedPerspective.IsEmpty()) {
        return QueryStatus::NoPath;
    }

    // Build a resolved set of excepted tokens for O(1) lookup.
    std::unordered_set<TfToken, TfToken::HashFunctor> resolvedExcepted;
    for (const TfToken& e : excepted) {
        TfToken resolved = ResolveCapability(e);
        if (!resolved.IsEmpty()) {
            resolvedExcepted.insert(resolved);
        } else {
            resolvedExcepted.insert(e);
        }
    }

    UsdProfileRegistry& instance = UsdProfileRegistry::GetInstance();

    // Precedence: NoPath > DeprecationConflict > Excepted > Deprecated > ValidPath
    // CycleFound is treated as NoPath in the aggregate.
    // A single NoPath (or Excepted, unless allowExceptions) makes the
    // aggregate NoPath.
    QueryStatus aggregate = QueryStatus::ValidPath;
    bool anyNoPath = false;
    bool anyExcepted = false;

    for (const TfToken& cap : required) {
        // Resolve each required capability — unversioned names match the
        // highest registered versioned form; versioned names are exact.
        TfToken resolvedCap = ResolveCapability(cap);
        const TfToken& reportToken = resolvedCap.IsEmpty() ? cap : resolvedCap;

        QueryStatus s = resolvedCap.IsEmpty()
            ? QueryStatus::NoPath
            : instance._capabilityGraph->HasPredecessor(
                resolvedPerspective, resolvedCap);

        // An exception records a capability the perspective doesn't support,
        // so it applies only where there's no path. A capability that is
        // reached keeps its status, so a stale exception can't make the
        // query fail.
        if ((s == QueryStatus::NoPath || s == QueryStatus::CycleFound)
                && resolvedExcepted.count(reportToken)) {
            s = QueryStatus::Excepted;
        }

        if (results) {
            results->insert({reportToken, s});
        }

        if (s == QueryStatus::Excepted && allowExceptions) {
            anyExcepted = true;
            continue;
        }

        if (s == QueryStatus::NoPath || s == QueryStatus::CycleFound
                || s == QueryStatus::Excepted) {
            anyNoPath = true;
            // Keep accumulating so results is fully populated.
            continue;
        }

        // Escalate aggregate: DeprecationConflict > Deprecated > ValidPath
        if (s == QueryStatus::DeprecationConflict) {
            aggregate = QueryStatus::DeprecationConflict;
        } else if (s == QueryStatus::Deprecated
                   && aggregate != QueryStatus::DeprecationConflict) {
            aggregate = QueryStatus::Deprecated;
        }
    }

    if (anyNoPath) {
        return QueryStatus::NoPath;
    }
    if (anyExcepted && aggregate != QueryStatus::DeprecationConflict) {
        return QueryStatus::Excepted;
    }
    return aggregate;
}

/* static */
UsdProfileRegistry::QueryStatus
UsdProfileRegistry::SatisfiesCapabilities(
    const TfToken& capability,
    const std::set<TfToken>& provided,
    std::set<CapabilityResult>* results)
{
    if (results) {
        results->clear();
    }

    TfToken resolvedCapability = ResolveCapability(capability);
    if (resolvedCapability.IsEmpty()) {
        return QueryStatus::NoPath;
    }

    // Resolved tokens are registered nodes, so query the graph directly
    // below; the public queries would resolve them again, which would turn
    // the node for a _v0 request into the latest version.
    const _CapabilityGraph& graph = *GetInstance()._capabilityGraph;

    // Profiles are bundles of requirements, not something an asset provides,
    // so a profile is never provided and never a requirement.
    auto isProfile = [&graph](const TfToken& cap) {
        auto metadata = graph.GetMetadata(cap);
        return metadata && metadata->IsProfile();
    };

    // A provided capability also provides everything it depends on: its
    // transitive predecessors, through deprecated edges too. A provided
    // profile provides nothing. Unknown tokens are kept as given; they can't
    // match a requirement.
    std::unordered_set<TfToken, TfToken::HashFunctor> resolvedProvided;
    for (const TfToken& p : provided) {
        const TfToken resolved = ResolveCapability(p);
        if (resolved.IsEmpty()) {
            resolvedProvided.insert(p);
            continue;
        }
        if (isProfile(resolved)
                || !resolvedProvided.insert(resolved).second) {
            continue;
        }
        for (const CapabilityResult& pred :
                 graph.GetTransitivePredecessors(resolved)) {
            resolvedProvided.insert(pred.capability);
        }
    }

    // Requirements are every ancestor of the capability, plus the capability
    // itself, leaving out profiles. A profile among the ancestors still
    // contributes its own ancestors.
    std::set<CapabilityResult> required;
    for (const CapabilityResult& pred :
             graph.GetTransitivePredecessors(resolvedCapability)) {
        if (!isProfile(pred.capability)) {
            required.insert(pred);
        }
    }
    if (!isProfile(resolvedCapability)) {
        required.insert({resolvedCapability, QueryStatus::ValidPath});
    }

    // Precedence: NoPath > DeprecationConflict > Deprecated > ValidPath
    QueryStatus aggregate = QueryStatus::ValidPath;
    bool anyNoPath = false;

    for (const CapabilityResult& req : required) {
        QueryStatus s = resolvedProvided.count(req.capability)
            ? req.status : QueryStatus::NoPath;

        if (results) {
            results->insert({req.capability, s});
        }

        if (s == QueryStatus::NoPath || s == QueryStatus::CycleFound) {
            anyNoPath = true;
            continue;
        }

        if (s == QueryStatus::DeprecationConflict) {
            aggregate = QueryStatus::DeprecationConflict;
        } else if (s == QueryStatus::Deprecated
                   && aggregate != QueryStatus::DeprecationConflict) {
            aggregate = QueryStatus::Deprecated;
        }
    }

    if (anyNoPath) {
        return QueryStatus::NoPath;
    }
    return aggregate;
}

/* static */
bool
UsdProfileRegistry::IsProfile(const TfToken& capability)
{
    auto c = GetInstance()._capabilityGraph->GetMetadata(
        ResolveCapability(capability));
    return c && c->IsProfile();
}

/* static */
VtDictionary
UsdProfileRegistry::GetCapabilityMetadata(const TfToken& capability)
{
    VtDictionary result;
    auto c = GetInstance()._capabilityGraph->GetMetadata(
        ResolveCapability(capability));
    if (c) {
        result["name"]      = VtValue(c->GetName().GetString());
        result["docstring"] = VtValue(c->GetDocString());
        result["style"]     = VtValue(c->GetStyle().GetString());
        result["subgraph"]  = VtValue(c->GetSubgraph().GetString());
        result["isProfile"] = VtValue(c->IsProfile());
    }
    return result;
}

/* static */
std::set<UsdProfileRegistry::CapabilityResult>
UsdProfileRegistry::GetPredecessors(const TfToken& capability)
{
    return GetInstance()._capabilityGraph->GetPredecessors(
        ResolveCapability(capability));
}

/* static */
std::set<UsdProfileRegistry::CapabilityResult>
UsdProfileRegistry::GetTransitivePredecessors(const TfToken& capability)
{
    return GetInstance()._capabilityGraph->GetTransitivePredecessors(
        ResolveCapability(capability));
}

/* static */
std::pair<TfToken, int>
UsdProfileRegistry::ParseCapabilityVersion(const TfToken& capability)
{
    const std::string& s = capability.GetString();

    // Find the last occurrence of "_v" followed by one or more digits.
    // We scan backwards so "usd.foo_v2_v3" correctly finds "_v3".
    size_t pos = std::string::npos;
    size_t searchFrom = s.size();
    while (searchFrom > 1) {
        size_t found = s.rfind("_v", searchFrom - 1);
        if (found == std::string::npos) {
            break;
        }
        // Verify every character after "_v" is a digit and there is at least one.
        size_t digitStart = found + 2;
        if (digitStart < s.size()) {
            bool allDigits = true;
            for (size_t i = digitStart; i < s.size(); ++i) {
                if (!std::isdigit(static_cast<unsigned char>(s[i]))) {
                    allDigits = false;
                    break;
                }
            }
            if (allDigits) {
                pos = found;
                break;
            }
        }
        searchFrom = found;
    }

    if (pos == std::string::npos) {
        // No _vN suffix: the unversioned form is implicitly version 0, the
        // same as _v0.
        return {capability, 0};
    }

    TfToken baseName(s.substr(0, pos));
    int version = std::stoi(s.substr(pos + 2));
    return {baseName, version};
}

/* static */
TfToken
UsdProfileRegistry::ResolveCapability(const TfToken& capability)
{
    TRACE_FUNCTION();

    UsdProfileRegistry& instance = UsdProfileRegistry::GetInstance();

    auto [inputBase, inputVersion] = ParseCapabilityVersion(capability);
    if (inputBase != capability) {
        // An explicit _vN suffix names exactly that version and never a
        // higher sibling. _v0 can't be registered; it names the unversioned
        // node, which is implicitly version 0.
        const TfToken& exact = inputVersion == 0 ? inputBase : capability;
        return instance._capabilityGraph->HasCapability(exact)
            ? exact : TfToken();
    }

    // An unversioned input means any version. Scan all registered
    // capabilities for forms sharing the base name; the highest N wins, and
    // the unversioned node counts as 0. With no versioned form, the
    // unversioned node itself wins.
    TfToken best;
    int bestVersion = -1;  // -1 = nothing found yet

    for (const TfToken& cap : instance._capabilityGraph->GetAllCapabilities()) {
        auto [base, ver] = ParseCapabilityVersion(cap);
        if (base != inputBase) continue;

        if (ver > bestVersion) {
            best = cap;
            bestVersion = ver;
        }
    }

    return best;
}

/* static */
UsdProfileRegistry::QueryStatus
UsdProfileRegistry::HasPredecessor(const TfToken& capabilityA, const TfToken& capabilityB)
{
    TfToken resolvedA = ResolveCapability(capabilityA);
    TfToken resolvedB = ResolveCapability(capabilityB);
    if (resolvedA.IsEmpty() || resolvedB.IsEmpty()) {
        return QueryStatus::NoPath;
    }
    UsdProfileRegistry& instance = UsdProfileRegistry::GetInstance();
    return instance._capabilityGraph->HasPredecessor(resolvedA, resolvedB);
}


// Shared implementation: gather impliesCapabilities from plugInfo for a type
// and all its ancestor types (including the type itself). The plugInfo value
// is a JSON string array (e.g. ["usd.core.colorspace"]); strengths live on
// the consumer's claim, not on the implication. Results are cached per TfType
// in a shared static cache behind cacheMutex.
static std::set<TfToken>
_GetTypeImpliedCapabilities(const TfType& type)
{
    if (type.IsUnknown()) {
        return {};
    }

    static std::mutex cacheMutex;
    static std::unordered_map<TfType, std::set<TfToken>, TfHash> cache;

    {
        std::lock_guard<std::mutex> lock(cacheMutex);
        auto it = cache.find(type);
        if (it != cache.end()) {
            return it->second;
        }
    }

    // Walk the full inheritance chain (type itself at index 0).
    std::vector<TfType> ancestors;
    type.GetAllAncestorTypes(&ancestors);

    std::set<TfToken> result;
    PlugRegistry& plugReg = PlugRegistry::GetInstance();

    static const TfToken impliesKey("impliesCapabilities");
    for (const TfType& t : ancestors) {
        if (t.IsUnknown()) {
            TF_CODING_ERROR("Malformed impliesCapabilities found");
            continue;
        }
        JsValue impliesVal = plugReg.GetDataFromPluginMetaData(t, impliesKey);
        if (impliesVal.IsNull() || !impliesVal.IsArray()) {
            continue;
        }
        for (const JsValue& capVal : impliesVal.GetJsArray()) {
            if (!capVal.IsString()) {
                continue;
            }
            result.insert(TfToken(capVal.GetString()));
        }
    }

    std::lock_guard<std::mutex> lock(cacheMutex);
    return cache.emplace(type, std::move(result)).first->second;
}

/* static */
std::set<TfToken>
UsdProfileRegistry::GetTypeImpliedCapabilities(const TfType& type,
                                               TypeCapabilityCache* cache)
{
    if (type.IsUnknown()) {
        return {};
    }

    // The caller's cache is checked before the registry-wide cache
    if (cache) {
        auto it = cache->find(type);
        if (it != cache->end()) {
            return it->second;
        }
    }

    std::set<TfToken> result = _GetTypeImpliedCapabilities(type);

    if (cache) {
        cache->emplace(type, result);
    }

    return result;
}

/* static */
std::set<TfToken>
UsdProfileRegistry::GetPrimImpliedCapabilities(const UsdPrim& prim,
                                               PrimCapabilityCache* cache)
{
    if (!prim) {
        return {};
    }

    // The cache is optional. Without one, use a local cache so a layer shared
    // by several nodes of the prim index is only looked up once.
    PrimCapabilityCache localCache;
    if (!cache) {
        cache = &localCache;
    }

    std::set<TfToken> implied;

    // Applied API schemas. Multiple-apply schemas imply capabilities by type,
    // so drop the instance name.
    for (const TfToken& schemaToken : prim.GetAppliedSchemas()) {
        const TfToken typeName =
            UsdSchemaRegistry::GetTypeNameAndInstance(schemaToken).first;
        const TfType schemaType = UsdSchemaRegistry::GetTypeFromName(typeName);
        if (schemaType.IsUnknown()) {
            continue;
        }
        std::set<TfToken> schemaCaps =
            GetTypeImpliedCapabilities(schemaType, &cache->typeCache);
        implied.insert(schemaCaps.begin(), schemaCaps.end());
    }

    // The concrete prim type.
    const TfToken primTypeName = prim.GetTypeName();
    if (!primTypeName.IsEmpty()) {
        const TfType primType = UsdSchemaRegistry::GetTypeFromName(primTypeName);
        if (!primType.IsUnknown()) {
            std::set<TfToken> typeCaps =
                GetTypeImpliedCapabilities(primType, &cache->typeCache);
            implied.insert(typeCaps.begin(), typeCaps.end());
        }
    }

    // The file formats of the layers that contribute to the prim. Skip inert
    // nodes, except relocates, as UsdPrimCompositionQuery does.
    //
    // Use the expanded prim index, not the cached GetPrimIndex(). The cached
    // index culls nodes that hold no specs for the prim, so a prim defined
    // only locally beneath a reference or payload would lose the referenced
    // layers' formats. It is also empty for a prototype's root prim. The
    // expanded index is recomputed on every call, which costs much more than
    // GetPrimIndex() per prim.
    const PcpPrimIndex expandedPrimIndex = prim.ComputeExpandedPrimIndex();
    for (const PcpNodeRef& node : expandedPrimIndex.GetNodeRange()) {
        if (node.IsInert() && node.GetArcType() != PcpArcTypeRelocate) {
            continue;
        }
        for (const SdfLayerRefPtr& layer : node.GetLayerStack()->GetLayers()) {
            if (!layer || layer->IsAnonymous()) {
                continue;
            }
            auto [layerIt, inserted] =
                cache->layerCache.try_emplace(SdfLayerHandle(layer));
            if (inserted) {
                if (SdfFileFormatConstPtr fmt = layer->GetFileFormat()) {
                    layerIt->second = TfType::Find(*fmt);
                }
            }
            const TfType& formatType = layerIt->second;
            if (formatType.IsUnknown()) {
                continue;
            }
            std::set<TfToken> fmtCaps =
                GetTypeImpliedCapabilities(formatType, &cache->typeCache);
            implied.insert(fmtCaps.begin(), fmtCaps.end());
        }
    }

    return implied;
}

/* static */
TfToken
UsdProfileRegistry::GetStyleForCapability(const TfToken& cap)
{
    auto c = GetInstance()._capabilityGraph->GetMetadata(
        ResolveCapability(cap));
    return c ? c->GetStyle() : TfToken{};
}

/* static */
TfToken
UsdProfileRegistry::GetSubgraphForCapability(const TfToken& cap)
{
    auto c = GetInstance()._capabilityGraph->GetMetadata(
        ResolveCapability(cap));
    return c ? c->GetSubgraph() : TfToken{};
}

/* static */
std::string
UsdProfileRegistry::GetDocString(const TfToken& cap)
{
    auto c = GetInstance()._capabilityGraph->GetMetadata(
        ResolveCapability(cap));
    return c ? c->GetDocString() : std::string{};
}

/* static */
std::string
UsdProfileRegistry::GetDisplayName(const TfToken& cap)
{
    auto c = GetInstance()._capabilityGraph->GetMetadata(
        ResolveCapability(cap));
    return c ? std::string{c->GetName()} : std::string{};
}

/* static */
std::map<TfToken, std::string>
UsdProfileRegistry::GetCapabilityStyles()
{
    return UsdProfileRegistry::GetInstance()._capabilityStyles;
}

/* static */
std::set<TfToken>
UsdProfileRegistry::GetAllCapabilities()
{
    UsdProfileRegistry& instance = UsdProfileRegistry::GetInstance();
    return instance._capabilityGraph->GetAllCapabilities();
}

/* static */
std::set<TfToken>
UsdProfileRegistry::GetAllProfiles()
{
    UsdProfileRegistry& instance = UsdProfileRegistry::GetInstance();
    return instance._capabilityGraph->GetAllProfiles();
}

// Helper function to read a string from a dictionary
static std::string
_GetStringFromDict(const JsObject &dict, const std::string &key, 
                   const std::string &defaultValue = "")
{
    JsObject::const_iterator i = dict.find(key);
    if (i != dict.end() && i->second.IsString()) {
        return i->second.GetString();
    }
    return defaultValue;
}

// Read the presentation string \p key from capability \p capId's object.
// A missing key returns \p defaultValue; a wrong-typed one warns and returns
// \p defaultValue.
static std::string
_ReadPresentationString(const JsObject& capObj, const TfToken& capId,
                        const TfToken& key, const std::string& defaultValue)
{
    auto it = capObj.find(key);
    if (it == capObj.end()) {
        return defaultValue;
    }
    if (!it->second.IsString()) {
        TF_WARN("Expected string for %s on capability '%s' - using default",
                key.GetText(), capId.GetText());
        return defaultValue;
    }
    return it->second.GetString();
}

bool
UsdProfileRegistry::_MergeProfileData(
    const JsObject& profileData)
{
    bool valid = true;

    // --- Styles ---

    auto stylesIt = profileData.find(_tokens->CapabilityStylesKey);
    if (stylesIt != profileData.end()) {
        if (!stylesIt->second.IsObject()) {
            TF_RUNTIME_ERROR("Expected object for 'CapabilityStyles'");
            valid = false;
        } else {
            const JsObject& stylesData = stylesIt->second.GetJsObject();
            for (const auto& stylePair : stylesData) {
                const TfToken style(stylePair.first);
                if (!stylePair.second.IsString()) {
                    TF_WARN("Expected string for capability style '%s' - "
                            "ignoring", style.GetText());
                    continue;
                }
                const std::string value = stylePair.second.GetString();
                const auto [it, inserted] =
                    _capabilityStyles.emplace(style, value);
                if (!inserted && it->second != value) {
                    TF_WARN("Duplicate capability style '%s' - keeping the "
                            "first definition", style.GetText());
                }
            }
        }
    }

    // --- Build capability graph ---

    auto capsIt = profileData.find(_tokens->CapabilitiesKey);
    if (capsIt == profileData.end()) {
        // No Capabilities section is valid (e.g., plugin only has styles)
        return valid;
    }
    if (!capsIt->second.IsObject()) {
        TF_RUNTIME_ERROR("Expected object for 'Capabilities'");
        return false;
    }

    const JsObject& capsData = capsIt->second.GetJsObject();
    for (const auto& capPair : capsData) {
        const TfToken capId(capPair.first);

        if (!capPair.second.IsObject()) {
            TF_RUNTIME_ERROR("Expected object for capability '%s'",
                     capId.GetText());
            valid = false;
            continue;
        }

        const JsObject& capObj = capPair.second.GetJsObject();
        bool capValid = true;

        // Extract predecessors (incoming edges)
        // Supports hybrid format: string or object with deprecation
        std::vector<_CapabilityGraph::Edge> incomingEdges;
        auto predIt = capObj.find(_tokens->PredecessorsKey);
        if (predIt != capObj.end()) {
            if (!predIt->second.IsArray()) {
                TF_RUNTIME_ERROR(
                    "Expected array for 'predecessors' on capability '%s'",
                    capId.GetText());
                capValid = false;
            } else {
                const JsArray& predArray = predIt->second.GetJsArray();
                for (const JsValue& predValue : predArray) {
                    _CapabilityGraph::Edge edge;
                    edge.deprecated = false;

                    if (predValue.IsString()) {
                        edge.name = TfToken(predValue.GetString());
                    }
                    else if (predValue.IsObject()) {
                        const JsObject& predObj =
                            predValue.GetJsObject();

                        auto nameIt = predObj.find("name");
                        if (nameIt == predObj.end()
                                || !nameIt->second.IsString()) {
                            TF_RUNTIME_ERROR(
                                "Predecessor object missing string 'name' "
                                "for capability '%s'", capId.GetText());
                            capValid = false;
                            break;
                        }
                        edge.name = TfToken(nameIt->second.GetString());

                        auto deprecatedIt = predObj.find("deprecated");
                        if (deprecatedIt != predObj.end()) {
                            if (!deprecatedIt->second.IsBool()) {
                                TF_RUNTIME_ERROR(
                                    "Expected bool for 'deprecated' on "
                                    "predecessor of capability '%s'",
                                    capId.GetText());
                                capValid = false;
                                break;
                            }
                            edge.deprecated =
                                deprecatedIt->second.GetBool();
                        }
                    }
                    else {
                        TF_RUNTIME_ERROR(
                            "Invalid predecessor format for capability '%s'",
                            capId.GetText());
                        capValid = false;
                        break;
                    }

                    // Canonicalize duplicate predecessor entries.
                    bool duplicate = false;
                    for (const auto& existing : incomingEdges) {
                        if (existing.name != edge.name) {
                            continue;
                        }
                        if (existing.deprecated != edge.deprecated) {
                            TF_WARN("Conflicting duplicate predecessor '%s' "
                                    "on capability '%s' - reporting "
                                    "DeprecationConflict",
                                    edge.name.GetText(), capId.GetText());
                            // Keep both so queries can report the conflict.
                        } else {
                            TF_WARN("Duplicate predecessor '%s' on capability "
                                    "'%s' - ignoring duplicate",
                                    edge.name.GetText(), capId.GetText());
                            duplicate = true;
                        }
                        break;
                    }
                    if (!duplicate) {
                        incomingEdges.push_back(std::move(edge));
                    }
                }
            }
        }

        if (!capValid) {
            valid = false;
            continue;
        }

        // Presentation metadata: a wrong type degrades to the default.
        const std::string docstring = _ReadPresentationString(
            capObj, capId, _tokens->DocstringKey, "");
        const std::string displayName = _ReadPresentationString(
            capObj, capId, _tokens->NameKey, capId.GetString());
        const TfToken style(_ReadPresentationString(
            capObj, capId, _tokens->StyleKey, ""));
        const TfToken subgraph(_ReadPresentationString(
            capObj, capId, _tokens->SubgraphKey, ""));

        bool isProfile = false;
        auto isProfileIt = capObj.find(_tokens->IsProfileKey);
        if (isProfileIt != capObj.end()) {
            if (!isProfileIt->second.IsBool()) {
                TF_RUNTIME_ERROR(
                    "Expected bool for 'isProfile' on capability '%s'",
                    capId.GetText());
                capValid = false;
            } else {
                isProfile = isProfileIt->second.GetBool();
            }
        }

        if (!capValid) {
            valid = false;
            continue;
        }

        Capability cap(capId, TfToken(displayName), docstring,
                       isProfile);
        cap.SetStyle(style);
        cap.SetSubgraph(subgraph);

        _capabilityGraph->AddCapability(capId, incomingEdges, cap);
    }

    return valid;
}

struct UsdProfileRegistry::_ProfilesSource {
    std::string pluginName;
    std::string pluginPath;
    JsValue profiles;
};

bool
UsdProfileRegistry::_LoadProfiles(
    std::vector<_ProfilesSource>* sources,
    std::vector<std::string>* errors)
{
    // Merge in plugin-name order, so duplicate capability/style precedence
    // does not depend on discovery order. The path only breaks ties between
    // same-name plugins; the stable sort keeps the given order after that.
    std::stable_sort(sources->begin(), sources->end(),
                     [](const _ProfilesSource& a, const _ProfilesSource& b) {
                         if (a.pluginName != b.pluginName) {
                             return a.pluginName < b.pluginName;
                         }
                         return a.pluginPath < b.pluginPath;
                     });

    // Merge every plugin and validate the result even after an error, so
    // one load reports as many problems as possible.
    for (const _ProfilesSource& source : *sources) {
        if (!source.profiles.IsObject()) {
            errors->push_back(TfStringPrintf(
                "Expected object for 'Profiles' in plugin '%s' (%s)",
                source.pluginName.c_str(), source.pluginPath.c_str()));
            continue;
        }

        TfDiagnosticTrap trap;
        const bool merged = _MergeProfileData(source.profiles.GetJsObject());
        const bool hasErrors = !merged || trap.HasErrors();
        if (trap.IsClean() && !hasErrors) {
            continue;
        }

        std::vector<std::string> msgs;
        trap.ForEach([&](TfDiagnosticBase const& d) {
            msgs.push_back(d.GetCommentary());
        });
        trap.Clear();
        const std::string msg = TfStringPrintf(
            "Problems loading Profiles data from plugin '%s' (%s): %s",
            source.pluginName.c_str(), source.pluginPath.c_str(),
            TfStringJoin(msgs, "; ").c_str());
        if (hasErrors) {
            errors->push_back(msg);
        } else {
            TF_WARN("%s", msg.c_str());
        }
    }

    // Validate the graph.
    std::vector<std::string> validationErrors;
    _capabilityGraph->ValidateEdges(&validationErrors);
    _capabilityGraph->ValidateAcyclic(&validationErrors);
    _capabilityGraph->ValidateRoot(&validationErrors);
    _capabilityGraph->ValidateVersionSuffixes(&validationErrors);
    std::sort(validationErrors.begin(), validationErrors.end());
    errors->insert(errors->end(),
                   validationErrors.begin(), validationErrors.end());

    // Any error leaves the registry empty.
    if (!errors->empty()) {
        _capabilityGraph->Clear();
        _capabilityStyles.clear();
        return false;
    }
    return true;
}

void
UsdProfileRegistry::_RegisterFromPlugins()
{
    TRACE_SCOPE("UsdProfileRegistry::_RegisterFromPlugins");

    std::vector<_ProfilesSource> sources;
    for (const PlugPluginPtr& plug :
             PlugRegistry::GetInstance().GetAllPlugins()) {
        const JsObject& metadata = plug->GetMetadata();
        auto profilesIt = metadata.find(_tokens->PluginProfilesKey);
        if (profilesIt != metadata.end()) {
            sources.push_back(
                {plug->GetName(), plug->GetPath(), profilesIt->second});
        }
    }

    std::vector<std::string> errors;
    if (!_LoadProfiles(&sources, &errors)) {
        for (const std::string& err : errors) {
            TF_RUNTIME_ERROR("%s", err.c_str());
        }
        TF_RUNTIME_ERROR("Profiles metadata has errors; the capability "
                         "registry is empty");
    }
}

class Usd_ProfilesRegistryTestAccess {
public:
    static void Clear() {
        UsdProfileRegistry& instance = UsdProfileRegistry::GetInstance();
        instance._capabilityGraph->Clear();
        instance._capabilityStyles.clear();
    }

    static bool LoadFromFile(const std::string& filePath,
                             std::vector<std::string>* errors) {
        // Clear existing state. Every failure below, including an unreadable
        // file, leaves the registry empty.
        Clear();

        // Open and parse the JSON file
        std::ifstream ifs(filePath);
        if (!ifs.is_open()) {
            if (errors) {
                errors->push_back(
                    TfStringPrintf("Failed to open file: %s", filePath.c_str()));
            }
            return false;
        }

        JsParseError parseError;
        JsValue root = JsParseStream(ifs, &parseError);
        if (root.IsNull()) {
            if (errors) {
                errors->push_back(
                    TfStringPrintf("JSON parse error in '%s' at line %d col %d: %s",
                        filePath.c_str(),
                        parseError.line, parseError.column,
                        parseError.reason.c_str()));
            }
            return false;
        }

        if (!root.IsObject()) {
            if (errors) {
                errors->push_back(
                    TfStringPrintf("Expected JSON object at root of '%s'",
                        filePath.c_str()));
            }
            return false;
        }

        const JsObject& rootObj = root.GetJsObject();

        // Unwrap canonical plugInfo.json format:
        //   { "Plugins": [{ "Info": { "Profiles": {...} }, ... }, ...] }
        // Iterate each plugin entry, extract its Info dict, and look for Profiles.
        UsdProfileRegistry& instance = UsdProfileRegistry::GetInstance();

        auto pluginsIt = rootObj.find("Plugins");
        if (pluginsIt == rootObj.end() || !pluginsIt->second.IsArray()) {
            if (errors) {
                errors->push_back(TfStringPrintf(
                    "Expected 'Plugins' array at root of '%s'",
                    filePath.c_str()));
            }
            return false;
        }

        // Each plugin entry stands in for one plugin found by Plug. The file
        // is the path of every plugin it lists; _LoadProfiles keeps their
        // array order after sorting by name.
        std::vector<std::string> loadErrors;
        std::vector<UsdProfileRegistry::_ProfilesSource> sources;
        for (const JsValue& pluginValue : pluginsIt->second.GetJsArray()) {
            if (!pluginValue.IsObject()) {
                loadErrors.push_back("Expected object for a Plugins entry");
                continue;
            }
            const JsObject& pluginObj = pluginValue.GetJsObject();
            const std::string pluginName =
                _GetStringFromDict(pluginObj, "Name");

            auto infoIt = pluginObj.find("Info");
            if (infoIt == pluginObj.end()) {
                continue;
            }
            if (!infoIt->second.IsObject()) {
                loadErrors.push_back(TfStringPrintf(
                    "Expected object for 'Info' in plugin '%s'",
                    pluginName.c_str()));
                continue;
            }
            const JsObject& infoDict = infoIt->second.GetJsObject();

            auto profilesIt = infoDict.find(_tokens->PluginProfilesKey);
            if (profilesIt != infoDict.end()) {
                sources.push_back({pluginName, filePath, profilesIt->second});
            }
        }

        const bool valid = instance._LoadProfiles(&sources, &loadErrors);
        if (errors) {
            errors->insert(errors->end(),
                           loadErrors.begin(), loadErrors.end());
        }
        return valid;
    }
};

USDPROFILES_API void
Usd_ProfilesRegistryTestClear()
{
    Usd_ProfilesRegistryTestAccess::Clear();
}

USDPROFILES_API bool
Usd_ProfilesRegistryTestLoadFromFile(
    const std::string& filePath,
    std::vector<std::string>* errors)
{
    return Usd_ProfilesRegistryTestAccess::LoadFromFile(filePath, errors);
}

PXR_NAMESPACE_CLOSE_SCOPE
