//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hgiVulkan/debugTooling/nsightGraphics.h"

#include "pxr/base/tf/unicodeUtils.h"
#include "pxr/imaging/hgiVulkan/hgi.h"

#include <NGFX_Vulkan.h>
#include <NGFX_GraphicsCapture_Vulkan.h>

#include "pxr/base/tf/diagnostic.h"

#include <algorithm>
#include <iostream>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

bool
HgiVulkanNsightGraphics::IsSupported()
{
    NGFX_SetLibraryLoadFn(NGFX_LoadLib_NoVerification);
    NGFX_GraphicsCapture_InitializeActivity_Vulkan_Params params =
        { NGFX_GraphicsCapture_InitializeActivity_Vulkan_Params_VER };
    NGFX_Result res = NGFX_GraphicsCapture_InitializeActivity_Vulkan(&params);
    return res == NGFX_Result_Success;
}

HgiVulkanNsightGraphics::HgiVulkanNsightGraphics(HgiVulkan* hgi)
    : _hgi(hgi)
{
    if (HgiVulkanDebugWindow::IsSupported(hgi)) {
        _window = std::make_unique<HgiVulkanDebugWindow>(hgi);
    }
}

std::string
HgiVulkanNsightGraphics::GetName()
{
    return "Nsight";
}

void 
HgiVulkanNsightGraphics::BeginCapture()
{
    NGFX_GraphicsCapture_StartCapture_Vulkan_Params params = 
        { NGFX_GraphicsCapture_StartCapture_Vulkan_Params_VER };
    NGFX_Result res = NGFX_GraphicsCapture_StartCapture_Vulkan(&params);
    TF_VERIFY(res == NGFX_Result_Success,
        "Error starting capture: %u", (uint)res);
}

void 
HgiVulkanNsightGraphics::EndCapture()
{
    NGFX_GraphicsCapture_StopCapture_Vulkan_Params params = 
        { NGFX_GraphicsCapture_StopCapture_Vulkan_Params_VER };
    NGFX_Result res = NGFX_GraphicsCapture_StopCapture_Vulkan(&params);
    TF_VERIFY(res == NGFX_Result_Success,
        "Error ending capture: %u", (uint)res);
}

void
HgiVulkanNsightGraphics::BeginFrame()
{
    if (_window) {
        _window->BeginFrame();
    }
}

void
HgiVulkanNsightGraphics::EndFrame()
{
    if (_window) {
        _window->EndFrame();
    }
    NGFX_FrameBoundary_Vulkan_Params params = 
        { NGFX_FrameBoundary_Vulkan_Params_VER };
    params.queue =
        _hgi->GetPrimaryDevice()->GetCommandQueue()->GetVulkanGraphicsQueue();
    NGFX_Result res = NGFX_FrameBoundary_Vulkan(&params);
    TF_VERIFY(res == NGFX_Result_Success,
        "Error sending frame boundary: %u", (uint)res);
}

PXR_NAMESPACE_CLOSE_SCOPE
