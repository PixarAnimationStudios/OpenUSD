//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hgiVulkan/debugTooling/renderdoc.h"

#include "pxr/base/arch/library.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/dl.h"

#include <renderdoc_app.h>

PXR_NAMESPACE_OPEN_SCOPE

static RENDERDOC_API_1_1_2 *rdoc_api = nullptr;

bool
HgiVulkanRenderdocTool::IsSupported()
{
    std::string dlerror;
#if defined(ARCH_OS_WINDOWS)
    void* mod = TfDlopen("renderdoc.dll", ARCH_LIBRARY_LAZY, &dlerror);
#else
    void* mod = TfDlopen("librenderdoc.so", ARCH_LIBRARY_LAZY, &dlerror);
#endif
    if (dlerror.empty()) {
        pRENDERDOC_GetAPI RENDERDOC_GetAPI = (pRENDERDOC_GetAPI)
            ArchLibraryGetSymbolAddress(mod, "RENDERDOC_GetAPI");
        if (RENDERDOC_GetAPI) {
            RENDERDOC_GetAPI(eRENDERDOC_API_Version_1_1_2, (void **)&rdoc_api);
            rdoc_api->MaskOverlayBits(eRENDERDOC_Overlay_None,
                eRENDERDOC_Overlay_Enabled |
                eRENDERDOC_Overlay_FrameRate |
                eRENDERDOC_Overlay_CaptureList);
            rdoc_api->SetCaptureKeys(nullptr, 0);
            rdoc_api->MaskOverlayBits(eRENDERDOC_Overlay_None, 0);
            return true;
        } else {
            TF_WARN("Unable to get symbol address for \"RENDERDOC_GetAPI\": %p", mod);
        }
    }
    return false;
}

HgiVulkanRenderdocTool::HgiVulkanRenderdocTool(VkInstance instance)
    : _instance(instance)
{}

std::string
HgiVulkanRenderdocTool::GetName()
{
    return "Renderdoc";
}

void
HgiVulkanRenderdocTool::BeginCapture()
{
    rdoc_api->StartFrameCapture(
        RENDERDOC_DEVICEPOINTER_FROM_VKINSTANCE(_instance), NULL);
}

void
HgiVulkanRenderdocTool::EndCapture()
{
    bool success = rdoc_api->EndFrameCapture(
        RENDERDOC_DEVICEPOINTER_FROM_VKINSTANCE(_instance), nullptr);
    if (success) {
        if (!rdoc_api->IsTargetControlConnected()) {
            rdoc_api->LaunchReplayUI(1, "");
        }
    }
}

PXR_NAMESPACE_CLOSE_SCOPE
