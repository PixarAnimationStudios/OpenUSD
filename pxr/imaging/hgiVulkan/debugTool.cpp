//
// Copyright 2020 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hgiVulkan/debugTool.h"

#include "pxr/imaging/hgiVulkan/diagnostic.h"
#include "pxr/imaging/hgiVulkan/instance.h"
#if HGI_DEBUGTOOLING_RENDERDOC
#include "pxr/imaging/hgiVulkan/debugTooling/renderdoc.h"
#endif
#if HGI_DEBUGTOOLING_NSIGHT
#include "pxr/imaging/hgiVulkan/debugTooling/nsightGraphics.h"
#endif
#if HGI_DEBUGTOOLING_DEBUG_WINDOW
#include "pxr/imaging/hgiVulkan/debugTooling/debugWindow.h"
#endif

PXR_NAMESPACE_OPEN_SCOPE

HgiVulkanDebugTool*
HgiVulkanDebugTool::Create(HgiVulkan* hgi)
{
#if HGI_DEBUGTOOLING_RENDERDOC
    if (HgiVulkanRenderdocTool::IsSupported()) {
        return new HgiVulkanRenderdocTool(
            hgi->GetVulkanInstance()->GetVulkanInstance());
    } else
#endif
#if HGI_DEBUGTOOLING_NSIGHT
    if (HgiVulkanNsightGraphics::IsSupported()) {
        return new HgiVulkanNsightGraphics(hgi);
    } else
#endif
#if HGI_DEBUGTOOLING_DEBUG_WINDOW
    if (HgiVulkanDebugWindow::IsSupported(hgi)) {
        return new HgiVulkanDebugWindow(hgi);
    } else
#endif
    { 
        return nullptr;
    }
}

PXR_NAMESPACE_CLOSE_SCOPE
