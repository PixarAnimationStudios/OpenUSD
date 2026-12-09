# To be sure our VtVisitValue polyfill works correctly, the preprocessor must
# resolve the #include <pxr/base/vt/visitValue.h> in our identically-named
# polyfill to the real one in libpxr. But CMAKE_INCLUDE_CURRENT_DIR injects the
# cpp source directory as the first include search path. The preprocessor
# therefore finds only our polyfill and stops looking, never getting the chance
# to find the libpxr one. Setting this to OFF allows the preprocessor to resolve
# the angle-include to libpxr instead, and does not affect any other part of the
# hdPrman build. The polyfill will be removed once hdPrman drops support for
# USD versions older than 22.11.
set(CMAKE_INCLUDE_CURRENT_DIR OFF)

# Install hdPrman's headers in pxr/imaging alongside other shared
# libraries for Hydra backends, like hdSt.
set(PXR_PREFIX pxr/imaging)
set(PXR_PACKAGE hdPrman)

# RiEntryPoints.h incorrectly makes libloadprman symbols DLL import
# This is only temporary and will be removed shortly
add_definitions(-DPRMANBUILDINGAPI)

# Needed to prevent YY files trying to include unistd.h
if (WIN32)
    add_compile_definitions("YY_NO_UNISTD_H")
endif()

# TODO The pxr cmake macros don't provide a good way to link prman with link_directories
# on Linux/OSX without resorting to absolute rpath. For now, simply avoid linking
# libprman on Linux/OSX.
set(optionalLibs "")
if(WIN32)
    set( CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} /NODEFAULTLIB:libmmd.lib /NODEFAULTLIB:libirc.lib /NODEFAULTLIB:svml_dispmd.lib /NODEFAULTLIB:libdecimal.lib" )
    list(APPEND optionalLibs ${PXRCORE_LIBRARY})
    list(APPEND optionalLibs ${PRMAN_LIBRARY})
    list(APPEND optionalLibs ${PRMAN_STATS_LIBRARY})
elseif(APPLE)
    set( CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -undefined dynamic_lookup -headerpad_max_install_names" )
endif()

if(PXR_VERSION AND PXR_VERSION LESS 2508)
    list(APPEND optionalLibs ndr)
endif()

set(optionalIncludeDirs "")
set(optionalPublicClasses "")
if (${PXR_ENABLE_MATERIALX_SUPPORT})
    list(APPEND optionalLibs
        MaterialXCore
        MaterialXFormat
        MaterialXGenGlsl
        MaterialXGenOsl
        MaterialXGenShader
        MaterialXRender
        MaterialXRenderGlsl
        MaterialXRenderHw
        MaterialXRenderOsl
        usdMtlx
        hdMtlx
    )
    list(APPEND optionalPublicClasses 
        matfiltMaterialX
        pxr/imaging/hdMtlx/hdMtlx
    )

    if (${PXR_ENABLE_OSL_SUPPORT})
        if (DEFINED OSL_SHADER_INSTALL_DIR)
            add_compile_definitions(
              OSL_SHADER_INSTALL_DIR=\"${OSL_SHADER_INSTALL_DIR}\"
            )
        endif()

        list(APPEND optionalLibs ${OSL_COMP_LIBRARY})
        list(APPEND optionalIncludeDirs ${OSL_INCLUDE_DIR})
    endif()
endif()

if (${PXR_ENABLE_OPENVDB_SUPPORT})
    list(APPEND optionalLibs hioOpenVDB)
endif()

# Riley Schemas require hd/containerSchema.h (USD > 23.11)
# Remove this guard once USD <= 23.11 is no longer supported
if(PXR_VERSION AND PXR_VERSION GREATER 2311)
    list(APPEND optionalPublicClasses
        rileyCameraSchema
        rileyClippingPlaneSchema
        rileyCoordinateSystemSchema
        rileyDisplacementSchema
        rileyDisplayFilterSchema
        rileyDisplaySchema
        rileyEnergyFilterSchema
        rileyGeometryInstanceSchema
        rileyGeometryPrototypeSchema
        rileyGlobalsSchema
        rileyIntegratorSchema
        rileyLightInstanceSchema
        rileyLightShaderSchema
        rileyMaterialSchema
        rileyParamSchema
        rileyParamListSchema
        rileyPrimvarSchema
        rileyPrimvarListSchema
        rileyRenderOutputSchema
        rileyRenderTargetSchema
        rileyRenderViewSchema
        rileySampleFilterSchema
        rileyShadingNodeSchema
    )
endif()

pxr_plugin(${PXR_PACKAGE}
    LIBRARIES
        ar
        arch
        cameraUtil
        js
        plug
        pxOsd
        sdf
        sdr
        tf
        trace
        vt
        gf
        hd
        hdGp
        hdsi
        hf
        hio
        TBB::tbb
        usdRi
        usdImaging
        usdLux
        usdVol
        usdVolImaging
        work
        ${optionalLibs}

    INCLUDE_DIRS
        ${RENDERMAN_INCLUDE_DIR}
        ${optionalIncludeDirs}

    PUBLIC_CLASSES
        basisCurves
        camera
        cone
        coordSys
        coordSysPrimSceneIndexPlugin
        cylinder
        debugCodes
        dependencySceneIndexPlugin
        dependencyForwardingSceneIndexPlugin
        displayFilter
        energyFilter
        displayColorSpaceSceneIndexPlugin
        gprim
        gprimbase
        idMap
        instancer
        integrator
        light
        lightFilter
        material
        matfiltConvertPreviewMaterial
        matfiltResolveVstructs
        matfiltSceneIndexPlugins
        mesh
        meshLightResolvingSceneIndex
        meshLightResolvingSceneIndexPlugin
        points
        portalLightResolvingSceneIndexPlugin
        renderDelegate
        renderSettings
        renderTerminalOutputInvalidatingSceneIndexPlugin
        renderTerminalTimeSamplingSceneIndexPlugin
        renderingColorSpaceSceneIndexPlugin
        rixStrings
        sampleFilter
        sphere
        tetMeshConversionSceneIndexPlugin
        tokens
        volume
        volumeFilter
        xcpt
        ${optionalPublicClasses}

    PRIVATE_CLASSES
        backPlateSceneIndexPlugin
        cameraContext
        debugUtil
        extComputationPrimvarPruningSceneIndexPlugin
        fallbackMaterialsSceneIndexPlugin
        framebuffer
        idSceneIndexPlugin
        implicitSurfaceSceneIndexPlugin
        materialPrimvarTransferSceneIndexPlugin
        motionBlurSceneIndexPlugin
        particleFieldConversionSceneIndexPlugin
        pinnedCurveExpandingSceneIndexPlugin
        pxr/imaging/hdsi/pinnedCurveExpandingSceneIndex
        previewSurfacePrimvarsSceneIndexPlugin
        relationshipPathVectorConvertingSceneIndexPlugin
        renderBuffer
        renderParam
        renderPass
        renderPassPruneSceneIndexPlugin
        renderPassSceneIndex
        renderPassSceneIndexPlugin
        renderPassVisibilityAndMatteSceneIndexPlugin
        renderSettingsFilteringSceneIndexPlugin
        renderViewContext
        resourceRegistry
        retesselationSceneIndexPlugin
        rileyCameraPrim
        rileyConversionSceneIndex
        rileyCoordinateSystemPrim
        rileyClippingPlanePrim
        rileyDisplacementPrim
        rileyDisplayFilterPrim
        rileyEnergyFilterPrim
        rileyDisplayPrim
        rileyFallbackMaterial
        rileyGeometryInstancePrim
        rileyGeometryPrototypePrim
        rileyGlobalsSceneIndex
        rileyGlobalsPrim
        rileyIntegratorPrim
        rileyLightInstancePrim
        rileyLightShaderPrim
        rileyMaterialPrim
        rileyPrimBase
        rileyPrimFactory
        rileyRenderOutputPrim
        rileyRenderTargetPrim
        rileyRenderViewPrim
        rileySampleFilterPrim
        rileyTypes
        sceneIndexObserverApi
        statsListener
        statsMetrics
        worldOffsetSceneIndexPlugin
        updateObjectSettingsSceneIndex
        updateObjectSettingsSceneIndexPlugin
        utils
        pxr/imaging/hdsi/velocityMotionResolvingSceneIndex
        velocityMotionResolvingSceneIndexPlugin
        virtualStructResolvingSceneIndex

    PUBLIC_HEADERS
        api.h
        concurrentMap.h
        rileySchemaTypeDefs.h

    PRIVATE_HEADERS
        prmanArchDefs.h
        rileyIds.h
        virtualStructConditionalGrammar.tab.h

    CPPFILES
        lightLinkingSceneIndexPlugin.cpp
        renderer2SceneIndexPlugin.cpp
        rendererPlugin.cpp
        sceneIndexPluginOrdering.cpp
        virtualStructConditionalGrammar.lex.cpp
        virtualStructConditionalGrammar.tab.cpp

    RESOURCE_FILES
        plugInfo.json

    DISABLE_PRECOMPILED_HEADERS
)

# Include paths to hdPrman headers within hdPrman itself look like
# #include "hdPrman/...", so we need to augment the include paths for this library.
if(TARGET hdPrman)
    target_include_directories(${PXR_PACKAGE}
        PRIVATE
            "${PROJECT_SOURCE_DIR}/third_party/renderman/plugin"
    )

    # Add the project source directory to the front of the include search path
    # so that the "#include <pxr/base/vt/visitValue.h>" in the polyfill finds
    # the "real" header. This can be removed along with the polyfill -- see
    # comments at the top of the file.
    target_include_directories(${PXR_PACKAGE}
        BEFORE
        PRIVATE "${PROJECT_SOURCE_DIR}"
    )
    if(WIN32)
        target_compile_definitions(${PXR_PACKAGE} PRIVATE _WIN32)
    elseif(APPLE)
        target_compile_definitions(${PXR_PACKAGE} PRIVATE OSX)
    elseif(UNIX)
        target_compile_definitions(${PXR_PACKAGE} PRIVATE LINUX)
    endif()
endif()

if(WIN32 AND NOT BUILD_SHARED_LIBS)
    # XXX: Temporarily disable this test on static Windows builds
    #      due to symbol visibility issues.
else()
    pxr_build_test(testHdPrman
        LIBRARIES
            cameraUtil
            hdPrman
            hd
            usd
            usdImaging
            usdRender
            usdRiPxrImaging
            ${PXRCORE_LIBRARY}
            ${PRMAN_LIBRARY}
        CPPFILES
            testenv/testHdPrman.cpp
    )
endif()
