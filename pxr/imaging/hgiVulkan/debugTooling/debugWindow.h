//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_IMAGING_HGIVULKAN_DEBUGTOOLING_DEBUG_WINDOW_H
#define PXR_IMAGING_HGIVULKAN_DEBUGTOOLING_DEBUG_WINDOW_H

#include "pxr/pxr.h"

#include "pxr/imaging/hgiVulkan/api.h"
#include "pxr/imaging/hgiVulkan/vulkan.h"
#include "pxr/imaging/hgiVulkan/hgi.h"
#include "pxr/imaging/hgiVulkan/debugTool.h"

#include <vector>

#if defined(VK_USE_PLATFORM_WIN32_KHR)
    #include <WinDef.h>
#elif defined(VK_USE_PLATFORM_XLIB_KHR)
    #include <X11/X.h>
    #include <X11/Xlib.h>
#endif

PXR_NAMESPACE_OPEN_SCOPE

// Invisible window that can call present to signal debug tools without
// requiring integration. Ex: RenderDoc/GfxReconstruct/RGP
class HgiVulkanDebugWindow : public HgiVulkanDebugTool
{
public:
    HGIVULKAN_API
    static bool IsSupported(HgiVulkan* hgi);

    HGIVULKAN_API
    HgiVulkanDebugWindow(HgiVulkan* hgi);

    HGIVULKAN_API
    ~HgiVulkanDebugWindow() override;

    HGIVULKAN_API
    std::string GetName() override;

    void EndFrame() override;

private:
    HgiVulkan* hgi;
#if defined(VK_USE_PLATFORM_WIN32_KHR)
    HWND window;
#elif defined(VK_USE_PLATFORM_XLIB_KHR)
    Display* display;
    Window window;
#endif
    VkSurfaceKHR surface;
    VkSwapchainKHR swapchain;
    std::vector<VkImage> images;
    std::vector<VkSemaphore> semaphores;
    std::vector<VkSemaphore> syncSemaphores;
    uint32_t semaphoreIndex;
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif