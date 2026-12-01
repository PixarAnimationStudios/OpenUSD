//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
#include "pxr/imaging/hdsi/purposeFilteringSceneIndex.h"

#include "pxr/imaging/hd/dataSource.h"
#include "pxr/imaging/hd/purposeSchema.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/sceneIndexCreateArgsSchema.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/base/tf/debug.h"
#include "pxr/base/tf/registryManager.h"
#include "pxr/base/work/loops.h"
#include "pxr/base/trace/trace.h"

#include <atomic>

PXR_NAMESPACE_OPEN_SCOPE

TF_DEBUG_CODES(HDSI_PURPOSE_FILTERING_SCENE_INDEX);

TF_REGISTRY_FUNCTION(TfDebug)
{
    TF_DEBUG_ENVIRONMENT_SYMBOL(HDSI_PURPOSE_FILTERING_SCENE_INDEX,
        "Logging for the purpose filtering scene index");
}

TF_DEFINE_PUBLIC_TOKENS(HdsiPurposeFilteringSceneIndexTokens,
    HDSI_PURPOSE_FILTERING_SCENE_INDEX_TOKENS);

namespace
{

// Returns the array of accepted purposes if present, otherwise nullopt.
std::optional<VtArray<TfToken>>
_GetAcceptedPurposes(HdContainerDataSourceHandle const &inputArgs)
{
    if (!inputArgs) {
        return std::nullopt;
    }
    auto const ds =
        HdTokenArrayDataSource::Cast(
            inputArgs->Get(
                HdsiPurposeFilteringSceneIndexTokens->purposes));
    if (!ds) {
        return std::nullopt;
    }
    return ds->GetTypedValue(0.0f);
}

// Returns the excluded purposes hint if present, otherwise an empty array.
VtArray<TfToken>
_GetExcludedPurposesHint(HdContainerDataSourceHandle const &inputArgs)
{
    const HdSceneIndexCreateArgsSchema createArgsSchema(inputArgs);
    if (!createArgsSchema) {
        return {};
    }

    if (const auto ds = createArgsSchema.GetExcludedPurposesHint()) {
        return ds->GetTypedValue(0.0f);
    }
    return {};
}

// Returns the purpose of the prim if present, otherwise nullopt.
std::optional<TfToken>
_GetPurpose(HdContainerDataSourceHandle const &primDs)
{
    const auto purposeDs = HdPurposeSchema::GetFromParent(primDs).GetPurpose();
    return purposeDs
        ? std::optional<TfToken>(purposeDs->GetTypedValue(0.0f))
        : std::nullopt;
}

// Unified pruning predicate.
//
// - If purposes has a value and is non-empty: prune if purpose is NOT in
//      *purposes
// - If purposes is nullopt (hint mode): prune if purpose IS in hint.
bool
_ComputeShouldPrune(
    const std::optional<TfToken> &primPurpose,
    const std::optional<VtArray<TfToken>> &purposesToKeep,
    const VtArray<TfToken> &excludedPurposesHint)
{
    if (!primPurpose || primPurpose->IsEmpty()) {
        return false;
    }

if (purposesToKeep) {
        if (purposesToKeep->empty()) {
            return false;
        }
        return std::find(
            purposesToKeep->begin(), purposesToKeep->end(), *primPurpose)
                == purposesToKeep->end();
    }

    // Hint mode.
    return std::find(
        excludedPurposesHint.begin(), excludedPurposesHint.end(), *primPurpose)
            != excludedPurposesHint.end();
}

} // anon namespace

// ----------------------------------------------------------------------------

/* static */
HdsiPurposeFilteringSceneIndexRefPtr
HdsiPurposeFilteringSceneIndex::New(
    HdSceneIndexBaseRefPtr const &inputSceneIndex,
    HdContainerDataSourceHandle const &inputArgs)
{
    return TfCreateRefPtr(
        new HdsiPurposeFilteringSceneIndex(inputSceneIndex, inputArgs));
}

HdsiPurposeFilteringSceneIndex::HdsiPurposeFilteringSceneIndex(
    HdSceneIndexBaseRefPtr const &inputSceneIndex,
    HdContainerDataSourceHandle const &inputArgs)
    : HdSingleInputFilteringSceneIndexBase(inputSceneIndex)
    , _purposes(_GetAcceptedPurposes(inputArgs))
    , _excludedPurposesHint(_GetExcludedPurposesHint(inputArgs))
{
}

HdsiPurposeFilteringSceneIndex::
~HdsiPurposeFilteringSceneIndex() = default;

void
HdsiPurposeFilteringSceneIndex::SetPurposes(VtArray<TfToken> const &purposes)
{
    // No-op if already in explicit mode with the same array.
    if (_purposes == purposes) {
        return;
    }

    _purposes = purposes;

    if (!_IsObserved()) {
        return;
    }

    TRACE_FUNCTION();

    // Un-prune all currently-pruned paths whose purpose is now accepted.
    // Admitted paths are never retroactively pruned — that is the core
    // semantic of this scene index.
    HdSceneIndexObserver::AddedPrimEntries addedEntries;

    for (auto it = _prunedByPurpose.begin();
             it != _prunedByPurpose.end(); ) {
        const TfToken &purpose = it->first;
        // In explicit mode, a purpose is accepted iff it appears in _purposes
        // (or _purposes is empty, meaning no filtering).
        const bool nowAccepted =
            _purposes->empty() ||
            std::find(_purposes->begin(), _purposes->end(), purpose)
                != _purposes->end();

        if (nowAccepted) {
            for (const SdfPath &path : it->second) {
                _prunedPathToPurpose.erase(path);
                const HdSceneIndexPrim prim =
                    _GetInputSceneIndex()->GetPrim(path);
                addedEntries.emplace_back(path, prim.primType);
            }
            it = _prunedByPurpose.erase(it);
        } else {
            ++it;
        }
    }

    TF_DEBUG(HDSI_PURPOSE_FILTERING_SCENE_INDEX).Msg(
        "SetPurposes: un-pruned %zu prims.\n", addedEntries.size());

    _SendPrimsAdded(addedEntries);
}

VtArray<TfToken> const &
HdsiPurposeFilteringSceneIndex::GetPurposes() const
{
    if (_purposes) {
        return *_purposes;
    }
    static const VtArray<TfToken> empty;
    return empty;
}

HdSceneIndexPrim
HdsiPurposeFilteringSceneIndex::GetPrim(const SdfPath &primPath) const
{
    HdSceneIndexPrim prim = _GetInputSceneIndex()->GetPrim(primPath);
    if (prim.primType != HdPrimTypeTokens->instancer &&
            _prunedPathToPurpose.count(primPath)) {
        prim.primType = TfToken();
    }
    return prim;
}

SdfPathVector
HdsiPurposeFilteringSceneIndex::GetChildPrimPaths(
    const SdfPath &primPath) const
{
    // Scene topology is unchanged.
    return _GetInputSceneIndex()->GetChildPrimPaths(primPath);
}

void
HdsiPurposeFilteringSceneIndex::_PrimsAdded(
    const HdSceneIndexBase &sender,
    const HdSceneIndexObserver::AddedPrimEntries &entries)
{
    // Fast path: no filtering is active.
    if (!_IsFilteringActive()) {
        TF_DEBUG(HDSI_PURPOSE_FILTERING_SCENE_INDEX).Msg(
            "No filtering active, sending all added notices.\n");
        _SendPrimsAdded(entries);
        return;
    }

    TRACE_FUNCTION();

    // Phase 1 (parallel): determine which added prims should be pruned.
    // We store the purpose alongside the prune flag so the serial phase can
    // populate the maps without a second data-source lookup.
    struct _PruneResult { bool pruned = false; TfToken purpose; };
    std::vector<_PruneResult> results(entries.size());
    std::atomic<bool> anythingPruned{false};

    WorkParallelForN(entries.size(), [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end; ++i) {
            if (entries[i].primType.IsEmpty()) {
                continue;
            }
            const HdSceneIndexPrim prim =
                _GetInputSceneIndex()->GetPrim(entries[i].primPath);
            if (prim.primType == HdPrimTypeTokens->instancer) {
                continue;
            }
            const auto purpose = _GetPurpose(prim.dataSource);
            if (_ComputeShouldPrune(purpose, _purposes, _excludedPurposesHint)) {
                results[i].pruned = true;
                results[i].purpose = *purpose;
                anythingPruned.store(true, std::memory_order_relaxed);
            }
        }
    });

    if (!anythingPruned.load(std::memory_order_relaxed)) {
        _SendPrimsAdded(entries);
        return;
    }

    // Phase 2 (serial): update the prune maps and build the filtered entries.
    HdSceneIndexObserver::AddedPrimEntries filteredEntries = entries;
    size_t numPruned = 0;
    for (size_t i = 0; i < filteredEntries.size(); ++i) {
        if (results[i].pruned) {
            const SdfPath &path = filteredEntries[i].primPath;
            _prunedPathToPurpose[path] = results[i].purpose;
            _prunedByPurpose[results[i].purpose].insert(path);
            filteredEntries[i].primType = TfToken();
            ++numPruned;
        }
    }

    if (TfDebug::IsEnabled(HDSI_PURPOSE_FILTERING_SCENE_INDEX)) {
        if (numPruned > 0) {
            TfDebug::Helper().Msg(
                "Number of prims pruned during _PrimsAdded: %zu\n", numPruned);
        }
    }

    _SendPrimsAdded(filteredEntries);
}

void
HdsiPurposeFilteringSceneIndex::_PrimsRemoved(
    const HdSceneIndexBase &,
    const HdSceneIndexObserver::RemovedPrimEntries &entries)
{
    if (_prunedPathToPurpose.empty()) {
        _SendPrimsRemoved(entries);
        return;
    }

    // Removing a prim implicitly removes its entire subtree, so we must
    // also evict any pruned descendants from the maps.
    //
    // For the teardown scenario where </> is removed, the maps can be cleared
    // entirely.
    if (entries.size() == 1 &&
        entries[0].primPath == SdfPath::AbsoluteRootPath()) {
        _prunedPathToPurpose.clear();
        _prunedByPurpose.clear();
        _SendPrimsRemoved(entries);
        return;
    }

    // Sort the keys of the _prunedPathToPurpose map for efficient prefix
    // checking.
    SdfPathSet sortedPrunedPaths;
    for (const auto &[path, purpose] : _prunedPathToPurpose) {
        sortedPrunedPaths.insert(path);
    }

    for (const auto &entry : entries) {
        auto it = sortedPrunedPaths.lower_bound(entry.primPath);
        while (it != sortedPrunedPaths.end() && it->HasPrefix(entry.primPath)) {
            const SdfPath &path = *it;
            const TfToken &purpose = _prunedPathToPurpose[path];
            if (auto it2 = _prunedByPurpose.find(purpose);
                it2 != _prunedByPurpose.end()) {
                SdfPathSet &bucket = it2->second;
                bucket.erase(path);
                if (bucket.empty()) {
                    _prunedByPurpose.erase(it2);
                }
            }
            _prunedPathToPurpose.erase(path);
            it = sortedPrunedPaths.erase(it);
        }
    }
    _SendPrimsRemoved(entries);
}

void
HdsiPurposeFilteringSceneIndex::_PrimsDirtied(
    const HdSceneIndexBase &,
    const HdSceneIndexObserver::DirtiedPrimEntries &entries)
{
    // Fast path: no filtering is active.
    if (!_IsFilteringActive()) {
        TF_DEBUG(HDSI_PURPOSE_FILTERING_SCENE_INDEX).Msg(
            "No filtering active, sending all dirtied notices.\n");
        _SendPrimsDirtied(entries);
        return;
    }

    TRACE_FUNCTION();

    const HdDataSourceLocator &purposeLocator =
        HdPurposeSchema::GetDefaultLocator();

    // For each entry:
    //   - Non-purpose-dirty: pass through as a dirty notice.
    //   - Purpose-dirty, admitted (not in prune map): pass through as dirty.
    //     Admitted prims are never re-pruned by this scene index.
    //   - Purpose-dirty, pruned (in prune map): re-evaluate.
    //       If now accepted  → remove from maps, emit added notice (un-prune).
    //       If still excluded, purpose changed → update maps, suppress notice.
    //       If still excluded, purpose unchanged → suppress notice entirely.
    HdSceneIndexObserver::AddedPrimEntries addedEntries;
    HdSceneIndexObserver::DirtiedPrimEntries passedEntries;

    for (const auto &entry : entries) {
        if (!entry.dirtyLocators.Intersects(purposeLocator)) {
            passedEntries.push_back(entry);
            continue;
        }

        const SdfPath &path = entry.primPath;
        const auto mapIt = _prunedPathToPurpose.find(path);

        if (mapIt == _prunedPathToPurpose.end()) {
            // Admitted prim: pass dirty through, never re-prune.
            passedEntries.push_back(entry);
            continue;
        }

        // Pruned prim: check if it should become admitted.
        const TfToken oldPurpose = mapIt->second;
        const HdSceneIndexPrim prim = _GetInputSceneIndex()->GetPrim(path);
        const auto newPurpose = _GetPurpose(prim.dataSource);

        if (!_ComputeShouldPrune(
                newPurpose, _purposes, _excludedPurposesHint)) {
            // Prim transitions pruned → admitted.
            if (auto it = _prunedByPurpose.find(oldPurpose);
                it != _prunedByPurpose.end()) {
                SdfPathSet &bucket = it->second;
                bucket.erase(path);
                if (bucket.empty()) {
                    _prunedByPurpose.erase(it);
                }
            }
            _prunedPathToPurpose.erase(mapIt);
            addedEntries.emplace_back(path, prim.primType);
        } else {
            const TfToken newPurposeToken = newPurpose.value_or(TfToken());
            if (newPurposeToken != oldPurpose) {
                // Still pruned but purpose changed:
                //      update maps, suppress notice.
                if (auto it = _prunedByPurpose.find(oldPurpose);
                    it != _prunedByPurpose.end()) {
                    SdfPathSet &oldBucket = it->second;
                    oldBucket.erase(path);
                    if (oldBucket.empty()) {
                        _prunedByPurpose.erase(it);
                    }
                }
                _prunedByPurpose[newPurposeToken].insert(path);
                mapIt->second = newPurposeToken;
            }
            // Else: purpose unchanged and still excluded — suppress entirely.
        }
    }

    if (TfDebug::IsEnabled(HDSI_PURPOSE_FILTERING_SCENE_INDEX)) {
        if (addedEntries.size() > 0) {
            TfDebug::Helper().Msg(
                "Number of prims un-pruned during _PrimsDirtied: %zu\n",
                addedEntries.size());
        }
    }

    _SendPrimsAdded(addedEntries);
    _SendPrimsDirtied(passedEntries);
}

bool
HdsiPurposeFilteringSceneIndex::_IsFilteringActive() const
{
    return _purposes.has_value() ? !_purposes->empty()
                                 : !_excludedPurposesHint.empty();
}



PXR_NAMESPACE_CLOSE_SCOPE
