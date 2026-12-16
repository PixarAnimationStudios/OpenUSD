//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/garch/glApi.h"

#include "pxr/imaging/cameraUtil/conformWindow.h"
#include "pxr/imaging/hd/camera.h"
#include "pxr/imaging/hd/renderBuffer.h"
#include "pxr/imaging/hd/renderIndex.h"
#include "pxr/imaging/hdx/drawTargetTask.h"
#include "pxr/imaging/hdx/tokens.h"
#include "pxr/imaging/hdx/debugCodes.h"
#include "pxr/imaging/hdSt/drawTarget.h"
#include "pxr/imaging/hdSt/renderParam.h"
#include "pxr/imaging/hdSt/renderPass.h"
#include "pxr/imaging/hdSt/renderPassState.h"
#include "pxr/imaging/hdSt/simpleLightingShader.h"

PXR_NAMESPACE_OPEN_SCOPE

using HdSt_RenderPassUniquePtr = std::unique_ptr<HdSt_RenderPass>;

struct
HdxDrawTargetTask::_RenderPassInfo
{
    HdSt_RenderPassUniquePtr renderPass;
    HdStRenderPassStateSharedPtr renderPassState;
    HdStSimpleLightingShaderSharedPtr simpleLightingShader;
    HdStDrawTarget *target;
    unsigned collectionVersion;
};

struct
HdxDrawTargetTask::_CameraInfo
{
    GfMatrix4d viewMatrix;
    GfMatrix4d projectionMatrix;
    GfVec4d viewport;
    std::vector<GfVec4d> clipPlanes;
};

static
HdCompareFunction
HdxDrawTargetTask_GetResolvedDepthFunc(HdCompareFunction depthFunc,
                                       HdDepthPriority  priority)
{
    static const HdCompareFunction
        ResolvedDepthFunc[HdDepthPriorityCount][HdCmpFuncLast] =
    {
        // HdDepthPriorityNearest
        {
            HdCmpFuncNever,     // HdCmpFuncNever
            HdCmpFuncLess,      // HdCmpFuncLess
            HdCmpFuncEqual,     // HdCmpFuncEqual
            HdCmpFuncLEqual,    // HdCmpFuncLEqual
            HdCmpFuncGreater,   // HdCmpFuncGreater
            HdCmpFuncNotEqual,  // HdCmpFuncNotEqual
            HdCmpFuncGEqual,    // HdCmpFuncGEqual
            HdCmpFuncAlways,    // HdCmpFuncAlways
        },

        // HdDepthPriorityFarthest
        {
            HdCmpFuncNever,     // HdCmpFuncNever
            HdCmpFuncGEqual,    // HdCmpFuncLess
            HdCmpFuncEqual,     // HdCmpFuncEqual
            HdCmpFuncGreater,   // HdCmpFuncLEqual
            HdCmpFuncLEqual,    // HdCmpFuncGreater
            HdCmpFuncNotEqual,  // HdCmpFuncNotEqual
            HdCmpFuncLess,      // HdCmpFuncGEqual
            HdCmpFuncAlways,    // HdCmpFuncAlways
        },
    };

    return ResolvedDepthFunc[priority][depthFunc];
}

HdxDrawTargetTask::HdxDrawTargetTask(HdSceneDelegate* delegate,
                                     SdfPath const& id)
 : HdTask(id)
 , _currentDrawTargetSetVersion(0)
 , _renderPassesInfo()
 , _overrideColor()
 , _wireframeColor()
 , _enableLighting(false)
 , _alphaThreshold(0.0f)
 , _depthBiasUseDefault(true)
 , _depthBiasEnable(false)
 , _depthBiasConstantFactor(0.0f)
 , _depthBiasSlopeFactor(1.0f)
 , _depthFunc(HdCmpFuncLEqual)
 , _cullStyle(HdCullStyleBackUnlessDoubleSided)
 , _enableSampleAlphaToCoverage(true)
 , _renderTags()
{
}

HdxDrawTargetTask::~HdxDrawTargetTask() = default;

namespace {

//
// Topological sorting of the draw targets based on their
// inter-dependencies.
//

bool
_DoesCollectionContainPath(HdRprimCollection const &collection,
                           SdfPath const& path)
{
    for (SdfPath const &excludePath : collection.GetExcludePaths()) {
        if (path.HasPrefix(excludePath)) {
            return false;
        }
    }
    for (SdfPath const &rootPath : collection.GetRootPaths()) {
        if (path.HasPrefix(rootPath)) {
            return true;
        }
    }
    return false;
}

// Determines whether the collection of the first draw target contains
// the path of the second draw target.
//
// This is used as a simple heuristic to determine the dependencies
// between draw targets. In theory, one could imagine a scenaria where
// this is not correct: a draw target collection includes a piece of
// geometry but not the draw target that serves as texture for the
// geometry. See HYD-1833.
//
// Once we have better tracking of the prim depedencies in hydra,
// we can address this in a better way.
bool
_IsDependentOn(HdStDrawTarget const *drawTarget,
               HdStDrawTarget const *otherDrawTarget)
{
    return
        drawTarget &&
        otherDrawTarget &&
        drawTarget != otherDrawTarget &&
        _DoesCollectionContainPath(drawTarget->GetCollection(),
                                   otherDrawTarget->GetId());
}

// Information returned by topological sort
struct _DrawTargetEntry
{
    // Index in draw target vector created by namespace traversal
    size_t originalIndex;
    // The draw target
    HdStDrawTarget * drawTarget;
};

using _DrawTargetEntryVector = std::vector<_DrawTargetEntry>;

// Topologically sort draw targets.
static
void
_SortDrawTargets(HdStDrawTargetPtrVector const &drawTargets,
                 _DrawTargetEntryVector * result)
{
    TRACE_FUNCTION();

    if (drawTargets.empty()) {
        return;
    }

    // Number of draw targets
    const size_t n = drawTargets.size();

    // Index of draw target to indices of draw targets it depends on
    std::vector<std::set<size_t>>    indexToDependencies(n);
    // Index of draw target to indices of draw targets that depend on it
    std::vector<std::vector<size_t>> indexToDependents(n);

    {
        TRACE_FUNCTION_SCOPE("Computing drawtarget dependencies");

        // Determine which draw target depends on which
        for (size_t dependent = 0; dependent < n; dependent++) {
            for (size_t dependency = 0; dependency < n; dependency++) {
                if (_IsDependentOn(drawTargets[dependent],
                                   drawTargets[dependency])) {
                    indexToDependencies[dependent].insert(dependency);
                    indexToDependents[dependency].push_back(dependent);
                }
            }
        }
    }

    {
        TRACE_FUNCTION_SCOPE("Topological sort");

        // Start by scheduling draw targets that do not depend on
        // any other draw target.
        result->reserve(n);
        for (size_t dependent = 0; dependent < n; dependent++) {
            if (indexToDependencies[dependent].empty()) {
                result->push_back(
                    {dependent, drawTargets[dependent]});
            }
        }

        // Iterate through all scheduled draw targets (while scheduling
        // new draw targets).
        for (size_t i = 0; i < result->size(); i++) {
            _DrawTargetEntry &entry = (*result)[i];
            const size_t dependency = entry.originalIndex;
            // For each draw target that depends on this draw target.
            for (const size_t dependent : indexToDependents[dependency]) {
                // Since this draw target has been scheduled, remove it as
                // dependency.
                indexToDependencies[dependent].erase(dependency);
                // If this was the last dependency of the other draw
                // target, we can schedule the other draw target.
                if (indexToDependencies[dependent].empty()) {
                    result->push_back(
                        {dependent, drawTargets[dependent]});
                }
            }
        }
        
        // Infinite mirrors and Droste cocoa pictures!
        //
        // If there are any cycles, the above process didn't schedule
        // the involved draw targets.
        if (result->size() < n) {
            // Schedule them now in the order they were given originally.
            for (size_t i = 0; i < n; i++) {
                if (!indexToDependencies[i].empty()) {
                    result->push_back(
                        {i, drawTargets[i]});
                }
            }
        }

        if (result->size() != drawTargets.size()) {
            TF_CODING_ERROR("Mismatch");
        }
    }
}

// Retrieve draw targets from render index and perform topoogical sort
void
_GetSortedDrawTargets(
    HdRenderIndex *renderIndex,
    _DrawTargetEntryVector *result)
{
    HdStDrawTargetPtrVector unsortedDrawTargets;
    HdStDrawTarget::GetDrawTargets(renderIndex, &unsortedDrawTargets);
    
    _SortDrawTargets(unsortedDrawTargets, result);
}

} // namespace anonymous

HdxDrawTargetTask::_RenderPassInfoVector
HdxDrawTargetTask::_ComputeRenderPassInfos(HdRenderIndex * const renderIndex)
{
    HdxDrawTargetTask::_RenderPassInfoVector result;

    _DrawTargetEntryVector drawTargetEntries;
    _GetSortedDrawTargets(renderIndex, &drawTargetEntries);
                              
    result.reserve(drawTargetEntries.size());

    for (_DrawTargetEntry const &entry : drawTargetEntries) {
        if (HdStDrawTarget * const drawTarget = entry.drawTarget) {
            if (drawTarget->IsEnabled()) {

                HdStResourceRegistrySharedPtr registry =
                    std::dynamic_pointer_cast<HdStResourceRegistry>(
                        renderIndex->GetResourceRegistry());
                const Hgi* hgi = registry ? registry->GetHgi() : nullptr;
                result.push_back(
                    { std::make_unique<HdSt_RenderPass>(
                            renderIndex, HdRprimCollection()),
                      std::make_shared<HdStRenderPassState>(),
                      std::make_shared<HdStSimpleLightingShader>(hgi),
                      drawTarget,
                      0 });
            }
        }
    }
    
    return result;
}


HdxDrawTargetTask::_CameraInfo
HdxDrawTargetTask::_ComputeCameraInfo(
    const HdRenderIndex &renderIndex,
    const HdStDrawTarget * const drawTarget)
{
    // Update camera/framing state
    // XXX Since we flip the projection matrix below, we can't set the
    // camera handle on renderPassState and use its projection matrix.
    GfVec2i const &resolution = drawTarget->GetResolution();
    const GfVec4d viewport(0, 0, resolution[0], resolution[1]);
    const double aspect =
        resolution[1] != 0.0 ? resolution[0] / resolution[1] : 1.0;

    const HdStDrawTargetRenderPassState * const state =
        drawTarget->GetDrawTargetRenderPassState();

    const SdfPath &cameraId = state->GetCamera();
    
    // XXX: Need to detect when camera changes and only update if
    // needed
    const HdCamera * const camera = static_cast<const HdCamera *>(
        renderIndex.GetSprim(HdPrimTypeTokens->camera, cameraId));

    if (!camera) {
        // Render pass should not have been added to task list.
        TF_CODING_ERROR("Invalid camera for render pass: %s",
                        cameraId.GetText());
        return { GfMatrix4d(1.0),
                 GfMatrix4d(1.0),
                 viewport,
                 {} };
    }

    static const GfMatrix4d yflip = GfMatrix4d().SetScale(
        GfVec3d(1.0, -1.0, 1.0));

    const GfMatrix4d projectionMatrix =
        CameraUtilConformedWindow(camera->ComputeProjectionMatrix(), 
                                  camera->GetWindowPolicy(),
                                  aspect)
        * yflip;
    
    return { camera->GetTransform().GetInverse(),
             projectionMatrix,
             viewport,
             camera->GetClipPlanes() };
}

void
HdxDrawTargetTask::_UpdateRenderPassState(
    const HdRenderIndex &renderIndex,
    const _CameraInfo &cameraInfo,
    HdStSimpleLightingShaderSharedPtr const &lightingShader,
    const HdStDrawTargetRenderPassState * const srcState,
    HdStRenderPassStateSharedPtr const &state) const
{
    // Update Raster States
    state->SetOverrideColor(_overrideColor);
    state->SetWireframeColor(_wireframeColor);
    state->SetLightingEnabled(_enableLighting);
    state->SetAlphaThreshold(_alphaThreshold);
    state->SetAlphaToCoverageEnabled(_enableSampleAlphaToCoverage);
    state->SetCullStyle(_cullStyle);

    state->SetDepthFunc(
        HdxDrawTargetTask_GetResolvedDepthFunc(
            _depthFunc, srcState->GetDepthPriority()));

    // The draw target's bindings may identify their render buffer only by
    // path. HdStRenderPassState expects bindings with the render buffer
    // resolved, so resolve them here (see HdRenderPassAovBinding).
    HdRenderPassAovBindingVector aovBindings = srcState->GetAovBindings();
    for (HdRenderPassAovBinding &aovBinding : aovBindings) {
        if (!aovBinding.renderBuffer) {
            aovBinding.renderBuffer = dynamic_cast<HdRenderBuffer*>(
                renderIndex.GetBprim(HdPrimTypeTokens->renderBuffer,
                                     aovBinding.renderBufferId));
            TF_VERIFY(aovBinding.renderBuffer,
                      "No render buffer at path %s for AOV %s",
                      aovBinding.renderBufferId.GetText(),
                      aovBinding.aovName.GetText());
        }
    }
    state->SetAovBindings(aovBindings);

    state->SetLightingShader(lightingShader);
    
    state->SetCameraFramingState(
        cameraInfo.viewMatrix,
        cameraInfo.projectionMatrix,
        cameraInfo.viewport,
        cameraInfo.clipPlanes);
    
    state->Prepare(renderIndex.GetResourceRegistry());
}

void
HdxDrawTargetTask::_UpdateLightingContext(
    const _CameraInfo &cameraInfo,
    GlfSimpleLightingContextConstRefPtr const &srcContext,
    GlfSimpleLightingContextRefPtr const &ctx)
{
    ctx->SetCamera(cameraInfo.viewMatrix, cameraInfo.projectionMatrix);

    if (!srcContext) {
        return;
    }
     
    ctx->SetUseLighting(srcContext->GetUseLighting());
    ctx->SetLights(srcContext->GetLights());
    ctx->SetMaterial(srcContext->GetMaterial());
    ctx->SetSceneAmbient(srcContext->GetSceneAmbient());
    ctx->SetShadows(srcContext->GetShadows());
    ctx->SetUseColorMaterialDiffuse(srcContext->GetUseColorMaterialDiffuse());
}

void
HdxDrawTargetTask::_UpdateRenderPass(
    _RenderPassInfo *info)
{
    const HdStDrawTargetRenderPassState * const state =
        info->target->GetDrawTargetRenderPassState();
    const unsigned newCollectionVersion = state->GetRprimCollectionVersion();

    if (info->collectionVersion != newCollectionVersion) {
        info->renderPass->SetRprimCollection(state->GetRprimCollection());
        info->collectionVersion = newCollectionVersion;
    }
    
    info->renderPass->Sync();
}

void
HdxDrawTargetTask::Sync(HdSceneDelegate* delegate,
                        HdTaskContext* ctx,
                        HdDirtyBits* dirtyBits)
{
    HD_TRACE_FUNCTION();
    HF_MALLOC_TAG_FUNCTION();

    if ((*dirtyBits) & HdChangeTracker::DirtyParams) {
        HdxDrawTargetTaskParams params;

        if (!_GetTaskParams(delegate, &params)) {
            return;
        }

        // Raster State
        // XXX: Update master raster state that is used by all passes?
        _wireframeColor              = params.wireframeColor;
        _enableLighting              = params.enableLighting;
        _overrideColor               = params.overrideColor;
        _alphaThreshold              = params.alphaThreshold;
        _enableSampleAlphaToCoverage = params.enableAlphaToCoverage &&
            !TfDebug::IsEnabled(HDX_DISABLE_ALPHA_TO_COVERAGE);
        _cullStyle                   = params.cullStyle;

        // Depth
        // XXX: Should be in raster state?
        _depthBiasUseDefault     = params.depthBiasUseDefault;
        _depthBiasEnable         = params.depthBiasEnable;
        _depthBiasConstantFactor = params.depthBiasConstantFactor;
        _depthBiasSlopeFactor    = params.depthBiasSlopeFactor;
        _depthFunc               = params.depthFunc;
    }

    if ((*dirtyBits) & HdChangeTracker::DirtyRenderTags) {
        _renderTags = _GetTaskRenderTags(delegate);
    }

    HdRenderIndex &renderIndex = delegate->GetRenderIndex();

    const HdStRenderParam * const renderParam =
        static_cast<const HdStRenderParam*>(
            renderIndex.GetRenderDelegate()->GetRenderParam());
    const unsigned int drawTargetSetVersion =
        renderParam->GetActiveDrawTargetSetVersion();

    if (_currentDrawTargetSetVersion != drawTargetSetVersion) {
        _renderPassesInfo = _ComputeRenderPassInfos(&renderIndex);
        _currentDrawTargetSetVersion = drawTargetSetVersion;
    }

    ///----------------------

    // lighting context and lighting shader
    GlfSimpleLightingContextRefPtr srcLightingContext;
    _GetTaskContextData(ctx, HdxTokens->lightingContext, &srcLightingContext);

    HdStSimpleLightingShaderSharedPtr srcSimpleLightingShader;
    VtValue lightingShader = (*ctx)[HdxTokens->lightingShader];
    if (lightingShader.IsHolding<HdStLightingShaderSharedPtr>()) {
        if (HdStSimpleLightingShaderSharedPtr simpleLightingShader =
            std::dynamic_pointer_cast<HdStSimpleLightingShader>(
                lightingShader.UncheckedGet<HdStLightingShaderSharedPtr>())) {
            srcSimpleLightingShader = simpleLightingShader;
        }
    }

    for (_RenderPassInfo &renderPassInfo : _renderPassesInfo) {
        if (srcSimpleLightingShader) {
            renderPassInfo.simpleLightingShader = srcSimpleLightingShader;
        }

        const _CameraInfo cameraInfo = _ComputeCameraInfo(
            renderIndex,
            renderPassInfo.target);

        _UpdateLightingContext(
            cameraInfo,
            srcLightingContext,
            renderPassInfo.simpleLightingShader->GetLightingContext());

        _UpdateRenderPassState(
            renderIndex,
            cameraInfo,
            renderPassInfo.simpleLightingShader,
            renderPassInfo.target->GetDrawTargetRenderPassState(),
            renderPassInfo.renderPassState);

        _UpdateRenderPass(
            &renderPassInfo);
    }

    *dirtyBits = HdChangeTracker::Clean;
}

void
HdxDrawTargetTask::Prepare(HdTaskContext* ctx,
                           HdRenderIndex* renderIndex)
{
}

void
HdxDrawTargetTask::Execute(HdTaskContext* ctx)
{
    HD_TRACE_FUNCTION();
    HF_MALLOC_TAG_FUNCTION();

    // Apply polygon offset to whole pass.
    // XXX TODO: Move to an appropriate home
    if (!_depthBiasUseDefault) {
        if (_depthBiasEnable) {
            glEnable(GL_POLYGON_OFFSET_FILL);
            glEnable(GL_POLYGON_OFFSET_LINE);
            glEnable(GL_POLYGON_OFFSET_POINT);
            glPolygonOffset(_depthBiasSlopeFactor, _depthBiasConstantFactor);
        } else {
            glDisable(GL_POLYGON_OFFSET_FILL);
            glDisable(GL_POLYGON_OFFSET_LINE);
            glDisable(GL_POLYGON_OFFSET_POINT);
        }
    }

    glEnable(GL_PROGRAM_POINT_SIZE);

    // XXX: We "Known" Hydra is always using CCW fase winding
    // which we need to flip.  This is a hack for now, but belongs in Hydra's
    // PSO.
    glFrontFace(GL_CW);

    for (const _RenderPassInfo &renderPassInfo : _renderPassesInfo) {
        HdStRenderPassStateSharedPtr const renderPassState =
            renderPassInfo.renderPassState;
        
        // XXX: Should the Raster State or Renderpass set and restore this?
        // save the current viewport
        GLint originalViewport[4];
        glGetIntegerv(GL_VIEWPORT, originalViewport);

        renderPassInfo.renderPass->Execute(renderPassState, GetRenderTags());

        // restore viewport
        glViewport(originalViewport[0],
                   originalViewport[1],
                   originalViewport[2],
                   originalViewport[3]);

    }

    // Restore to GL defaults
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glDisable(GL_PROGRAM_POINT_SIZE);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_POLYGON_OFFSET_LINE);
    glDisable(GL_POLYGON_OFFSET_POINT);
    glFrontFace(GL_CCW);
}

const TfTokenVector &
HdxDrawTargetTask::GetRenderTags() const
{
    return _renderTags;
}
// --------------------------------------------------------------------------- //
// VtValue Requirements
// --------------------------------------------------------------------------- //

std::ostream& operator<<(std::ostream& out, const HdxDrawTargetTaskParams& pv)
{
    out << "HdxDrawTargetTaskParams: (...) \n"
        << "         overrideColor           = " << pv.overrideColor << "\n"
        << "         wireframeColor          = " << pv.wireframeColor << "\n"
        << "         enableLighting          = " << pv.enableLighting << "\n"
        << "         alphaThreshold          = " << pv.alphaThreshold << "\n"
        << "         depthBiasUseDefault     = " 
            << pv.depthBiasUseDefault << "\n"
        << "         depthBiasEnable         = " << pv.depthBiasEnable << "\n"
        << "         depthBiasConstantFactor = " 
            << pv.depthBiasConstantFactor << "\n"
        << "         depthFunc               = " << pv.depthFunc << "\n"
        << "         cullStyle               = " << pv.cullStyle << "\n"
        ;

    return out;
}

bool operator==(
    const HdxDrawTargetTaskParams& lhs, 
    const HdxDrawTargetTaskParams& rhs)
{
    return 
        lhs.overrideColor == rhs.overrideColor                      && 
        lhs.wireframeColor == rhs.wireframeColor                    &&  
        lhs.enableLighting == rhs.enableLighting                    && 
        lhs.alphaThreshold == rhs.alphaThreshold                    && 
        lhs.depthBiasUseDefault == rhs.depthBiasUseDefault          && 
        lhs.depthBiasEnable == rhs.depthBiasEnable                  && 
        lhs.depthBiasConstantFactor == rhs.depthBiasConstantFactor  && 
        lhs.depthBiasSlopeFactor == rhs.depthBiasSlopeFactor        && 
        lhs.depthFunc == rhs.depthFunc                              && 
        lhs.cullStyle == rhs.cullStyle;
}

bool operator!=(
    const HdxDrawTargetTaskParams& lhs, 
    const HdxDrawTargetTaskParams& rhs)
{
    return !(lhs == rhs);
}

PXR_NAMESPACE_CLOSE_SCOPE

