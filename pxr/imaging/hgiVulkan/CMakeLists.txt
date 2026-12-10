set(PXR_PREFIX pxr/imaging)
set(PXR_PACKAGE hgiVulkan)

if (NOT ${PXR_BUILD_GPU_SUPPORT} OR NOT ${PXR_ENABLE_VULKAN_SUPPORT})
    message(STATUS
        "Skipping ${PXR_PACKAGE} because PXR_BUILD_GPU_SUPPORT or PXR_ENABLE_VULKAN_SUPPORT is OFF")
    return()
endif()

if (${PXR_ENABLE_VULKAN_DEBUG_WINDOW})
    if (UNIX AND NOT APPLE)
        find_package(X11 REQUIRED)
        set(VULKAN_DEBUG_WINDOW_LIBS ${X11_LIBRARIES})
    endif()
    list(APPEND DEBUG_TOOLS "debugTooling/debugWindow")
else()
    set(VULKAN_DEBUG_WINDOW_LIBS "")
endif()

if (PXR_RENDERDOC_INCLUDE_PATH)
    list(APPEND DEBUG_TOOLS "debugTooling/renderdoc")
endif()

if (PXR_NSIGHT_INCLUDE_PATH)
    list(APPEND DEBUG_TOOLS "debugTooling/nsightGraphics")
endif()

pxr_library(hgiVulkan
    LIBRARIES
        arch
        hgi
        tf
        trace
        ${VULKAN_LIBS}
        ${VULKAN_DEBUG_WINDOW_LIBS}

    PUBLIC_CLASSES
        blitCmds
        buffer
        capabilities
        commandBuffer
        commandQueue
        computeCmds
        computePipeline
        conversions
        debugTool
        descriptorSetLayouts
        device
        diagnostic
        garbageCollector
        graphicsCmds
        graphicsPipeline
        hgi
        instance
        pipelineCache
        resourceBindings
        sampler
        shaderCompiler
        shaderFunction
        shaderGenerator
        shaderProgram
        shaderSection
        texture
        vk_mem_alloc
        ${DEBUG_TOOLS}

    INCLUDE_DIRS
        ${PXR_RENDERDOC_INCLUDE_PATH}
        ${PXR_NSIGHT_INCLUDE_PATH}

    PUBLIC_HEADERS
        api.h
        vulkan.h

    PRIVATE_CLASSES
        debugCodes

    RESOURCE_FILES
        plugInfo.json
)

target_compile_definitions(hgiVulkan
    PRIVATE
        HGI_DEBUGTOOLING_RENDERDOC=$<BOOL:${PXR_RENDERDOC_INCLUDE_PATH}>
        HGI_DEBUGTOOLING_NSIGHT=$<BOOL:${PXR_NSIGHT_INCLUDE_PATH}>
        HGI_DEBUGTOOLING_DEBUG_WINDOW=$<BOOL:${PXR_ENABLE_VULKAN_DEBUG_WINDOW}>
)

if (${PXR_HEADLESS_TEST_MODE})
    message(STATUS "Skipping ${PXR_PACKAGE} tests because PXR_HEADLESS_TEST_MODE is ON")
    return()
endif()

if (APPLE)
    message(STATUS "Skipping ${PXR_PACKAGE} tests because they are currently unsupported on macOS")
    return()
endif()

pxr_build_test(testHgiVulkan
    LIBRARIES
        hgiVulkan
        hgi
        hio
        tf
    CPPFILES
        testenv/testHgiVulkan.cpp
)
pxr_register_test(testHgiVulkan
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testHgiVulkan"
    TESTENV testenv/testHgiVulkan
    IMAGE_DIFF_COMPARE
        graphicsCmdsClear.png
        srgba.png
        copyTextureToBuffer.png
        copyBufferToTexture.png
    FAIL 1
    FAIL_PERCENT 0.001
    PERCEPTUAL
    EXPECTED_RETURN_CODE 0
    ENV
        HGI_ENABLE_VULKAN=1
        HGIVULKAN_DEBUG=1
)

pxr_build_test(testHgiVulkanWorkGroupMembers
    LIBRARIES
        hgiVulkan
        hgi
        tf
        gf
    CPPFILES
        testenv/testHgiVulkanWorkGroupMembers.cpp
)
pxr_register_test(testHgiVulkanWorkGroupMembers
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testHgiVulkanWorkGroupMembers"
    EXPECTED_RETURN_CODE 0
    ENV
        HGI_ENABLE_VULKAN=1
        HGIVULKAN_DEBUG=1
)

# This test is not currently supported on static builds as it relies on 
# testHgiCommand, which is not linked in the static hgiVulkan library. 
if (BUILD_SHARED_LIBS)

pxr_register_test(testHgiVulkanCommand
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testHgiCommand --write testHgiVulkanCommand_triangle.png"
    TESTENV testenv/testHgiVulkanCommand
    IMAGE_DIFF_COMPARE
        testHgiVulkanCommand_triangle.png
    FAIL 1
    FAIL_PERCENT 0.001
    PERCEPTUAL
    EXPECTED_RETURN_CODE 0
    ENV
        HGI_ENABLE_VULKAN=1
        HGIVULKAN_DEBUG=1
        HGIVULKAN_DEBUG_VERBOSE=1
)

endif() # BUILD_SHARED_LIBS
