//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_IMAGING_HGIVULKAN_DEBUGTOOLING_RENDERDOC_H
#define PXR_IMAGING_HGIVULKAN_DEBUGTOOLING_RENDERDOC_H

#include "pxr/pxr.h"

#include "pxr/imaging/hgiVulkan/api.h"
#include "pxr/imaging/hgiVulkan/debugTool.h"
#include <vulkan/vulkan.h>

PXR_NAMESPACE_OPEN_SCOPE

class HgiVulkanRenderdocTool : public HgiVulkanDebugTool
{
public:
    HGIVULKAN_API
    static bool IsSupported();

    HGIVULKAN_API
    HgiVulkanRenderdocTool(VkInstance instance);

    HGIVULKAN_API
    ~HgiVulkanRenderdocTool() override = default;

    HGIVULKAN_API
    std::string GetName() override;

    HGIVULKAN_API
    void BeginCapture() override;

    HGIVULKAN_API
    void EndCapture() override;

private:
    VkInstance _instance;
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif