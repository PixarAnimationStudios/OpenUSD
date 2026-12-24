//
// Copyright 2020 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_IMAGING_HGIVULKAN_DEBUGTOOLING_DEBUG_TOOL_H
#define PXR_IMAGING_HGIVULKAN_DEBUGTOOLING_DEBUG_TOOL_H

#include "pxr/pxr.h"

#include "pxr/imaging/hgiVulkan/api.h"

#include <string>

PXR_NAMESPACE_OPEN_SCOPE

class HgiVulkan;

class HgiVulkanDebugTool
{
public:
    HGIVULKAN_API
    static
    HgiVulkanDebugTool* Create(HgiVulkan* hgi);

    HGIVULKAN_API
    virtual ~HgiVulkanDebugTool() = default;

    HGIVULKAN_API
    virtual std::string GetName() = 0;

    HGIVULKAN_API
    virtual void BeginFrame() {}

    HGIVULKAN_API
    virtual void EndFrame() {}

    HGIVULKAN_API
    virtual void BeginCapture() {}

    HGIVULKAN_API
    virtual void EndCapture() {}

protected:
    HGIVULKAN_API
    HgiVulkanDebugTool() = default;
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif