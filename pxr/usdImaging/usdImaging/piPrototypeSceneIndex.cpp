//
// Copyright 2022 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/piPrototypeSceneIndex.h"

#include "pxr/usdImaging/usdImaging/geomModelSchema.h"
#include "pxr/usdImaging/usdImaging/prototypeSceneIndexUtils.h"
#include "pxr/usdImaging/usdImaging/usdPrimInfoSchema.h"

#include "pxr/imaging/hd/dataSource.h"
#include "pxr/imaging/hd/dataSourceTypeDefs.h"
#include "pxr/imaging/hd/filteringSceneIndex.h"
#include "pxr/imaging/hd/instancedBySchema.h"
#include "pxr/imaging/hd/overlayContainerDataSource.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/sceneIndex.h"
#include "pxr/imaging/hd/sceneIndexObserver.h"
#include "pxr/imaging/hd/sceneIndexPrimView.h"
#include "pxr/imaging/hd/tokens.h"
#include "pxr/imaging/hd/visibilitySchema.h"
#include "pxr/imaging/hd/xformSchema.h"

#include "pxr/usd/sdf/path.h"

#include "pxr/base/tf/refPtr.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/trace/trace.h"
#include "pxr/base/vt/array.h"
#include "pxr/base/work/loops.h"

#include "pxr/pxr.h"

#include <cstddef>
#include <tbb/enumerable_thread_specific.h>
#include <optional>
#include <utility>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

using namespace UsdImaging_PrototypeSceneIndexUtils;

namespace
{

HdContainerDataSourceHandle
_ComputeUnderlaySource(const SdfPath &instancer, const SdfPath &prototypeRoot)
{
    if (instancer.IsEmpty()) {
        return nullptr;
    }

    using DataSource = HdRetainedTypedSampledDataSource<VtArray<SdfPath>>;

    return
        HdRetainedContainerDataSource::New(
            HdInstancedBySchema::GetSchemaToken(),
            HdInstancedBySchema::Builder()
                .SetPaths(DataSource::New({ instancer }))
                .SetPrototypeRoots(DataSource::New({ prototypeRoot }))
                .Build());
}

HdContainerDataSourceHandle
_ComputePrototypeRootOverlaySource(const SdfPath &instancer)
{
    if (instancer.IsEmpty()) {
        return nullptr;
    }

    static HdContainerDataSourceHandle const ds =
        HdRetainedContainerDataSource::New(
            HdXformSchema::GetSchemaToken(),
            HdXformSchema::Builder()
                .SetResetXformStack(
                    HdRetainedTypedSampledDataSource<bool>::New(
                        true))
                .Build());
    return ds;
}

HdContainerDataSourceHandle
_ComputePrototypeRootUnderlaySource(const SdfPath &instancer)
{
    if (instancer.IsEmpty()) {
        return nullptr;
    }

    static HdContainerDataSourceHandle const ds =
        HdRetainedContainerDataSource::New(
            // By underlaying this data, we do not override visibility
            // explicitly authored on a prototype instanced by a point
            // instancer in USD.
            HdVisibilitySchema::GetSchemaToken(),
            HdVisibilitySchema::Builder()
                .SetVisibility(
                    HdRetainedTypedSampledDataSource<bool>::New(
                        true))
                .Build());
    return ds;
}

}

std::optional<UsdImaging_PiPrototypeSceneIndex::_PrimTag>
UsdImaging_PiPrototypeSceneIndex::_ComputePrimTag(
    const HdSceneIndexPrim &prim)
{
    // Check for undefined first:
    // instancers make their strict descendants unrenderable;
    // undefined prims make themselves and their descendants unrenderable.
    UsdImagingUsdPrimInfoSchema schema =
        UsdImagingUsdPrimInfoSchema::GetFromParent(prim.dataSource);
    if (HdTokenDataSourceHandle const ds = schema.GetSpecifier()) {
        if (ds->GetTypedValue(0.0f) != UsdImagingUsdPrimInfoSchemaTokens->def) {
            return _PrimTag::Undefined; // i.e, class or over.
        }
    }

    if (prim.primType == HdPrimTypeTokens->instancer) {
        return _PrimTag::Instancer;
    }

    return std::nullopt;
}

bool
UsdImaging_PiPrototypeSceneIndex::_IsUnrenderable(const SdfPath &path) const
{
    // Fast path for simple cases.
    if (_pathToPrimTagMap.empty()) {
        return false;
    }

    // First check if this prim is undefined.
    {
        const auto it = _pathToPrimTagMap.find(path);
        if (it != _pathToPrimTagMap.end()
            && it->second == _PrimTag::Undefined) {
            return true;
        }
    }

    // ext, check if any ancestor prim was tagged as either an instancer
    // or undefined.  In either case, this prim will be unrenderable.
    for (SdfPath p = path.GetParentPath(); !p.IsEmpty();
         p = p.GetParentPath()) {
        if (_pathToPrimTagMap.count(p) > 0) {
            return true;
        }
    }
    return false;
}

UsdImaging_PiPrototypeSceneIndexRefPtr
UsdImaging_PiPrototypeSceneIndex::New(
    HdSceneIndexBaseRefPtr const &inputSceneIndex,
    const SdfPath &instancer,
    const SdfPath &prototypeRoot)
{
    return TfCreateRefPtr(
        new UsdImaging_PiPrototypeSceneIndex(
            inputSceneIndex, instancer, prototypeRoot));
}

UsdImaging_PiPrototypeSceneIndex::
UsdImaging_PiPrototypeSceneIndex(
    HdSceneIndexBaseRefPtr const &inputSceneIndex,
    const SdfPath &instancer,
    const SdfPath &prototypeRoot)
  : HdSingleInputFilteringSceneIndexBase(inputSceneIndex)
  , _instancer(instancer)
  , _prototypeRoot(prototypeRoot)
{
    _Populate();
}

void
UsdImaging_PiPrototypeSceneIndex::_Populate()
{
    HdSceneIndexPrimView view(_GetInputSceneIndex(), _prototypeRoot);
    for (auto it = view.begin(); it != view.end(); ++it) {
        const SdfPath &path = *it;

        HdSceneIndexPrim const prim = _GetInputSceneIndex()->GetPrim(path);
        if (const std::optional<_PrimTag> tag = _ComputePrimTag(prim)) {
            _pathToPrimTagMap.emplace(path, *tag);
            // Skip descendants since they are implicitly unrenderable.
            it.SkipDescendants();
        }
    }
}

static
void
_MakeUnrenderable(HdSceneIndexPrim * const prim)
{
    // Force the prim type to empty.
    if (IsRenderablePrimType(prim->primType)) {
        prim->primType = TfToken();
    }

    if (!prim->dataSource) {
        return;
    }

    // Note that native USD instances are still picked up by the
    // native instance scene indices even when the prim type is empty.
    //
    // We explicitly block the data source indicating a USD instanced.
    //
    // This, unfortuantely, means that a point instancing scene index
    // needs to know about a native instancing token.
    //
    static HdContainerDataSourceHandle const overlaySource =
        HdRetainedContainerDataSource::New(
            UsdImagingUsdPrimInfoSchema::GetSchemaToken(),
            HdRetainedContainerDataSource::New(
                UsdImagingUsdPrimInfoSchemaTokens->niPrototypePath,
                HdBlockDataSource::New()),
            UsdImagingGeomModelSchema::GetSchemaToken(),
            HdRetainedContainerDataSource::New(
                UsdImagingGeomModelSchemaTokens->applyDrawMode,
                HdRetainedTypedSampledDataSource<bool>::New(false)));
    prim->dataSource = HdOverlayContainerDataSource::New(
        overlaySource,
        prim->dataSource);
}

HdSceneIndexPrim
UsdImaging_PiPrototypeSceneIndex::GetPrim(const SdfPath &primPath) const
{
    HdSceneIndexPrim prim = _GetInputSceneIndex()->GetPrim(primPath);

    if (!primPath.HasPrefix(_prototypeRoot)) {
        return prim;
    }

    if (_IsUnrenderable(primPath)) {
        _MakeUnrenderable(&prim);
        return prim;
    }

    if (!prim.dataSource) {
        return prim;
    }

    TfSmallVector<HdContainerDataSourceHandle, 4> dsVec;

    if (primPath == _prototypeRoot) {
        if (HdContainerDataSourceHandle ds =
            _ComputePrototypeRootOverlaySource(_instancer)) {
            dsVec.emplace_back(ds);
        }
    }
    
    dsVec.emplace_back(prim.dataSource);
    
    if (primPath == _prototypeRoot) {
        if (HdContainerDataSourceHandle ds =
            _ComputePrototypeRootUnderlaySource(_instancer)) {
            dsVec.emplace_back(ds);
        }
    }

    if (HdContainerDataSourceHandle ds =
        _ComputeUnderlaySource(_instancer, _prototypeRoot)) {
        dsVec.emplace_back(ds);
    }

    if (dsVec.size() > 1)
        prim.dataSource = HdOverlayContainerDataSource::New(
            dsVec.size(), dsVec.data());
    
    return prim;
}

SdfPathVector
UsdImaging_PiPrototypeSceneIndex::GetChildPrimPaths(
    const SdfPath &primPath) const
{
    return _GetInputSceneIndex()->GetChildPrimPaths(primPath);
}

void
UsdImaging_PiPrototypeSceneIndex::_PrimsAdded(
    const HdSceneIndexBase& /*sender*/,
    const HdSceneIndexObserver::AddedPrimEntries &entries)
{
    TRACE_FUNCTION();

    // First pass: Identify instancers and undefined prims and also things
    // that used to be instancers/undefined prims but are no longer.
    // Use thread-local results to avoid synchronizing.
    using _PathAndTagVector = std::vector<std::pair<SdfPath, _PrimTag>>;
    tbb::enumerable_thread_specific<_PathAndTagVector> perThreadToAdd;
    tbb::enumerable_thread_specific<SdfPathVector> perThreadToRemove;
    WorkParallelForN(
        //entries.begin(), entries.end(),
        entries.size(),
        [&](size_t begin, size_t end)
        {
            _PathAndTagVector &toAdd = perThreadToAdd.local();
            SdfPathVector &toRemove = perThreadToRemove.local();
            for (size_t i=begin; i<end; ++i) {
                const HdSceneIndexObserver::AddedPrimEntry& entry = entries[i];
                // Rather than consult the entry's primType, we use `GetPrim()`
                // (since we are calling it anyways).
                if (std::optional<_PrimTag> tag = _ComputePrimTag(
                        _GetInputSceneIndex()->GetPrim(entry.primPath))) {
                    toAdd.emplace_back(entry.primPath, *tag);
                }
                else if (_pathToPrimTagMap.count(entry.primPath) > 0) {
                    // Note that this scene index does not handle adding prims
                    // that are underneath a prim that goes from prototype to
                    // no longer a prototype.  It is assuming an upstream scene
                    // index will re-add the necessary prims.
                    toRemove.push_back(entry.primPath);
                }
            }
        },
        256 /* note: relatively coarse grain size */ );

    // Commit per-thread results back into _pathToPrimTagMap.
    for (const SdfPath &path: tbb::flatten2d(perThreadToRemove)) {
        _pathToPrimTagMap.erase(path);
    }
    // Note that assigning updates the tag in place if it changed
    // (an undefined prim becoming a defined instancer, etc.).
    for (const auto &[path, tag]: tbb::flatten2d(perThreadToAdd)) {
        _pathToPrimTagMap[path] = tag;
    }

    // Second pass: Clear out types for unrenderable prims.
    HdSceneIndexObserver::AddedPrimEntries newEntries(entries);
    WorkParallelForEach(
        newEntries.begin(), newEntries.end(),
        [&](HdSceneIndexObserver::AddedPrimEntry &entry)
    {
        if (IsRenderablePrimType(entry.primType) &&
                _IsUnrenderable(entry.primPath)) {
            entry.primType = TfToken();
        }
    });

    // Note that we do not handle the case that the type of a prim
    // changes and we get a single AddedPrimEntry about it.
    //
    // E.g. if a prim becomes an instancer or undefined, we need to re-sync
    // its namespace descendants since their type change to empty.
    // Similarly, if a prim was an instancer or undefined.

    _SendPrimsAdded(newEntries);
}

void
UsdImaging_PiPrototypeSceneIndex::_PrimsDirtied(
    const HdSceneIndexBase& /*sender*/,
    const HdSceneIndexObserver::DirtiedPrimEntries &entries)
{
    _SendPrimsDirtied(entries);
}

void
UsdImaging_PiPrototypeSceneIndex::_PrimsRemoved(
    const HdSceneIndexBase& /*sender*/,
    const HdSceneIndexObserver::RemovedPrimEntries &entries)
{
    TRACE_FUNCTION();

    if (!_pathToPrimTagMap.empty()) {
        // Collapse entries to their minimal subtree roots so we don't
        // scan _pathToPrimTagMap once per leaf prim.
        SdfPathVector roots;
        roots.reserve(entries.size());
        for (const auto &entry : entries) {
            roots.push_back(entry.primPath);
        }
        SdfPath::RemoveDescendentPaths(&roots);

        for (const SdfPath &root : roots) {
            for (auto i = _pathToPrimTagMap.begin();
                 i != _pathToPrimTagMap.end();) {
                if (i->first.HasPrefix(root)) {
                    i = _pathToPrimTagMap.erase(i);
                } else {
                    ++i;
                }
            }
        }
    }

    _SendPrimsRemoved(entries);
}

PXR_NAMESPACE_CLOSE_SCOPE
