//
// Copyright 2020 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/dataSourcePointInstancer.h"

#include "pxr/usdImaging/usdImaging/dataSourceAttribute.h"
#include "pxr/usdImaging/usdImaging/dataSourcePrimvars.h"
#include "pxr/usdImaging/usdImaging/dataSourceRelationship.h"
#include "pxr/usdImaging/usdImaging/primvarUtils.h"

#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/base/tf/smallVector.h"

#include "pxr/usd/sdf/listOp.h"
#include "pxr/base/tf/diagnostic.h"

#include "pxr/imaging/hd/instancerTopologySchema.h"
#include "pxr/imaging/hd/mapContainerDataSource.h"
#include "pxr/imaging/hd/overlayContainerDataSource.h"
#include "pxr/imaging/hd/primvarSchema.h"
#include "pxr/imaging/hd/primvarsSchema.h"

#include <limits>

PXR_NAMESPACE_OPEN_SCOPE

namespace
{

bool
_IsConstantOrUniformPrimvar(HdPrimvarSchema schema)
{
    if (HdTokenDataSourceHandle const ds = schema.GetInterpolation()) {
        const TfToken interpolation = ds->GetTypedValue(0.0f);
        return
            interpolation == HdPrimvarSchemaTokens->constant ||
            interpolation == HdPrimvarSchemaTokens->uniform;
    }
    return false;
}

// Usd does not have "instance" as interpolation for primvars but that is
// what is needed for hydra. The USD spec also treats both constant and uniform
// as constant.
//
// The following data source is for locator primvars:FOO and forces the
// interpolation to be instanced unless it is uniform or constant.
//
class _PrimvarDataSource : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_PrimvarDataSource);

    TfTokenVector GetNames() override {
        return _inputPrimvarDs->GetNames();
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override {
        if (name == HdPrimvarSchemaTokens->interpolation) {
            if (_IsConstantOrUniformPrimvar(_inputPrimvarDs)) {
                static HdDataSourceBaseHandle const ds =
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        HdPrimvarSchemaTokens->constant);
                return ds;
            } else {
                static HdDataSourceBaseHandle const ds =
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        HdPrimvarSchemaTokens->instance);
                return ds;
            }
        }

        return _inputPrimvarDs->Get(name);
    }

private:
    _PrimvarDataSource(HdContainerDataSourceHandle const &inputPrimvarDs)
      : _inputPrimvarDs(inputPrimvarDs)
    {
    }    

    HdContainerDataSourceHandle const _inputPrimvarDs;
};

HdDataSourceBaseHandle
_GetPrimvarDataSource(HdDataSourceBaseHandle const &ds)
{
    if (HdContainerDataSourceHandle const containerDs =
            HdContainerDataSource::Cast(ds)) {
        return _PrimvarDataSource::New(containerDs);
    } else {
        return nullptr;
    }
}

// Helper used to prune the prototypes list for prototypes where all instances
// are inactive.  Returns a mask where mask[i] is true if all instances of
// prototype i have their IDs in the inactiveIds metadata. The mask is left
// empty when no prototypes are fully inactive (i.e., no filtering needed).
//
// Returns false (with a warning) if the authored data is invalid: a
// protoIndex outside [0, numProtos), more instances than fit in an int, or
// an ids array whose size doesn't match protoIndices. This matches the
// validation in UsdGeomPointInstancer.
bool
_ComputeFullyInactiveProtoMask(
    const UsdGeomPointInstancer &usdPI,
    const VtIntArray &protoIndices,
    size_t numProtos,
    const UsdImagingDataSourceStageGlobals &stageGlobals,
    std::vector<bool> *mask)
{
    mask->clear();

    if (!usdPI.GetPrim().HasMetadata(UsdGeomTokens->inactiveIds)) {    
        return true;
    }

    TRACE_FUNCTION();

    // inactiveIds is metadata on UsdGeomPointInstancer that is used to
    // deactivate specific instances.  Unlike visibility, it cannot vary
    // over time.
    SdfInt64ListOp inactiveIdsListOp;
    usdPI.GetPrim().GetMetadata(
        UsdGeomTokens->inactiveIds, &inactiveIdsListOp);
    const std::vector<int64_t> inactiveIdsList =
        inactiveIdsListOp.GetExplicitItems();
    if (inactiveIdsList.empty()) {
        return true;
    }

    const std::set<int64_t> inactiveIds(
        inactiveIdsList.begin(), inactiveIdsList.end());

    // If ids attribute is present it maps array index -> instance ID;
    // otherwise the array index is the instance ID.
    VtInt64Array instanceIds;
    usdPI.GetIdsAttr().Get(&instanceIds, stageGlobals.GetTime());
    if (!instanceIds.empty() && instanceIds.size() != protoIndices.size()) {
        TF_WARN("%s -- ids.size() [%zu] != protoIndices.size() [%zu]",
                usdPI.GetPrim().GetPath().GetText(),
                instanceIds.size(), protoIndices.size());
        return false;
    }

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"
#pragma GCC diagnostic ignored "-Wstringop-overflow"
#endif
    TfSmallVector<size_t, 32> totalCount(numProtos, 0);
    TfSmallVector<size_t, 32> inactiveCount(numProtos, 0);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
    for (size_t i = 0; i < protoIndices.size(); ++i) {
        const int protoIdx = protoIndices[i];
        if (protoIdx < 0 || size_t(protoIdx) >= numProtos) {
            TF_WARN("%s -- invalid prototype index: %d. Should be in [0, %zu)",
                    usdPI.GetPrim().GetPath().GetText(),
                    protoIdx, numProtos);
            return false;
        }
        ++totalCount[protoIdx];
        const int64_t id = instanceIds.empty() ? int64_t(i) : instanceIds[i];
        if (inactiveIds.count(id)) {
            ++inactiveCount[protoIdx];
        }
    }

    mask->assign(numProtos, false);
    bool anyInactive = false;
    for (size_t i = 0; i < numProtos; ++i) {
        if (totalCount[i] > 0 && totalCount[i] == inactiveCount[i]) {
            (*mask)[i] = true;
            anyInactive = true;
        }
    }

    if (!anyInactive) {
        mask->clear();
    }
    return true;
}

// Instance indices are stored as int in the hydra schemas, so an instancer with more
// instances than int_max can't be represented. (Note, in theory in Usd ids are int64,
// so we may need to update the hydra schemas down the road).
bool
_HasTooManyInstances(const UsdGeomPointInstancer &usdPI, size_t numInstances)
{
    if (numInstances > size_t(std::numeric_limits<int>::max())) {
        TF_WARN("%s -- too many instances [%zu]; the hydra maximum is %d",
                usdPI.GetPrim().GetPath().GetText(),
                numInstances, std::numeric_limits<int>::max());
        return true;
    }
    return false;
}

};

// ----------------------------------------------------------------------------

UsdImagingDataSourcePointInstancerMask::UsdImagingDataSourcePointInstancerMask(
        const SdfPath &sceneIndexPath,
        const UsdGeomPointInstancer &usdPI,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
  : _usdPI(usdPI)
  , _stageGlobals(stageGlobals)
{
    if (UsdAttribute attr = usdPI.GetInvisibleIdsAttr()) {
        if (attr.ValueMightBeTimeVarying()) {
            static const HdDataSourceLocator locator =
                HdInstancerTopologySchema::GetDefaultLocator()
                    .Append(HdInstancerTopologySchemaTokens->mask);
            _stageGlobals.FlagAsTimeVarying(sceneIndexPath, locator);
        }
    }
}

VtValue
UsdImagingDataSourcePointInstancerMask::GetValue(
        const HdSampledDataSource::Time shutterOffset)
{
    return VtValue(GetTypedValue(shutterOffset));
}

VtBoolArray
UsdImagingDataSourcePointInstancerMask::GetTypedValue(
        HdSampledDataSource::Time shutterOffset)
{
    // XXX: Add PI visibility here: if the PI is invisible, treat it as
    // everything masked.

    const std::vector<bool> mask = _usdPI.ComputeMaskAtTime(
        _stageGlobals.GetTime());
    VtBoolArray result(mask.begin(), mask.end());
    return result;
}


bool
UsdImagingDataSourcePointInstancerMask::GetContributingSampleTimesForInterval(
        HdSampledDataSource::Time startTime,
        HdSampledDataSource::Time endTime,
        std::vector<HdSampledDataSource::Time> *outSampleTimes)
{
    return false;
}    

// ----------------------------------------------------------------------------

UsdImagingDataSourcePointInstancerTopology::
UsdImagingDataSourcePointInstancerTopology(
        const SdfPath &sceneIndexPath,
        UsdGeomPointInstancer usdPI,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
  : _sceneIndexPath(sceneIndexPath)
  , _usdPI(usdPI)
  , _stageGlobals(stageGlobals)
{}

TfTokenVector
UsdImagingDataSourcePointInstancerTopology::GetNames()
{
    return {
        HdInstancerTopologySchemaTokens->prototypes,
        HdInstancerTopologySchemaTokens->instanceIndices,
        HdInstancerTopologySchemaTokens->mask,
    };
}

static
UsdImagingDataSourceCustomPrimvars::Mappings
_Merge(const UsdImagingDataSourceCustomPrimvars::Mappings &a,
       const UsdImagingDataSourceCustomPrimvars::Mappings &b)
{
    UsdImagingDataSourceCustomPrimvars::Mappings result = a;
    for (const auto &mapping : b) {
        result.push_back(mapping);
    }
    return result;
}

const UsdImagingDataSourceCustomPrimvars::Mappings &
_GetCustomPrimvarMappings(const UsdPrim &usdPrim)
{
    static const UsdImagingDataSourceCustomPrimvars::Mappings baseMappings = {
        {
            HdInstancerTokens->instanceTranslations,
            UsdGeomTokens->positions,
            HdPrimvarSchemaTokens->instance
        },
        {
            HdInstancerTokens->instanceScales,
            UsdGeomTokens->scales,
            HdPrimvarSchemaTokens->instance
        },
        {
            HdTokens->velocities,
            UsdGeomTokens->velocities,
            HdPrimvarSchemaTokens->instance
        },
        {
            HdTokens->accelerations,
            UsdGeomTokens->accelerations,
            HdPrimvarSchemaTokens->instance
        },
        {
            HdTokens->angularVelocities,
            UsdGeomTokens->angularVelocities,
            HdPrimvarSchemaTokens->instance
        }
    };

    TfToken usdOrientationsToken;
    UsdGeomPointInstancer instancer(usdPrim);
    if (instancer.UsesOrientationsf(&usdOrientationsToken)) {
        static const UsdImagingDataSourceCustomPrimvars::Mappings
            mappingsOrientationsf = _Merge(baseMappings,
            {
                {
                    HdInstancerTokens->instanceRotations,
                    UsdGeomTokens->orientationsf,
                    HdPrimvarSchemaTokens->instance
                }
            });
        return mappingsOrientationsf;
    } else {
        static const UsdImagingDataSourceCustomPrimvars::Mappings
            mappingsOrientations = _Merge(baseMappings,
            {
                {
                    HdInstancerTokens->instanceRotations,
                    UsdGeomTokens->orientations,
                    HdPrimvarSchemaTokens->instance
                }
            });
        return mappingsOrientations;
    }
}

HdDataSourceBaseHandle
UsdImagingDataSourcePointInstancerTopology::Get(const TfToken &name)
{
    if (name == HdInstancerTopologySchemaTokens->prototypes) {
        if (!_usdPI.GetPrim().HasMetadata(UsdGeomTokens->inactiveIds)) {    
            // No inactiveIds in use.
            return UsdImagingDataSourceRelationship::New(
                    _usdPI.GetPrototypesRel(), _stageGlobals);
        } else {
            // Filter prototypes based on inactiveIds.
            SdfPathVector protoPaths;
            _usdPI.GetPrototypesRel().GetTargets(&protoPaths);

            VtIntArray protoIndices;
            _usdPI.GetProtoIndicesAttr().Get(
                &protoIndices, _stageGlobals.GetTime());

            // If the data is invalid, the instanceIndices are empty; leave
            // the prototypes unfiltered.
            std::vector<bool> inactiveMask;
            if (_HasTooManyInstances(_usdPI, protoIndices.size()) ||
                !_ComputeFullyInactiveProtoMask(
                    _usdPI, protoIndices, protoPaths.size(), _stageGlobals,
                    &inactiveMask) ||
                inactiveMask.empty()) {
                return UsdImagingDataSourceRelationship::New(
                        _usdPI.GetPrototypesRel(), _stageGlobals);
            }

            VtArray<SdfPath> filteredPaths;
            for (size_t i = 0; i < protoPaths.size(); ++i) {
                if (!inactiveMask[i]) {
                    filteredPaths.push_back(protoPaths[i]);
                }
            }
            return HdRetainedTypedSampledDataSource<VtArray<SdfPath>>::New(
                filteredPaths);
        }

    } else if (name == HdInstancerTopologySchemaTokens->instanceIndices) {
        UsdAttribute attr = _usdPI.GetProtoIndicesAttr();
        if (!attr) {
            return nullptr;
        }

        if (attr.ValueMightBeTimeVarying()) {
            static const HdDataSourceLocator locator =
                HdInstancerTopologySchema::GetDefaultLocator()
                    .Append(HdInstancerTopologySchemaTokens->instanceIndices);
            _stageGlobals.FlagAsTimeVarying(_sceneIndexPath, locator);
        }

        VtIntArray protoIndices;
        attr.Get(&protoIndices, _stageGlobals.GetTime());

        // Validate against the prototype count, as UsdGeomPointInstancer does.
        // If the data is invalid, produce no instances rather than index out
        // of bounds. The check is fused into the flip loop below to avoid an
        // extra pass over the (potentially very large) array.
        SdfPathVector protoPaths;
        _usdPI.GetPrototypesRel().GetTargets(&protoPaths);
        const size_t numProtos = protoPaths.size();

        static const auto emptyVector =
            HdRetainedSmallVectorDataSource::New(0, nullptr);

        if (_HasTooManyInstances(_usdPI, protoIndices.size())) {
            return emptyVector;
        }

        // We need to flip the protoIndices: [0,1,0] -> 0: [0,2], 1: [1].
        std::vector<VtIntArray> instanceIndices;
        for (size_t i = 0; i < protoIndices.size(); ++i) {
            const int protoIndex = protoIndices[i];
            // The cast catches both negative values and values >= numProtos.
            if (size_t(protoIndex) >= numProtos) {
                TF_WARN("%s -- invalid prototype index: %d. "
                        "Should be in [0, %zu)",
                        _usdPI.GetPrim().GetPath().GetText(),
                        protoIndex, numProtos);
                return emptyVector;
            }
            if (size_t(protoIndex) >= instanceIndices.size()) {
                instanceIndices.resize(protoIndex+1);
            }
            instanceIndices[protoIndex].push_back(i);
        }

        // Remove entries for fully-inactive prototypes to keep this array
        // in sync with the filtered prototypes path array.
        std::vector<bool> inactiveMask;
        if (!_ComputeFullyInactiveProtoMask(
                _usdPI, protoIndices, instanceIndices.size(), _stageGlobals,
                &inactiveMask)) {
            return emptyVector;
        }

        std::vector<HdDataSourceBaseHandle> indicesVec;
        for (size_t i = 0; i < instanceIndices.size(); ++i) {
            if (inactiveMask.empty() || !inactiveMask[i]) {
                indicesVec.push_back(
                    HdRetainedTypedSampledDataSource<VtArray<int>>::New(
                        instanceIndices[i]));
            }
        }
        return HdRetainedSmallVectorDataSource::New(
            indicesVec.size(), indicesVec.data());
    } else if (name == HdInstancerTopologySchemaTokens->mask) {
        return UsdImagingDataSourcePointInstancerMask::New(
                _sceneIndexPath, _usdPI, _stageGlobals);
    }

    return nullptr;
}

// ----------------------------------------------------------------------------

UsdImagingDataSourcePointInstancerPrim::UsdImagingDataSourcePointInstancerPrim(
        const SdfPath &sceneIndexPath,
        UsdPrim usdPrim,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
  : UsdImagingDataSourcePrim(sceneIndexPath, usdPrim, stageGlobals)
{
}

TfTokenVector
UsdImagingDataSourcePointInstancerPrim::GetNames()
{
    TfTokenVector result = UsdImagingDataSourcePrim::GetNames();
    result.push_back(HdInstancerTopologySchema::GetSchemaToken());
    result.push_back(HdPrimvarsSchema::GetSchemaToken());
    return result;
}

HdDataSourceBaseHandle
UsdImagingDataSourcePointInstancerPrim::Get(const TfToken &name)
{
    if (name == HdInstancerTopologySchema::GetSchemaToken()) {
        return UsdImagingDataSourcePointInstancerTopology::New(
                _GetSceneIndexPath(),
                UsdGeomPointInstancer(_GetUsdPrim()),
                _GetStageGlobals());
    } else if (name == HdPrimvarsSchema::GetSchemaToken()) {
        // Note that we are not yet handling velocities, accelerations
        // and angularVelocities.
        return
            HdOverlayContainerDataSource::New(
                HdMapContainerDataSource::New(
                    _GetPrimvarDataSource,
                    HdContainerDataSource::Cast(
                        UsdImagingDataSourcePrim::Get(name))),
                UsdImagingDataSourceCustomPrimvars::New(
                    _GetSceneIndexPath(),
                    _GetUsdPrim(),
                    _GetCustomPrimvarMappings(_GetUsdPrim()),
                    _GetStageGlobals()));
    } else {
        return UsdImagingDataSourcePrim::Get(name);
    }
}

HdDataSourceLocatorSet
UsdImagingDataSourcePointInstancerPrim::Invalidate(
    UsdPrim const &prim,
    const TfToken &subprim,
    const TfTokenVector &properties,
    const UsdImagingPropertyInvalidationType invalidationType)
{
    HdDataSourceLocatorSet locators =
        UsdImagingDataSourcePrim::Invalidate(
            prim, subprim, properties, invalidationType);

    if (subprim.IsEmpty()) {
        for (const TfToken &propertyName : properties) {

            if (propertyName == UsdGeomTokens->prototypes) {
                locators.insert(
                    HdInstancerTopologySchema::GetDefaultLocator());
            }
            if (propertyName == UsdGeomTokens->protoIndices) {
                static const HdDataSourceLocator locator =
                    HdInstancerTopologySchema::GetDefaultLocator()
                    .Append(HdInstancerTopologySchemaTokens->instanceIndices);
                locators.insert(locator);
            }
            // inactiveIds are metadata - changing those will cause a resync
            // of the prim, that is prim remove and add to the stage scene index.
            // So we do not need to deal with them here.
            if (propertyName == UsdGeomTokens->invisibleIds) {
                static const HdDataSourceLocator locator =
                    HdInstancerTopologySchema::GetDefaultLocator()
                    .Append(HdInstancerTopologySchemaTokens->mask);
                locators.insert(locator);
            }
            // Need to invalidate both orientations tokens. One will be
            // invalidated via the call to Invalidate() for custom primvars
            // and the other is explicitly invalidated here.
            if (propertyName == UsdGeomTokens->orientations ||
                propertyName == UsdGeomTokens->orientationsf) {
                locators.insert(HdPrimvarsSchema::GetDefaultLocator().Append(
                    HdInstancerTokens->instanceRotations));
            }
        }

        locators.insert(
            UsdImagingDataSourceCustomPrimvars::Invalidate(
                properties, _GetCustomPrimvarMappings(prim)));
    }

    

    return locators;
}

PXR_NAMESPACE_CLOSE_SCOPE
