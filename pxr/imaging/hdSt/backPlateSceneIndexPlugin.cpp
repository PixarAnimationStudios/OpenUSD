// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.

#include "backPlateSceneIndexPlugin.h"

#include "pxr/imaging/hd/sceneIndexPluginRegistry.h"
#include "pxr/imaging/hd/backPlateSchema.h"
#include "pxr/imaging/hd/cameraSchema.h"
#include "pxr/imaging/hd/legacyDisplayStyleSchema.h"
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
#include "pxr/imaging/hd/tokens.h"
#include "pxr/imaging/hd/xformSchema.h"
#include "pxr/imaging/hdsi/backPlateSceneIndex.h"
#include "pxr/imaging/hio/image.h"
#include "pxr/imaging/hio/types.h"
#include "pxr/imaging/pxOsd/tokens.h"
#include "pxr/base/plug/plugin.h"
#include "pxr/base/plug/thisPlugin.h"
PXR_NAMESPACE_OPEN_SCOPE

TF_DEFINE_PRIVATE_TOKENS(
    _tokens,
    ((sceneIndexPluginName, "HdSt_BackPlateSceneIndexPlugin"))
);

TF_DEFINE_PRIVATE_TOKENS(_materialNodeNamesTokens,
    (UsdPrimvarReader_float2)
    (UsdUVTexture)
    (AlphaTexture)
    (DepthTexture)
    (UnlitSurface)
);

TF_DEFINE_PRIVATE_TOKENS(_materialNodeParamsTokens,
    (rgb)
    (r)
    (displacement)
    (a)
    (clamp)
    (opacity)
    (file)
    (st)
    (wrapS)
    (wrapT)
    (material)
    (implementationSource)
    (backPlateColor)
    (sourceAsset)
    (varname)
    (result)
    ((glslfxSourceAsset, "glslfx:sourceAsset"))
    ((glslfxShader, "shaders/backPlateSurface.glslfx"))
);

namespace {
static const char* const _pluginDisplayName = "GL";
static constexpr int _depthPlateSubdivs = 32;
static constexpr int _flatPlateSubdivs = 1;
static constexpr int _plateRefineLevel = 3;
}

TF_REGISTRY_FUNCTION(TfType)
{
    HdSceneIndexPluginRegistry::Define<HdSt_BackPlateSceneIndexPlugin>();
}

TF_REGISTRY_FUNCTION(HdSceneIndexPlugin)
{
    const HdSceneIndexPluginRegistry::InsertionPhase insertionPhase = 0;

    HdSceneIndexPluginRegistry::GetInstance().RegisterSceneIndexForRenderer(
        _pluginDisplayName, _tokens->sceneIndexPluginName, nullptr,
        insertionPhase, HdSceneIndexPluginRegistry::InsertionOrderAtStart);
}

HdSt_BackPlateSceneIndexPlugin::HdSt_BackPlateSceneIndexPlugin() = default;

///////////////////////// HdSt BackPlateSceneIndex /////////////////////////////
namespace {
class HdSt_BackPlateSceneIndex : public HdsiBackPlateSceneIndex
{
public:
    static HdsiBackPlateSceneIndexRefPtr
    New(const HdSceneIndexBaseRefPtr &inputSceneIndex)
    {
        return TfCreateRefPtr(
            new HdSt_BackPlateSceneIndex(inputSceneIndex));
    }

    using HdsiBackPlateSceneIndex::_GetBackPlateSchema;
    using HdsiBackPlateSceneIndex::_GetDefaultTypedValue;
    using HdsiBackPlateSceneIndex::_ComputeEffectiveDimensions;
    using HdsiBackPlateSceneIndex::_ComputeLocalXform;
    using _AssetPathDataSource = HdsiBackPlateSceneIndex::_AssetPathDataSource;
    using _ColorGradingDataSource = 
        HdsiBackPlateSceneIndex::_ColorGradingDataSource;
    using _DepthVarDataSource = HdsiBackPlateSceneIndex::_DepthVarDataSource;

protected:
    HdSt_BackPlateSceneIndex(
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

    HdDataSourceLocatorSet
    _GetAdditionalDirtyLocators() const override;
};

/////////////////////////// DataSource Builders ///////////////////////////////

int _GetPlateSubdiv(bool hasDepth) 
{
    return hasDepth ? _depthPlateSubdivs : _flatPlateSubdivs; 
}

class _PointsValueDataSource : public HdVec3fArrayDataSource
{
public:
    HD_DECLARE_DATASOURCE(_PointsValueDataSource);

    VtValue GetValue(Time t) override {
        return VtValue(GetTypedValue(t));
    }

    VtVec3fArray GetTypedValue(Time t) override {
        GfVec2f dims = HdSt_BackPlateSceneIndex::_ComputeEffectiveDimensions( 
                            _instanceName, _primDS, t);
        float width = dims[0];
        float length = dims[1];
        const int N = _GetPlateSubdiv(_hasDepth); 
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
            HdSt_BackPlateSceneIndex::_GetBackPlateSchema(_instanceName, 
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
                        HdContainerDataSourceHandle const &primDS,
                        bool const hasDepth)
    : _instanceName(instanceName)
    , _primDS(primDS)
    , _hasDepth(hasDepth) {}

    TfToken const _instanceName;
    HdContainerDataSourceHandle const _primDS;
    bool const _hasDepth;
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
            HdSt_BackPlateSceneIndex::_ComputeLocalXform(
                _primDS, _instanceName, shutterOffset);
        GfMatrix4d camXformMatrix(1.0);

        if (camXform) {
            HdSt_BackPlateSceneIndex::_GetDefaultTypedValue(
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
            HdSt_BackPlateSceneIndex::_GetBackPlateSchema(_instanceName, 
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
                    _PointsValueDataSource::New(
                        _instanceName, _primDS, _hasDepth))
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
            const int N = _GetPlateSubdiv(_hasDepth); 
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
    _PrimvarsDataSource(
        TfToken const & instanceName,
        HdContainerDataSourceHandle const &primDS,
        bool const &hasDepth)
    : _instanceName(instanceName),
    _primDS(primDS),
    _hasDepth(hasDepth)
    {
    }
    TfToken const _instanceName;
    HdContainerDataSourceHandle const _primDS;
    bool const _hasDepth;
};

HdDataSourceBaseHandle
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

class _RefineLevelDataSource : public HdIntDataSource
{
public:
    HD_DECLARE_DATASOURCE(_RefineLevelDataSource);

    VtValue GetValue(Time t) override {
        return VtValue(GetTypedValue(t));
    }

    int GetTypedValue(Time shutterOffset) override {
        HdLegacyDisplayStyleSchema displayStyle = 
            HdLegacyDisplayStyleSchema::GetFromParent(_primDS);
        int refineLevel = 0;
        HdSt_BackPlateSceneIndex::_GetDefaultTypedValue(
            displayStyle.GetRefineLevel(), shutterOffset, &refineLevel);
        return refineLevel;
    }

    bool GetContributingSampleTimesForInterval(
            Time startTime, Time endTime,
            std::vector<Time> *outSampleTimes) override
    {
        HdLegacyDisplayStyleSchema displayStyle = 
            HdLegacyDisplayStyleSchema::GetFromParent(_primDS);
        if (const HdSampledDataSourceHandle &source = 
            displayStyle.GetRefineLevel()) {
            return source->GetContributingSampleTimesForInterval(
                startTime, endTime, outSampleTimes);
        }
        return false;
    }

private:
    _RefineLevelDataSource(HdContainerDataSourceHandle const &primDS)
    : _primDS(primDS) {}

    HdContainerDataSourceHandle const _primDS;
};

HdContainerDataSourceHandle
_BuildMeshTopologyDataSource(const bool hasDepth) 
{
    VtIntArray numVerts;
    VtIntArray verts;
    const int N = _GetPlateSubdiv(hasDepth);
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

HdContainerDataSourceHandle
_BuildMaterialBindingsDataSource(const SdfPath &platePath)
{
    SdfPath materialPath =
        platePath.AppendChild(_materialNodeParamsTokens->material);
    HdDataSourceBaseHandle materialBindingDs = 
                HdMaterialBindingSchema::Builder()
                    .SetPath(HdRetainedTypedSampledDataSource<SdfPath>::New(
                        materialPath))
                    .Build();
    return HdRetainedContainerDataSource::New(
            HdMaterialBindingsSchemaTokens->allPurpose,
            materialBindingDs);
}

HdContainerDataSourceHandle
_BuildMeshDataSource(const bool hasDepth)
{
    return HdRetainedContainerDataSource::New( 
        HdMeshSchemaTokens->topology,
            _BuildMeshTopologyDataSource(hasDepth),
        HdMeshSchemaTokens->subdivisionScheme,
            HdRetainedTypedSampledDataSource<TfToken>::New(
                PxOsdOpenSubdivTokens->catmullClark),
        HdMeshSchemaTokens->doubleSided,
            HdRetainedTypedSampledDataSource<bool>::New(false));
}

HdContainerDataSourceHandle
_BuildDisplayStyleDataSource(
    const HdContainerDataSourceHandle &primDS, bool hasDepth)
{
    if (hasDepth) {
        return HdLegacyDisplayStyleSchema::Builder()
            .SetRefineLevel(
                HdRetainedTypedSampledDataSource<int>::New(
                    _plateRefineLevel))
            .Build();
    }
    return HdLegacyDisplayStyleSchema::Builder()
        .SetRefineLevel(
            _RefineLevelDataSource::New(primDS))
        .Build();
}

HdRetainedSmallVectorDataSourceHandle
_BuildConnection(const TfToken outputNodeName, const TfToken upstreamNodeName) 
{
    return HdRetainedSmallVectorDataSource::New(
        1,
        std::array<HdDataSourceBaseHandle, 1>{
            HdMaterialConnectionSchema::Builder()
                .SetUpstreamNodePath(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        outputNodeName))
                .SetUpstreamNodeOutputName(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        upstreamNodeName))
                .Build()
        }.data()
    );
}

// Returns the UsdUVTexture's alpha channel or an empty token.
// The channel returned depends on the number of channels in the texture file as
// according to the UsdUVTexture documentation: 
// https://openusd.org/release/spec_usdpreviewsurface.html
TfToken
_GetAlphaOutputName(const SdfAssetPath &assetPath)
{
    std::string path = assetPath.GetResolvedPath();
    if (path.empty()) {
        path = assetPath.GetAssetPath();
    }
    if (path.empty()) {
        return TfToken();
    }

    HioImageSharedPtr const image = HioImage::OpenForReading(
        path, /*subimage=*/0, /*mip=*/0,
        HioImage::SourceColorSpace::Auto, /*suppressErrors=*/true);
    if (!image) {
        return TfToken();
    }

    const HioFormat format = image->GetFormat();
    int channelCount = HioGetComponentCount(format);

    if (channelCount == 1) {
        return _materialNodeParamsTokens->r;
    } else if (channelCount == 2 || channelCount == 4){ 
        return _materialNodeParamsTokens->a;
    }
    return TfToken();
}

HdContainerDataSourceHandle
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
    const HdDataSourceBaseHandle primvarReaderNode
        = HdMaterialNodeSchema::Builder()
            .SetParameters(
                HdRetainedContainerDataSource::New(
                    _materialNodeParamsTokens->varname,
                    usdPrimvarReaderParams))
            .SetNodeIdentifier(
                HdRetainedTypedSampledDataSource<TfToken>::New(
                    _materialNodeNamesTokens->UsdPrimvarReader_float2))
            .Build();

    /// USD UVTextureNode Params
    static const std::vector<TfToken> texParamNames = { 
        _materialNodeParamsTokens->file, 
        _materialNodeParamsTokens->st, 
        _materialNodeParamsTokens->wrapS, 
        _materialNodeParamsTokens->wrapT };
    HdAssetPathDataSource::Handle assetPathDs = 
        HdSt_BackPlateSceneIndex::_AssetPathDataSource::New(
            appliedInstanceName,
            HdsiBackPlateSceneIndexTokens->image,
            primDS);
    HdAssetPathDataSource::Handle depthAssetPathDs = 
        HdSt_BackPlateSceneIndex::_AssetPathDataSource::New(
            appliedInstanceName,
            HdsiBackPlateSceneIndexTokens->depthImage,
            primDS);
    HdAssetPathDataSource::Handle alphaAssetPathDs =
        HdSt_BackPlateSceneIndex::_AssetPathDataSource::New(
            appliedInstanceName,
            HdsiBackPlateSceneIndexTokens->alphaImage,
            primDS);
    // USD UVTextureNode Connections
    static const std::vector<TfToken> texConnectionNames =
        {_materialNodeParamsTokens->st};
    std::vector<HdDataSourceBaseHandle> texConnections = {
        _BuildConnection(_materialNodeNamesTokens->UsdPrimvarReader_float2, 
            _materialNodeParamsTokens->result)
    };
    std::vector<HdDataSourceBaseHandle> texParams = {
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
    std::vector<HdDataSourceBaseHandle> alphaTexParams = {
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(alphaAssetPathDs)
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

    // UsdUvTexture Node for AlphaImage
    const HdDataSourceBaseHandle alphaTextureNode =
        HdMaterialNodeSchema::Builder()
        .SetNodeIdentifier(
            HdRetainedTypedSampledDataSource<TfToken>::New(
                _materialNodeNamesTokens->UsdUVTexture))
        .SetInputConnections(
            HdRetainedContainerDataSource::New(texConnections.size(), 
                texConnectionNames.data(), texConnections.data()))
        .SetParameters(
            HdRetainedContainerDataSource::New(texParamNames.size(), 
                texParamNames.data(), alphaTexParams.data()))
        .Build();
    // USDUVTextureNode 
    const HdDataSourceBaseHandle textureNode =
        HdMaterialNodeSchema::Builder()
        .SetNodeIdentifier(
            HdRetainedTypedSampledDataSource<TfToken>::New(
                _materialNodeNamesTokens->UsdUVTexture))
        .SetInputConnections(
            HdRetainedContainerDataSource::New(texConnections.size(), 
                texConnectionNames.data(), texConnections.data()))
        .SetParameters(
            HdRetainedContainerDataSource::New(texParamNames.size(),
                texParamNames.data(), texParams.data()))
        .Build();
    
    TfToken alphaChannelName = 
        _GetAlphaOutputName(alphaAssetPathDs->GetTypedValue(0.0));

    static const std::vector<TfToken> depthParamNames = { 
        _materialNodeParamsTokens->file, 
        _materialNodeParamsTokens->st
    };

    std::vector<HdDataSourceBaseHandle> depthParams = {
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(depthAssetPathDs)
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdRetainedTypedSampledDataSource<TfToken>::New(
                _materialNodeParamsTokens->st))
            .Build()};
    const HdDataSourceBaseHandle depthTextureNode =
    HdMaterialNodeSchema::Builder()
        .SetNodeIdentifier(
            HdRetainedTypedSampledDataSource<TfToken>::New(
                _materialNodeNamesTokens->UsdUVTexture))
        .SetInputConnections(
            HdRetainedContainerDataSource::New(texConnections.size(),
                texConnectionNames.data(), texConnections.data()))
        .SetParameters(
            HdRetainedContainerDataSource::New(depthParams.size(),
                depthParamNames.data(), depthParams.data()))
        .Build();

    // USD Unlit Surface Connections
    static const HdDataSourceBaseHandle depthConnection = {
        _BuildConnection(
            _materialNodeNamesTokens->DepthTexture,
            _materialNodeParamsTokens->r)
    };
    static const HdDataSourceBaseHandle surfaceConnection = {
        _BuildConnection(
            _materialNodeNamesTokens->UsdUVTexture,
            _materialNodeParamsTokens->rgb)
        };
    const HdDataSourceBaseHandle opacityConnection = {
        _BuildConnection(
            _materialNodeNamesTokens->AlphaTexture,
            alphaChannelName)
    };
    static const std::vector<TfToken> usdUnlitSurfaceConnectionNames = {
        _materialNodeParamsTokens->backPlateColor,
        _materialNodeParamsTokens->displacement,
        _materialNodeParamsTokens->opacity
    };
    const std::vector<HdDataSourceBaseHandle> usdUnlitSurfaceConnections = {
        surfaceConnection, depthConnection, opacityConnection
    };
    static const std::vector<TfToken> usdUnlitSurfaceParamNames = {
        HdsiBackPlateSceneIndexTokens->offset,
        HdsiBackPlateSceneIndexTokens->slope,
        HdsiBackPlateSceneIndexTokens->power,
        HdsiBackPlateSceneIndexTokens->depthMinOffset,
        HdsiBackPlateSceneIndexTokens->depthNormalizingFactor,
        HdsiBackPlateSceneIndexTokens->depthCameraSpaceOffset,
        _materialNodeParamsTokens->opacity
    };
    const std::vector<HdDataSourceBaseHandle> usdUnlitSurfaceParams = {
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdSt_BackPlateSceneIndex::_ColorGradingDataSource::New(
                appliedInstanceName, 
                HdsiBackPlateSceneIndexTokens->offset, 
                primDS))
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdSt_BackPlateSceneIndex::_ColorGradingDataSource::New(
                appliedInstanceName, 
                HdsiBackPlateSceneIndexTokens->slope, 
                primDS))
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdSt_BackPlateSceneIndex::_ColorGradingDataSource::New(
                appliedInstanceName, 
                HdsiBackPlateSceneIndexTokens->power, 
                primDS))
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdSt_BackPlateSceneIndex::_DepthVarDataSource::New(
                appliedInstanceName, 
                HdsiBackPlateSceneIndexTokens->depthMinOffset, 
                primDS))
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdSt_BackPlateSceneIndex::_DepthVarDataSource::New(
                appliedInstanceName, 
                HdsiBackPlateSceneIndexTokens->depthNormalizingFactor, 
                primDS))
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
            .SetValue(HdSt_BackPlateSceneIndex::_DepthVarDataSource::New(
                appliedInstanceName, 
                HdsiBackPlateSceneIndexTokens->depthCameraSpaceOffset, 
                primDS))
            .Build(),
        HdMaterialNodeParameterSchema::Builder()
        .SetValue(HdRetainedTypedSampledDataSource<float>::New(1.0f))
        .Build()};

    const HdContainerDataSourceHandle nodeTypeInfoDs = 
        HdRetainedContainerDataSource::New(
            _materialNodeParamsTokens->implementationSource,
            HdRetainedTypedSampledDataSource<TfToken>::New(
                _materialNodeParamsTokens->sourceAsset),
            _materialNodeParamsTokens->glslfxSourceAsset,
                HdRetainedTypedSampledDataSource<SdfAssetPath>::New(
                    SdfAssetPath(PlugFindPluginResource(PLUG_THIS_PLUGIN, 
                        _materialNodeParamsTokens->glslfxShader))));
    
    // If imageAlpha is valid then we connect that input to the 
    // displayed opacity. If not then we default the opacity to 1 via the 
    // usdUnlitSurfaceParameters.
    bool assetHasOpacity = !alphaChannelName.IsEmpty();
    const int paramSize =  usdUnlitSurfaceParams.size();
    const int connSize = usdUnlitSurfaceConnections.size();
    const int paramNum = assetHasOpacity ? paramSize - 1 : paramSize;
    const int connNum = assetHasOpacity ? connSize : connSize-1;

    const HdDataSourceBaseHandle unlitSurfaceNode =
        HdMaterialNodeSchema::Builder()
            .SetNodeTypeInfo(nodeTypeInfoDs)
            .SetParameters(
                HdRetainedContainerDataSource::New(
                paramNum,
                usdUnlitSurfaceParamNames.data(), 
                usdUnlitSurfaceParams.data())
            )
            .SetInputConnections(HdRetainedContainerDataSource::New(
                connNum,
                usdUnlitSurfaceConnectionNames.data(), 
                usdUnlitSurfaceConnections.data()))
            .Build();
    // USD Unlit Surface Nodes
    const HdContainerDataSourceHandle nodesDs = 
        HdRetainedContainerDataSource::New(
            _materialNodeNamesTokens->UsdPrimvarReader_float2, 
                primvarReaderNode,
            _materialNodeNamesTokens->UnlitSurface, unlitSurfaceNode,
            _materialNodeNamesTokens->DepthTexture, depthTextureNode,
            _materialNodeNamesTokens->AlphaTexture, alphaTextureNode,
            _materialNodeNamesTokens->UsdUVTexture, textureNode);

    // USD Unlit Surface Terminals
    static const HdContainerDataSourceHandle terminalsDs
        = HdRetainedContainerDataSource::New(
            HdMaterialTerminalTokens->surface,
            HdMaterialConnectionSchema::Builder()
                .SetUpstreamNodePath(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        _materialNodeNamesTokens->UnlitSurface))
                .SetUpstreamNodeOutputName(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        HdMaterialTerminalTokens->surface))
                .Build()
    );

    // USD Unlit Surface Material Network
    const HdDataSourceBaseHandle materialNetworkDs
        = HdMaterialNetworkSchema::Builder()
            .SetNodes(nodesDs)
            .SetTerminals(terminalsDs)
            .Build();

    // USD Unlit Surface Material
    const HdContainerDataSourceHandle materialDs
        = HdMaterialSchema::BuildRetained(
            1,
            &HdMaterialSchemaTokens->universalRenderContext,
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

////////////////////////////// HDST Overrides /////////////////////////////////
HdContainerDataSourceHandle
HdSt_BackPlateSceneIndex::_BuildMaterialDataSource(
    const TfToken &instanceName,
    const HdContainerDataSourceHandle &primDS) const
{
    return _MaterialDataSource::New(instanceName, primDS);
}

HdContainerDataSourceHandle
HdSt_BackPlateSceneIndex::_BuildMeshPrimDataSource(
    const SdfPath &platePath,
    const TfToken &instanceName,
    const HdContainerDataSourceHandle &primDS) const
{
    HdBackPlateSchema backPlate =
        HdSt_BackPlateSceneIndex::_GetBackPlateSchema(
            instanceName, primDS);
    bool hasDepth = false;
    if (backPlate) {
        SdfAssetPath depthAsset;
        HdSt_BackPlateSceneIndex::_GetDefaultTypedValue(
            backPlate.GetDepthImage(), 0.0, &depthAsset);
        hasDepth = depthAsset != SdfAssetPath();
    }
    return
        HdRetainedContainerDataSource::New(
            HdMeshSchemaTokens->mesh,
                _BuildMeshDataSource(hasDepth),
            HdPrimvarsSchemaTokens->primvars,
                _PrimvarsDataSource::New(instanceName, primDS, hasDepth),
            HdXformSchemaTokens->xform,
                _BuildXformDataSource(instanceName, primDS),
            HdLegacyDisplayStyleSchema::GetSchemaToken(),
                _BuildDisplayStyleDataSource(primDS, hasDepth),
            HdMaterialBindingsSchema::GetSchemaToken(),
                _BuildMaterialBindingsDataSource(platePath));
}

HdDataSourceLocatorSet
HdSt_BackPlateSceneIndex::_GetAdditionalDirtyLocators() const 
{
    return HdDataSourceLocatorSet({
        HdLegacyDisplayStyleSchema::GetDefaultLocator()
    });
}
} // anonymous namespace

HdSceneIndexBaseRefPtr
HdSt_BackPlateSceneIndexPlugin::_AppendSceneIndex(
    const HdSceneIndexBaseRefPtr& inputSceneIndex,
    const HdContainerDataSourceHandle& inputArgs)
{
    TF_UNUSED(inputArgs);

    return HdSt_BackPlateSceneIndex::New(inputSceneIndex);
}

PXR_NAMESPACE_CLOSE_SCOPE
