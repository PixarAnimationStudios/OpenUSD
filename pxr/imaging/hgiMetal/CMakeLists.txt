set(PXR_PREFIX pxr/imaging)
set(PXR_PACKAGE hgiMetal)

if (NOT ${PXR_BUILD_GPU_SUPPORT} OR NOT ${PXR_ENABLE_METAL_SUPPORT})
    message(STATUS
        "Skipping ${PXR_PACKAGE} because PXR_BUILD_GPU_SUPPORT or PXR_ENABLE_METAL_SUPPORT is OFF")
    return()
endif()

if (PXR_APPLE_EMBEDDED)
    set(APPLE_UI_FRAMEWORK "UIKit")
else()
    set(APPLE_UI_FRAMEWORK "AppKit")
endif()

pxr_library(hgiMetal
    LIBRARIES
        arch
        hgi
        tf
        trace
        "-framework Foundation"
        "-framework Metal"
        "-framework ${APPLE_UI_FRAMEWORK}"

    PUBLIC_HEADERS
        api.h
        blitCmds.h
        buffer.h
        capabilities.h
        computeCmds.h
        computePipeline.h
        diagnostic.h
        graphicsCmds.h
        graphicsPipeline.h
        hgi.h
        indirectCommandEncoder.h
        resourceBindings.h
        sampler.h
        shaderFunction.h
        shaderProgram.h
        stepFunctions.h
        texture.h

    PRIVATE_HEADERS
        conversions.h
        shaderGenerator.h
        shaderSection.h

    CPPFILES
        blitCmds.mm
        buffer.mm
        capabilities.mm
        computePipeline.mm
        computeCmds.mm
        conversions.mm
        diagnostic.mm
        graphicsCmds.mm
        graphicsPipeline.mm
        hgi.mm
        indirectCommandEncoder.mm
        resourceBindings.mm
        sampler.mm
        shaderFunction.mm
        shaderGenerator.mm
        shaderProgram.mm
        shaderSection.mm
        stepFunctions.mm
        texture.mm

    RESOURCE_FILES
        plugInfo.json

    DISABLE_PRECOMPILED_HEADERS
)

if (${PXR_HEADLESS_TEST_MODE})
    message(STATUS "Skipping ${PXR_PACKAGE} tests because PXR_HEADLESS_TEST_MODE is ON")
    return()
endif()

pxr_build_test(testHgiMetalWorkGroupMembers
    LIBRARIES
        hgiMetal
        hgi
        tf
        "-framework Foundation"
        "-framework Metal"
    CPPFILES
        testenv/testHgiMetalWorkGroupMembers.mm
)
pxr_register_test(testHgiMetalWorkGroupMembers
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testHgiMetalWorkGroupMembers"
    EXPECTED_RETURN_CODE 0
)
