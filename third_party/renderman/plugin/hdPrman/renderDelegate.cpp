//
// Copyright 2019 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "hdPrman/renderDelegate.h"

#include "hdPrman/basisCurves.h"
#include "hdPrman/camera.h"
#include "hdPrman/coordSys.h"
#include "hdPrman/instancer.h"
#include "hdPrman/light.h"
#include "hdPrman/lightFilter.h"
#include "hdPrman/material.h"
#include "hdPrman/mesh.h"
#include "hdPrman/points.h"
#include "hdPrman/renderBuffer.h"
#include "hdPrman/renderParam.h"
#include "hdPrman/renderPass.h"
#include "hdPrman/resourceRegistry.h"
#include "hdPrman/sceneIndexObserverApi.h"
#include "hdPrman/tokens.h"
#include "hdPrman/volume.h"
#include "hdPrman/volumeFilter.h"

#include "pxr/imaging/hd/aov.h"
#include "pxr/imaging/hd/bprim.h"
#include "pxr/imaging/hd/dataSource.h"
#include "pxr/imaging/hd/extComputation.h"
#include "pxr/imaging/hd/instancer.h"
#include "pxr/imaging/hd/renderDelegate.h"
#include "pxr/imaging/hd/rprim.h"
#include "pxr/imaging/hd/rprimCollection.h"
#include "pxr/imaging/hd/sprim.h"
#include "pxr/imaging/hd/tokens.h"
#include "pxr/imaging/hd/types.h"
#include "pxr/imaging/hd/version.h"

#include "pxr/usd/sdf/path.h"
#include "pxr/usd/sdr/registry.h"

#include "pxr/base/gf/vec3f.h"
#include "pxr/base/gf/vec4f.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/envSetting.h"
#include "pxr/base/tf/getenv.h"
#include "pxr/base/tf/staticData.h"
#include "pxr/base/tf/staticTokens.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/vt/array.h"
#include "pxr/base/vt/dictionary.h"
#include "pxr/base/vt/value.h"

#include "pxr/pxr.h"

#include <memory>
#include <prmanapi.h>
#include <string>
#include <vector>

#ifdef HDPRMAN_USE_SCENE_INDEX_OBSERVER
#include "hdPrman/rileyPrimFactory.h"

#include "pxr/imaging/hdsi/primManagingSceneIndexObserver.h"
#include "pxr/imaging/hdsi/primTypeNoticeBatchingSceneIndex.h"
#endif
#if HD_API_VERSION >= 60
#include "pxr/imaging/hd/renderCapabilitiesSchema.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#endif
#include "hdPrman/cone.h"
#include "hdPrman/cylinder.h"
#include "hdPrman/sphere.h"
#if PXR_VERSION >= 2308
#include "hdPrman/displayFilter.h"
#if _PRMANAPI_VERSION_MAJOR_ >= 27
#include "hdPrman/energyFilter.h"
#endif
#include "hdPrman/integrator.h"
#include "hdPrman/renderSettings.h"
#include "hdPrman/sampleFilter.h"
#endif

PXR_NAMESPACE_OPEN_SCOPE

#if HD_API_VERSION >= 71
TF_DEFINE_ENV_SETTING(
    HD_PRMAN_ENABLE_PARALLEL_PRIM_SYNC, true,
    "Enables parallel prim Sync for supported prim types");
static bool _enableParallelPrimSync =
    TfGetEnvSetting(HD_PRMAN_ENABLE_PARALLEL_PRIM_SYNC);
#endif

// \class HdPrmanRenderDelegate::_RileySceneIndices.
//
// Holds the scene indices and scene index observers past the terminal scene
// index coming from the render index. The Hydra 2.0 implementation also
// relies on several plugin scene indices inserted by the render index (only if
// HD_PRMAN_EXPERIMENTAL_RILEY_SCENE_INDEX_OBSERVER is true).
//
// Overall, the scene indices are as follows:
// XXX HdPrman_RileyGlobalsSceneIndex is not mentioned here ...
//
// 1. HdPrman_RileyFallbackMaterial::AppendSceneIndex
//    Adds a hard-coded riley material at
//    HdPrman_RileyFallbackMaterial::GetPrimPath().
//
// 2. HdPrman_RileyConversionSceneIndex
//
//    Converts some hydra prims to riley prims (following, e.g.,
//    HdPrmanRileyGeometryPrototypeSchema).
//
//    Note that we can have some hydra prims be handled by converting them to
//    riley prims in this scene index and others go through emulation and
//    the Hydra 1.0 path.
//
//    For example, the scene index converts a sphere to a
//    riley:geometryPrototype and riley:geometryInstance. These prims will
//    be observed (see later) by
//    HdPrmanRenderDelegate::_RileySceneIndices::_primManagingSceneIndexObserver
//    which will issue the corresponding riley Create/Modify/Delete calls.
//    Because the original sphere has been converted to different prim types,
//    there is no instantiation of HdPrman_Sphere.
//    Also, note that we do not report riley:geometryPrototype or
//    riley:geometryInstance by any
//    HdPrmanRenderDelegate::GetSupported[RSB]primTypes().
//
//    Another example is mesh. The scene index does not convert a mesh.
//    mesh is reported by HdPrmanRenderDelegate::GetSupportedRprimTypes().
//    Thus, HdSceneIndexAdapterSceneDelegate will call _InsertRprim for
//    a mesh and thus we instantiate HdPrman_mesh.
//
// The conversion scene index is also the terminal scene index in the render
// index. However, _RileySceneIndices continues the chain of filtering scene
// indices and observers as follows:
//
// 3. HdsiPrimTypeNoticeBatchingSceneIndex _noticeBatchingSceneIndex
//
//    This scene index postpones any prim messages until we sync.
//    During sync (more precisely, in HdPrmanRenderDelegate::Update()), it
//    sorts and batches the messages to fulfill dependencies between prims.
//    E.g. the Riley::CreateGeometryInstance call needs the result of
//    Riley::CreateGeometryPrototype, so this scene index sends out the
//    messages for riley:geometryInstance first.
//
// 4. HdsiPrimManagingSceneIndexObserver _primManagingSceneIndexObserver
//
//    This observer calls, e.g., Riley::Create/Modify/DeleteGeometryInstance
//    in response to add/modify/delete prim messages.
//
struct HdPrmanRenderDelegate::_RileySceneIndices
{
#ifdef HDPRMAN_USE_SCENE_INDEX_OBSERVER
    _RileySceneIndices(
        HdSceneIndexBaseRefPtr const &terminalSceneIndex,
        HdPrman_RenderParam * const renderParam)
      : _noticeBatchingSceneIndex(
            HdsiPrimTypeNoticeBatchingSceneIndex::New(
                terminalSceneIndex,
                HdPrman_RileyPrimFactory::
                    GetPrimTypeNoticeBatchingSceneIndexInputArgs()))
      , _primManagingSceneIndexObserver(
            HdsiPrimManagingSceneIndexObserver::New(
                _noticeBatchingSceneIndex,
                _Args(renderParam)))
    {
    }

    static
    HdContainerDataSourceHandle
    _Args(HdPrman_RenderParam * const renderParam)
    {
        using DataSource =
            HdRetainedTypedSampledDataSource<
                HdsiPrimManagingSceneIndexObserver::PrimFactoryBaseHandle>;

        return
            HdRetainedContainerDataSource::New(
                HdsiPrimManagingSceneIndexObserverTokens->primFactory,
                DataSource::New(
                    std::make_shared<HdPrman_RileyPrimFactory>(renderParam)));
    }

    void Update()
    {
        _noticeBatchingSceneIndex->Flush();
    }

    HdsiPrimTypeNoticeBatchingSceneIndexRefPtr _noticeBatchingSceneIndex;
    HdsiPrimManagingSceneIndexObserverRefPtr _primManagingSceneIndexObserver;
#endif
};

extern TfEnvSetting<bool> HD_PRMAN_ENABLE_QUICKINTEGRATE;

TF_DEFINE_PRIVATE_TOKENS(
    _tokens,
    (openvdbAsset)
    (field3dAsset)
    (ri)
    ((outputsRi, "outputs:ri"))
    ((mtlxRenderContext, "mtlx"))
    ((hvisualizeRenderContext, "hvisualize"))
    (renderCameraPath)
    (DefaultMayaLight)
    (__FnKat_bbox)
    (viewerMouseClick)
    ((houdiniInteractive, "houdini:interactive"))
    ((houdiniViewport, "houdini:viewport"))
    (volumeFilter)
);

TF_DEFINE_PUBLIC_TOKENS(HdPrmanRenderSettingsTokens,
    HDPRMAN_RENDER_SETTINGS_TOKENS);

TF_DEFINE_PUBLIC_TOKENS(HdPrmanExperimentalRenderSpecTokens,
    HDPRMAN_EXPERIMENTAL_RENDER_SPEC_TOKENS);

TF_DEFINE_PUBLIC_TOKENS(HdPrmanIntegratorTokens,
    HDPRMAN_INTEGRATOR_TOKENS);

TF_DEFINE_PUBLIC_TOKENS(HdPrmanProjectionTokens,
    HDPRMAN_PROJECTION_TOKENS);

TF_DEFINE_PUBLIC_TOKENS(HdPrmanRenderProductTokens,
    HDPRMAN_RENDER_PRODUCT_TOKENS);

TF_DEFINE_PUBLIC_TOKENS(HdPrmanAovSettingsTokens,
    HDPRMAN_AOV_SETTINGS_TOKENS);

#if PXR_VERSION <= 2308
TF_DEFINE_PUBLIC_TOKENS(HdAspectRatioConformPolicyTokens,
                        HD_ASPECT_RATIO_CONFORM_POLICY);
#endif

const TfTokenVector HdPrmanRenderDelegate::SUPPORTED_RPRIM_TYPES =
{
    HdPrimTypeTokens->cone,
    HdPrimTypeTokens->cylinder,
    HdPrimTypeTokens->sphere,
    HdPrimTypeTokens->mesh,
    HdPrimTypeTokens->basisCurves,
    HdPrimTypeTokens->points,
    HdPrimTypeTokens->volume,

    // New type, specific to mesh light source geom.
    HdPrmanTokens->meshLightSourceMesh,
    HdPrmanTokens->meshLightSourcePoints,
    HdPrmanTokens->meshLightSourceVolume
};

const TfTokenVector HdPrmanRenderDelegate::SUPPORTED_SPRIM_TYPES =
{
    HdPrimTypeTokens->camera,
    HdPrimTypeTokens->material,
    HdPrimTypeTokens->distantLight,
    HdPrimTypeTokens->domeLight,
    HdPrimTypeTokens->light,
    HdPrimTypeTokens->lightFilter,
    HdPrimTypeTokens->rectLight,
    HdPrimTypeTokens->diskLight,
    HdPrimTypeTokens->cylinderLight,
    HdPrimTypeTokens->sphereLight,
#if _PRMANAPI_VERSION_MAJOR_ >= 27
    _tokens->volumeFilter,
#endif
#if PXR_VERSION <= 2211
    HdPrmanTokens->meshLight,
#else
    HdPrimTypeTokens->meshLight,
#endif
    HdPrimTypeTokens->pluginLight,
    HdPrimTypeTokens->extComputation,
    HdPrimTypeTokens->coordSys,
#if PXR_VERSION >= 2308
    HdPrimTypeTokens->integrator,
    HdPrimTypeTokens->sampleFilter,
    HdPrimTypeTokens->displayFilter,
#if _PRMANAPI_VERSION_MAJOR_ >= 27
    HdPrimTypeTokens->energyFilter,
#endif
#endif
};

const TfTokenVector HdPrmanRenderDelegate::SUPPORTED_BPRIM_TYPES =
{
    HdPrimTypeTokens->renderBuffer,
#if PXR_VERSION >= 2308
    HdPrimTypeTokens->renderSettings,
#endif
    _tokens->openvdbAsset,
#ifndef HDPRMAN_DISABLE_FIELD3D
    _tokens->field3dAsset,
#endif
};

static
std::vector<std::string>
_GetExtraArgs(const HdRenderSettingsMap &settingsMap)
{
    std::string extraArgs;

    auto it = settingsMap.find(HdPrmanRenderSettingsTokens->batchCommandLine);
    if (it != settingsMap.end()) {
        // husk's --delegate-options arg allows users to pass an arbitrary
        // string of args which we pass along to PRManBegin.
        if (it->second.IsHolding<VtArray<std::string>>()) {
            const VtArray<std::string>& v =
                it->second.UncheckedGet<VtArray<std::string>>();
            for (VtArray<std::string>::const_iterator i = v.cbegin();
                 i != v.cend(); ++i) {
                if (*i == "--delegate-options") {
                    ++i;
                    if(i != v.cend()) {
                        extraArgs = *i;
                    }
                }
            }
        }
    }
    return TfStringTokenize(extraArgs, " ");
}

TF_MAKE_STATIC_DATA(
    std::vector<HdPrmanRenderDelegate::DidCreateRenderPassCallback>,
    _didCreateRenderPassCallbacks)
{
    _didCreateRenderPassCallbacks->clear();
}

TF_MAKE_STATIC_DATA(
    std::vector<HdPrmanRenderDelegate::WillDestructRenderPassCallback>,
    _willDestructRenderPassCallbacks)
{
    _willDestructRenderPassCallbacks->clear();
}


HdPrmanRenderDelegate::HdPrmanRenderDelegate(
    HdRenderSettingsMap const& settingsMap,
        TfToken const& rileyVariant,
        int xpuCpuConfig,
        std::vector<int> xpuGpuConfig)
  : HdRenderDelegate(settingsMap)
  , _renderParam(
      std::make_unique<HdPrman_RenderParam>(
                     this,
                     rileyVariant,
                     xpuCpuConfig,
                     xpuGpuConfig,
                     _GetExtraArgs(settingsMap)))
  , _isHoudiniViewport(false)
{
    if(_renderParam->IsValid()) {
        _Initialize();
    }
}

bool
HdPrmanRenderDelegate::IsInteractive() const
{
    return GetRenderSetting<bool>(
        HdRenderSettingsTokens->enableInteractive, true);
}

void
HdPrmanRenderDelegate::_Initialize()
{
    // Ensure Sdr shader registry is initialized.
    (void) SdrRegistry::GetInstance();

    // Prepare list of render settings descriptors
    // TODO: With this approach some settings will need to be updated as the
    // defaults change in Renderman. Although these defaults are unlikely to
    // change we should either change how settings defaults are obtained or
    // automate using PRManOptions.args.
    _settingDescriptors.reserve(5);

    const std::string integrator = TfGetenv("HD_PRMAN_INTEGRATOR");
    if (!integrator.empty()) {
        // The priority order should be:
        //   1) RenderSettings prim + Integrator prim
        //   2) Legacy RenderSettingsMap
        //   3) HD_PRMAN_INTEGRATOR
        //   4) HdPrman_RenderParam::SetDefaultIntegratorOverride()
        //   5) PxrPathTracer
        // So we only include this here if the env var is set. We cannot include
        // a fallback value here. Otherwise we cannot tell (3) from (5).
        // Fallback resolution is now handled by RenderParam.
        _settingDescriptors.push_back({
            std::string("Integrator"),
            HdPrmanRenderSettingsTokens->integratorName,
            VtValue(integrator)
        });
    }

    if (TfGetEnvSetting(HD_PRMAN_ENABLE_QUICKINTEGRATE)) {
        const std::string interactiveIntegrator =
            HdPrmanIntegratorTokens->PxrDirectLighting;
        _settingDescriptors.push_back({
            std::string("Interactive Integrator"),
            HdPrmanRenderSettingsTokens->interactiveIntegrator,
            VtValue(interactiveIntegrator)
        });

        // If >0, the time in ms that we'll render quick output before switching
        // to path tracing
        _settingDescriptors.push_back({
            std::string("Interactive Integrator Timeout (ms)"),
            HdPrmanRenderSettingsTokens->interactiveIntegratorTimeout,
            VtValue(200)
        });
    }

#if _PRMANAPI_VERSION_MAJOR_ >= 26
    const int maxSamplesDefault = 0;
#else
    const int maxSamplesDefault = 64;
#endif
    const int maxSamples = TfGetenvInt("HD_PRMAN_MAX_SAMPLES",
                                       maxSamplesDefault);
    _settingDescriptors.push_back({
        std::string("Max Samples"),
        HdRenderSettingsTokens->convergedSamplesPerPixel,
        VtValue(maxSamples)
    });

#if _PRMANAPI_VERSION_MAJOR_ >= 26
    const float pixelVariance = 0.015f;
#else
    const float pixelVariance = 0.001f;
#endif
    _settingDescriptors.push_back({
        std::string("Variance Threshold"),
        HdRenderSettingsTokens->convergedVariance,
        VtValue(pixelVariance)
    });

    _settingDescriptors.push_back({
        std::string("Disable Motion Blur"),
        HdPrmanRenderSettingsTokens->disableMotionBlur,
        VtValue(false)
    });

    _PopulateDefaultSettings(_settingDescriptors);

    _renderParam->Begin(this);

    _resourceRegistry = std::make_shared<HdPrman_ResourceRegistry>(
        _renderParam);
}

HdPrmanRenderDelegate::~HdPrmanRenderDelegate()
{
    // Invoke destruction callback for render pass.
    if (_renderPass) {
        for(auto const& cb: *_willDestructRenderPassCallbacks) {
            cb(this, _renderPass);
        }
        _renderPass.reset();
    }
}

HdRenderSettingsMap
HdPrmanRenderDelegate::GetRenderSettingsMap() const
{
    return _settingsMap;
}

HdRenderSettingDescriptorList
HdPrmanRenderDelegate::GetRenderSettingDescriptors() const
{
    return _settingDescriptors;
}

HdRenderParam*
HdPrmanRenderDelegate::GetRenderParam() const
{
    return _renderParam.get();
}

VtDictionary
HdPrmanRenderDelegate::GetRenderStats() const
{
    VtDictionary stats;
    _renderParam->UpdateRenderStats(stats);
    return stats;
}

void
HdPrmanRenderDelegate::CommitResources(HdChangeTracker *tracker)
{
    // Do nothing
}

TfTokenVector const&
HdPrmanRenderDelegate::GetSupportedRprimTypes() const
{
    return SUPPORTED_RPRIM_TYPES;
}

TfTokenVector const&
HdPrmanRenderDelegate::GetSupportedSprimTypes() const
{
    return SUPPORTED_SPRIM_TYPES;
}

TfTokenVector const&
HdPrmanRenderDelegate::GetSupportedBprimTypes() const
{
    return SUPPORTED_BPRIM_TYPES;
}

HdResourceRegistrySharedPtr
HdPrmanRenderDelegate::GetResourceRegistry() const
{
    return _resourceRegistry;
}

HdRenderPassSharedPtr
HdPrmanRenderDelegate::CreateRenderPass(HdRenderIndex *index,
                                        HdRprimCollection const& collection)
{
    if (!_renderPass) {
        _renderPass = std::make_shared<HdPrman_RenderPass>(
            index, collection, _renderParam);
        // Invoke render pass creation callback.  This represents the first
        // opportunity for HdPrman extensions to access the HdRenderIndex.
        for(auto const& cb: *_didCreateRenderPassCallbacks) {
            cb(this, _renderPass);
        }
    }
    return _renderPass;
}

HdInstancer *
HdPrmanRenderDelegate::CreateInstancer(HdSceneDelegate *delegate,
                                       SdfPath const& id)
{
    return new HdPrmanInstancer(delegate, id);
}

void
HdPrmanRenderDelegate::DestroyInstancer(HdInstancer *instancer)
{
    delete instancer;
}

HdRprim *
HdPrmanRenderDelegate::CreateRprim(TfToken const& typeId,
                                    SdfPath const& rprimId)
{
    // Weirdly, Katana6 produces bboxes around lights
    // that render as meshes, so ignore them by name.
    if(rprimId.GetName() == _tokens->__FnKat_bbox) {
        return nullptr;
    }
    if (typeId == HdPrmanTokens->meshLightSourceMesh) {
        return new HdPrman_Mesh(rprimId, true /* isMeshLight */);
    } else if (typeId == HdPrmanTokens->meshLightSourcePoints) {
        return new HdPrman_Points(rprimId, true /* isMeshLight */);
    } else if (typeId == HdPrmanTokens->meshLightSourceVolume) {
        return new HdPrman_Volume(rprimId, true /* isMeshLight */);
    } else if (typeId == HdPrimTypeTokens->mesh) {
        return new HdPrman_Mesh(rprimId, false /* isMeshLight */);
    } else if (typeId == HdPrimTypeTokens->basisCurves) {
        return new HdPrman_BasisCurves(rprimId);
    } if (typeId == HdPrimTypeTokens->cone) {
        return new HdPrman_Cone(rprimId);
    } if (typeId == HdPrimTypeTokens->cylinder) {
        return new HdPrman_Cylinder(rprimId);
    } if (typeId == HdPrimTypeTokens->sphere) {
        return new HdPrman_Sphere(rprimId);
    } else if (typeId == HdPrimTypeTokens->points) {
        return new HdPrman_Points(rprimId);
    } else if (typeId == HdPrimTypeTokens->volume) {
        return new HdPrman_Volume(rprimId, false /* isMeshLight */);
    } else {
        TF_CODING_ERROR("Unknown Rprim Type %s", typeId.GetText());
    }

    return nullptr;
}

void
HdPrmanRenderDelegate::DestroyRprim(HdRprim *rPrim)
{
    delete rPrim;
}

HdSprim *
HdPrmanRenderDelegate::CreateSprim(TfToken const& typeId,
                                    SdfPath const& sprimId)
{
    HdSprim* sprim = nullptr;
    if (typeId == HdPrimTypeTokens->camera) {
        sprim = new HdPrmanCamera(sprimId);
    } else if (typeId == HdPrimTypeTokens->material) {
        sprim = new HdPrmanMaterial(sprimId);
    } else if (typeId == HdPrimTypeTokens->coordSys) {
        sprim = new HdPrmanCoordSys(sprimId);
#if _PRMANAPI_VERSION_MAJOR_ >= 27
    } else if (typeId == _tokens->volumeFilter) {
        sprim = new HdPrman_VolumeFilter(sprimId);
#endif
    } else if (typeId == HdPrimTypeTokens->lightFilter) {
        sprim = new HdPrmanLightFilter(sprimId, typeId);
    } else if (typeId == HdPrimTypeTokens->light ||
               typeId == HdPrimTypeTokens->distantLight ||
               typeId == HdPrimTypeTokens->domeLight ||
               typeId == HdPrimTypeTokens->rectLight ||
               typeId == HdPrimTypeTokens->diskLight ||
               typeId == HdPrimTypeTokens->cylinderLight ||
               typeId == HdPrimTypeTokens->sphereLight ||
#if PXR_VERSION <= 2305
               typeId == HdPrmanTokens->meshLight ||
#else
               typeId == HdPrimTypeTokens->meshLight ||
#endif
               typeId == HdPrimTypeTokens->pluginLight) {
        if(typeId == HdPrimTypeTokens->distantLight &&
           (sprimId.GetString().rfind(_tokens->DefaultMayaLight) !=
            std::string::npos)) {
            // The default maya distant light causes bad behavior in prman;
            // not sure why
        } else {
            sprim = new HdPrmanLight(sprimId, typeId);
        }

        // Disregard fallback prims in count.
        if (sprim && sprim->GetId() != SdfPath()) {
            _renderParam->IncreaseSceneLightCount();
        }
    } else if (typeId == HdPrimTypeTokens->extComputation) {
        sprim = new HdExtComputation(sprimId);
#if PXR_VERSION >= 2308
    } else if (typeId == HdPrimTypeTokens->integrator) {
        sprim = new HdPrman_Integrator(sprimId);
    } else if (typeId == HdPrimTypeTokens->sampleFilter) {
        sprim = new HdPrman_SampleFilter(sprimId);
    } else if (typeId == HdPrimTypeTokens->displayFilter) {
        sprim = new HdPrman_DisplayFilter(sprimId);
#if _PRMANAPI_VERSION_MAJOR_ >= 27
    } else if (typeId == HdPrimTypeTokens->energyFilter) {
        sprim = new HdPrman_EnergyFilter(sprimId);
#endif
#endif
    } else {
        TF_CODING_ERROR("Unknown Sprim Type %s", typeId.GetText());
    }

    return sprim;
}

HdSprim *
HdPrmanRenderDelegate::CreateFallbackSprim(TfToken const& typeId)
{
    // For fallback sprims, create objects with an empty scene path.
    // They'll use default values and won't be updated by a scene delegate.
    if (typeId == HdPrimTypeTokens->camera) {
        return new HdPrmanCamera(SdfPath::EmptyPath());
    } else if (typeId == HdPrimTypeTokens->material) {
        return new HdPrmanMaterial(SdfPath::EmptyPath());
    } else if (typeId == HdPrimTypeTokens->coordSys) {
        return new HdPrmanCoordSys(SdfPath::EmptyPath());
    } else if (typeId == HdPrimTypeTokens->lightFilter) {
        return new HdPrmanLightFilter(SdfPath::EmptyPath(), typeId);
#if _PRMANAPI_VERSION_MAJOR_ >= 27
    } else if (typeId == _tokens->volumeFilter) {
        return new HdPrman_VolumeFilter(SdfPath::EmptyPath());
#endif
    } else if (typeId == HdPrimTypeTokens->light ||
               typeId == HdPrimTypeTokens->distantLight ||
               typeId == HdPrimTypeTokens->domeLight ||
               typeId == HdPrimTypeTokens->rectLight ||
               typeId == HdPrimTypeTokens->diskLight ||
               typeId == HdPrimTypeTokens->cylinderLight ||
               typeId == HdPrimTypeTokens->sphereLight ||
#if PXR_VERSION <= 2305
               typeId == HdPrmanTokens->meshLight ||
#else
               typeId == HdPrimTypeTokens->meshLight ||
#endif
               typeId == HdPrimTypeTokens->pluginLight) {
        return new HdPrmanLight(SdfPath::EmptyPath(), typeId);
    } else if (typeId == HdPrimTypeTokens->extComputation) {
        return new HdExtComputation(SdfPath::EmptyPath());
#if PXR_VERSION >= 2308
    } else if (typeId == HdPrimTypeTokens->integrator) {
        return new HdPrman_Integrator(SdfPath::EmptyPath());
    } else if (typeId == HdPrimTypeTokens->sampleFilter) {
        return new HdPrman_SampleFilter(SdfPath::EmptyPath());
    } else if (typeId == HdPrimTypeTokens->displayFilter) {
        return new HdPrman_DisplayFilter(SdfPath::EmptyPath());
#if _PRMANAPI_VERSION_MAJOR_ >= 27
    } else if (typeId == HdPrimTypeTokens->energyFilter) {
        return new HdPrman_EnergyFilter(SdfPath::EmptyPath());
#endif
#endif
    } else {
        TF_CODING_ERROR("Unknown Sprim Type %s", typeId.GetText());
    }

    return nullptr;
}

void
HdPrmanRenderDelegate::DestroySprim(HdSprim *sprim)
{
    if(dynamic_cast<HdPrmanLight*>(sprim)) {
        // Disregard fallback prims in count.
        if (sprim->GetId() != SdfPath()) {
            _renderParam->DecreaseSceneLightCount();
        }
    }
    delete sprim;
}

HdBprim *
HdPrmanRenderDelegate::CreateBprim(
    TfToken const& typeId,
    SdfPath const& bprimId)
{
    if (typeId == _tokens->openvdbAsset
#ifndef HDPRMAN_DISABLE_FIELD3D
        || typeId == _tokens->field3dAsset
#endif
        ) {
        return new HdPrman_Field(typeId, bprimId);
    } else if (typeId == HdPrimTypeTokens->renderBuffer) {
        return new HdPrmanRenderBuffer(bprimId);
#if PXR_VERSION >= 2308
    } else if (typeId == HdPrimTypeTokens->renderSettings) {
        return new HdPrman_RenderSettings(bprimId);
#endif
    } else {
        TF_CODING_ERROR("Unknown Bprim Type %s", typeId.GetText());
    }
    return nullptr;
}

HdBprim *
HdPrmanRenderDelegate::CreateFallbackBprim(TfToken const& typeId)
{
    if (typeId == _tokens->openvdbAsset
#ifndef HDPRMAN_DISABLE_FIELD3D
        || typeId == _tokens->field3dAsset
#endif
        ) {
        return new HdPrman_Field(typeId, SdfPath::EmptyPath());
    } else if (typeId == HdPrimTypeTokens->renderBuffer) {
        return new HdPrmanRenderBuffer(SdfPath::EmptyPath());
#if PXR_VERSION >= 2308
    } else if (typeId == HdPrimTypeTokens->renderSettings) {
        return new HdPrman_RenderSettings(SdfPath::EmptyPath());
#endif
    } else {
        TF_CODING_ERROR("Unknown Bprim Type %s", typeId.GetText());
    }
    return nullptr;
}

void
HdPrmanRenderDelegate::DestroyBprim(HdBprim *bPrim)
{
    delete bPrim;
}

HdAovDescriptor
HdPrmanRenderDelegate::GetDefaultAovDescriptor(
    TfToken const& name) const
{
    if (name == HdAovTokens->color) {
        return HdAovDescriptor(
            HdFormatFloat32Vec4,
            false,
            VtValue(GfVec4f(0.0f)));
    } else if (name == HdAovTokens->depth) {
        return HdAovDescriptor(HdFormatFloat32, false, VtValue(1.0f));
    } else if (name == HdAovTokens->primId ||
               name == HdAovTokens->instanceId ||
               name == HdAovTokens->elementId) {
        return HdAovDescriptor(HdFormatInt32, false, VtValue(-1));
    }
    return HdAovDescriptor(
        HdFormatFloat32Vec3,
        false,
        VtValue(GfVec3f(0.0f)));
}

TfToken
HdPrmanRenderDelegate::GetMaterialBindingPurpose() const
{
    return HdTokens->full;
}

TfTokenVector
HdPrmanRenderDelegate::GetMaterialRenderContexts() const
{
    TfTokenVector contexts;

    // From H22.0, the visualize VOP used for soloing materials in Solaris
    // generates a "ND_surface_unlit" in the "hvisualize" render context.
    if (_isHoudiniViewport) {
        contexts.push_back(_tokens->hvisualizeRenderContext);
    }

    contexts.push_back(_tokens->ri);

#ifdef PXR_MATERIALX_SUPPORT_ENABLED
    contexts.push_back(_tokens->mtlxRenderContext);
#endif

    return contexts;
}

TfTokenVector
HdPrmanRenderDelegate::GetShaderSourceTypes() const
{
    return HdPrmanMaterial::GetShaderSourceTypes();
}

#if HD_API_VERSION > 46
TfTokenVector
HdPrmanRenderDelegate::GetRenderSettingsNamespaces() const
{
#if PXR_VERSION <= 2403
    return {_tokens->ri, _tokens->outputsRi};
#else
    return {_tokens->ri};
#endif
}
#endif

#if HD_API_VERSION >= 60
HdContainerDataSourceHandle
HdPrmanRenderDelegate::GetCapabilities() const
{
    static const HdContainerDataSourceHandle result =
        HdRenderCapabilitiesSchema::Builder()
            .SetMotionBlur(
                HdRetainedTypedSampledDataSource<bool>::New(true))
            .Build();
    return result;
}
#endif

void
HdPrmanRenderDelegate::SetRenderSetting(TfToken const &key,
                                        VtValue const &value)
{
    // Solaris will send mouse clicks to the render settings.
    // We want to ignore these as they will cause the render to restart which
    // can be frustrating for users.
    if (key == _tokens->viewerMouseClick || key == _tokens->houdiniInteractive)
        return;

    if(key == _tokens->houdiniViewport) {
        _isHoudiniViewport = true;
        return;
    }

    HdRenderDelegate::SetRenderSetting(key, value);

    if(key == _tokens->renderCameraPath)
    {
        // Need to know the name of the render camera as soon as possible
        // so that as cameras are processed (directly after render settings),
        // the shutter of the active camera can be passed to riley,
        // prior to handling any geometry.
        SdfPath camPath = value.UncheckedGet<SdfPath>();
        _renderParam->GetCameraContext().SetActiveCameraPath(camPath);
        _renderParam->GetCameraContext().MarkCameraInvalidIfActive(camPath);
        HdRenderIndex *renderIndex = GetRenderIndex();
        if(renderIndex) {
            // Needed to trigger call to
            // param->SetRileyShutterIntervalFromCameraContextCameraPath
            // from HdPrmanCamera::Sync.

            if (renderIndex->GetSprim(
                    HdPrimTypeTokens->camera, camPath)) {
                renderIndex->GetChangeTracker().MarkSprimDirty(
                    camPath, HdChangeTracker::DirtyParams);
            }
        }
    }
}

bool
HdPrmanRenderDelegate::IsStopSupported() const
{
    if (IsInteractive()) {
        return true;
    }
    return false;
}

bool
HdPrmanRenderDelegate::IsStopped() const
{
    if (IsInteractive()) {
        return !_renderParam->IsRendering();
    }
    return true;
}

bool
HdPrmanRenderDelegate::Stop(bool blocking)
{
    if (IsInteractive()) {
        _renderParam->StopRender(blocking);
        return !_renderParam->IsRendering();
    }
    return true;
}

bool
HdPrmanRenderDelegate::Restart()
{
    if (IsInteractive()) {
        // Next call into HdPrman_RenderPass::_Execute will do a StartRender
        _renderParam->sceneVersion++;
        return true;
    }
    return false;
}

bool
HdPrmanRenderDelegate::Pause()
{
    if (IsInteractive()) {
        _renderParam->StopRender();
    }
    return true;
}

bool
HdPrmanRenderDelegate::Resume()
{
    if (IsInteractive()) {
        // Indicate that render should start
        // at next HdxPrman_RenderPass::_Execute
        if (!_renderParam->IsRendering()) {
            _renderParam->sceneVersion++;
        }
    }
    return true;
}

HdRenderIndex*
HdPrmanRenderDelegate::GetRenderIndex() const
{
    if (_renderPass) {
        return _renderPass->GetRenderIndex();
    }
    return nullptr;
}

void
HdPrmanRenderDelegate::RegisterDidCreateRenderPassCallback(
    DidCreateRenderPassCallback const& callback)
{
    if (!callback) {
        TF_CODING_ERROR("Null callback provided; ignoring");
        return;
    }
    _didCreateRenderPassCallbacks->push_back(callback);
}

void
HdPrmanRenderDelegate::RegisterWillDestructRenderPassCallback(
    WillDestructRenderPassCallback const& callback)
{
    if (!callback) {
        TF_CODING_ERROR("Null callback provided; ignoring");
        return;
    }
    _willDestructRenderPassCallbacks->push_back(callback);
}

#if HD_API_VERSION >= 55

////////////////////////////////////////////////////////////////////////////
///
/// Hydra 2.0 API
///
////////////////////////////////////////////////////////////////////////////

void
HdPrmanRenderDelegate::SetTerminalSceneIndex(
    const HdSceneIndexBaseRefPtr &terminalSceneIndex)
{
#ifdef HDPRMAN_USE_SCENE_INDEX_OBSERVER
    if (terminalSceneIndex) {
        if (!_rileySceneIndices) {
            _rileySceneIndices =
                std::make_unique<_RileySceneIndices>(
                    terminalSceneIndex, _renderParam.get());
        }
    }
#endif
}

void
HdPrmanRenderDelegate::Update()
{
#ifdef HDPRMAN_USE_SCENE_INDEX_OBSERVER
    if (_rileySceneIndices) {
        _rileySceneIndices->Update();
    }
#endif
}

#if HD_API_VERSION >= 71
bool
HdPrmanRenderDelegate::IsParallelSyncEnabled(const TfToken &primType) const
{
    // The prim types below have been reviewed for Sync thread safety.
    //
    // Notable exceptions include integrator, renderSettings,
    // volume, lights, displayFilters, and sampleFilters.
    //
    // These exceptions are generally due to interaction with
    // HdChangeTracker state.  Display and sample filters are
    // excluded due to interaction with HdPrmanRenderParam.
    return
        _enableParallelPrimSync && (
        primType == HdPrimTypeTokens->camera ||
        primType == HdPrimTypeTokens->coordSys ||
        primType == HdPrimTypeTokens->lightFilter ||
        primType == HdPrimTypeTokens->material);
}
#endif

#endif

PXR_NAMESPACE_CLOSE_SCOPE
