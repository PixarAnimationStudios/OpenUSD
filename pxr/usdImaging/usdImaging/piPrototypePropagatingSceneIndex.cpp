//
// Copyright 2022 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/piPrototypePropagatingSceneIndex.h"

#include "pxr/usdImaging/usdImaging/piPrototypeSceneIndex.h"
#include "pxr/usdImaging/usdImaging/usdPrimInfoSchema.h"
#include "pxr/usdImaging/usdImaging/rerootingSceneIndex.h"

#include "pxr/imaging/hd/mergingSceneIndex.h"
#include "pxr/imaging/hd/tokens.h"
#include "pxr/imaging/hd/instancerTopologySchema.h"
#include "pxr/imaging/hd/retainedSceneIndex.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/sceneIndexPrimView.h"
#include "pxr/imaging/hd/skinningSettings.h"

#include "pxr/base/gf/dualQuatd.h"
#include "pxr/base/gf/dualQuatf.h"
#include "pxr/base/gf/dualQuath.h"
#include "pxr/base/gf/frustum.h"
#include "pxr/base/gf/interval.h"
#include "pxr/base/gf/matrix2f.h"
#include "pxr/base/gf/matrix2d.h"
#include "pxr/base/gf/matrix3f.h"
#include "pxr/base/gf/matrix3d.h"
#include "pxr/base/gf/matrix4f.h"
#include "pxr/base/gf/multiInterval.h"
#include "pxr/base/gf/quatd.h"
#include "pxr/base/gf/quatf.h"
#include "pxr/base/gf/quath.h"
#include "pxr/base/gf/quaternion.h"
#include "pxr/base/gf/range1f.h"
#include "pxr/base/gf/range2f.h"
#include "pxr/base/gf/range3f.h"
#include "pxr/base/gf/rect2i.h"

#include "pxr/base/trace/trace.h"
#include "pxr/base/tf/envSetting.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/vt/arrayEdit.h"
#include "pxr/base/vt/visitValue.h"

#include <algorithm>

PXR_NAMESPACE_OPEN_SCOPE

TF_DEFINE_ENV_SETTING(USDIMAGING_SHOW_POINT_PROTOTYPE_SCENE_INDICES, false,
                      "If true, the prototype propagating scene index will "
                      "list as input scene indices all intermediate scene "
                      "indices for all prototypes.");

namespace UsdImagingPiPrototypePropagatingSceneIndex_Impl
{

// Container data source for __usdPrimInfo/piPropagatedPrototypes
//
// It stores a map internally and has API to modify the map.
//
class _PropagatedPrototypesSource : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_PropagatedPrototypesSource);

    TfTokenVector GetNames() override {
        TfTokenVector result;
        result.reserve(_instancerHashToPropagatedPrototype.size());
        for (const auto &item : _instancerHashToPropagatedPrototype) {
            result.push_back(item.first);
        }
        return result;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override {
        const auto it = _instancerHashToPropagatedPrototype.find(name);
        if (it == _instancerHashToPropagatedPrototype.end()) {
            return nullptr;
        }
        return HdRetainedTypedSampledDataSource<VtArray<SdfPath>>::New(
            it->second);
    }

    // Makes Get(instancerHash) return propagatedPrototypes. Returns false
    // if the entry already had that value.
    bool SetPropagatedPrototypes(
        const TfToken &instancerHash,
        const VtArray<SdfPath> &propagatedPrototypes) {
        VtArray<SdfPath> &entry =
            _instancerHashToPropagatedPrototype[instancerHash];
        if (entry == propagatedPrototypes) {
            return false;
        }
        entry = propagatedPrototypes;
        return true;
    }

    // Removes entry for instancerHash.
    void RemovePropagatedPrototype(const TfToken &instancerHash) {
        _instancerHashToPropagatedPrototype.erase(instancerHash);
    }

    bool IsEmpty() const {
        return _instancerHashToPropagatedPrototype.empty();
    }

private:
    std::map<TfToken, VtArray<SdfPath>> _instancerHashToPropagatedPrototype;
};

HD_DECLARE_DATASOURCE_HANDLES(_PropagatedPrototypesSource);

TF_DECLARE_REF_PTRS(_UsdPrimInfoSceneIndex);

// A retained scene index providing a container data source at
// __usdPrimInfo:piPropagatedSceneIndices.
// For each prototype (that is each prim targeted by a the prototype
// relationship of a Usd point instancer), the container data
// source is a map from instancerHash's to propagated prototypes
// (that is the copies of the prototype created).
class _UsdPrimInfoSceneIndex : public HdRetainedSceneIndex
{
public:
    static _UsdPrimInfoSceneIndexRefPtr New() {
        return TfCreateRefPtr(new _UsdPrimInfoSceneIndex);
    }

    // Sets the data source at
    // __usdPrimInfo:piPropagatedPrototypes:INSTANCER_HASH of the prim at
    // prototype to propagatedPrototypes, replacing any previous value (it
    // does not append). Dirties the prim only if the value changed.
    void SetPropagatedPrototypes(
        const SdfPath &prototype,
        const TfToken &instancerHash,
        const VtArray<SdfPath> &propagatedPrototypes);

    // Removes entry for prim at prototype and locator
    // __usdPrimInfo:piPropagatedPrototypes:INSTANCER_HASH.
    void RemovePropagatedPrototype(
        const SdfPath &prototype,
        const TfToken &instancerHash);

private:
    _PropagatedPrototypesSourceHandle _GetDataSource(
        const SdfPath &prototype);
    _PropagatedPrototypesSourceHandle _CreateDataSource(
        const SdfPath &prototype);
    _PropagatedPrototypesSourceHandle _GetOrCreateDataSource(
        const SdfPath &prototype);
};

_PropagatedPrototypesSourceHandle
_UsdPrimInfoSceneIndex::_GetDataSource(
    const SdfPath &prototype)
{
    HdContainerDataSourceHandle const primSource =
        GetPrim(prototype).dataSource;
    UsdImagingUsdPrimInfoSchema schema =
        UsdImagingUsdPrimInfoSchema::GetFromParent(primSource);
    return
        _PropagatedPrototypesSource::Cast(
            schema.GetPiPropagatedPrototypes());
}

_PropagatedPrototypesSourceHandle
_UsdPrimInfoSceneIndex::_CreateDataSource(
    const SdfPath &prototype)
{
    _PropagatedPrototypesSourceHandle const ds =
        _PropagatedPrototypesSource::New();
    AddPrims(
        { { prototype,
              TfToken(),
              HdRetainedContainerDataSource::New(
                  UsdImagingUsdPrimInfoSchema::GetSchemaToken(),
                  UsdImagingUsdPrimInfoSchema::Builder()
                      .SetPiPropagatedPrototypes(ds)
                      .Build()) } } );
    return ds;
}

_PropagatedPrototypesSourceHandle
_UsdPrimInfoSceneIndex::_GetOrCreateDataSource(
    const SdfPath &prototype)
{
    if (_PropagatedPrototypesSourceHandle const ds =
            _GetDataSource(prototype)) {
        return ds;
    } else {
        return _CreateDataSource(prototype);
    }
}

void
_UsdPrimInfoSceneIndex::SetPropagatedPrototypes(
    const SdfPath &prototype,
    const TfToken &instancerHash,
    const VtArray<SdfPath> &propagatedPrototypes)
{
    _PropagatedPrototypesSourceHandle const ds =
        _GetOrCreateDataSource(prototype);
    if (!ds->SetPropagatedPrototypes(instancerHash, propagatedPrototypes)) {
        return;
    }
    static const HdDataSourceLocator locator =
        UsdImagingUsdPrimInfoSchema::GetDefaultLocator()
        .Append(UsdImagingUsdPrimInfoSchemaTokens->piPropagatedPrototypes);
    DirtyPrims(
        { { prototype, locator } } );
}

void
_UsdPrimInfoSceneIndex::RemovePropagatedPrototype(
    const SdfPath &prototype,
    const TfToken &instancerHash)
{
    _PropagatedPrototypesSourceHandle const ds =
        _GetDataSource(prototype);
    if (!ds) {
        return;
    }
    ds->RemovePropagatedPrototype(instancerHash);
    if (ds->IsEmpty()) {
        RemovePrims({prototype});
    }
}

// Locators on an instancer that require recomputing its propagated
// prototypes when dirtied.
//
// The prototypes are always needed. When permuting, the instance indices and
// the per-instance override schemas also feed the grouping, and the permuted
// instanceIndices we author in the instancerSceneIndex override upstream's.
// Without them a time-varying protoIndices or an override edit would leave
// stale groups. They are only watched when permuting so the deferred (default)
// path does not pay for per-frame protoIndices dirties.
HdDataSourceLocatorSet
_ComputeInstancerDirtyLocators(
    const bool shouldPermutePrototypes,
    const TfTokenVector &instancerDataSourceNames)
{
    HdDataSourceLocatorSet result{
        HdInstancerTopologySchema::GetDefaultLocator().Append(
            HdInstancerTopologySchemaTokens->prototypes) };
    if (shouldPermutePrototypes) {
        result.insert(
            HdInstancerTopologySchema::GetDefaultLocator().Append(
                HdInstancerTopologySchemaTokens->instanceIndices));
        for (const TfToken &name : instancerDataSourceNames) {
            result.insert(HdDataSourceLocator(name));
        }
    }
    return result;
}

class _Context
{
public:
    _Context(
        const HdSceneIndexBaseRefPtr &inputSceneIndex,
        const TfTokenVector &instancerDataSourceNames)
      : inputSceneIndex(inputSceneIndex)
      , instancerDataSourceNames(instancerDataSourceNames)
      , shouldPermutePrototypes(
          !HdSkinningSettings::IsSkinningDeferred() &&
          !instancerDataSourceNames.empty())
      , instancerDirtyLocators(_ComputeInstancerDirtyLocators(
          shouldPermutePrototypes, instancerDataSourceNames))
      , instancerSceneIndex(HdRetainedSceneIndex::New())
      , usdPrimInfoSceneIndex(_UsdPrimInfoSceneIndex::New())
      , mergingSceneIndex(HdMergingSceneIndex::New())
    {
        mergingSceneIndex->AddInputScene(
            instancerSceneIndex, SdfPath::AbsoluteRootPath());
        mergingSceneIndex->AddInputScene(
            usdPrimInfoSceneIndex, SdfPath::AbsoluteRootPath());
    }

    void AddInputScene(
        const HdSceneIndexBaseRefPtr& scene,
        const SdfPath& sceneRoot)
    {
        if (_batchDepth == 0) {
            mergingSceneIndex->AddInputScene(scene, sceneRoot);
            return;
        }
        _pendingInserts.push_back({ scene, sceneRoot });
    }

    void RemoveInputScene(const HdSceneIndexBaseRefPtr& scene)
    {
        if (_batchDepth == 0) {
            mergingSceneIndex->RemoveInputScene(scene);
            return;
        }

        const auto it = std::find_if(
            _pendingInserts.begin(), _pendingInserts.end(),
            [&scene](const HdMergingSceneIndex::InputScene& inputScene) {
                return inputScene.scene == scene;
            });
        if (it != _pendingInserts.end()) {
            _pendingInserts.erase(it);
            return;
        }
        _pendingRemovals.push_back(scene);
    }

    const HdSceneIndexBaseRefPtr inputSceneIndex;
    const TfTokenVector instancerDataSourceNames;
    /// Do we need to permute the prototypes based on
    /// instancerDataSourceNames? Only for non-deferred skinning.
    const bool shouldPermutePrototypes;
    /// Dirty locators on an instancer within a prototype that require
    /// recomputing its propagated prototypes (see
    /// _InstancerObserver::PrimsDirtied).
    const HdDataSourceLocatorSet instancerDirtyLocators;
    /// Scene index used to override the instancerTopology::prototypes
    /// data sources of instancers to account for the re-rooting.
    HdRetainedSceneIndexRefPtr const instancerSceneIndex;
    /// Scene index providing the data source at
    /// __usdPrimInfo:piPropagatedSceneIndices.
    _UsdPrimInfoSceneIndexRefPtr const usdPrimInfoSceneIndex;
    /// Our "output" scene index.
    HdMergingSceneIndexRefPtr const mergingSceneIndex;

    class BatchScope
    {
    public:
        explicit BatchScope(const _ContextSharedPtr& context)
          : _context(context)
        {
            if (_context) {
                ++_context->_batchDepth;
            }
        }

        ~BatchScope()
        {
            if (_context && --_context->_batchDepth == 0) {
                _context->_FlushInputScenes();
            }
        }

        BatchScope(const BatchScope&) = delete;
        BatchScope& operator=(const BatchScope&) = delete;
    private:
        _ContextSharedPtr _context;
    };

private:
    void _FlushInputScenes()
    {
        if (!_pendingRemovals.empty()) {
            mergingSceneIndex->RemoveInputScenes(_pendingRemovals);
            _pendingRemovals.clear();
        }
        if (!_pendingInserts.empty()) {
            mergingSceneIndex->InsertInputScenes(_pendingInserts);
            _pendingInserts.clear();
        }
    }

    size_t _batchDepth = 0;
    std::vector<HdMergingSceneIndex::InputScene> _pendingInserts;
    std::vector<HdSceneIndexBaseRefPtr> _pendingRemovals;
};

/// \class _InstancerObserver
///
/// A scene index observer that adds the root of a scene or re-rooted
/// prototypes to the mergingSceneIndex.
///
/// It observes the scene to detect instancers within the prototype.
///
/// It querries the instancer for its prototypes to then add (recursively)
/// _InstancerObservers to add re-rooted copies of the prototype and update the
/// instancers with the re-rooted paths by authoring stronger opinions
/// in the instancerSceneIndex.
///
class _InstancerObserver final : public HdSceneIndexObserver
{
public:
    _InstancerObserver(
        _ContextSharedPtr const &context);

    /// Adds the prims under prototype at propagatedPrototype
    /// and sets the instancedBy:paths data source of those prims
    /// to instancer.
    _InstancerObserver(
        _ContextSharedPtr const &context,
        const SdfPath &instancer,
        const SdfPath &prototype,
        const SdfPath &propagatedPrototype,
        const SdfPathSet &ancestorPrototypes);

    ~_InstancerObserver();

    void PrimsAdded(
        const HdSceneIndexBase &sender,
        const AddedPrimEntries &entries) override;

    void PrimsDirtied(
        const HdSceneIndexBase &sender,
        const DirtiedPrimEntries &entries) override;

    void PrimsRemoved(
        const HdSceneIndexBase &sender,
        const RemovedPrimEntries &entries) override;

    void PrimsRenamed(
        const HdSceneIndexBase &sender,
        const RenamedPrimEntries &entries) override;

private:
    // For point instancers nested within this prototype, we store the map
    // instancer -> prototype -> propagatedPrototype -> _InstancerObserver.
    // If we're permuting prototype with _context->instancerDataSourceNames
    // a prototype will map to multiple observers, one per propagated
    // prototype.
    using _ObserverMap = std::map<SdfPath, _InstancerObserverUniquePtr>;
    using _Map0 = std::map<SdfPath, _ObserverMap>;
    using _Map1 = std::map<SdfPath, _Map0>;

    // prototype -> propagated prototypes, used to sync _Map0.
    using _PropagatedPrototypesMap = std::map<SdfPath, VtArray<SdfPath>>;

    SdfPath _RerootedPath(const SdfPath &instancer) const;
    // Create a unique name for re-rooted prototypes for instancers within
    // this prototype.
    TfToken _InstancerHash(const SdfPath &instancer) const;

    // Create or destory instancerObservers for an instancer within this
    // prototype.
    void _UpdateInstancerPrototypes(
        _Map0 * prototypeToInstancerObserver,
        const SdfPath &instancer,
        const VtArray<SdfPath> &prototypes);

    // Make prototypeToInstancerObserver contain exactly one _InstancerObserver
    // per entry of prototypeToPropagatedPrototypes. Existing observers are
    // kept, missing ones are created and stale ones are destroyed. Also
    // updates the piPropagatedPrototypes in the usdPrimInfoSceneIndex.
    void _SyncInstancerObservers(
        _Map0 * prototypeToInstancerObserver,
        const SdfPath &rerootedInstancer,
        const TfToken &instancerHash,
        const _PropagatedPrototypesMap &prototypeToPropagatedPrototypes,
        const SdfPathSet &ancestorPrototypes);

    // Permute the instancer's prototypes based on the per-instance
    // overrides in _context->instancerDataSourceNames. Returns false if
    // the permutation is not feasible.
    bool _PermuteInstancerPrototypes(
        _Map0 * prototypeToInstancerObserver,
        const SdfPath &instancerPath,
        const VtArray<SdfPath> &prototypes,
        const SdfPathSet &ancestorPrototypes);

    // Convenience methods for _UpdateInstancerPrototypes.
    void _UpdateInstancer(
        _Map0 * prototypeToInstancerObserver, const SdfPath &path);
    void _UpdateInstancer(
        const SdfPath &path, const HdSceneIndexPrim &prim);
    void _UpdateInstancer(
        const SdfPath &path);

    void _Populate();

    // Do we need to permute the prototypes based on
    // _context->instancerDataSourceNames? Computed once on the context so it
    // agrees with the locators watched in PrimsDirtied.
    bool _ShouldPermutePrototypes() const {
        return _context->shouldPermutePrototypes;
    }

    const _ContextSharedPtr _context;
    
    const SdfPath _prototype;
    const SdfPath _propagatedPrototype;

    // Prototype paths of ancestor _InstancerObservers, used to detect
    // recursive prototypes.  These are ancestors in the sense of being
    // previously-seen prototypes, but not necessarily namespace path
    // prefixes.  For example, there may be co-recursive cycles:
    //
    //   </PrototypeA/InstancerOfPrototypeB>
    //   </PrototypeB/InstancerOfPrototypeA>
    //
    // This possibility is a consequence of UsdGeomPointInstancer's
    // ability to use prototypes outside the scope of the instancer.
    //
    const SdfPathSet _ancestorPrototypes;

    HdSceneIndexBaseRefPtr const _prototypeSceneIndex;
    HdSceneIndexBaseRefPtr const _rerootingSceneIndex;

    // instancer -> prototype -> instancerObserver
    _Map1 _subinstancerObservers;
};

HdSceneIndexBaseRefPtr
_RerootingSceneIndex(HdSceneIndexBaseRefPtr const &sceneIndex,
                     const SdfPath &srcPrefix,
                     const SdfPath &dstPrefix)
{
    if (srcPrefix.IsAbsoluteRootPath() && dstPrefix.IsAbsoluteRootPath()) {
        return sceneIndex;
    } else {
        return UsdImagingRerootingSceneIndex::New(
            sceneIndex, srcPrefix, dstPrefix);
    }
}

_InstancerObserver::_InstancerObserver(_ContextSharedPtr const &context)
  : _InstancerObserver(
      context,
      /* instancer = */ SdfPath(),
      /* prototype = */ SdfPath::AbsoluteRootPath(),
      /* propagatedPrototype = */ SdfPath::AbsoluteRootPath(),
      /* ancestorPrototypes = */ SdfPathSet())
{
}

_InstancerObserver::_InstancerObserver(
        _ContextSharedPtr const &context,
        const SdfPath &instancer,
        const SdfPath &prototype,
        const SdfPath &propagatedPrototype,
        const SdfPathSet &ancestorPrototypes)
  : _context(context)
  , _prototype(prototype)
  , _propagatedPrototype(propagatedPrototype)
  , _ancestorPrototypes(ancestorPrototypes)
  , _prototypeSceneIndex(
      UsdImaging_PiPrototypeSceneIndex::New(
          // Isolate the prototype
          _RerootingSceneIndex(
              context->inputSceneIndex,
              prototype, prototype),
          instancer,
          prototype))
  , _rerootingSceneIndex(
      _RerootingSceneIndex(
          _prototypeSceneIndex,
          prototype, propagatedPrototype))
{
    _context->AddInputScene(
        _rerootingSceneIndex,
        propagatedPrototype);

    _prototypeSceneIndex->AddObserver(HdSceneIndexObserverPtr(this));

    _Populate();
}

_InstancerObserver::~_InstancerObserver()
{
    // _InstancerObserver is RAII.
    // Upon deletion, it removes the scene indices and prims it added
    // to the merging scene index and retained scene index, respectively.

    if (!_subinstancerObservers.empty()) {
        HdSceneIndexObserver::RemovedPrimEntries removedInstancers;
        removedInstancers.reserve(_subinstancerObservers.size());

        for (const auto &instancerAndObserver : _subinstancerObservers) {
            const SdfPath &instancer = instancerAndObserver.first;
            removedInstancers.emplace_back(_RerootedPath(instancer));
        }

        _context->instancerSceneIndex->RemovePrims(removedInstancers);

        _subinstancerObservers.clear();
    }
    // We remove the scene indices in the order opposite to how we
    // added them.
    _context->RemoveInputScene(_rerootingSceneIndex);
}

SdfPath
_InstancerObserver::_RerootedPath(const SdfPath &instancer) const
{
    return instancer.ReplacePrefix(_prototype, _propagatedPrototype);
}

TfToken
_InstancerObserver::_InstancerHash(const SdfPath &instancer) const
{
    // Compute name when making a re-rooted copy of the prototype.
    //
    // This name uses the (1) instancer name and (2) the re-rooted path of the
    // prototype inserted by this _InstancerObserver.
    //
    // This is for the following reasons:
    // (1) Two instancers within this prototype could instance the same
    // prototype.
    //
    // (2) This prototype could have been instantiated by two different
    // instancers and we have two _InstancerObservers, each one needs to in
    // turn insert the same prototype under different names. Note that the
    // re-rooted path of this prototype contains the instancer hash, so we
    // actually compute a chain of hashes if we have nested point instancers.
    //
    // We use a hash of the path string representation, rather than the
    // SdfPath instance, in order to provide a stable result run-to-run.
    // Note that SdfPath's hash method uses the memory address of the
    // heap allocated path node, which will vary.
    const size_t h = TfHash::Combine(
        instancer.GetString(),
        _propagatedPrototype.GetString());

    return TfToken(TfStringPrintf("ForInstancer%zx", h));
}

HdContainerDataSourceHandle
_InstancerTopology(
    const VtArray<SdfPath> &prototypes, 
    const std::vector<VtIntArray>& instanceIndices)
{
    HdInstancerTopologySchema::Builder builder;
    if (!prototypes.empty()) {
        builder.SetPrototypes(
            HdRetainedTypedSampledDataSource<VtArray<SdfPath>>::New(
                prototypes));
    }
    if (!instanceIndices.empty()) {
        std::vector<HdDataSourceBaseHandle> indicesDsVector;
        indicesDsVector.reserve(instanceIndices.size());

        for (const VtIntArray& indices : instanceIndices) {
            indicesDsVector.push_back(
                HdRetainedTypedSampledDataSource<VtIntArray>::New(indices));
        }
        HdVectorDataSourceHandle instanceIndicesDs = 
            HdRetainedSmallVectorDataSource::New(
                indicesDsVector.size(), indicesDsVector.data());

        builder.SetInstanceIndices(instanceIndicesDs);
    }
    return HdRetainedContainerDataSource::New(
        HdInstancerTopologySchema::GetSchemaToken(), builder.Build());
}

void
_InstancerObserver::_UpdateInstancerPrototypes(
    _Map0 * const prototypeToInstancerObserver,
    const SdfPath &instancer,
    const VtArray<SdfPath> &prototypes)
{
    TRACE_FUNCTION();

    // Record this prototype as having been visited, for purposes
    // of cycle detection.
    SdfPathSet ancestorPrototypes = _ancestorPrototypes;
    ancestorPrototypes.insert(_prototype);

    // Continue without permutation if fails.
    if (_ShouldPermutePrototypes() && _PermuteInstancerPrototypes(
            prototypeToInstancerObserver, instancer, prototypes,
            ancestorPrototypes)) {
        return;
    }

    const SdfPath rerootedInstancer = _RerootedPath(instancer);
    const TfToken instancerHash = _InstancerHash(instancer);

    // Compute the re-rooted paths for the instancer's prototypes.
    // _SyncInstancerObservers adds a _InstancerObserver for the re-rooted path
    // if there wasn't a _InstancerObserver already and removes
    // _InstancerObservers for prims that are no longer targeted by the
    // instancer's prototype relationship.
    VtArray<SdfPath> propagatedPrototypes;
    propagatedPrototypes.reserve(prototypes.size());
    _PropagatedPrototypesMap prototypeToPropagatedPrototypes;
    for (const SdfPath &prototype : prototypes) {
        if (instancer.HasPrefix(prototype) || _ancestorPrototypes.count(prototype)) {
            // In the case of cycles, we create the _InstancerObserver but
            // do not populate the prototype.  This case is exercised by
            // the pi_cycles.usda case in testUsdImagingGLPointInstancer.
            TF_WARN(
                "Cycle detected in point instancer prototype propagation: "
                "prototype <%s> contains a point instancer <%s> using "
                "itself as a prototype.  Skipping to avoid infinite "
                "recursion.",
                prototype.GetText(),
                instancer.GetText());
            continue;
        }
        const SdfPath propagatedPrototype =
            prototype.AppendChild(instancerHash);
        propagatedPrototypes.push_back(propagatedPrototype);

        // Assign rather than append so that a prototype targeted more than
        // once by the relationship still has a single propagated prototype.
        prototypeToPropagatedPrototypes[prototype] = { propagatedPrototype };
    }

    _SyncInstancerObservers(
        prototypeToInstancerObserver, rerootedInstancer, instancerHash,
        prototypeToPropagatedPrototypes, ancestorPrototypes);

    // Update the instancer's prototypes to point to the re-rooted prototypes.
    _context->instancerSceneIndex->AddPrims(
        { { rerootedInstancer,
            HdPrimTypeTokens->instancer,
            _InstancerTopology(propagatedPrototypes, {}) } });
}

void
_InstancerObserver::_SyncInstancerObservers(
    _Map0 * const prototypeToInstancerObserver,
    const SdfPath &rerootedInstancer,
    const TfToken &instancerHash,
    const _PropagatedPrototypesMap &prototypeToPropagatedPrototypes,
    const SdfPathSet &ancestorPrototypes)
{
    TRACE_FUNCTION();

    // Remove _InstancerObservers that are no longer needed first, either
    // because the prototype is no longer targeted by the instancer's prototype
    // relationship or because its propagated prototype has changed.
    for (auto it = prototypeToInstancerObserver->begin();
         it != prototypeToInstancerObserver->end(); ) {
        const SdfPath &prototype = it->first;
        const auto desiredIt = prototypeToPropagatedPrototypes.find(prototype);
        if (desiredIt == prototypeToPropagatedPrototypes.end()) {
            _context->usdPrimInfoSceneIndex->RemovePropagatedPrototype(
                prototype, instancerHash);
            it = prototypeToInstancerObserver->erase(it);
            continue;
        }
        const SdfPathSet desired(
            desiredIt->second.begin(), desiredIt->second.end());
        _ObserverMap &observers = it->second;
        for (auto obsIt = observers.begin(); obsIt != observers.end(); ) {
            if (desired.count(obsIt->first) == 0) {
                obsIt = observers.erase(obsIt);
            } else {
                ++obsIt;
            }
        }
        ++it;
    }

    // Add a _InstancerObserver for each propagated prototype if there wasn't
    // a _InstancerObserver already.
    for (const auto &entry : prototypeToPropagatedPrototypes) {
        const SdfPath &prototype = entry.first;
        const VtArray<SdfPath> &propagatedPrototypes = entry.second;
        _ObserverMap &observers = (*prototypeToInstancerObserver)[prototype];
        for (const SdfPath &propagatedPrototype : propagatedPrototypes) {
            _InstancerObserverUniquePtr &observer =
                observers[propagatedPrototype];
            if (!observer) {
                observer = std::make_unique<_InstancerObserver>(
                    _context, rerootedInstancer, prototype,
                    propagatedPrototype, ancestorPrototypes);
            }
        }
        _context->usdPrimInfoSceneIndex->SetPropagatedPrototypes(
            prototype, instancerHash, propagatedPrototypes);
    }
}

VtArray<SdfPath>
_GetPrototypes(const HdSceneIndexPrim &instancer)
{
    HdInstancerTopologySchema topologySchema =
        HdInstancerTopologySchema::GetFromParent(instancer.dataSource);
    if (HdPathArrayDataSourceHandle const ds = topologySchema.GetPrototypes()) {
        return ds->GetTypedValue(0.0f);
    } else {
        return {};
    }
}

void
_InstancerObserver::_UpdateInstancer(
    _Map0 * const prototypeToInstancerObserver,
    const SdfPath &path)
{
    _UpdateInstancerPrototypes(
        prototypeToInstancerObserver,
        path,
        _GetPrototypes(_prototypeSceneIndex->GetPrim(path)));
}

void
_InstancerObserver::_UpdateInstancer(
    const SdfPath &path,
    const HdSceneIndexPrim &prim)
{
    _UpdateInstancerPrototypes(
        &_subinstancerObservers[path],
        path,
        _GetPrototypes(prim));
}

void
_InstancerObserver::_UpdateInstancer(
    const SdfPath &path)
{
    _UpdateInstancer(
        &_subinstancerObservers[path],
        path);
}

void
_InstancerObserver::_Populate()
{
    HdSceneIndexPrimView view(_prototypeSceneIndex, _prototype);
    for (auto it = view.begin(); it != view.end(); ++it) {
        const SdfPath &path = *it;
        const HdSceneIndexPrim prim = _prototypeSceneIndex->GetPrim(path);
        if (prim.primType == HdPrimTypeTokens->instancer) {
            _UpdateInstancer(path, prim);
            // Do not visit descendants: if the instancer has another instancer
            // as descendant, then we only want to pick it up if it is within
            // a prototype of this instancer.
            // The _InstancerObserver that _UpdateInstancer inserted will
            // do that.
            it.SkipDescendants();
        }
    }
}

void
_InstancerObserver::PrimsAdded(const HdSceneIndexBase &sender,
                    const AddedPrimEntries &entries)
{
    TRACE_FUNCTION();
    _Context::BatchScope batch(_context);
    for (const AddedPrimEntry &entry : entries) {
        const SdfPath &path = entry.primPath;
        if (entry.primType == HdPrimTypeTokens->instancer) {
            _UpdateInstancer(path);
        } else {
            // If prim was re-synced and is no longer an instancer,
            // delete it from the necessary places.
            if (_subinstancerObservers.erase(path) > 0) {
                _context->instancerSceneIndex->RemovePrims(
                    { { _RerootedPath(path) } });
            }
        }
    }
}

void
_InstancerObserver::PrimsDirtied(const HdSceneIndexBase &sender,
                                 const DirtiedPrimEntries &entries)
{
    TRACE_FUNCTION();

    if (_subinstancerObservers.empty()) {
        return;
    }

    // See _ComputeInstancerDirtyLocators for which locators are watched.
    // Intersects (rather than Contains) also catches dirties of a
    // descendant, e.g. skelInstancedAnimationSources:sources.
    const HdDataSourceLocatorSet &locators = _context->instancerDirtyLocators;
    _Context::BatchScope batch(_context);
    for (const DirtiedPrimEntry &entry : entries) {
        const SdfPath &path = entry.primPath;
        if (!entry.dirtyLocators.Intersects(locators)) {
            continue;
        }
        auto it = _subinstancerObservers.find(path);
        if (it == _subinstancerObservers.end()) {
            continue;
        }
        _UpdateInstancer(&it->second, path);
    }
}

void
_InstancerObserver::PrimsRemoved(const HdSceneIndexBase &sender,
                                 const RemovedPrimEntries &entries)
{
    TRACE_FUNCTION();

    if (_subinstancerObservers.empty()) {
        return;
    }

    HdSceneIndexObserver::RemovedPrimEntries removedInstancers;
    _Context::BatchScope batch(_context);
    for (const RemovedPrimEntry &entry : entries) {
        const SdfPath &path = entry.primPath;
        // Find all instancers that are namespace descendants of
        // the removed prim to delete them.
        auto it = _subinstancerObservers.lower_bound(path);
        while (it != _subinstancerObservers.end() &&
               it->first.HasPrefix(path)) {
            removedInstancers.emplace_back(_RerootedPath(it->first));
            it = _subinstancerObservers.erase(it);
        }
    }

    if (!removedInstancers.empty()) {
        _context->instancerSceneIndex->RemovePrims(removedInstancers);
    }
}

void
_InstancerObserver::PrimsRenamed(const HdSceneIndexBase &sender,
                                 const RenamedPrimEntries &entries)
{
    ConvertPrimsRenamedToRemovedAndAdded(sender, entries, this);
}

// Utils for permuting prototypes
// We use a simplified pattern of niInstanceAggregationSceneIndex, instead of 
// hashing all the attribute data sources of all the bindings on a prim we hash
// all the instance override values per instance.

/// \class _InstanceOverrideEvalBase
/// Abstract interface that decouples the permutation algorithm from 
/// the underlying data types of the instance overrides.
class _InstanceOverrideEvalBase {
public:
    virtual ~_InstanceOverrideEvalBase() = default;

    /// Computes a combined hash representing the total override state of an 
    /// instance.
    virtual size_t ComputeHash(int instanceId) const = 0;

    /// Checks if two instances share the exact same override values.
    virtual bool AreEqual(int instanceIdA, int instanceIdB) const = 0;

    /// Like ComputeHash, but stable from one run to the next, used to name
    /// the propagated prototypes. Slower, so only call it once per group.
    virtual size_t ComputeStableHash(int instanceId) const = 0;

    virtual bool HasOverride() const = 0;
};

// Groups instances based on their original prototype AND their unique 
// per-instance override signature. When permuting, duplicate the prototype
// and update newInstanceIndices. newPrototypes and newInstanceIndices are 
// then used to update instancerTopologySchema on the instancer, keeping 
// the overrides unchanged.
void
_PermutePrototypes(
    const VtArray<SdfPath>& originalPrototypes,
    const std::vector<VtIntArray>& originalInstanceIndices,
    const _InstanceOverrideEvalBase& evaluator,
    VtArray<SdfPath>* newPrototypes,
    std::vector<VtIntArray>* newInstanceIndices)
{
    if (!newPrototypes || !newInstanceIndices) {
        return;
    }
    
    struct InstanceKey { 
        int instanceId; 
        int originalProtoId; 
    };

    struct KeyHasher {
        const _InstanceOverrideEvalBase& eval;
        size_t operator()(const InstanceKey& key) const {
            size_t hash = TfHash::Combine(key.originalProtoId);
            hash = TfHash::Combine(hash, eval.ComputeHash(key.instanceId));
            return hash;
        }
    };

    struct KeyEqual {
        const _InstanceOverrideEvalBase& eval;
        bool operator()(const InstanceKey& a, const InstanceKey& b) const {
            return (a.originalProtoId != b.originalProtoId) ? 
                false : eval.AreEqual(a.instanceId, b.instanceId);
        }
    };

    // Maps a unique (Prototype + Override) signature to a new prototype ID.
    std::unordered_map<InstanceKey, int, KeyHasher, KeyEqual> 
        uniqueStateToNewProto(0, KeyHasher{evaluator}, KeyEqual{evaluator});

    // Iterate directly through the existing topology buckets.
    for (size_t protoId = 0; protoId < originalInstanceIndices.size() && 
        protoId < originalPrototypes.size(); ++protoId) {
        
        const SdfPath &protoPath = originalPrototypes[protoId];

        for (const int instanceId : originalInstanceIndices[protoId]) {
            const InstanceKey key{instanceId, static_cast<int>(protoId)};
            const auto it = uniqueStateToNewProto.find(key);
            if (it == uniqueStateToNewProto.end()) {
                // Discovered a new unique combination, register the new 
                // prototype ID
                const int newProtoId = 
                    static_cast<int>(newInstanceIndices->size());
                newInstanceIndices->push_back({instanceId});
                uniqueStateToNewProto[key] = newProtoId;
                
                newPrototypes->push_back(protoPath);
            } else {
                // Add instance to the existing group
                const int existingNewProtoId = it->second;
                (*newInstanceIndices)[existingNewProtoId].push_back(instanceId);
            }
        }
    }
}

// Compile-time trait to detect if a type is a VtArray, and extract its inner 
// type.
template <typename T>
struct _VtArrayTraits {
    static constexpr bool is_array = false;
};

template <typename T>
struct _VtArrayTraits<VtArray<T>> {
    static constexpr bool is_array = true;
    using element_type = T;
};

// Hash of a single override value that is stable from one run to the next.
// Follows the same rules as _HashVisitor in hd/dataSourceHash.cpp (used by
// the native instance aggregation to name its binding scopes): TfToken and
// SdfPath hash by string since their default hashes are not stable.
template <typename T>
size_t
_StableHash(const T &value)
{
    if constexpr (std::is_same_v<T, SdfPath> || std::is_same_v<T, TfToken>) {
        return TfHash()(value.GetString());
    } else {
        return TfHash()(value);
    }
}

/// \class _AttributeAccessor
/// Type-erased base class for accessing individual array elements.
class _AttributeAccessor {
public:
    virtual ~_AttributeAccessor() = default;
    virtual size_t ComputeHash(int instanceId) const = 0;
    virtual size_t ComputeStableHash(int instanceId) const = 0;
    virtual bool AreEqual(int instanceIdA, int instanceIdB) const = 0;
};

/// \class _TypedAttributeAccessor
/// Strongly-typed implementation that holds a reference to the actual data 
/// array, allowing fast, inline lookups without VtValue overhead.
template <typename T>
class _TypedAttributeAccessor : public _AttributeAccessor {
public:
    _TypedAttributeAccessor(const VtArray<T>& array) : _array(array) {}
    
    size_t ComputeHash(int instanceId) const override {
        if (instanceId < 0 || instanceId >= static_cast<int>(_array.size())) {
            return TfHash()(T()); 
        }
        return TfHash()(_array[instanceId]);
    }

    size_t ComputeStableHash(int instanceId) const override {
        if (instanceId < 0 || instanceId >= static_cast<int>(_array.size())) {
            return _StableHash(T());
        }
        return _StableHash(_array[instanceId]);
    }

    bool AreEqual(int instanceIdA, int instanceIdB) const override {
        const int arraySize = static_cast<int>(_array.size());
        const bool aValid = instanceIdA >= 0 && instanceIdA < arraySize;
        const bool bValid = instanceIdB >= 0 && instanceIdB < arraySize;
        
        if (!aValid && !bValid) {
            return true;
        }
        if (aValid != bValid) {
            return false;
        }
        return _array[instanceIdA] == _array[instanceIdB];
    }

private:
    const VtArray<T> _array;
};

/// \class _DynamicSchemaEval
/// Discovers and stores typed accessors for all requested override schemas.
class _DynamicSchemaEval : public _InstanceOverrideEvalBase {
public:
    _DynamicSchemaEval(
        size_t expectedNumInstances,
        const TfTokenVector& schemaTokens, 
        const HdContainerDataSourceHandle& primDataSource) 
        : _expectedNumInstances(expectedNumInstances)
    {
        for (const TfToken& schemaName : schemaTokens) {
            HdContainerDataSourceHandle schemaDs = 
                HdContainerDataSource::Cast(primDataSource->Get(schemaName));
            if (!schemaDs) {
                continue;
            }

            for (const TfToken& attrName : schemaDs->GetNames()) {
                HdSampledDataSourceHandle attrDs = 
                    HdSampledDataSource::Cast(schemaDs->Get(attrName));
                
                if (attrDs) {
                    _RegisterAttribute(attrName, attrDs->GetValue(0.0f));
                }
            }
        }
    }

    /// Generates a single hash combining all stored override attributes for an 
    /// instance.
    size_t ComputeHash(int instanceId) const override {
        size_t hash = 0;
        for (const auto& accessor : _accessors) {
            hash = TfHash::Combine(hash, accessor->ComputeHash(instanceId));
        }
        return hash;
    }

    /// Stable counterpart of ComputeHash. Accessors are registered in the
    /// order of the schema's names, so the combined hash is stable too.
    size_t ComputeStableHash(int instanceId) const override {
        size_t hash = 0;
        for (const auto& accessor : _accessors) {
            hash = TfHash::Combine(
                hash, accessor->ComputeStableHash(instanceId));
        }
        return hash;
    }

    /// Verifies that every stored override attribute matches between two
    /// instances.
    bool AreEqual(int instanceIdA, int instanceIdB) const override {
        for (const auto& accessor : _accessors) {
            if (!accessor->AreEqual(instanceIdA, instanceIdB)) {
                return false;
            }
        }
        return true;
    }

    bool HasOverride() const override {
        return !_accessors.empty();
    }

private:
    /// Helper to validate array size and store the strongly-typed accessor.
    template <typename ElementType>
    void _RegisterTypedArray(
        const TfToken& attrName, const VtArray<ElementType>& typedData) {
        if (typedData.size() != _expectedNumInstances) {
            TF_WARN("Attribute '%s' has %zu elements, but expected %zu. "
                "This override will be ignored.", 
                attrName.GetText(), typedData.size(), _expectedNumInstances);
            return; 
        }
        _accessors.push_back(
            std::make_unique<_TypedAttributeAccessor<ElementType>>(typedData));
    }

    /// Unwraps a generic VtValue into a specific VtArray.
    void _RegisterAttribute(const TfToken& attrName, const VtValue& val) {
        if (!val.IsArrayValued()) {
            return;
        }

        // Explicitly check for higher-level Sdf types because relationships 
        // in USD will turn into SdfPath arrays in hydra.
        if (val.IsHolding<VtArray<SdfPath>>()) {
            _RegisterTypedArray(attrName, val.UncheckedGet<VtArray<SdfPath>>());
            return;
        } 
        if (val.IsHolding<VtArray<SdfAssetPath>>()) {
            _RegisterTypedArray(
                attrName, val.UncheckedGet<VtArray<SdfAssetPath>>());
            return;
        }

        VtVisitValue(val, [this, &attrName] (const auto& typedData) {
            using DataType = std::decay_t<decltype(typedData)>;
            
            // We only care about array typed instance overrides but 
            // VtVisitValue generates code for all registered USD types at 
            // compile time (even the non-arrays), we use if constexpr to ensure 
            // the compiler only attempts to instantiate our 
            // _TypedAttributeAccessor for actual arrays.
            if constexpr (_VtArrayTraits<DataType>::is_array) {
                using ElementType = 
                    typename _VtArrayTraits<DataType>::element_type;
                _RegisterTypedArray<ElementType>(attrName, typedData);
            }
        });
    }

    std::vector<std::unique_ptr<_AttributeAccessor>> _accessors;
    const size_t _expectedNumInstances;
};

bool
_InstancerObserver::_PermuteInstancerPrototypes(
    _Map0 * const prototypeToInstancerObserver,
    const SdfPath &instancerPath,
    const VtArray<SdfPath> &prototypes,
    const SdfPathSet &ancestorPrototypes)
{
    TRACE_FUNCTION();

    const HdSceneIndexPrim prim = _prototypeSceneIndex->GetPrim(instancerPath);
    if (!prim.dataSource) {
        return false;
    }
    const HdInstancerTopologySchema topologySchema =
        HdInstancerTopologySchema::GetFromParent(prim.dataSource);
    if (!topologySchema) {
        return false;
    }
    const HdIntArrayVectorSchema indicesSchema = 
        topologySchema.GetInstanceIndices();
    if (!indicesSchema) {
        return false;
    }

    // Unpack instanceIndices from topology and count instances
    const size_t numPrototypes = indicesSchema.GetNumElements();
    if (numPrototypes == 0) {
        return false;
    }

    size_t numInstances = 0;
    std::vector<VtIntArray> instanceIndices;
    instanceIndices.reserve(numPrototypes);
    for (size_t protoId = 0; protoId < numPrototypes; ++protoId) {
        if (HdIntArrayDataSourceHandle ds = indicesSchema.GetElement(protoId)) {
            const VtIntArray indices = ds->GetTypedValue(0.0f);
            numInstances += indices.size();
            instanceIndices.push_back(indices);
        } else {
            instanceIndices.push_back(VtIntArray());
        }
    }
    if (numInstances == 0) {
        return false;
    }

    _DynamicSchemaEval dynamicEval(
        numInstances, _context->instancerDataSourceNames, prim.dataSource);
    if (!dynamicEval.HasOverride()) {
        return false;
    }

    VtArray<SdfPath> newPrototypes;
    std::vector<VtIntArray> newInstanceIndices;
    _PermutePrototypes(prototypes, instanceIndices, dynamicEval,
        &newPrototypes, &newInstanceIndices);

    const SdfPath rerootedInstancer = _RerootedPath(instancerPath);
    const TfToken instancerHash = _InstancerHash(instancerPath);

    const int numNewPrototypes = static_cast<int>(newPrototypes.size());
    VtArray<SdfPath> propagatedPrototypes;
    propagatedPrototypes.reserve(numNewPrototypes);
    // Kept parallel to propagatedPrototypes: entry i holds the instances of
    // propagatedPrototypes[i].
    std::vector<VtIntArray> propagatedInstanceIndices;
    propagatedInstanceIndices.reserve(numNewPrototypes);
    _PropagatedPrototypesMap prototypeToPropagatedPrototypes;
    for (int i = 0; i < numNewPrototypes; ++i) {
        const SdfPath &prototype = newPrototypes[i];
        if (instancerPath.HasPrefix(prototype) ||
            _ancestorPrototypes.count(prototype)) {
            // In the case of cycles, we create the _InstancerObserver but
            // do not populate the prototype.  This case is exercised by
            // the pi_cycles.usda case in testUsdImagingGLPointInstancer.
            //
            // We also drop the instances of this group so the remaining
            // instanceIndices stay aligned with propagatedPrototypes. The
            // instances of the skipped prototype are not drawn.
            TF_WARN(
                "Cycle detected in point instancer prototype propagation: "
                "prototype <%s> contains a point instancer <%s> using "
                "itself as a prototype.  Skipping to avoid infinite "
                "recursion.",
                prototype.GetText(),
                instancerPath.GetText());
            continue;
        }
        // Name the copy by a run-to-run stable hash of the group's override
        // values, similar to how the native instance aggregation names its
        // binding scopes. All instances of a group have equal overrides, so
        // hashing the first one is enough. The name stays the same when other
        // groups change.
        VtArray<SdfPath> &protoGroups =
            prototypeToPropagatedPrototypes[prototype];
        const std::string baseName = TfStringPrintf("%s_Override%zx",
            instancerHash.GetText(),
            dynamicEval.ComputeStableHash(newInstanceIndices[i][0]));
        SdfPath propagatedPrototype =
            prototype.AppendChild(TfToken(baseName));

        // Unlike the native instance aggregation, we know the groups are
        // distinct, so on a hash collision between two groups of the same
        // prototype we add an ordinal suffix to keep the names unique.
        // Groups are discovered in instance order, so the suffix is
        // deterministic too.
        for (size_t suffix = 1; std::find(protoGroups.cbegin(), 
            protoGroups.cend(), propagatedPrototype) != protoGroups.cend();
            ++suffix) {
            propagatedPrototype = prototype.AppendChild(
                TfToken(TfStringPrintf("%s_%zu", baseName.c_str(), suffix)));
        }
        propagatedPrototypes.push_back(propagatedPrototype);
        // safe to move, no longer used.
        propagatedInstanceIndices.push_back(std::move(newInstanceIndices[i]));
        protoGroups.push_back(propagatedPrototype);
    }

    _SyncInstancerObservers(
        prototypeToInstancerObserver, rerootedInstancer, instancerHash,
        prototypeToPropagatedPrototypes, ancestorPrototypes);

    // Update the instancer's prototypes to point to the re-rooted prototypes.
    _context->instancerSceneIndex->AddPrims(
        { { rerootedInstancer,
            HdPrimTypeTokens->instancer,
            _InstancerTopology(
                propagatedPrototypes, propagatedInstanceIndices) } });
    return true;
}

}

using namespace UsdImagingPiPrototypePropagatingSceneIndex_Impl;

UsdImagingPiPrototypePropagatingSceneIndexRefPtr
UsdImagingPiPrototypePropagatingSceneIndex::New(
    const HdSceneIndexBaseRefPtr &inputSceneIndex,
    const TfTokenVector &instancerDataSourceNames)
{
    return TfCreateRefPtr(
        new UsdImagingPiPrototypePropagatingSceneIndex(
            inputSceneIndex, instancerDataSourceNames));
}

UsdImagingPiPrototypePropagatingSceneIndex::
UsdImagingPiPrototypePropagatingSceneIndex(
    const HdSceneIndexBaseRefPtr &inputSceneIndex,
    const TfTokenVector &instancerDataSourceNames)
  : _context(std::make_shared<_Context>(
        inputSceneIndex, instancerDataSourceNames))
  , _mergingSceneIndexObserver(this)
  , _instancerObserver(std::make_unique<_InstancerObserver>(_context))
{
}

UsdImagingPiPrototypePropagatingSceneIndex::
~UsdImagingPiPrototypePropagatingSceneIndex()
{
    _Context::BatchScope batch(_context);
    _instancerObserver.reset();
}

std::vector<HdSceneIndexBaseRefPtr>
UsdImagingPiPrototypePropagatingSceneIndex::GetInputScenes() const
{
    if (TfGetEnvSetting(USDIMAGING_SHOW_POINT_PROTOTYPE_SCENE_INDICES)) {
        return _context->mergingSceneIndex->GetInputScenes();
    } else {
        return { _context->inputSceneIndex };
    }
}

std::vector<HdSceneIndexBaseRefPtr>
UsdImagingPiPrototypePropagatingSceneIndex::GetEncapsulatedScenes() const
{
    return { _context->mergingSceneIndex };
}

HdSceneIndexPrim
UsdImagingPiPrototypePropagatingSceneIndex::GetPrim(
    const SdfPath &primPath) const
{
    TRACE_FUNCTION();

    return _context->mergingSceneIndex->GetPrim(primPath);
}

SdfPathVector
UsdImagingPiPrototypePropagatingSceneIndex::GetChildPrimPaths(
    const SdfPath &primPath) const
{
    TRACE_FUNCTION();

    return _context->mergingSceneIndex->GetChildPrimPaths(primPath);
}

UsdImagingPiPrototypePropagatingSceneIndex::
_MergingSceneIndexObserver::_MergingSceneIndexObserver(
    UsdImagingPiPrototypePropagatingSceneIndex * const owner)
  : _owner(owner)
{
    HdSceneIndexObserverPtr const self(this);
    _owner->_context->mergingSceneIndex->AddObserver(self);
}


void
UsdImagingPiPrototypePropagatingSceneIndex::
_MergingSceneIndexObserver::PrimsAdded(
    const HdSceneIndexBase &sender,
    const AddedPrimEntries &entries)
{
    _owner->_SendPrimsAdded(entries);
}

void
UsdImagingPiPrototypePropagatingSceneIndex::
_MergingSceneIndexObserver::PrimsDirtied(
    const HdSceneIndexBase &sender,
    const DirtiedPrimEntries &entries)
{
    _owner->_SendPrimsDirtied(entries);
}

void
UsdImagingPiPrototypePropagatingSceneIndex::
_MergingSceneIndexObserver::PrimsRemoved(
    const HdSceneIndexBase &sender,
    const RemovedPrimEntries &entries)
{
    _owner->_SendPrimsRemoved(entries);
}

void
UsdImagingPiPrototypePropagatingSceneIndex::
_MergingSceneIndexObserver::PrimsRenamed(
    const HdSceneIndexBase &sender,
    const RenamedPrimEntries &entries)
{
    ConvertPrimsRenamedToRemovedAndAdded(sender, entries, this);
}

PXR_NAMESPACE_CLOSE_SCOPE
