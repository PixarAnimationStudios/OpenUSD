//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.

#include "pxr/imaging/hd/version.h"
#include "pxr/imaging/hd/sceneIndexPluginRegistry.h"
#include "hdPrman/backPlateSceneIndexPlugin.h"
#include "hdPrman/tokens.h"

// There was no hdsi/version.h before this HD_API_VERSION.
#if HD_API_VERSION >= 58
#if HDSI_API_VERSION >= 23
#define HDPRMAN_USE_BACK_PLATE_SCENE_INDEX
#endif
#endif // #if HD_API_VERSION >= 58

#ifdef HDPRMAN_USE_BACK_PLATE_SCENE_INDEX
#include "pxr/usdImaging/usdImaging/tokens.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/materialSchema.h"
#include "pxr/imaging/hd/materialNetworkSchema.h"
#include "pxr/imaging/hd/materialNodeSchema.h"
#include "pxr/imaging/hd/materialNodeParameterSchema.h"
#include "pxr/imaging/hd/materialConnectionSchema.h"
#include "pxr/imaging/hd/materialBindingsSchema.h"
#include "pxr/imaging/hd/materialBindingSchema.h"
#include "pxr/imaging/hd/meshSchema.h"
#include "pxr/imaging/hd/meshTopologySchema.h"
#include "pxr/imaging/hd/primvarsSchema.h"
#include "pxr/imaging/hd/primvarSchema.h"
#include "pxr/imaging/hd/schemaTypeDefs.h"
#include "pxr/imaging/hd/xformSchema.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/imaging/hdsi/backPlateSceneIndex.h"
#include "pxr/imaging/pxOsd/tokens.h"
#include <array>
#endif // HDPRMAN_USE_BACK_PLATE_SCENE_INDEX

PXR_NAMESPACE_OPEN_SCOPE

#ifdef HDPRMAN_USE_BACK_PLATE_SCENE_INDEX
static constexpr int _flatPlateSubdivs = 1;
TF_DEFINE_PRIVATE_TOKENS(_backPlatePrimsTokens,
    (mesh)
    (material)
);

TF_DEFINE_PRIVATE_TOKENS(_materialNodeNamesTokens,
    (UsdPrimvarReader_float2)
    (UsdUVTexture)
    (DepthTexture)
    (PxrConstant)
    (BackPlateAlpha)
);

TF_DEFINE_PRIVATE_TOKENS(_materialNodeParamsTokens,
    (rgb)
    (ri)
    (clamp)
    (file)
    (st)
    (wrapS)
    (wrapT)
    (implementationSource)
    (emitColor)
    (varname)
    (result)
);
#endif // HDPRMAN_USE_BACK_PLATE_SCENE_INDEX

TF_REGISTRY_FUNCTION(TfType)
{
    HdSceneIndexPluginRegistry::Define<HdPrman_BackPlateSceneIndexPlugin>();
}

TF_REGISTRY_FUNCTION(HdSceneIndexPlugin)
{
    const HdSceneIndexPluginRegistry::InsertionPhase insertionPhase = 2;

    for (const auto& pluginDisplayName : HdPrman_GetPluginDisplayNames()) {
        HdSceneIndexPluginRegistry::GetInstance().RegisterSceneIndexForRenderer(
            pluginDisplayName, HdPrmanPluginTokens->backPlate, nullptr,
            insertionPhase, HdSceneIndexPluginRegistry::InsertionOrderAtStart);
    }
}

HdPrman_BackPlateSceneIndexPlugin::HdPrman_BackPlateSceneIndexPlugin() = 
    default;

#ifdef HDPRMAN_USE_BACK_PLATE_SCENE_INDEX
namespace {

// TODO: Add support for opacity, color grading, and displacement.
class HdPrman_BackPlateSceneIndex : public HdsiBackPlateSceneIndex
{
public:
    static HdsiBackPlateSceneIndexRefPtr
    New(const HdSceneIndexBaseRefPtr &inputSceneIndex)
    {
        return TfCreateRefPtr(
            new HdPrman_BackPlateSceneIndex(inputSceneIndex));
    }

    using HdsiBackPlateSceneIndex::_GetBackPlateSchema;
    using HdsiBackPlateSceneIndex::_GetDefaultTypedValue;
    using HdsiBackPlateSceneIndex::_ComputeEffectiveDimensions;
    using HdsiBackPlateSceneIndex::_ComputeLocalXform;
    using _AssetPathDataSource = HdsiBackPlateSceneIndex::_AssetPathDataSource;

protected:
    HdPrman_BackPlateSceneIndex(
        const HdSceneIndexBaseRefPtr &inputSceneIndex)
        : HdsiBackPlateSceneIndex(inputSceneIndex) {}

    HdContainerDataSourceHandle
    _BuildMaterialDataSource(
        const TfToken &instanceName,
        const HdContainerDataSourceHandle &primDS) const override;

    HdContainerDataSourceHandle
    _BuildMeshPrimDataSource(
        const SdfPath &platePath,
        const TfToken &instanceName,
        const HdContainerDataSourceHandle &primDS) const override;
};

/////////////////////////// DataSource Builders ///////////////////////////////
class _PointsValueDataSource : public HdVec3fArrayDataSource
{
public:
    HD_DECLARE_DATASOURCE(_PointsValueDataSource);

    VtValue GetValue(Time t) override {
        return VtValue(GetTypedValue(t));
    }

    VtVec3fArray GetTypedValue(Time t) override {
        GfVec2f dims = 
            HdPrman_BackPlateSceneIndex::_ComputeEffectiveDimensions( 
                _instanceName, _primDS, t);
        float width = dims[0];
        float length = dims[1];
        const int N = _flatPlateSubdivs; 
        const int dim  = N + 1;
        VtVec3fArray pts(dim*dim);
        for (int r = 0; r < dim; ++r) {
            for (int i = 0; i < dim; ++i) {
                const float u = float(i) / N;
                const float v = float(r) / N;
                pts[r*dim + i] = 
                    GfVec3f((u - 0.5f) * width, (v - 0.5f) * length, 0.0f);
            }
        }
        return pts;
    }

    bool GetContributingSampleTimesForInterval(
        Time startTime, Time endTime,
        std::vector<Time> *outSampleTimes) override
    {
        HdCameraSchema cam = HdCameraSchema::GetFromParent(_primDS);
        HdBackPlateSchema backPlate = 
            HdPrman_BackPlateSceneIndex::_GetBackPlateSchema(_instanceName, 
                                                                _primDS);
        HdSampledDataSourceHandle sources[] = {
            cam.GetHorizontalAperture(),
            cam.GetVerticalAperture(),
            cam.GetFocalLength(),
            cam.GetFocusDistance(),
            cam.GetProjection(),
            backPlate.GetScaleTweak()
        };
        return HdGetMergedContributingSampleTimesForInterval(
            TfArraySize(sources),
            sources, 
            startTime, 
            endTime, 
            outSampleTimes);
    }
private:
    _PointsValueDataSource(TfToken const &instanceName,
                        HdContainerDataSourceHandle const &primDS)
    : _instanceName(instanceName)
    , _primDS(primDS) {}

    TfToken const _instanceName;
    HdContainerDataSourceHandle const _primDS;
}; 

class _XformMatrixDataSource : public HdMatrixDataSource
{
public:
    HD_DECLARE_DATASOURCE(_XformMatrixDataSource);

    VtValue GetValue(Time t) override {
        return VtValue(GetTypedValue(t));
    }

    GfMatrix4d GetTypedValue(Time shutterOffset) override {
        HdXformSchema camXform = HdXformSchema::GetFromParent(
            _primDS);

        const GfMatrix4d local = 
            HdPrman_BackPlateSceneIndex::_ComputeLocalXform(
                _primDS, _instanceName, shutterOffset);
        GfMatrix4d camXformMatrix(1.0);

        if (camXform) {
            HdPrman_BackPlateSceneIndex::_GetDefaultTypedValue(
                camXform.GetMatrix(), shutterOffset, &camXformMatrix);
        }
        return local * camXformMatrix;
    }

    bool GetContributingSampleTimesForInterval(
            Time startTime, Time endTime,
            std::vector<Time> *outSampleTimes) override
    {
        HdCameraSchema cam = 
            HdCameraSchema::GetFromParent(_primDS);
        HdXformSchema camXform = 
            HdXformSchema::GetFromParent(_primDS);
        HdBackPlateSchema backPlate = 
            HdPrman_BackPlateSceneIndex::_GetBackPlateSchema(_instanceName, 
                                                                _primDS);
        HdSampledDataSourceHandle sources[] = {
            cam.GetFocusDistance(),
            backPlate.GetTranslateTweak(),
            backPlate.GetRotateXYZTweak(),
            camXform.GetMatrix()
        };
        return HdGetMergedContributingSampleTimesForInterval(
            TfArraySize(sources), 
            sources, 
            startTime, 
            endTime, 
            outSampleTimes);
    }           

private:
    _XformMatrixDataSource(TfToken const &instanceName,
                            HdContainerDataSourceHandle const &primDS)
    : _instanceName(instanceName)
    , _primDS(primDS) {}

    TfToken const _instanceName;
    HdContainerDataSourceHandle const _primDS;
};

static HdContainerDataSourceHandle
_BuildMeshTopologyDataSource() 
{
    VtIntArray numVerts;
    VtIntArray verts;
    const int N = _flatPlateSubdivs;
    const int dim = N+1;
    numVerts = VtIntArray(N*N, 4);
    verts.reserve(N * N * 4);
    for (int r = 0; r < N; ++r) {
        for (int i = 0; i < N; ++i) {
            const int botL = r*dim + i;
            const int botR = r*dim + i + 1;
            const int topL = (r+1)*dim + i;
            const int topR = (r+1)*dim + i + 1;
            verts.insert(verts.end(), {topR, topL, botL, botR});
        }
    }

    HdContainerDataSourceHandle topologyDs =
        HdMeshTopologySchema::Builder()
            .SetFaceVertexCounts(
                HdRetainedTypedSampledDataSource<VtIntArray>::New(numVerts))
            .SetFaceVertexIndices(
                HdRetainedTypedSampledDataSource<VtIntArray>::New(verts))
            .SetOrientation(
                HdRetainedTypedSampledDataSource<TfToken>::New(
                    HdMeshTopologySchemaTokens->rightHanded))
            .Build();
    return topologyDs;
}

class _PrimvarsDataSource : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_PrimvarsDataSource);

    TfTokenVector GetNames() override {
        static const TfTokenVector result
            {HdPrimvarsSchemaTokens->points, 
            _materialNodeParamsTokens->st};
        return result;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override {
        if (name == HdPrimvarsSchemaTokens->points) {
            HdContainerDataSourceHandle pointsPrimvarDs =
            HdPrimvarSchema::Builder()
                .SetPrimvarValue(
                    _PointsValueDataSource::New(_instanceName, _primDS))
                .SetInterpolation(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        HdPrimvarSchemaTokens->vertex))
                .SetRole(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        HdPrimvarSchemaTokens->point))
                .Build();
            return pointsPrimvarDs;
        }
        if (name == _materialNodeParamsTokens->st) {
            const int N = _flatPlateSubdivs;
            const int dim = N+1;
            VtVec2fArray st(dim*dim);
            for (int r = 0; r < dim; ++r) {
                for (int i = 0; i < dim; ++i) {
                    st[r*dim + i] = GfVec2f(float(i)/N, float(r)/N);
                }
            }

            const HdContainerDataSourceHandle stPrimvarDs =
                HdPrimvarSchema::Builder()
                .SetPrimvarValue(
                    HdRetainedTypedSampledDataSource<VtVec2fArray>::New(
                        st))
                .SetInterpolation(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        HdPrimvarSchemaTokens->vertex))
                .SetRole(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        TfToken()))
                .Build();
            return stPrimvarDs;
        }
        return nullptr;
    }

private:
    _PrimvarsDataSource(TfToken const & instanceName,
        HdContainerDataSourceHandle const &primDS)
    : _instanceName(instanceName)
    , _primDS(primDS){}
    
    TfToken const _instanceName;
    HdContainerDataSourceHandle const _primDS;
};

static HdDataSourceBaseHandle
_BuildXformDataSource(
    const TfToken &instanceName,
    const HdContainerDataSourceHandle &primDS) {

    HdDataSourceBaseHandle xformDs = HdXformSchema::Builder()
        .SetMatrix(
            _XformMatrixDataSource::New(instanceName, primDS))
        .SetResetXformStack(
            HdRetainedTypedSampledDataSource<bool>::New(false))
        .Build();
    return xformDs;
}

static HdContainerDataSourceHandle
_BuildMaterialBindingsDataSource(const SdfPath &platePath)
{
    SdfPath materialPath =
        platePath.AppendChild(_backPlatePrimsTokens->material);
    HdDataSourceBaseHandle materialBindingDs = 
                HdMaterialBindingSchema::Builder()
                    .SetPath(HdRetainedTypedSampledDataSource<SdfPath>::New(
                        materialPath))
                    .Build();
    return HdRetainedContainerDataSource::New(
            HdMaterialBindingsSchemaTokens->allPurpose,
            materialBindingDs);
}

static HdContainerDataSourceHandle
_BuildMeshDataSource()
{
    return HdRetainedContainerDataSource::New( 
        HdMeshSchemaTokens->topology,
            _BuildMeshTopologyDataSource(),
        HdMeshSchemaTokens->subdivisionScheme,
            HdRetainedTypedSampledDataSource<TfToken>::New(
                PxOsdOpenSubdivTokens->catmullClark),
        HdMeshSchemaTokens->doubleSided,
            HdRetainedTypedSampledDataSource<bool>::New(false));
}

static HdContainerDataSourceHandle
_BuildMaterialNetworkDataSource (
    TfToken const &appliedInstanceName,
    HdContainerDataSourceHandle const &primDS)
{
    // USD Primvar Reader Params
    static const HdDataSourceBaseHandle usdPrimvarReaderParams = {
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdRetainedTypedSampledDataSource<VtValue>::New(
                VtValue(_materialNodeParamsTokens->st)))
            .Build()};

    // USD Primvar Reader Node
    const HdDataSourceBaseHandle usdPrimvarReaderNode
        = HdMaterialNodeSchema::Builder()
            .SetParameters(
                HdRetainedContainerDataSource::New(
                    _materialNodeParamsTokens->varname,
                    usdPrimvarReaderParams))
            .SetNodeIdentifier(
                HdRetainedTypedSampledDataSource<TfToken>::New(
                    _materialNodeNamesTokens->UsdPrimvarReader_float2))
            .Build();

    /// Usd UVTextureNode Params
    static const TfToken texParamNames[] = { 
        _materialNodeParamsTokens->file, 
        _materialNodeParamsTokens->st, 
        _materialNodeParamsTokens->wrapS, 
        _materialNodeParamsTokens->wrapT };
    HdAssetPathDataSource::Handle assetPathDs = 
        HdPrman_BackPlateSceneIndex::_AssetPathDataSource::New(
            appliedInstanceName,
            HdsiBackPlateSceneIndexTokens->image,
            primDS);
    HdDataSourceBaseHandle texParams[] = {
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(assetPathDs)
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdRetainedTypedSampledDataSource<TfToken>::New(
                _materialNodeParamsTokens->st))
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdRetainedTypedSampledDataSource<TfToken>::New(
                _materialNodeParamsTokens->clamp))
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdRetainedTypedSampledDataSource<TfToken>::New(
                _materialNodeParamsTokens->clamp))
            .Build()};

    // Usd UVTextureNode Connections
    static const TfToken texConnectionNames[] = 
        {_materialNodeParamsTokens->st};
    HdDataSourceBaseHandle texConnections[] = {
        HdRetainedSmallVectorDataSource::New(
            1,
            std::array<HdDataSourceBaseHandle, 1>{
                HdMaterialConnectionSchema::Builder()
                    .SetUpstreamNodePath(
                        HdRetainedTypedSampledDataSource<TfToken>::New(
                            _materialNodeNamesTokens->UsdPrimvarReader_float2))
                    .SetUpstreamNodeOutputName(
                        HdRetainedTypedSampledDataSource<TfToken>::New(
                            _materialNodeParamsTokens->result))
                    .Build()
            }.data())
    };
    // UsdUVTextureNode 
    HdDataSourceBaseHandle textureNode =
        HdMaterialNodeSchema::Builder()
        .SetNodeIdentifier(
            HdRetainedTypedSampledDataSource<TfToken>::New(
                _materialNodeNamesTokens->UsdUVTexture))
        .SetInputConnections(
            HdRetainedContainerDataSource::New(
                1, texConnectionNames, texConnections))
        .SetParameters(
            HdRetainedContainerDataSource::New(4, texParamNames, texParams))
        .Build();
    const HdDataSourceBaseHandle surfaceConnection = {
        HdRetainedSmallVectorDataSource::New(
            1,
            std::array<HdDataSourceBaseHandle, 1> {
                HdMaterialConnectionSchema::Builder()
                    .SetUpstreamNodePath(
                        HdRetainedTypedSampledDataSource<TfToken>::New(
                            _materialNodeNamesTokens->UsdUVTexture))
                    .SetUpstreamNodeOutputName(
                        HdRetainedTypedSampledDataSource<TfToken>::New(
                            _materialNodeParamsTokens->rgb))
                    .Build()}.data())};
    static const TfToken pxrConstantConnectionNames[] = {
        _materialNodeParamsTokens->emitColor,
    };

    static const HdDataSourceBaseHandle pxrConstantConnections[] = {
        surfaceConnection,
    };

    const int connNum = 1;

    const HdDataSourceBaseHandle pxrConstantNode = 
    HdMaterialNodeSchema::Builder()
        .SetInputConnections(HdRetainedContainerDataSource::New(
            connNum, pxrConstantConnectionNames, pxrConstantConnections))
        .SetNodeIdentifier(HdRetainedTypedSampledDataSource<TfToken>::New(
            _materialNodeNamesTokens->PxrConstant))
    
        .Build(); 

    // USD Unlit Surface Nodes
    const HdContainerDataSourceHandle nodesDs
        = HdRetainedContainerDataSource::New(
            _materialNodeNamesTokens->UsdPrimvarReader_float2, 
                usdPrimvarReaderNode,
            _materialNodeNamesTokens->PxrConstant, pxrConstantNode,
            _materialNodeNamesTokens->UsdUVTexture, textureNode);

    // USD Unlit Surface Terminals
    static const HdContainerDataSourceHandle terminalsDs
        = HdRetainedContainerDataSource::New(
            HdMaterialTerminalTokens->surface,
            HdMaterialConnectionSchema::Builder()
                .SetUpstreamNodePath(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        _materialNodeNamesTokens->PxrConstant))
                .SetUpstreamNodeOutputName(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        HdMaterialTerminalTokens->surface))
                .Build()
    );

    // PxrConstant Material Network
    const HdDataSourceBaseHandle materialNetworkDs
        = HdMaterialNetworkSchema::Builder()
            .SetNodes(nodesDs)
            .SetTerminals(terminalsDs)
            .Build();

    // PxrConstant Material
    const HdContainerDataSourceHandle materialDs
        = HdMaterialSchema::BuildRetained(
            1,
            &_materialNodeParamsTokens->ri,
            &materialNetworkDs
    );
    return materialDs;
}

class _MaterialDataSource : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_MaterialDataSource);

    TfTokenVector GetNames() override {
        static const TfTokenVector result = {
            HdMaterialSchemaTokens->material
        };
        return result;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override {
        if (name == HdMaterialSchemaTokens->material) {
            return _BuildMaterialNetworkDataSource(_instanceName,
                                                    _primDS);
        }
        return nullptr;
    }

private:
    _MaterialDataSource(
        TfToken const & instanceName,
        HdContainerDataSourceHandle const &primDS)
    : _instanceName(instanceName),
    _primDS(primDS)
    {}
    TfToken const _instanceName;
    HdContainerDataSourceHandle const _primDS;
};

////////////////////////////// HdPrman Overrides ////////////////////////////////
HdContainerDataSourceHandle
HdPrman_BackPlateSceneIndex::_BuildMaterialDataSource(
    const TfToken &instanceName,
    const HdContainerDataSourceHandle &primDS) const
{
    return _MaterialDataSource::New(instanceName, primDS);
}

HdContainerDataSourceHandle
HdPrman_BackPlateSceneIndex::_BuildMeshPrimDataSource(
    const SdfPath &platePath,
    const TfToken &instanceName,
    const HdContainerDataSourceHandle &primDS) const 
{
    return
        HdRetainedContainerDataSource::New(
            HdMeshSchemaTokens->mesh,
                _BuildMeshDataSource(),
            HdPrimvarsSchemaTokens->primvars,
                _PrimvarsDataSource::New(instanceName, primDS),
            HdXformSchemaTokens->xform,
                _BuildXformDataSource(instanceName, primDS),
            HdMaterialBindingsSchema::GetSchemaToken(),
                _BuildMaterialBindingsDataSource(platePath));
}

} // end anonymous namespace
#endif // HDPRMAN_USE_BACK_PLATE_SCENE_INDEX


HdSceneIndexBaseRefPtr
HdPrman_BackPlateSceneIndexPlugin::_AppendSceneIndex(
    const HdSceneIndexBaseRefPtr& inputScene,
    const HdContainerDataSourceHandle& inputArgs)
{
#ifdef HDPRMAN_USE_BACK_PLATE_SCENE_INDEX
    return HdPrman_BackPlateSceneIndex::New(inputScene);
#else
    return inputScene;
#endif
}

PXR_NAMESPACE_CLOSE_SCOPE

