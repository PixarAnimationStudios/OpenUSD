//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hgiVulkan/debugTooling/debugWindow.h"

#include "pxr/imaging/hgiVulkan/blitCmds.h"
#include "pxr/imaging/hgiVulkan/commandBuffer.h"
#include "pxr/imaging/hgiVulkan/diagnostic.h"
#include "pxr/imaging/hgiVulkan/hgi.h"
#include "pxr/imaging/hgiVulkan/instance.h"

#if defined(VK_USE_PLATFORM_WIN32_KHR)
    #include <Windows.h>
#elif defined(VK_USE_PLATFORM_XLIB_KHR)
    #include <X11/Xutil.h>
#endif

PXR_NAMESPACE_OPEN_SCOPE

bool
HgiVulkanDebugWindow::IsSupported(HgiVulkan* hgi)
{
    return hgi->GetCapabilities()->supportsNativeWindow;
}

#if defined(VK_USE_PLATFORM_WIN32_KHR)
LRESULT WINAPI
MsgProcDebug(HWND hWnd, UINT msg,
    WPARAM wParam, LPARAM lParam)
{
    return DefWindowProc(hWnd, msg, wParam, lParam);
}
#endif

HgiVulkanDebugWindow::HgiVulkanDebugWindow(HgiVulkan* hgi) :
    hgi(hgi),
    semaphoreIndex(0)
{
    VkInstance instance = hgi->GetVulkanInstance()->GetVulkanInstance();
    HgiVulkanDevice* device = hgi->GetPrimaryDevice();
    // Make Window
#if defined(VK_USE_PLATFORM_WIN32_KHR)
    WNDCLASSA wc;
    HINSTANCE hInstance = GetModuleHandle(NULL);
    const char* className = "HgiVulkan";
    if (GetClassInfo(hInstance, className, &wc) == 0) {
        ZeroMemory(&wc, sizeof(WNDCLASS));

        wc.lpfnWndProc = &DefWindowProc;
        wc.hInstance = hInstance;
        wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
        wc.hCursor = NULL;
        wc.lpszClassName = className;

        if (RegisterClassA(&wc) == 0) {
            TF_FATAL_ERROR("RegisterClass failed");
        }
    }

    DWORD flags = 0;
    DWORD exFlags = 0;

    window = CreateWindowExA(exFlags, className,
                           nullptr, flags, 100, 100, 480, 480,
                           (HWND)NULL, (HMENU)NULL, hInstance,
                           (LPVOID)NULL);
    if (window == 0) {
        TF_FATAL_ERROR("CreateWindowExA failed");
    }
    // Purposely not calling ShowWindow so window stays invisible to user.

    VkWin32SurfaceCreateInfoKHR surfaceCreateInfo;
    surfaceCreateInfo.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    surfaceCreateInfo.pNext = NULL;
    surfaceCreateInfo.flags = 0;
    surfaceCreateInfo.hinstance = hInstance;
    surfaceCreateInfo.hwnd = window;

    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkCreateWin32SurfaceKHR(instance,
            &surfaceCreateInfo,
            HgiVulkanAllocator(),
            &surface));
#elif defined(VK_USE_PLATFORM_XLIB_KHR)
    display = XOpenDisplay(NULL);
    long mask = VisualScreenMask;
    int numberOfVisuals;
    XVisualInfo infoTemplate {};
     infoTemplate.screen = DefaultScreen(display);
    XVisualInfo* info =
        XGetVisualInfo(display, mask, &infoTemplate, &numberOfVisuals);

    Colormap colorMap = 
        XCreateColormap(display, RootWindow(display, infoTemplate.screen),
            info->visual, AllocNone);

    XSetWindowAttributes windowAttribs = {};
    windowAttribs.colormap = colorMap;
    windowAttribs.event_mask = 0; // don't need any events;

    window = XCreateWindow(display, RootWindow(display, DefaultScreen(display)),
        0, 0, 480, 480, 0, info->depth, InputOutput, info->visual,
        CWColormap, &windowAttribs);

    // Purposely not calling XMap so window stays invisible to user.

    XFlush(display);

    // Make Surface
    VkXlibSurfaceCreateInfoKHR surfaceCreateInfo;
    surfaceCreateInfo.sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR;
    surfaceCreateInfo.pNext = NULL;
    surfaceCreateInfo.flags = 0;
    surfaceCreateInfo.dpy = display;
    surfaceCreateInfo.window = window;

    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkCreateXlibSurfaceKHR(instance,
            &surfaceCreateInfo,
            HgiVulkanAllocator(),
            &surface));
#endif

    VkBool32 bSupported;
    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkGetPhysicalDeviceSurfaceSupportKHR(
            device->GetVulkanPhysicalDevice(), device->GetGfxQueueFamilyIndex(),
            surface, &bSupported));
    if (!bSupported) {
        TF_FATAL_ERROR("Surfaces not supported by Graphics Queue!");
    }

    uint32_t formatCount;
    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkGetPhysicalDeviceSurfaceFormatsKHR(
            device->GetVulkanPhysicalDevice(), surface, &formatCount, nullptr));
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkGetPhysicalDeviceSurfaceFormatsKHR(
            device->GetVulkanPhysicalDevice(), surface,
            &formatCount, formats.data()));

    // Make Swapchain
    VkSurfaceCapabilitiesKHR surfaceCapabilities;
    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
            device->GetVulkanPhysicalDevice(), surface, &surfaceCapabilities));
    
    VkExtent2D swapchainExtent;
    if (surfaceCapabilities.currentExtent.width == 0xFFFFFFFF) {
        swapchainExtent.width = std::clamp((uint32_t)480, 
            surfaceCapabilities.minImageExtent.width,
            surfaceCapabilities.maxImageExtent.width);
        swapchainExtent.height = std::clamp((uint32_t)480, 
            surfaceCapabilities.minImageExtent.height,
            surfaceCapabilities.maxImageExtent.height);
    } else {
        swapchainExtent = surfaceCapabilities.currentExtent;
    }

    TF_VERIFY(surfaceCapabilities.maxImageExtent.width != 0,
        "Failed to create VK surface: maxImageExtent is 0");

    if (surfaceCapabilities.maxImageCount == 0) {
        // maxImageCount == 0 means unlimited
        surfaceCapabilities.maxImageCount = UINT32_MAX;
    }
    uint32_t swapChainImageCount = std::clamp((uint32_t)2,
        surfaceCapabilities.minImageCount, surfaceCapabilities.maxImageCount);

    // Using swapchain properties that are guarenteed to be supported.
    // If we want a native windowing solution this would need expanding
    VkSwapchainCreateInfoKHR swapchainCreateInfo = {};
    swapchainCreateInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    swapchainCreateInfo.pNext = nullptr;
    swapchainCreateInfo.surface = surface;
    swapchainCreateInfo.minImageCount = swapChainImageCount;
    swapchainCreateInfo.imageFormat = formats[0].format;
    swapchainCreateInfo.imageColorSpace = formats[0].colorSpace;
    swapchainCreateInfo.imageExtent = swapchainExtent;
    swapchainCreateInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    swapchainCreateInfo.preTransform = surfaceCapabilities.currentTransform;
    swapchainCreateInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    swapchainCreateInfo.imageArrayLayers = 1;
    swapchainCreateInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    swapchainCreateInfo.queueFamilyIndexCount = 0;
    swapchainCreateInfo.pQueueFamilyIndices = NULL;
    swapchainCreateInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    swapchainCreateInfo.clipped = true;
    swapchainCreateInfo.oldSwapchain = VK_NULL_HANDLE;

    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkCreateSwapchainKHR(device->GetVulkanDevice(),
        &swapchainCreateInfo, HgiVulkanAllocator(), &swapchain));

    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkGetSwapchainImagesKHR(device->GetVulkanDevice(),
            swapchain, &swapChainImageCount, nullptr));

    images.resize(swapChainImageCount);

    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkGetSwapchainImagesKHR(device->GetVulkanDevice(), 
            swapchain, &swapChainImageCount, images.data()));

    // We don't need VkImageViews for the swapchain images since we're only
    // using this as a debugger signal.

    semaphores.resize(swapChainImageCount);
    syncSemaphores.resize(swapChainImageCount);
    for (uint32_t i = 0; i < swapChainImageCount; i++) {
        VkSemaphoreCreateInfo semaphoreInfo;
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        semaphoreInfo.pNext = nullptr;
        semaphoreInfo.flags = 0;
        HGIVULKAN_VERIFY_VK_RESULT(
            vkCreateSemaphore(device->GetVulkanDevice(),
                &semaphoreInfo, HgiVulkanAllocator(), &semaphores[i]));
        HGIVULKAN_VERIFY_VK_RESULT(
            vkCreateSemaphore(device->GetVulkanDevice(),
                &semaphoreInfo, HgiVulkanAllocator(), &syncSemaphores[i]));
    }


    HgiBlitCmdsUniquePtr cmds = hgi->CreateBlitCmds();
    HgiVulkanBlitCmds* vkCmds = static_cast<HgiVulkanBlitCmds*>(cmds.get());
    vkCmds->InsertMemoryBarrier(HgiMemoryBarrierAll);

    VkImageMemoryBarrier barrierTemplate = {};
    barrierTemplate.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrierTemplate.srcAccessMask = 0;
    barrierTemplate.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
    barrierTemplate.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrierTemplate.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrierTemplate.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrierTemplate.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrierTemplate.image = VK_NULL_HANDLE;
    barrierTemplate.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrierTemplate.subresourceRange.baseMipLevel = 0;
    barrierTemplate.subresourceRange.levelCount = 1;
    barrierTemplate.subresourceRange.layerCount = 1;

    std::vector<VkImageMemoryBarrier> barriers(
        swapChainImageCount, barrierTemplate);
    for (uint32_t i = 0; i < swapChainImageCount; i++) {
        barriers[i].image = images[i];
    }
    vkCmdPipelineBarrier(
        vkCmds->GetCommandBuffer()->GetVulkanCommandBuffer(),
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, NULL, 0, NULL, barriers.size(), barriers.data());
    hgi->SubmitCmds(cmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);
}

HgiVulkanDebugWindow::~HgiVulkanDebugWindow()
{
    VkInstance instance = hgi->GetVulkanInstance()->GetVulkanInstance();
    HgiVulkanDevice* device = hgi->GetPrimaryDevice();
    device->WaitForIdle();
    for (VkSemaphore& semaphore : semaphores) {
        vkDestroySemaphore(device->GetVulkanDevice(), semaphore,
            HgiVulkanAllocator());
    }
    for (VkSemaphore& semaphore : syncSemaphores) {
        vkDestroySemaphore(device->GetVulkanDevice(), semaphore,
            HgiVulkanAllocator());
    }
    device->vkDestroySwapchainKHR(device->GetVulkanDevice(),
        swapchain, HgiVulkanAllocator());
    device->vkDestroySurfaceKHR(instance,
        surface, HgiVulkanAllocator());

#if defined(VK_USE_PLATFORM_WIN32_KHR)
    DestroyWindow(window);
#elif defined(VK_USE_PLATFORM_XLIB_KHR)
    XDestroyWindow(display, window);
#endif
}

std::string HgiVulkanDebugWindow::GetName()
{
    return "Debug Window";
}

void
HgiVulkanDebugWindow::EndFrame()
{
    HgiVulkanDevice* device = hgi->GetPrimaryDevice();
    uint32_t imageIndex;
    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkAcquireNextImageKHR(device->GetVulkanDevice(), swapchain,
            UINT64_MAX, semaphores[semaphoreIndex], nullptr, &imageIndex));

    // Adding a dependency on the acquire to the graphics queue, then making
    // present depend on the graphics queue to fix validation error.
    // Likely not needed, but fixes the validation error.
    HgiBlitCmdsUniquePtr cmds = hgi->CreateBlitCmds();
    HgiVulkanBlitCmds* vkCmds = static_cast<HgiVulkanBlitCmds*>(cmds.get());
    vkCmds->InsertMemoryBarrier(HgiMemoryBarrierAll);
    hgi->SubmitCmds(cmds.get(), HgiSubmitWaitTypeNoWait);
    device->GetCommandQueue()->Flush(HgiSubmitWaitTypeNoWait);
    VkPipelineStageFlags waitMask = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkSubmitInfo submitInfo = {};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.pWaitSemaphores = &semaphores[semaphoreIndex];
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitDstStageMask = &waitMask;
    submitInfo.pSignalSemaphores = &syncSemaphores[semaphoreIndex];
    submitInfo.signalSemaphoreCount = 1;

    HGIVULKAN_VERIFY_VK_RESULT(
        vkQueueSubmit(device->GetCommandQueue()->GetVulkanGraphicsQueue(),
            1, &submitInfo, VK_NULL_HANDLE));

    VkPresentInfoKHR presInfo = {};
    presInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presInfo.pNext = nullptr;
    presInfo.waitSemaphoreCount = 1;
    presInfo.pWaitSemaphores = &syncSemaphores[semaphoreIndex];
    presInfo.swapchainCount = 1;
    presInfo.pSwapchains = &swapchain;
    presInfo.pImageIndices = &imageIndex;

    HGIVULKAN_VERIFY_VK_RESULT(
        device->vkQueuePresentKHR(
            device->GetCommandQueue()->GetVulkanGraphicsQueue(), &presInfo));

    semaphoreIndex = (semaphoreIndex + 1) % semaphores.size();
}

PXR_NAMESPACE_CLOSE_SCOPE