//
// Copyright 2020 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hgi/debugCodes.h"
#include "pxr/imaging/hgiVulkan/blitCmds.h"
#include "pxr/imaging/hgiVulkan/buffer.h"
#include "pxr/imaging/hgiVulkan/capabilities.h"
#include "pxr/imaging/hgiVulkan/commandQueue.h"
#include "pxr/imaging/hgiVulkan/computeCmds.h"
#include "pxr/imaging/hgiVulkan/computePipeline.h"
#include "pxr/imaging/hgiVulkan/debugTool.h"
#include "pxr/imaging/hgiVulkan/device.h"
#include "pxr/imaging/hgiVulkan/diagnostic.h"
#include "pxr/imaging/hgiVulkan/garbageCollector.h"
#include "pxr/imaging/hgiVulkan/graphicsCmds.h"
#include "pxr/imaging/hgiVulkan/graphicsPipeline.h"
#include "pxr/imaging/hgiVulkan/hgi.h"
#include "pxr/imaging/hgiVulkan/instance.h"
#include "pxr/imaging/hgiVulkan/resourceBindings.h"
#include "pxr/imaging/hgiVulkan/sampler.h"
#include "pxr/imaging/hgiVulkan/shaderFunction.h"
#include "pxr/imaging/hgiVulkan/shaderProgram.h"
#include "pxr/imaging/hgiVulkan/texture.h"

#include "pxr/base/trace/trace.h"

#include "pxr/base/tf/envSetting.h"
#include "pxr/base/tf/registryManager.h"
#include "pxr/base/tf/type.h"
#include "pxr/imaging/hgiVulkan/debugCodes.h"

PXR_NAMESPACE_OPEN_SCOPE

TF_DEFINE_ENV_SETTING(HGIVULKAN_THREAD_CONSISTENCY_CHECK, true,
   "Check that end frame and command submission are called from the same "
   "thread which created the HgiVulkan instance");

static bool
_IsThreadConsistencyCheckEnabled()
{
   static bool enabled = TfGetEnvSetting(HGIVULKAN_THREAD_CONSISTENCY_CHECK);
   return enabled;
}

TF_REGISTRY_FUNCTION(TfType)
{
    TfType t = TfType::Define<HgiVulkan, TfType::Bases<Hgi> >();
    t.SetFactory<HgiFactory<HgiVulkan>>();
}

HgiVulkan::HgiVulkan()
    : _instance(new HgiVulkanInstance())
    , _device(new HgiVulkanDevice(_instance))
    , _garbageCollector(new HgiVulkanGarbageCollector(this))
    , _threadId(std::this_thread::get_id())
    , _frameDepth(0)
{
    if (HgiVulkanIsDebugEnabled()) {
        _debugTool = HgiVulkanDebugTool::Create(this);
    } else {
        _debugTool = nullptr;
    }
}

HgiVulkan::~HgiVulkan()
{
    if (HgiVulkanCommandQueue* queue = _device->GetCommandQueue()) {
        // Wait for command buffers to complete, then reset command buffers for
        // each device's queue.
        queue->ResetConsumedCommandBuffers(
            HgiSubmitWaitTypeWaitUntilCompleted);

        // Wait for all devices and perform final garbage collection.
        _device->WaitForIdle();
        _garbageCollector->PerformGarbageCollection(_device);
    }

    if (_debugTool) {
        delete _debugTool;
    }

    delete _garbageCollector;
    delete _device;
    delete _instance;
}

bool
HgiVulkan::IsBackendSupported() const
{
    // Check if we at least found a usable device.
    if (!_device->GetVulkanDevice()) {
        return false;
    }

    // Want Vulkan 1.2 or higher.
    const uint32_t apiVersion = GetCapabilities()->GetAPIVersion();
    const uint32_t majorVersion = VK_VERSION_MAJOR(apiVersion);
    const uint32_t minorVersion = VK_VERSION_MINOR(apiVersion);

    bool support = (majorVersion > 1) ||
        ((majorVersion == 1) && (minorVersion >= 2));
    if (!support) {
        TF_DEBUG(HGI_DEBUG_IS_SUPPORTED).Msg(
            "HgiVulkan unsupported due to Vulkan API version: %d.%d "
            "(must be >= 1.2)\n",
            majorVersion, minorVersion);
    }
    return support;
}

/* Multi threaded */
HgiGraphicsCmdsUniquePtr
HgiVulkan::CreateGraphicsCmds(
    HgiGraphicsCmdsDesc const& desc)
{
    HgiVulkanGraphicsCmds* cmds(new HgiVulkanGraphicsCmds(this, desc));
    return HgiGraphicsCmdsUniquePtr(cmds);
}

/* Multi threaded */
HgiBlitCmdsUniquePtr
HgiVulkan::CreateBlitCmds()
{
    return HgiBlitCmdsUniquePtr(new HgiVulkanBlitCmds(this));
}

HgiComputeCmdsUniquePtr
HgiVulkan::CreateComputeCmds(
    HgiComputeCmdsDesc const& desc)
{
    HgiVulkanComputeCmds* cmds(new HgiVulkanComputeCmds(this, desc));
    return HgiComputeCmdsUniquePtr(cmds);
}

/* Multi threaded */
HgiTextureHandle
HgiVulkan::_CreateTexture(HgiTextureDesc const & desc)
{
    return HgiTextureHandle(
        new HgiVulkanTexture(this, desc,
            /*optimalTiling=*/ true, /*interop=*/false), GetUniqueId());
}

/* Multi threaded */
HgiTextureHandle
HgiVulkan::CreateTextureForInterop(
    HgiTextureDesc const & desc,
    bool optimalTiling)
{
    return HgiTextureHandle(
        new HgiVulkanTexture(this, desc,
            optimalTiling, /*interop=*/true), GetUniqueId());
}

/* Multi threaded */
void
HgiVulkan::DestroyTexture(HgiTextureHandle* texHandle)
{
    TrashObject(texHandle, GetGarbageCollector()->GetTextureList());
}

/* Multi threaded */
HgiTextureViewHandle
HgiVulkan::_CreateTextureView(HgiTextureViewDesc const & desc)
{
    HgiTextureHandle src = HgiTextureHandle(
        new HgiVulkanTexture(this, desc), GetUniqueId());
    HgiTextureView* view = new HgiTextureView(desc);
    view->SetViewTexture(src);
    return HgiTextureViewHandle(view, GetUniqueId());
}

void
HgiVulkan::DestroyTextureView(HgiTextureViewHandle* viewHandle)
{
    // Trash the texture inside the view and invalidate the view handle.
    HgiTextureHandle texHandle = (*viewHandle)->GetViewTexture();
    TrashObject(&texHandle, GetGarbageCollector()->GetTextureList());
    (*viewHandle)->SetViewTexture(HgiTextureHandle());
    delete viewHandle->Get();
    *viewHandle = HgiTextureViewHandle();
}

/* Multi threaded */
HgiSamplerHandle
HgiVulkan::CreateSampler(HgiSamplerDesc const & desc)
{
    return HgiSamplerHandle(
        new HgiVulkanSampler(GetPrimaryDevice(), desc),
        GetUniqueId());
}

/* Multi threaded */
void
HgiVulkan::DestroySampler(HgiSamplerHandle* smpHandle)
{
    TrashObject(smpHandle, GetGarbageCollector()->GetSamplerList());
}

/* Multi threaded */
HgiBufferHandle
HgiVulkan::_CreateBuffer(HgiBufferDesc const & desc)
{
    return HgiBufferHandle(
        new HgiVulkanBuffer(this, desc),
        GetUniqueId());
}

/* Multi threaded */
void
HgiVulkan::DestroyBuffer(HgiBufferHandle* bufHandle)
{
    TrashObject(bufHandle, GetGarbageCollector()->GetBufferList());
}

/* Multi threaded */
HgiShaderFunctionHandle
HgiVulkan::CreateShaderFunction(HgiShaderFunctionDesc const& desc)
{
    return HgiShaderFunctionHandle(
        new HgiVulkanShaderFunction(GetPrimaryDevice(), this, desc,
        GetCapabilities()->GetShaderVersion()), GetUniqueId());
}

/* Multi threaded */
void
HgiVulkan::DestroyShaderFunction(HgiShaderFunctionHandle* shaderFnHandle)
{
    TrashObject(shaderFnHandle, GetGarbageCollector()->GetShaderFunctionList());
}

/* Multi threaded */
HgiShaderProgramHandle
HgiVulkan::CreateShaderProgram(HgiShaderProgramDesc const& desc)
{
    return HgiShaderProgramHandle(
        new HgiVulkanShaderProgram(GetPrimaryDevice(), desc),
        GetUniqueId());
}

/* Multi threaded */
void
HgiVulkan::DestroyShaderProgram(HgiShaderProgramHandle* shaderPrgHandle)
{
    TrashObject(shaderPrgHandle, GetGarbageCollector()->GetShaderProgramList());
}

/* Multi threaded */
HgiResourceBindingsHandle
HgiVulkan::_CreateResourceBindings(HgiResourceBindingsDesc const& desc)
{
    return HgiResourceBindingsHandle(
        new HgiVulkanResourceBindings(GetPrimaryDevice(), desc),
        GetUniqueId());
}

/* Multi threaded */
void
HgiVulkan::DestroyResourceBindings(HgiResourceBindingsHandle* resHandle)
{
    TrashObject(resHandle, GetGarbageCollector()->GetResourceBindingsList());
}

/* Multi threaded */
HgiGraphicsPipelineHandle
HgiVulkan::CreateGraphicsPipeline(HgiGraphicsPipelineDesc const& desc)
{
    return HgiGraphicsPipelineHandle(
        new HgiVulkanGraphicsPipeline(GetPrimaryDevice(), desc),
        GetUniqueId());
}

void
HgiVulkan::DestroyGraphicsPipeline(HgiGraphicsPipelineHandle* pipeHandle)
{
    TrashObject(pipeHandle, GetGarbageCollector()->GetGraphicsPipelineList());
}

/* Multi threaded */
HgiComputePipelineHandle
HgiVulkan::CreateComputePipeline(HgiComputePipelineDesc const& desc)
{
    return HgiComputePipelineHandle(
        new HgiVulkanComputePipeline(GetPrimaryDevice(), desc),
        GetUniqueId());
}

void
HgiVulkan::DestroyComputePipeline(HgiComputePipelineHandle* pipeHandle)
{
    TrashObject(pipeHandle, GetGarbageCollector()->GetComputePipelineList());
}

/* Multi threaded */
TfToken const&
HgiVulkan::GetAPIName() const {
    return HgiTokens->Vulkan;
}

/* Multi threaded */
std::string
HgiVulkan::GetDebugToolName() const {
    return _debugTool ? _debugTool->GetName() : "";
}

/* Multi threaded */
HgiVulkanCapabilities const*
HgiVulkan::GetCapabilities() const
{
    return &_device->GetDeviceCapabilities();
}


HgiIndirectCommandEncoder*
HgiVulkan::GetIndirectCommandEncoder() const
{
    return nullptr;
}

/* Single threaded */
void
HgiVulkan::StartFrame()
{
    // Please read important usage limitations for Hgi::StartFrame

    if (_frameDepth++ == 0) {
        HgiVulkanBeginQueueLabel(GetPrimaryDevice(), "Full Hydra Frame");
        if (_debugTool) {
            _debugTool->BeginFrame();
            if (TfDebug::IsEnabled(HGI_DEBUG_CAPTURE)) {
                _debugTool->BeginCapture();
            }
        }
    }
}

/* Single threaded */
void
HgiVulkan::EndFrame()
{
    // Please read important usage limitations for Hgi::EndFrame

    if (--_frameDepth == 0) {
        _EndFrameSync();
        HgiVulkanEndQueueLabel(GetPrimaryDevice());
        if (_debugTool) {
            _device->GetCommandQueue()->Flush(HgiSubmitWaitTypeNoWait);
            _debugTool->EndFrame();
            if (TfDebug::IsEnabled(HGI_DEBUG_CAPTURE)) {
                _debugTool->EndCapture();
                TfDebug::Disable(HGI_DEBUG_CAPTURE);
            }
        }
    }
}

void
HgiVulkan::GarbageCollect()
{
    if (_IsThreadConsistencyCheckEnabled()) {
        if (ARCH_UNLIKELY(_threadId != std::this_thread::get_id())) {
            TF_CODING_ERROR("Secondary thread violation");
            return;
        }
    }

    HgiVulkanDevice* device = GetPrimaryDevice();

    // Perform garbage collection for each device.
    _garbageCollector->PerformGarbageCollection(device);
}

/* Multi threaded */
HgiVulkanInstance*
HgiVulkan::GetVulkanInstance() const
{
    return _instance;
}

/* Multi threaded */
HgiVulkanDevice*
HgiVulkan::GetPrimaryDevice() const
{
    return _device;
}

/* Multi threaded */
HgiVulkanGarbageCollector*
HgiVulkan::GetGarbageCollector() const
{
    return _garbageCollector;
}

/* Single threaded */
bool
HgiVulkan::_SubmitCmds(HgiCmds* cmds, HgiSubmitWaitType wait)
{
    TRACE_FUNCTION();

    // XXX The device queue is externally synchronized so we would at minimum
    // need a mutex here to ensure only one thread submits cmds at a time.
    // However, since we currently call garbage collection here and because
    // we only have one resource command buffer, we cannot support submitting
    // cmds from secondary threads until those issues are resolved.
    if (_IsThreadConsistencyCheckEnabled()) {
        if (ARCH_UNLIKELY(_threadId != std::this_thread::get_id())) {
            TF_CODING_ERROR("Secondary threads should not submit cmds");
            return false;
        }
    }

    // Submit Cmds work
    bool result = false;
    if (cmds) {
        result = Hgi::_SubmitCmds(cmds, wait);
    }

    // XXX If client does not call StartFrame / EndFrame we perform end of frame
    // cleanup after each SubmitCmds. This is more frequent than ideal and also
    // prevents us from making SubmitCmds thread-safe.
    if (_frameDepth==0) {
        _EndFrameSync();
    }

    return result;
}

/* Single threaded */
void
HgiVulkan::_EndFrameSync()
{
    // The garbage collector and command buffer reset must happen on the
    // main-thread when no threads are recording.
    if (_IsThreadConsistencyCheckEnabled()) {
        if (ARCH_UNLIKELY(_threadId != std::this_thread::get_id())) {
            TF_CODING_ERROR("Secondary thread violation");
            return;
        }
    }

    HgiVulkanDevice* device = GetPrimaryDevice();
    HgiVulkanCommandQueue* queue = device->GetCommandQueue();

    // Reset command buffers for each device's queue.
    queue->ResetConsumedCommandBuffers();

    // Perform garbage collection for each device.
    _garbageCollector->PerformGarbageCollection(device);

    if (TfDebug::IsEnabled(HGIVULKAN_DUMP_VMA_STATS)) {
        TfDebug::Disable(HGIVULKAN_DUMP_VMA_STATS);
        device->DumpMemoryStats();
    }
}


PXR_NAMESPACE_CLOSE_SCOPE
