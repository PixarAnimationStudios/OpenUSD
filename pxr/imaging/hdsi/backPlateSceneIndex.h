//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_IMAGING_HDSI_BACK_PLATE_SCENE_INDEX_H
#define PXR_IMAGING_HDSI_BACK_PLATE_SCENE_INDEX_H
 
#include "pxr/imaging/hdsi/api.h"
#include "pxr/imaging/hd/sceneIndex.h"
#include "pxr/imaging/hd/backPlateSchema.h"
#include "pxr/imaging/hd/cameraSchema.h"
#include "pxr/imaging/hd/filteringSceneIndex.h"
#include "pxr/base/tf/staticTokens.h"
#include "pxr/imaging/hd/dataSource.h"
#include "pxr/imaging/hd/dataSourceTypeDefs.h"

#include "pxr/base/gf/vec3f.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/vt/value.h"
#include "pxr/usd/sdf/assetPath.h"

#include <unordered_set>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

#define HDSI_BACK_PLATE_SCENE_INDEX_TOKENS \
    (image)                                \
    (alphaImage)                           \
    (depthImage)                           \
    (power)                                \
    (slope)                                \
    (offset)                               \
    (depthMinOffset)                       \
    (depthNormalizingFactor)               \
    (depthCameraSpaceOffset)

TF_DECLARE_PUBLIC_TOKENS(HdsiBackPlateSceneIndexTokens, HDSI_API,
    HDSI_BACK_PLATE_SCENE_INDEX_TOKENS);

TF_DECLARE_WEAK_AND_REF_PTRS(HdsiBackPlateSceneIndex);

/// \class HdsiBackPlateSceneIndex
///
/// The back plate scene index converts back plate prims into mesh and material
/// prims that align with the specifications outlined in:
/// https://github.com/PixarAnimationStudios/OpenUSD-proposals/tree/main/proposals/back-plates
/// 
class HdsiBackPlateSceneIndex :
    public HdSingleInputFilteringSceneIndexBase
{
public:
    HDSI_API
    HdSceneIndexPrim GetPrim(const SdfPath &primPath) const override final;
 
    HDSI_API
    SdfPathVector GetChildPrimPaths(const SdfPath &primPath) const override final;
 
protected:
    HDSI_API
    virtual HdContainerDataSourceHandle
    _BuildMeshPrimDataSource(
        const SdfPath &platePath,
        const TfToken &instanceName,
        const HdContainerDataSourceHandle &primDataSource) const = 0;

    HDSI_API
    virtual HdContainerDataSourceHandle
    _BuildMaterialDataSource(
        const TfToken &instanceName,
        const HdContainerDataSourceHandle &primDataSource) const = 0;
    
    HDSI_API
    virtual HdDataSourceLocatorSet
    _GetAdditionalDirtyLocators() const;
    
    HDSI_API
    void _PrimsAdded(
        const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::AddedPrimEntries &entries) override final;
 
    HDSI_API
    void _PrimsRemoved(
        const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::RemovedPrimEntries &entries) override final;
 
    HDSI_API
    void _PrimsDirtied(
        const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::DirtiedPrimEntries &entries) override final;

    static HdBackPlateSchema 
    _GetBackPlateSchema(TfToken const &instanceName, 
                        HdContainerDataSourceHandle const &primDataSource)
    {
        HdCameraSchema cam = HdCameraSchema::GetFromParent(primDataSource);
        HdBackPlateSchema backplate = cam.GetBackPlate().Get(instanceName);
        return backplate;
    }

    template <typename DataSourceHandle, typename T>
    static bool
    _GetDefaultTypedValue(const DataSourceHandle &dataSource, 
                        HdSampledDataSource::Time const shutterOffset,
                        T* result)
    {
        if (!dataSource || !result) {
            return false;
        }
        *result = dataSource->GetTypedValue(shutterOffset);
        return true;
    }

    HDSI_API
    static GfVec2f
    _ComputeEffectiveDimensions(
        TfToken const &instanceName,
        HdContainerDataSourceHandle const &primDataSource,
        HdSampledDataSource::Time const shutterOffset) ;

    HDSI_API
    static GfMatrix4d 
    _ComputeLocalXform(HdContainerDataSourceHandle const &primDataSource,
        TfToken const &instanceName,
        HdSampledDataSource::Time const shutterOffset);
 
    HDSI_API
    HdsiBackPlateSceneIndex(
        const HdSceneIndexBaseRefPtr &inputSceneIndex);

    
    class _VisibilityDataSource : public HdBoolDataSource 
    {
    public:
        HD_DECLARE_DATASOURCE(_VisibilityDataSource);

        VtValue GetValue(Time t) override {
            return VtValue(GetTypedValue(t));
        }

        bool GetTypedValue(Time shutterOffset) override {
            HdBackPlateSchema backPlate = 
                _GetBackPlateSchema(_instanceName, _primDS);
            TfToken result = HdBackPlateSchemaTokens->all;

            if (_GetDefaultTypedValue(
                backPlate.GetPlateVisibility(), shutterOffset, &result)){
                return result != HdBackPlateSchemaTokens->mute;
                }
            return true;
        }

        bool GetContributingSampleTimesForInterval(
                Time startTime, Time endTime,
                std::vector<Time> *outSampleTimes) override
        {
            HdBackPlateSchema backPlate = 
                _GetBackPlateSchema(_instanceName, _primDS);
            HdSampledDataSourceHandle source = backPlate.GetPlateVisibility();
            if (!source) {
                return false;
            }
            return source->GetContributingSampleTimesForInterval(
                startTime, endTime, outSampleTimes);
        }

    private:
        _VisibilityDataSource(TfToken const &instanceName,
                            HdContainerDataSourceHandle const &primDS)
        : _instanceName(instanceName)
        , _primDS(primDS){}

        TfToken const _instanceName;
        HdContainerDataSourceHandle const _primDS;
    };

    class _AssetPathDataSource : public HdAssetPathDataSource
    {
    public:
        HD_DECLARE_DATASOURCE(_AssetPathDataSource);

        VtValue GetValue(Time t) override {
            return VtValue(GetTypedValue(t));
        }

        SdfAssetPath GetTypedValue(Time shutterOffset) override {
            HdBackPlateSchema backPlate = 
                _GetBackPlateSchema(_instanceName, _primDS);
            SdfAssetPath assetPath;
            if (!_GetDefaultTypedValue(
                    _GetAssetType(backPlate), shutterOffset, &assetPath)){
                return SdfAssetPath();
            };
            return assetPath;
        }

        bool GetContributingSampleTimesForInterval(
                Time startTime, Time endTime,
                std::vector<Time> *outSampleTimes) override
        {
            HdBackPlateSchema backPlate = 
                _GetBackPlateSchema(_instanceName, _primDS);
            HdSampledDataSourceHandle source = _GetAssetType(backPlate);
            if (!source) {
                return false;
            }
            return source->GetContributingSampleTimesForInterval(
                startTime, endTime, outSampleTimes);
        }

    private:
        _AssetPathDataSource(TfToken const &instanceName,
                            TfToken const & assetType,
                            HdContainerDataSourceHandle const &primDS)
        : _instanceName(instanceName)
        , _assetType(assetType)
        , _primDS(primDS){}

        HdAssetPathDataSourceHandle 
        _GetAssetType(HdBackPlateSchema const &backPlate) const {
            if (_assetType == HdsiBackPlateSceneIndexTokens->image) {
                return backPlate.GetImage();
            }
            if (_assetType == HdsiBackPlateSceneIndexTokens->depthImage) {
                return backPlate.GetDepthImage();
            }
            if (_assetType == HdsiBackPlateSceneIndexTokens->alphaImage) {
                return backPlate.GetAlphaImage();
            }
            return nullptr;
        }

        TfToken const _instanceName;
        TfToken const _assetType;
        HdContainerDataSourceHandle const _primDS;
    };

    class _DepthVarDataSource : public HdFloatDataSource 
    {
    public:
        HD_DECLARE_DATASOURCE(_DepthVarDataSource);

        VtValue GetValue(Time t) override {
            return VtValue(GetTypedValue(t));
        }

        float GetTypedValue(Time shutterOffset) override {
            HdBackPlateSchema backPlate = 
                _GetBackPlateSchema(_instanceName, _primDS);
            float result(0.0);
            // if _type is depthNormalizingFactor we change the default to 1.0.
            if (_type == 
                HdsiBackPlateSceneIndexTokens->depthNormalizingFactor) {
                result = 1.0;
            }

            _GetDefaultTypedValue(
                 _GetVarType(backPlate), shutterOffset, &result);
            return result;
        }

        bool GetContributingSampleTimesForInterval(
                Time startTime, Time endTime,
                std::vector<Time> *outSampleTimes) override
        {
            HdBackPlateSchema backPlate = 
                _GetBackPlateSchema(_instanceName, _primDS);
            HdSampledDataSourceHandle source = _GetVarType(backPlate);
            if (!source) {
                return false;
            }
            return source->GetContributingSampleTimesForInterval(
                startTime, endTime, outSampleTimes);
        }

    private:
        _DepthVarDataSource(TfToken const &instanceName,
                            TfToken const & type,
                            HdContainerDataSourceHandle const &primDS)
        : _instanceName(instanceName)
        , _type(type)
        , _primDS(primDS){}

        HdFloatDataSourceHandle 
        _GetVarType(HdBackPlateSchema const &backPlate) const {
            if (_type == HdsiBackPlateSceneIndexTokens->depthMinOffset) {
                return backPlate.GetDepthMinOffset();
            }
            if (_type == 
                    HdsiBackPlateSceneIndexTokens->depthNormalizingFactor) {
                return backPlate.GetDepthNormalizingFactor();
            }
            if (_type == 
                    HdsiBackPlateSceneIndexTokens->depthCameraSpaceOffset) {
                return backPlate.GetDepthCameraSpaceOffset();
            }
            return nullptr;
        }

        TfToken const _instanceName;
        TfToken const _type;
        HdContainerDataSourceHandle const _primDS;
    };

    class _ColorGradingDataSource : public HdVec3fDataSource 
    {
    public:
        HD_DECLARE_DATASOURCE(_ColorGradingDataSource);

        VtValue GetValue(Time t) override {
            return VtValue(GetTypedValue(t));
        }

        GfVec3f GetTypedValue(Time shutterOffset) override {
            HdBackPlateSchema backPlate = 
                _GetBackPlateSchema(_instanceName, _primDS);
            GfVec3f result(0.0);
            // if _type is offset we leave the default as (0, 0, 0).
            if (_type == HdsiBackPlateSceneIndexTokens->slope || 
                _type == HdsiBackPlateSceneIndexTokens->power) {
                result = GfVec3f(1.0);
            }

            _GetDefaultTypedValue(
                _GetLumaSource(backPlate), shutterOffset, &result);
            return result;
        }

        bool GetContributingSampleTimesForInterval(
                Time startTime, Time endTime,
                std::vector<Time> *outSampleTimes) override
        {
            HdBackPlateSchema backPlate = 
                _GetBackPlateSchema(_instanceName, _primDS);
            HdSampledDataSourceHandle source = _GetLumaSource(backPlate);
            if (!source) {
                return false;
            }
            return source->GetContributingSampleTimesForInterval(
                startTime, endTime, outSampleTimes);
        }

    private:
        _ColorGradingDataSource(TfToken const &instanceName,
                                TfToken const & type,
                                HdContainerDataSourceHandle const &primDS)
        : _instanceName(instanceName)
        , _type(type)
        , _primDS(primDS){}

        HdVec3fDataSourceHandle 
        _GetLumaSource(HdBackPlateSchema const &backPlate) const {
            if (_type == HdsiBackPlateSceneIndexTokens->offset) {
                return backPlate.GetLumaOffset();
            }
            if (_type == HdsiBackPlateSceneIndexTokens->slope) {
                return backPlate.GetLumaSlope();
            }
            if (_type == HdsiBackPlateSceneIndexTokens->power) {
                return backPlate.GetLumaPower();
            }
            return nullptr;
        }

        TfToken const _instanceName;
        TfToken const _type;
        HdContainerDataSourceHandle const _primDS;
    };

private:
    void
    _RemoveBackPlateChildren(
        const SdfPath &primPath,
        SdfPathSet * const removedBackPlatePrims);
    void
    _AddBackPlateChildren(
        const SdfPath &primPath,
        SdfPathSet * const addedBackPlatePrims);
    void
    _DirtyBackPlateChildren(
        const SdfPath &primPath,
        HdSceneIndexObserver::DirtiedPrimEntries * const 
            dirtiedBackPlatePrims);

    HdSceneIndexPrim
    _GetMeshOrMaterialSiPrim(
        const SdfPath &plateInstancePath,
        const TfToken &plateChildType) const;
    
    bool
    _IsBackPlateInMap(
        const SdfPath &platePath) const;

    bool
    _HasTrackedBackPlates() const;
    
    bool
    _IsTrackedCamera(const SdfPath &primPath) const;

    void
    _RemoveTrackedCameras(const SdfPath &primPath);

    using _BackPlates = std::unordered_set<TfToken,TfToken::HashFunctor>;
    using _CameraToBackPlatesMap = std::map<SdfPath, _BackPlates>;

    // Maps the camera prim path to all the names of the back plate instances 
    // associated with it. 
    _CameraToBackPlatesMap _cameraToBackPlates;
    // Track all cameras
    SdfPathSet _cameraPaths;
};
 
PXR_NAMESPACE_CLOSE_SCOPE
 
#endif //PXR_IMAGING_HDSI_BACK_PLATE_SCENE_INDEX_H
