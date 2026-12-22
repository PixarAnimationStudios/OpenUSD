//
// Copyright 2022 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/stageSceneIndex.h"

#include "pxr/usdImaging/usdImaging/adapterManager.h"
#include "pxr/usdImaging/usdImaging/apiSchemaAdapter.h"
#include "pxr/usdImaging/usdImaging/dataSourceStage.h"
#include "pxr/usdImaging/usdImaging/primAdapter.h"
#include "pxr/usdImaging/usdImaging/tokens.h"
#include "pxr/usdImaging/usdImaging/sceneIndexCreateArgsSchema.h"

#include "pxr/imaging/hd/dataSourceTypeDefs.h"
#include "pxr/imaging/hd/overlayContainerDataSource.h"
#include "pxr/imaging/hd/retainedDataSource.h"

#include "pxr/usd/ar/resolverScopedCache.h"
#include "pxr/usd/sdf/path.h"
#include "pxr/usd/usd/attribute.h"
#include "pxr/usd/usd/primFlags.h"
#include "pxr/usd/usd/primRange.h"
#include "pxr/usd/usdHydra/primAPI.h"

#include "pxr/base/tf/denseHashSet.h"
#include "pxr/base/tf/hash.h"

#include <deque>
#include <iterator>
#include <unordered_set>
#include <utility>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

namespace
{

const char * const _subprimPrefix = "__";
    
using AdapterEntry = UsdImaging_AdapterManager::AdapterEntry;
using AdapterEntries = UsdImaging_AdapterManager::AdapterEntries;

TfToken
_AddSubprimPrefix(const TfToken &name)
{
    return TfToken(_subprimPrefix + name.GetString());
}

SdfPath
_SubPrimPath(const SdfPath &path, const TfToken subprim)
{
    if (subprim.IsEmpty()) {
        return path;
    }
    return path.AppendChild(_AddSubprimPrefix(subprim));
}

bool
_Contains(const TfTokenVector &vec, const TfToken &t)
{
    return std::find(vec.begin(), vec.end(), t) != vec.end();
}

bool
_Contains(const TfDenseHashSet<TfToken, TfHash> &s, const TfToken &t)
{
    return s.find(t) != s.end();
}

TfTokenVector
_GetImagingSubprims(
    UsdPrim const& prim,
    const AdapterEntries &entries)
{
    switch (entries.size())
    {
    case 0:
        {
            // If this prim isn't handled by any adapters, make sure we
            // include the trivial subprim "".
            static const TfTokenVector s_default = { TfToken() };
            return s_default;
        }
    case 1:
        {
            TfTokenVector subprims = entries[0].adapter->GetImagingSubprims(
                prim, entries[0].appliedInstanceName);
            // Enforce that the trivial subprim "" always exists, to pick up
            // inherited attributes and for traversal purposes.
            if (!_Contains(subprims, TfToken())) {
                subprims.push_back(TfToken());
            }
            return subprims;
        }
    default:
        {
            // We always add the empty token here and skip it in the loop below.
            // This ensures that we pick up the prim for inherited attributes
            // and for traversal purposes.
            TfTokenVector subprims = { TfToken() };
            TfDenseHashSet<TfToken, TfHash> subprimsSet;

            for (const AdapterEntry &entry : entries) {
                if (!entry.adapter) {
                    continue;
                }
                for (const TfToken &subprim :
                        entry.adapter->GetImagingSubprims(
                            prim, entry.appliedInstanceName)) {
                    if (subprim.IsEmpty()) {
                        continue;
                    }
                    if (!_Contains(subprimsSet, subprim)) {
                        subprims.push_back(subprim);
                        subprimsSet.insert(subprim);
                    }
                }
            }

            return subprims;
        }
    }
}

TfToken
_GetImagingSubprimType(
        const AdapterEntries &entries,
        UsdPrim const& prim,
        const TfToken &subprim)
{
    // strongest non-empty opinion wins
    for (const AdapterEntry &entry : entries) {
        const TfToken result =
            entry.adapter->GetImagingSubprimType(
                prim, subprim, entry.appliedInstanceName);

        if (!result.IsEmpty()) {
            return result;
        }
    }

    return TfToken();
}

HdContainerDataSourceHandle
_GetImagingSubprimData(
        const AdapterEntries &entries,
        UsdPrim const& prim,
        const TfToken &subprim,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
{
    if (entries.empty()) {
        return nullptr;
    }

    if (entries.size() == 1) {
        return entries[0].adapter->GetImagingSubprimData(
            prim, subprim, entries[0].appliedInstanceName, stageGlobals);
    }

    TfSmallVector<HdContainerDataSourceHandle, 8> containers;
    containers.reserve(entries.size());

    for (const AdapterEntry &entry : entries) {
        if (HdContainerDataSourceHandle ds =
                entry.adapter->GetImagingSubprimData(
                    prim, subprim, entry.appliedInstanceName, stageGlobals)) {
            containers.push_back(ds);
        }
    }

    if (containers.empty()) {
        return nullptr;
    }

    if (containers.size() == 1) {
        return containers[0];
    }

    return HdOverlayContainerDataSource::New(
        containers.size(), containers.data());
}

HdDataSourceLocatorSet
_InvalidateImagingSubprim(
        const AdapterEntries &entries,
        UsdPrim const& prim,
        TfToken const& subprim,
        TfTokenVector const& properties,
        const UsdImagingPropertyInvalidationType invalidationType)
{
    if (entries.empty()) {
        return HdDataSourceLocatorSet();
    }

    if (entries.size() == 1) {
        return entries[0].adapter->InvalidateImagingSubprim(
            prim, subprim, entries[0].appliedInstanceName,
            properties, invalidationType);
    }

    HdDataSourceLocatorSet result;

    for (const AdapterEntry &entry : entries) {
        result.insert(
            entry.adapter->InvalidateImagingSubprim(
                prim, subprim, entry.appliedInstanceName,
                properties, invalidationType));
    }

    return result;
}

bool
_GetIncludeUnloadedPrims(HdContainerDataSourceHandle const &createArgs)
{
    const UsdImagingSceneIndexCreateArgsSchema schema =
        UsdImagingSceneIndexCreateArgsSchema::GetFromParent(createArgs);
    HdBoolDataSourceHandle const ds = schema.GetIncludeUnloadedPrims();
    if (!ds) {
        return false;
    }
    return ds->GetTypedValue(0.0f);
}

}

// ---------------------------------------------------------------------------

UsdImagingStageSceneIndex::UsdImagingStageSceneIndex(
        HdContainerDataSourceHandle const &createArgs)
  : _includeUnloadedPrims(_GetIncludeUnloadedPrims(createArgs))
  , _adapterManager(std::make_unique<UsdImaging_AdapterManager>())
{
}

// Note:
// We don't emit notices on destruction.
//
// Let's take A -> B -> C as an example, with A being the stage scene
// index, and -> representing "is an input to". So, C observes B observes A.
// Also assume that we hold local references to A, B, and C.
//
// 1. Scenario: We reset the reference to A.
//    Because B holds a reference to A, resetting a local reference to A will
//    _not_ result in A being destroyed. It'll only decrement the ref count.
//    Only when we reset C will ~A and then ~B be called.
//
// 2. Scenario: We reset references to C and B.
//    At this point, A no longer has any observers.
//
// 3. Scenario: B is merging scene index.
// We should invoke RemoveInputScene(A) to generate the appropriate notices.
//
// In each of these scenarios, it doesn't make sense to emit notices on
// destruction.
//
UsdImagingStageSceneIndex::~UsdImagingStageSceneIndex() = default;

// ---------------------------------------------------------------------------

HdSceneIndexPrim
UsdImagingStageSceneIndex::GetPrim(const SdfPath &path) const
{
    TRACE_FUNCTION();

    static const HdSceneIndexPrim s_emptyPrim = {TfToken(), nullptr};

    if (!_stage) {
        return s_emptyPrim;
    }

    if (path.IsAbsoluteRootPath()) {
        return { TfToken(), UsdImagingDataSourceStage::New(_stage) };
    }

    UsdPrim prim = _stage->GetPrimAtPath(path);
    TfToken subprim;

    // If the prim doesn't exist, see if it's a subprim, e.g.
    // /usdPrim/__subprimName where /usdPrim is a valid path.
    if (!prim) {
        std::string nameToken = path.GetNameToken().GetString();
        if (TfStringStartsWith(nameToken, _subprimPrefix)) {
            subprim = TfToken(nameToken.substr(2));
            prim = _stage->GetPrimAtPath(path.GetParentPath());
        }

        if (!prim) {
            return s_emptyPrim;
        }
    }

    if (prim.IsInstanceProxy()
        && !UsdHydraPrimAPI::ShouldExpandInstancesForPrim(prim)) {
        // Instance proxy prims are not reflected into the scene index
        // unless hydra:expandInstances=1 is set on an ancestor.
        return s_emptyPrim;
    }

    if (!_GetPrimPredicate()(prim)) {
        return s_emptyPrim;
    }

    const AdapterEntries &entries =
        _adapterManager->LookupAdapters(prim).allAdapters;

    HdContainerDataSourceHandle dataSource =
        _GetImagingSubprimData(entries, prim, subprim, _stageGlobals);

    if (subprim.IsEmpty() && !dataSource) {
        static HdContainerDataSourceHandle const empty =
            HdRetainedContainerDataSource::New();
        dataSource = empty;
    }

    return {
        _GetImagingSubprimType(entries, prim, subprim),
        dataSource
    };
}

// ---------------------------------------------------------------------------

SdfPathVector
UsdImagingStageSceneIndex::GetChildPrimPaths(
        const SdfPath &path) const
{
    TRACE_FUNCTION();

    if (!_stage) {
        return {};
    }

    if (!path.IsAbsoluteRootOrPrimPath()) {
        return {};
    }

    UsdPrim prim = _stage->GetPrimAtPath(path);
    if (!prim) {
        return {};
    }

    // Determine if we need to expand instances at this path.
    bool expandInstances = false;
    if (prim.IsInstance() || prim.IsInstanceProxy()) {
        expandInstances = UsdHydraPrimAPI::ShouldExpandInstancesForPrim(prim);
        if (!expandInstances) {
            // This is an instance or instance proxy, but we are not
            // expanding the instance, so there are no children in the
            // Hydra scene index.
            return {};
        }
    }

    SdfPathVector result;

    // This function needs to match Populate() in traversal rules.  Namely:
    // 1.) Unless prim adapter represents descendent prims, all children of
    //     prim (modulo predicate) are traversed, although some of them may
    //     have null type.
    // 2.) If prim has imaging behaviors and defines subprims other than
    //     TfToken(), those need to be considered as well.

    const UsdImaging_AdapterManager::AdaptersEntry &entry =
        _adapterManager->LookupAdapters(prim);

    if (!(entry.primAdapter &&
            entry.primAdapter->GetPopulationMode() ==
                UsdImagingPrimAdapter::RepresentsSelfAndDescendents)) {
        Usd_PrimFlagsPredicate predicate = _GetPrimPredicate();
        if (expandInstances) {
            predicate.TraverseInstanceProxies(true);
        }
        UsdPrimSiblingRange range = prim.GetFilteredChildren(predicate);
        for (const UsdPrim &child: range) {
            result.push_back(child.GetPath());
        }
    }

    const SdfPath primPath = prim.GetPath();
    for (const TfToken &subprim : _GetImagingSubprims(
             prim, entry.allAdapters)) {
        if (!subprim.IsEmpty()) {
            result.push_back(
                primPath.AppendChild(
                    _AddSubprimPrefix(subprim)));
        }
    }

    if (path.IsAbsoluteRootPath()) {
        for (const UsdPrim &protoPrim : _stage->GetPrototypes()) {
            result.push_back(protoPrim.GetPath());
        }
    }

    return result;
}

// ---------------------------------------------------------------------------

void UsdImagingStageSceneIndex::SetTime(UsdTimeCode time)
{
    if (_stageGlobals.GetTime() != time) {
        _SetTime(time);
    }
}

void UsdImagingStageSceneIndex::SetTime(
    UsdTimeCode time,
    const bool forceDirtyingTimeDeps)
{
    if (_stageGlobals.GetTime() != time || forceDirtyingTimeDeps) {
        _SetTime(time);
    }
}

UsdTimeCode UsdImagingStageSceneIndex::GetTime() const
{
    return _stageGlobals.GetTime();
}

void UsdImagingStageSceneIndex::SetStage(UsdStageRefPtr stage)
{
    if (_stage == stage) {
        return;
    }

    TRACE_FUNCTION();

    ArResolverScopedCache resolverCache;

    if (_stage) {
        TF_DEBUG(USDIMAGING_POPULATION).Msg("[Population] Removing </>\n");
        _populatedPaths.clear();
        _SendPrimsRemoved({SdfPath::AbsoluteRootPath()});
        _stageGlobals.Clear();
        TfNotice::Revoke(_objectsChangedNoticeKey);
        _adapterManager->Reset();
    }

    _stage = stage;

    if (_stage) {
        _objectsChangedNoticeKey =
            TfNotice::Register(TfCreateWeakPtr(this),
                &UsdImagingStageSceneIndex::_OnUsdObjectsChanged, _stage);
    }

    _Populate();
}

void UsdImagingStageSceneIndex::_SetTime(UsdTimeCode time)
{
    TRACE_FUNCTION();

    HdSceneIndexObserver::DirtiedPrimEntries dirtied;
    _stageGlobals.SetTime(time, &dirtied);
    if (!dirtied.empty()) {
        _SendPrimsDirtied(dirtied);
    }
}

void UsdImagingStageSceneIndex::_Populate()
{
    if (!_stage) {
        return;
    }

    HdSceneIndexObserver::AddedPrimEntries addedPrims;

    // Populate each subtree, building up a single list of AddedPrimEntries.
    _PopulateSubtree(_stage->GetPseudoRoot(), &addedPrims);
    for (const UsdPrim &prim : _stage->GetPrototypes()) {
        _PopulateSubtree(prim, &addedPrims);
    }
    for (const auto& entry: addedPrims) {
        // We expect paths to be populated in namespace order, so
        // we provide an insertion hint iterator.
        _populatedPaths.insert(_populatedPaths.end(), entry.primPath);
    }

    if (TfDebug::IsEnabled(USDIMAGING_POPULATION)) {
        TF_DEBUG(USDIMAGING_POPULATION).Msg(
            "[Population] Populating\n");
        for (size_t i = 0; i < addedPrims.size(); ++i) {
            TF_DEBUG(USDIMAGING_POPULATION).Msg("\t<%s> (type = %s)\n",
                addedPrims[i].primPath.GetText(),
                addedPrims[i].primType.GetText());
        }
    }

    _SendPrimsAdded(addedPrims);
}

void UsdImagingStageSceneIndex::_PopulateSubtree(
    UsdPrim subtreeRoot,
    HdSceneIndexObserver::AddedPrimEntries *addedPrims)
{
    TRACE_FUNCTION();
    if (!subtreeRoot) {
        return;
    }

    UsdPrimRange range(
        subtreeRoot, UsdTraverseInstanceProxies(_GetPrimPredicate()));

    // During traversal, keep track of whether we are expanding an instance.
    // This will hold the root path of the instance being expanded, or
    // otherwise hold an empty path.  This is used to minimize calls
    // to ShouldExpandInstancesForPrim() during traversal.
    SdfPath instanceExpansionRoot;

    for (auto it = range.begin(); it != range.end(); ++it) {
        const UsdPrim &prim = *it;
        if (prim.IsPseudoRoot()) {
            // XXX for now, we have to make sure the prim at the absolute root
            // path is "added"
            addedPrims->emplace_back(SdfPath::AbsoluteRootPath(), TfToken());
            continue;
        }

        // Instance traversal.
        if (!instanceExpansionRoot.IsEmpty()) {
            // We have been expanding an instance.
            // Check if we are still under the same instance root.
            if (prim.GetPath().HasPrefix(instanceExpansionRoot)) {
                // Still expanding the same instance.
                // Continue traversing its proxy prims.
            } else {
                // No longer under the same instance.
                // Reset instance root, and check below if we have
                // entered a new instnace.
                instanceExpansionRoot = SdfPath::EmptyPath();
            }
        }
        // Check if we have reached a new instance to expand.
        if (instanceExpansionRoot.IsEmpty() && prim.IsInstance()) {
            // We do not need to includeAncestors when checking this prim
            // for Hydra-expansion state because we are already keeping
            // track of that in our recursive namespace traversal.
            constexpr bool includeAncestors = false;
            if (UsdHydraPrimAPI::ShouldExpandInstancesForPrim(
                    prim, includeAncestors)) {
                // We have reached a new instance and it is marked
                // for expansion.
                instanceExpansionRoot = prim.GetPath();
            } else {
                // We have reached a new instance but it is not marked
                // for expansion, so skip its children.  Note that
                // this is the expected common case for instances.
                it.PruneChildren();
            }
        }

        const UsdImaging_AdapterManager::AdaptersEntry &entry =
            _adapterManager->LookupAdapters(prim);

        if (entry.primAdapter &&
                 entry.primAdapter->GetPopulationMode() ==
                     UsdImagingPrimAdapter::RepresentsSelfAndDescendents) {
            it.PruneChildren();
        }

        // Enumerate the imaging sub-prims.
        const SdfPath primPath = prim.GetPath();
        const TfTokenVector subprims =
            _GetImagingSubprims(prim, entry.allAdapters);

        for (TfToken const& subprim : subprims) {
            addedPrims->emplace_back(
                _SubPrimPath(primPath, subprim),
                _GetImagingSubprimType(entry.allAdapters, prim, subprim));
        }
    }
}

Usd_PrimFlagsPredicate
UsdImagingStageSceneIndex::_GetPrimPredicate() const
{
    // This differs from UsdPrimDefaultPredicate by allowing abstract prims,
    // such as overs, classes and their namespace descendants.  Such prims
    // may contain prototypes for UsdGeomPointInstancer.  These prims are
    // subsequently made unrenderable by overriding their prim type to
    // empty in UsdImaging_PiPrototypeSceneIndex.
    if (_includeUnloadedPrims) {
        return UsdPrimIsActive;
    } else {
        return UsdPrimIsActive && UsdPrimIsLoaded;
    }
}

// ---------------------------------------------------------------------------

void
UsdImagingStageSceneIndex::_OnUsdObjectsChanged(
    UsdNotice::ObjectsChanged const& notice,
    UsdStageWeakPtr const& sender)
{
    if (!sender || !TF_VERIFY(sender == _stage)) {
        return;
    }

    TRACE_FUNCTION();

    TF_DEBUG(USDIMAGING_CHANGES).Msg("[Objects Changed] Notice received "
            "from stage with root layer @%s@\n",
            sender->GetRootLayer()->GetIdentifier().c_str());

    // These paths represent objects which have been modified in a structural
    // way, for example changing type or composition topology. These paths may
    // be paths to prims or properties. Prim resyncs trigger a repopulation of
    // the subtree rooted at the prim path. Property resyncs are promoted to
    // hydra property invalidations.
    const UsdNotice::ObjectsChanged::PathRange pathsToResync =
        notice.GetResyncedPaths();
    for (auto it = pathsToResync.begin(); it != pathsToResync.end(); ++it) {
        if (it->IsAbsoluteRootOrPrimPath()) {
            _usdPrimsToResync.push_back(*it);
            TF_DEBUG(USDIMAGING_CHANGES).Msg(" - Resync queued: %s\n",
                    it->GetText());
        } else if (it->IsPropertyPath()) {
            _usdPropertiesToResync[it->GetPrimPath()]
                .push_back(it->GetNameToken());
            TF_DEBUG(USDIMAGING_CHANGES).Msg(
                    " - Property resync queued: %s\n",
                    it->GetText());
            if (it->GetNameToken() == UsdHydraTokens->hydraExpandInstances) {
                // Toggling hydra:expandInstances changes the topology of the
                // scene index, so repopulate the affected subtree.
                _usdPrimsToResync.push_back(it->GetPrimPath());
            }
        }

        // Clear out recorded asset path dependencies since they are
        // subsumed by the object resyncs. This ensures we don't have stale
        // entries for dependent objects that have been removed from the
        // scene.
        _stageGlobals.RemoveAssetPathDependentsUnder(*it);
    }

    // These paths represent objects which have been modified in a
    // non-structural way, for example setting a value. These paths may be paths
    // to prims or properties. Property invalidations flow into hydra as dirty
    // locators. Prim invalidations are promoted to resyncs or ignored.
    const UsdNotice::ObjectsChanged::PathRange pathsToUpdate =
        notice.GetChangedInfoOnlyPaths();
    const SdfSchema& schema = SdfSchema::GetInstance();

    for (auto it = pathsToUpdate.begin(); it != pathsToUpdate.end(); ++it) {
        if (it->IsAbsoluteRootOrPrimPath()) {
            // By default, resync the prim if there are any changes to plugin
            // fields and ignore changes to built-in fields. Schemas typically
            // register their own plugin metadata fields instead of relying on
            // built-in fields.
            const TfTokenVector changedFields = it.GetChangedFields();
            for (const TfToken &field : changedFields) {
                const SdfSchema::FieldDefinition *fieldDef =
                    schema.GetFieldDefinition(field);
                if (fieldDef && fieldDef->IsPlugin()) {
                    _usdPrimsToResync.push_back(*it);
                    TF_DEBUG(USDIMAGING_CHANGES).Msg(
                            " - Resync due to prim update queued: %s\n",
                            it->GetText());
                    break;
                }
            }
        } else if (it->IsPropertyPath()) {
            if (it->GetNameToken() == UsdHydraTokens->hydraExpandInstances) {
                // Toggling hydra:expandInstances changes the topology of the
                // scene index, so repopulate the affected subtree.
                _usdPrimsToResync.push_back(it->GetPrimPath());
                TF_DEBUG(USDIMAGING_CHANGES).Msg(
                        " - Resync queued due to expandInstances change: %s\n",
                        it->GetText());
            }
            _usdPropertiesToUpdate[it->GetPrimPath()]
                .push_back(it->GetNameToken());
            TF_DEBUG(USDIMAGING_CHANGES).Msg(" - Property update queued: %s\n",
                    it->GetText());
        }
    }

    // These paths represent objects under which asset paths have
    // been invalidated. For each such path, we find all of the
    // asset path-dependent objects that have been recorded in the stage
    // globals and invalidate just those objects.
    const UsdNotice::ObjectsChanged::PathRange assetPathsToUpdate =
        notice.GetResolvedAssetPathsResyncedPaths();
    for (const SdfPath &path : assetPathsToUpdate) {
        _stageGlobals.InvalidateAssetPathDependentsUnder(
            path, &_usdPrimsToResync, &_usdPropertiesToUpdate);
    }
}

static
auto
_WalkResponsibleAncestors(
    UsdImaging_AdapterManager &adapterManager,
    const UsdPrim &prim,
    const bool stopAtFirst)
{
    std::deque<UsdPrim> parents { prim.GetParent() };
    std::vector<std::pair<UsdPrim, UsdImagingPrimAdapterSharedPtr>> results;
    std::unordered_set<SdfPath, TfHash> visited;

    while (!parents.empty()) {
        UsdPrim parentPrim = std::move(parents.front());
        parents.pop_front();
        while (parentPrim) {

            if (!visited.insert(parentPrim.GetPath()).second) {
                break;
            }

            const UsdImagingPrimAdapterSharedPtr& primAdapter =
                adapterManager.LookupAdapters(parentPrim).primAdapter;

            if (primAdapter && primAdapter->GetPopulationMode() ==
                UsdImagingPrimAdapter::RepresentsSelfAndDescendents) {

                results.emplace_back(std::move(parentPrim), primAdapter);
                if (stopAtFirst) {
                    return results;
                }
                break;
            }

            if (parentPrim.IsPrototype()) {
                std::vector<UsdPrim> instances = parentPrim.GetInstances();
                parents.insert(
                    parents.end(),
                    std::make_move_iterator(instances.begin()),
                    std::make_move_iterator(instances.end()));
                break;
            }

            parentPrim = parentPrim.GetParent();
        }
    }

    return results;
}

UsdImagingStageSceneIndex::_PrimAdapterPairVec
UsdImagingStageSceneIndex::_FindResponsibleAncestors(const UsdPrim &prim) const
{
    return _WalkResponsibleAncestors(
        *_adapterManager, prim, /* stopAtFirst = */ false);
}

bool
UsdImagingStageSceneIndex::_HasResponsibleAncestor(const UsdPrim &prim) const
{
    return !_WalkResponsibleAncestors(
        *_adapterManager, prim, /* stopAtFirst = */ true).empty();
}

static
void
_DeletePrefix(const SdfPath &prefix,
              std::map<SdfPath, TfTokenVector> * const m)
{
    auto start = m->lower_bound(prefix);
    auto end = start;
    while (end != m->end() && end->first.HasPrefix(prefix)) {
        ++end;
    }
    if (start != end) {
        m->erase(start, end);
    }
}

void
UsdImagingStageSceneIndex::_ApplyPendingResyncs()
{
    if (!_stage || _usdPrimsToResync.empty()) {
        return;
    }

    HdSceneIndexObserver::RemovedPrimEntries removedPrims;
    HdSceneIndexObserver::AddedPrimEntries addedPrims;
    HdSceneIndexObserver::DirtiedPrimEntries dirtiedPrims;

    std::sort(_usdPrimsToResync.begin(), _usdPrimsToResync.end());
    size_t lastResynced = 0;
    for (size_t i = 0; i < _usdPrimsToResync.size(); ++i) {
        const SdfPath &primPath = _usdPrimsToResync[i];
        // Coalesce paths with a common prefix, so as not to resync /A and /A/B,
        // since due to their hierarchical nature the latter is redundant.
        // Thanks to the sort, all suffixes of path[i] are in a contiguous block
        // to the right of i.  We skip all resync paths until we find one that's
        // not a suffix of path[i], which marks the start of a new (possibly
        // 1-element) contiguous block of suffixes of some path.
        if (i > 0 && primPath.HasPrefix(_usdPrimsToResync[lastResynced])) {
            continue;
        }
        lastResynced = i;

        UsdPrim prim = _stage->GetPrimAtPath(primPath);

        // For prims represented by an ancestor, we don't want to repopulate
        // (as they wouldn't have been populated in the first place) but instead
        // convert to an empty property name dirtying to be handled in
        // ApplyPendingUpdates. Do not worry about redundant property
        // invalidation in that case.
        const UsdImagingPrimAdapterSharedPtr &primAdapter =
            _adapterManager->LookupAdapters(prim).primAdapter;
        if (primAdapter &&
            primAdapter->GetPopulationMode() ==
                    UsdImagingPrimAdapter::RepresentedByAncestor) {
            if (_HasResponsibleAncestor(prim)) {
                TF_DEBUG(USDIMAGING_CHANGES).Msg(
                    "Invalidating ancestors due to resync of "
                    "descendant <%s>\n", primPath.GetText());
                _usdPropertiesToResync[primPath] = {TfToken()};
                continue;
            }
        }

        // For prims that were removed, check for an ancestor prim adapter
        // responsible for the removed prim and delegate to it.
        if (!prim) {
            for (SdfPath p = primPath.GetParentPath();
                 !p.IsEmpty(); p = p.GetParentPath()) {
                const UsdPrim ancestor = _stage->GetPrimAtPath(p);
                if (!ancestor) {
                    // This ancestor was also removed, so continue looking
                    // for an ancestor delegate.
                    continue;
                }
                // Consult the ancestor's adapter.
                const UsdImagingPrimAdapterSharedPtr &ancestorAdapter =
                    _adapterManager->LookupAdapters(ancestor).primAdapter;
                if (!ancestorAdapter) {
                    // No adapter for this ancestor.  Continue walking upwards.
                    continue;
                }
                const UsdImagingPrimAdapter::PopulationMode mode =
                    ancestorAdapter->GetPopulationMode();
                if (mode == UsdImagingPrimAdapter::RepresentedByAncestor) {
                    // This ancestor adapter is itself represented by
                    // another ancestor.  Continue walking upwards.
                    // (See UsdImagingNodeGraphAdapter for an example.)
                    continue;
                }
                if (mode == UsdImagingPrimAdapter::RepresentsSelf) {
                    // The closest ancestor does not represent descendants.
                    // No further delegation is required.
                    break;
                }
                if (mode==UsdImagingPrimAdapter::RepresentsSelfAndDescendents) {
                    // Ancestor delegate represents the removed prim.
                    // Delegate to it to determine dirty locators.
                    //
                    // XXX We use the existing approach of passing a single
                    // empty property name for this purpose; it might be
                    // better to have a more explicit way to represent this?
                    const TfTokenVector singleEmptyProperty = { TfToken() };
                    const HdDataSourceLocatorSet dirtyLocators =
                        ancestorAdapter->
                            InvalidateImagingSubprimFromDescendent(
                                ancestor, prim,
                                /* subprim */ TfToken(),
                                /* properties = */ singleEmptyProperty,
                                UsdImagingPropertyInvalidationType::Resync);

                    if (!dirtyLocators.IsEmpty()) {
                        dirtiedPrims.emplace_back(
                            ancestor.GetPrimPath(), dirtyLocators);
                    }
                    break;
                }
            }
        }

        TF_DEBUG(USDIMAGING_CHANGES).Msg("[Population] Repopulating <%s>\n",
                                         primPath.GetText());

        removedPrims.emplace_back(primPath);
        _PopulateSubtree(prim, &addedPrims);

        if (primPath.IsAbsoluteRootPath()) {
            for (const UsdPrim &protoPrim : _stage->GetPrototypes()) {
                _PopulateSubtree(protoPrim, &addedPrims);
            }
        }

        // Prune property updates of resynced prims, which are redundant.
        _DeletePrefix(primPath, &_usdPropertiesToResync);
        _DeletePrefix(primPath, &_usdPropertiesToUpdate);
    }

    _usdPrimsToResync.clear();

    // Optimization: Rather than sending notifications to remove and then
    // re-add the same prim, we first filter the list of removedPrims
    // to remove any that exist in addedPrims.  A single PrimsAdded
    // notification is sufficient to "re-sync" an existing prim.
    {
        // Build a hash-set of added prims.
        using PathSet = std::unordered_set<SdfPath, TfHash>;
        PathSet addedPaths;
        for (const auto& entry: addedPrims) {
            addedPaths.insert(entry.primPath);
        }
        // Filter out addedPrims from removedPrims.
        HdSceneIndexObserver::RemovedPrimEntries filteredRemovedPrims;
        for (const auto& entry: removedPrims) {
            // A removedPrims entry indicates that every prim prefixed
            // by that entry's primPath will implicitly be removed.
            // Therefore, to elide a removedPrim entry, we require
            // that every populated child prim is in addedPaths.
            SdfPath const& removedPath = entry.primPath;
            // Loop over all populated paths prefixed by removedPath.
            for (SdfPathSet::const_iterator i =
                 _populatedPaths.lower_bound(removedPath);
                 i != _populatedPaths.end() && i->HasPrefix(removedPath);
                 ++i)
            {
                if (addedPaths.find(*i) == addedPaths.end()) {
                    // This path will be removed, and not re-added, so
                    // make an entry for it specifically.
                    //
                    // XXX As a future refinement, we could detect the case
                    // when all child paths are removed and use the original
                    // entry.  Keep things simple for now and just explicitly
                    // remove every path.
                    filteredRemovedPrims.push_back({*i});
                }
            }
        }
        std::swap(removedPrims, filteredRemovedPrims);
    }

    // Update population list.
    for (const auto& entry: removedPrims) {
        _populatedPaths.erase(entry.primPath);
    }
    for (const auto& entry: addedPrims) {
        _populatedPaths.insert(entry.primPath);
    }

    _SendPrimsRemoved(removedPrims);
    _SendPrimsAdded(addedPrims);
    _SendPrimsDirtied(dirtiedPrims);
}

void
UsdImagingStageSceneIndex::ApplyPendingUpdates()
{
    if (!_stage) {
        return;
    }

    if (_usdPropertiesToUpdate.empty() &&
        _usdPropertiesToResync.empty() &&
        _usdPrimsToResync.empty()) {
        return;
    }

    TRACE_FUNCTION();

    ArResolverScopedCache resolverCache;

    _ApplyPendingResyncs();

    // Changed properties...
    HdSceneIndexObserver::DirtiedPrimEntries dirtiedPrims;

    _ComputeDirtiedEntries(_usdPropertiesToResync,
                           &_usdPrimsToResync,
                           UsdImagingPropertyInvalidationType::Resync,
                           &dirtiedPrims);
    _usdPropertiesToResync.clear();

    _ComputeDirtiedEntries(_usdPropertiesToUpdate,
                           &_usdPrimsToResync,
                           UsdImagingPropertyInvalidationType::Update,
                           &dirtiedPrims);
    _usdPropertiesToUpdate.clear();

    // Resync any prims whose property invalidation indicated repopulation
    // was necessary
    if (!_usdPrimsToResync.empty()) {
        _ApplyPendingResyncs();
    }

    if (!dirtiedPrims.empty()) {
        _SendPrimsDirtied(dirtiedPrims);
    }
}

void
UsdImagingStageSceneIndex::_ComputeDirtiedEntries(
    const std::map<SdfPath, TfTokenVector> &pathToUsdProperties,
    SdfPathVector * const primPathsToResync,
    UsdImagingPropertyInvalidationType const invalidationType,
    HdSceneIndexObserver::DirtiedPrimEntries * const dirtiedPrims) const
{
    for (auto const& pair : pathToUsdProperties) {
        const SdfPath &primPath = pair.first;
        const TfTokenVector &properties = pair.second;
        // XXX: We could sort/unique the properties here...

        const UsdPrim prim = _stage->GetPrimAtPath(primPath);

        const UsdImaging_AdapterManager::AdaptersEntry &entry =
            _adapterManager->LookupAdapters(prim);

        if (entry.primAdapter &&
                entry.primAdapter->GetPopulationMode()
                    == UsdImagingPrimAdapter::RepresentedByAncestor) {

            const _PrimAdapterPairVec& ancestors =
                _FindResponsibleAncestors(prim);

            for (const _PrimAdapterPair& ancestor : ancestors) {
                const UsdPrim& parentPrim = ancestor.first;
                const UsdImagingPrimAdapterSharedPtr& parentAdapter =
                    ancestor.second;

                // Give the parent adapter an opportunity to invalidate
                // each of the subprims it declares itself. API schema
                // adapters do not participate.
                for (const TfToken &subprim :
                        parentAdapter->GetImagingSubprims(parentPrim)) {

                    HdDataSourceLocatorSet dirtyLocators =
                        parentAdapter->
                            InvalidateImagingSubprimFromDescendent(
                                parentPrim, prim, subprim,
                                properties, invalidationType);

                    if (!dirtyLocators.IsEmpty()) {
                        dirtiedPrims->emplace_back(
                            _SubPrimPath(parentPrim.GetPrimPath(), subprim),
                            dirtyLocators);
                    }
                }
            }
            if (!ancestors.empty()) {
                // we were handled by an ancestor prim and need not do the
                // below invalidation on our own.
                continue;
            }

            // If a responsible ancestor wasn't found, we've likely been
            // populated and should at least get a chance to handle it
            // ourself below.
        }

        const TfTokenVector subprims =
            _GetImagingSubprims(prim, entry.allAdapters);

        for (TfToken const& subprim : subprims) {
            const HdDataSourceLocatorSet dirtyLocators =
                _InvalidateImagingSubprim(
                    entry.allAdapters, prim, subprim,
                    properties, invalidationType);

            if (!dirtyLocators.IsEmpty()) {

                const static HdDataSourceLocator repopulateLocator(
                    UsdImagingTokens->stageSceneIndexRepopulate);

                if (dirtyLocators.Contains(repopulateLocator)) {
                    primPathsToResync->push_back(primPath);
                } else {
                    dirtiedPrims->emplace_back(
                        _SubPrimPath(primPath, subprim),
                        dirtyLocators);
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------

void UsdImagingStageSceneIndex::_StageGlobals::FlagAsTimeVarying(
        const SdfPath & hydraPath,
        const HdDataSourceLocator & locator) const
{
    _VariabilityMap::accessor accessor;
    _timeVaryingLocators.insert(accessor, hydraPath);
    accessor->second.insert(locator);
}

void UsdImagingStageSceneIndex::_StageGlobals::FlagAsAssetPathDependent(
        const SdfPath & usdPath) const
{
    TRACE_FUNCTION();

    std::lock_guard<std::mutex> lock(_assetPathDependentsMutex);
    _assetPathDependents.insert(usdPath);
}

UsdTimeCode UsdImagingStageSceneIndex::_StageGlobals::GetTime() const
{
    return _time;
}

void UsdImagingStageSceneIndex::_StageGlobals::SetTime(UsdTimeCode time,
        HdSceneIndexObserver::DirtiedPrimEntries *dirtied)
{
    TRACE_FUNCTION();

    _time = time;
    if (dirtied && !_timeVaryingLocators.empty()) {
        dirtied->reserve(_timeVaryingLocators.size());
        for (const auto & entryPair : _timeVaryingLocators) {
            dirtied->emplace_back(entryPair.first, entryPair.second);
        }
    }
}

void
UsdImagingStageSceneIndex::_StageGlobals::RemoveAssetPathDependentsUnder(
    const SdfPath& path)
{
    TRACE_FUNCTION();

    std::lock_guard<std::mutex> lock(_assetPathDependentsMutex);

    auto beginAndEndPair = SdfPathFindPrefixedRange(
        _assetPathDependents.begin(), _assetPathDependents.end(), path);

    _assetPathDependents.erase(beginAndEndPair.first, beginAndEndPair.second);
}

void
UsdImagingStageSceneIndex::_StageGlobals::InvalidateAssetPathDependentsUnder(
    const SdfPath &path,
    std::vector<SdfPath> *primsToInvalidate,
    std::map<SdfPath, TfTokenVector> *propertiesToInvalidate) const
{
    TRACE_FUNCTION();

    std::lock_guard<std::mutex> lock(_assetPathDependentsMutex);

    auto beginAndEndPair = SdfPathFindPrefixedRange(
        _assetPathDependents.begin(), _assetPathDependents.end(), path);

    for (auto it = beginAndEndPair.first; it != beginAndEndPair.second; ++it) {
        const SdfPath &depPath = *it;
        if (depPath.IsAbsoluteRootOrPrimPath()) {
            primsToInvalidate->push_back(depPath);

            TF_DEBUG(USDIMAGING_CHANGES).Msg(
                " - Resync due to asset path resync queued: %s\n",
                depPath.GetText());
        }
        else if (depPath.IsPrimPropertyPath()) {
            (*propertiesToInvalidate)[depPath.GetPrimPath()].push_back(
                depPath.GetNameToken());

            TF_DEBUG(USDIMAGING_CHANGES).Msg(
                " - Property update due to asset path resync queued: %s\n",
                depPath.GetText());
        }
    }
}

void UsdImagingStageSceneIndex::_StageGlobals::Clear()
{
    _timeVaryingLocators.clear();
    _time = UsdTimeCode::EarliestTime();

    {
        std::lock_guard<std::mutex> lock(_assetPathDependentsMutex);
        _assetPathDependents.clear();
    }
}

PXR_NAMESPACE_CLOSE_SCOPE
