//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_IMAGING_HGIVULKAN_DEBUGTOOLING_NSIGHTGRAPHICS_H
#define PXR_IMAGING_HGIVULKAN_DEBUGTOOLING_NSIGHTGRAPHICS_H

#include "pxr/pxr.h"

#include "pxr/imaging/hgiVulkan/debugTool.h"
#include "pxr/imaging/hgiVulkan/debugTooling/debugWindow.h"

#include "pxr/imaging/hgiVulkan/api.h"
#include "pxr/imaging/hgiVulkan/vulkan.h"

PXR_NAMESPACE_OPEN_SCOPE

class HgiVulkan;

class HgiVulkanNsightGraphics : public HgiVulkanDebugTool
{
public:
    HGIVULKAN_API
    static bool IsSupported();

    HGIVULKAN_API
    HgiVulkanNsightGraphics(HgiVulkan* hgi);

    HGIVULKAN_API
    ~HgiVulkanNsightGraphics() override = default;

    HGIVULKAN_API
    std::string GetName() override;

    HGIVULKAN_API
    void BeginCapture() override;

    HGIVULKAN_API
    void EndCapture() override;

    HGIVULKAN_API
    void BeginFrame() override;

    HGIVULKAN_API
    void EndFrame() override;
private:
    HgiVulkan* _hgi;
    std::unique_ptr<HgiVulkanDebugWindow> _window;
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif