set(PXR_PREFIX pxr/usdImaging)
set(PXR_PACKAGE usdImagingGL)

if (NOT ${PXR_BUILD_GPU_SUPPORT})
    message(STATUS
        "Skipping ${PXR_PACKAGE} because PXR_BUILD_GPU_SUPPORT is OFF")
    return()
endif()

# Note: both python include directives are included for compatibility.
pxr_library(usdImagingGL
    LIBRARIES
        gf
        tf
        plug
        trace
        vt
        work
        hio
        garch
        glf
        hd
        hdGp
        hdsi
        hdx
        pxOsd
        sdf
        sdr
        usd
        usdGeom
        usdHydra
        usdShade
        usdImaging
        ar

    PUBLIC_CLASSES
        engine
        renderParams

    PUBLIC_HEADERS
        api.h
        rendererSettings.h
        version.h

    PRIVATE_HEADERS
        unitTestGLDrawing.h

    PYMODULE_CPPFILES
        module.cpp
        wrapEngine.cpp
        wrapRenderParams.cpp
        wrapRendererCommands.cpp
        wrapRendererSettings.cpp

    PYMODULE_FILES
        __init__.py

    RESOURCE_FILES
        plugInfo.json
)

#
# C++ tests - Only build on all platforms for now.
#
set(TEST_LIBS
        "arch"
        "garch"
        "glf"
        "hd"
        "sdf"
        "tf"
        "usd"
        "usdUtils"
        "usdImaging"
        "usdImagingGL")

pxr_build_test(testUsdImagingGLBasicDrawing
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLBasicDrawing.cpp
)

pxr_build_test(testUsdImagingGLHighlight
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLHighlight.cpp
)

pxr_build_test(testUsdImagingGLPickAndHighlight
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLPickAndHighlight.cpp
)

pxr_build_test(testUsdImagingGLInstancePicking
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLInstancePicking.cpp
)

pxr_build_test(testUsdImagingGLPurpose
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLPurpose.cpp
)

pxr_build_test(testUsdImagingGLResync
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLResync.cpp
)

pxr_build_test(testUsdImagingGLSublayerOperations
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLSublayerOperations.cpp
)

pxr_build_test(testUsdImagingGLSurfaceShader
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLSurfaceShader.cpp
)

pxr_build_test(testUsdImagingGLTaskController
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLTaskController.cpp
)

pxr_build_test(testUsdImagingGLTextureResync
    LIBRARIES
        ${TEST_LIBS}
    CPPFILES
        unitTestGLDrawing.cpp
        testenv/testUsdImagingGLTextureResync.cpp
)

if (${PXR_HEADLESS_TEST_MODE})
    message(STATUS "Skipping ${PXR_PACKAGE} tests because PXR_HEADLESS_TEST_MODE is ON")
    return()
endif()

# usdImagingGL tests require plugin mechanism to find different renderer
# plugins, which we do not support for static build configurations due to
# potential conflict in client applications linking against static build USD
if (NOT BUILD_SHARED_LIBS)
    message(STATUS "Skipping ${PXR_PACKAGE} tests on static build configuration")
    return()
endif()

#
# Register tests that don't depend on build configuration or external libraries
# (such as MaterialX, OpenVDB, PTEX).
#
pxr_register_test(testUsdImagingGLBackPlate
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -offscreen -camera /cam -times 0 1 2 3 -stage scene.usda -write testUsdImagingGLBackPlate_baseline.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBackPlate_baseline_000.png
        testUsdImagingGLBackPlate_baseline_001.png
        testUsdImagingGLBackPlate_baseline_002.png
        testUsdImagingGLBackPlate_baseline_003.png
    FAIL 0.02
    FAIL_PERCENT 0.4
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBackPlate
)

pxr_register_test(testUsdImagingGLBackPlate_changingCam
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -offscreen -camera /cam -times 0 1 2 -stage changingCam.usda -write testUsdImagingGLBackPlate_changingCam.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBackPlate_changingCam_000.png
        testUsdImagingGLBackPlate_changingCam_001.png
        testUsdImagingGLBackPlate_changingCam_002.png
    FAIL 0.01
    FAIL_PERCENT 0.02
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBackPlate
)

pxr_register_test(testUsdImagingGLBasicDrawing
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage basicDrawing/basicDrawing.usda -write testUsdImagingGLBasicDrawing.png"
    TESTENV testenv/testUsdImagingGLBasicDrawing
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawing.png
    FAIL 0.2
    FAIL_PERCENT 1.0
    EXPECTED_RETURN_CODE 0
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLBasicDrawing_refined
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -complexity 1.1 -stage basicDrawing/basicDrawing.usda -write testUsdImagingGLBasicDrawing_refined.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawing_refined.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicDrawing
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLBasicDrawing_leftHanded
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -shading wireOnSurface -stage basicDrawing/leftHanded.usda -write testUsdImagingGLBasicDrawing_leftHanded.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawing_leftHanded.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicDrawing
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLBasicDrawing_clipped
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage basicDrawing/basicDrawing.usda -clipPlane 1 0 0 0 -frameAll -write testUsdImagingGLBasicDrawing_clipped.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawing_clipped.png
    FAIL 1
    FAIL_PERCENT 0.9
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicDrawing
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

if (NOT APPLE)
pxr_register_test(testUsdImagingGLBasicDrawing_id
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -rendererAov primId -stage basicDrawing/shaders.usd -frameAll -write testUsdImagingGLBasicDrawing_id.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawing_id.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicDrawing
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)
endif()

pxr_register_test(testUsdImagingGLBasicDrawing_subdivTags
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage subdivTags.usda -frameAll -lighting -write testUsdImagingGLBasicDrawing_subdivTags.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawing_subdivTags.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicDrawing
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLBasicDrawing_subdivTagsRefined
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage subdivTags.usda -frameAll -lighting -complexity 1.4 -write testUsdImagingGLBasicDrawing_subdivTagsRefined.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawing_subdivTagsRefined.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicDrawing
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLBasicDrawing_inputShaderEncoding
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage basicDrawing/newInputShaderEncoding.usd -frameAll -lighting -write testUsdImagingGLBasicDrawing_inputShaderEncoding.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawing_inputShaderEncoding.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicDrawing
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLBasicDrawing_textureChannels
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage basicDrawing/textureChannels.usd -frameAll -lighting -write testUsdImagingGLBasicDrawing_textureChannels.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawing_textureChannels.png
    FAIL 0.01
    FAIL_PERCENT 1
    WARN 0.02
    WARN_PERCENT 0.05
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicDrawing
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLBasicDrawingNonBindless_batch
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -offscreen -stage shaders-batch.usda -frameAll -write testUsdImagingGLBasicDrawingNonBindless_batch.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicDrawingNonBindless_batch.png
    FAIL 1
    FAIL_PERCENT 1.4
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicDrawingNonBindless
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)

pxr_register_test(testUsdImagingGLBasicLighting
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage basicDrawing.usda -write testUsdImagingGLBasicLighting.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicLighting.png
    FAIL 0.5
    FAIL_PERCENT 1.0
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicLighting
)

pxr_register_test(testUsdImagingGLBasicLighting_refined
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -complexity 1.1 -lighting -stage basicDrawing.usda -write testUsdImagingGLBasicLighting_refined.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasicLighting_refined.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasicLighting
)

pxr_register_test(testUsdImagingGLCurves
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage basicCurves.usda -write testUsdImagingGLCurves.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLCurves.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCurves
)

pxr_register_test(testUsdImagingGLCurves_refined
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -complexity 1.1 -stage basicCurves.usda -write testUsdImagingGLCurves_refined.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLCurves_refined.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCurves
)

pxr_register_test(testUsdImagingGLCurves_moreCurves
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage moreCurves.usda -camlight -shading smooth -write testUsdImagingGL_moreCurves.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGL_moreCurves.png
    FAIL 1
    FAIL_PERCENT 0.5
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCurves
)

pxr_register_test(testUsdImagingGLCurves_moreCurves_refined
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -complexity 1.1 -stage moreCurves.usda -camlight -shading smooth -write testUsdImagingGL_moreCurves_refined.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGL_moreCurves_refined.png
    FAIL 1
    FAIL_PERCENT 0.9
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCurves
)

pxr_register_test(testUsdImagingGLCurves_moreCurves_faketubes
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -complexity 1.2 -stage moreCurves.usda -camlight -shading smooth -write testUsdImagingGL_moreCurves_faketubes.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGL_moreCurves_faketubes.png
    FAIL 1
    FAIL_PERCENT 0.9
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCurves
)

pxr_register_test(testUsdImagingGLCurves_moreCurves_tubes
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -complexity 1.3 -stage moreCurves.usda -camlight  -shading smooth -write testUsdImagingGL_moreCurves_tubes.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGL_moreCurves_tubes.png
    FAIL 1
    FAIL_PERCENT 0.9
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCurves
)

pxr_register_test(testUsdImagingGLCurves_pinnedCurves
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -complexity 1.3 -stage pinnedCurves.usda -camlight  -shading smooth -write testUsdImagingGL_pinnedCurves.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGL_pinnedCurves.png
    FAIL 1
    FAIL_PERCENT 0.2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCurves
)

pxr_register_test(testUsdImagingGLPoints
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage points.usda -widgetSize 640 480 -write testUsdImagingGLPoints.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPoints.png
    FAIL 1
    FAIL_PERCENT 0.9
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPoints
)

pxr_register_test(testUsdImagingGLPoints_clipped
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage points.usda -widgetSize 640 480 -clipPlane -1 0 0 0 -frameAll -write testUsdImagingGLPoints_clipped.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPoints_clipped.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPoints
)

pxr_register_test(testUsdImagingGLPoints_zoom
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage points.usda -dataWindow 0 0 639 479 -displayWindow -320 -240 1280 960 -frameAll -write testUsdImagingGLPoints_zoom.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPoints_zoom.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPoints
)

pxr_register_test(testUsdImagingGLPoints_zoom_pan
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage points.usda -dataWindow 0 0 639 479 -displayWindow -620 -240 1280 960 -frameAll -write testUsdImagingGLPoints_zoom_pan.png"
    IMAGE_DIFF_COMPARE
    testUsdImagingGLPoints_zoom_pan.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPoints
)

pxr_register_test(testUsdImagingGLDomeLight_ZupFront
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -camera /Scene/FrontCamera -stage domeLightZup.usda -write testUsdImagingGLDomeLight_ZupFront.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_ZupFront.png
    FAIL_PERCENT 0.005
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_ZupBack
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -camera /Scene/BackCamera -stage domeLightZup.usda -write testUsdImagingGLDomeLight_ZupBack.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_ZupBack.png
    FAIL_PERCENT 0.006
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_YupFront
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -camera /Scene/FrontCamera -stage domeLightYup.usda -write testUsdImagingGLDomeLight_YupFront.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_YupFront.png
    FAIL_PERCENT 0.01
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_YupBack
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -camera /Scene/BackCamera -stage domeLightYup.usda -write testUsdImagingGLDomeLight_YupBack.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_YupBack.png
    FAIL_PERCENT 0.003
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_multi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -stage multiDomeLights.usda -write testUsdImagingGLDomeLight_multi.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_multi.png
    FAIL_PERCENT 0.001
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_metallic
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -stage sphereMetallic.usda -write testUsdImagingGLDomeLight_metallic.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_metallic.png
    FAIL_PERCENT 0.001
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_rough
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -stage sphereRough.usda -write testUsdImagingGLDomeLight_rough.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_rough.png
    FAIL_PERCENT 0.005
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_grid
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -stage sphereGrid.usda -write testUsdImagingGLDomeLight_grid.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_grid.png
    FAIL_PERCENT 0.5
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_metallic_specwf
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -stage sphereMetallic_specwf.usda -write testUsdImagingGLDomeLight_metallic_specwf.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_metallic_specwf.png
    FAIL_PERCENT 0.4
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_grid_specwf
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -stage sphereGrid_specwf.usda -write testUsdImagingGLDomeLight_grid_specwf.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_grid_specwf.png
    FAIL_PERCENT 0.6
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDomeLight_invis
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -sceneLights -shading smooth -complexity 1.3 -stage invisDome.usda -write testUsdImagingGLDomeLight_invis.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDomeLight_invis.png
    FAIL_PERCENT 0.2
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLight
)

pxr_register_test(testUsdImagingGLDoubleSided
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage doubleSided2.usda -write testUsdImagingGLDoubleSided.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDoubleSided.png
    FAIL 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLDoubleSided
)

pxr_register_test(testUsdImagingGLExtents
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -stage testExtents.usda -write testUsdImagingGLExtents.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLExtents.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLExtents
)

pxr_register_test(testUsdImagingGLImplicits
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -shading wireOnSurface -frameAll -stage implicits.usda -write testUsdImagingGLImplicits.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLImplicits.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLImplicits
)

pxr_register_test(testUsdImagingGLImplicits_refined
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -shading wireOnSurface -complexity 1.1 -frameAll -stage implicits.usda -write testUsdImagingGLImplicits_refined.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLImplicits_refined.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLImplicits
)

pxr_register_test(testUsdImagingGLNativeImplicits_intersectingImplicits
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage intersectingImplicits.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_intersectingImplicits.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_intersectingImplicits.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_animatedImplicits
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -times 1 2 3 -stage animatedImplicits.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_animatedImplicits.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_animatedImplicits_001.png
        testUsdImagingGLNativeImplicits_animatedImplicits_002.png
        testUsdImagingGLNativeImplicits_animatedImplicits_003.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_planeIntersectionsWithImplicits
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage planeIntersectionsWithImplicits.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_planeIntersectionsWithImplicits.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_planeIntersectionsWithImplicits.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_implicitsWithOrthoCam
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage implicitsWithOrthoCam.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_implicitsWithOrthoCam.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_implicitsWithOrthoCam.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_implicitsWireframe
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wire -times 1 2 3 -stage intersectingImplicits.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_implicitsWireframe.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_implicitsWireframe_001.png
        testUsdImagingGLNativeImplicits_implicitsWireframe_002.png
        testUsdImagingGLNativeImplicits_implicitsWireframe_003.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_implicitsWireOnSurf
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wireOnSurface -times 1 2 3 -stage intersectingImplicits.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_implicitsWireOnSurf.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_implicitsWireOnSurf_001.png
        testUsdImagingGLNativeImplicits_implicitsWireOnSurf_002.png
        testUsdImagingGLNativeImplicits_implicitsWireOnSurf_003.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_implicitsWireframePlaneIntersections
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wire -stage planeIntersectionsWithImplicits.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_implicitsWireframePlaneIntersections.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_implicitsWireframePlaneIntersections.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_implicitsWireOnSurfPlaneIntersections
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wireOnSurface -stage planeIntersectionsWithImplicits.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_implicitsWireOnSurfPlaneIntersections.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_implicitsWireOnSurfPlaneIntersections.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_implicitsWireframeOrthoCam
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wire -stage implicitsWithOrthoCam.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_implicitsWireframeOrthoCam.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_implicitsWireframeOrthoCam.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_implicitsWireOnSurfOrthoCam
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wireOnSurface -stage implicitsWithOrthoCam.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_implicitsWireOnSurfOrthoCam.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_implicitsWireOnSurfOrthoCam.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_capsuleBackfaceCullWireframe
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle back -offscreen -lighting -shading wire -stage capsuleInsideCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_capsuleBackfaceCullWireframe.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_capsuleBackfaceCullWireframe.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_capsuleBackfaceCullWireOnSurf
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle back -offscreen -lighting -shading wireOnSurface -stage capsuleInsideCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_capsuleBackfaceCullWireOnSurf.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_capsuleBackfaceCullWireOnSurf.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_capsuleFrontfaceCullWireframe
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle front -offscreen -lighting -shading wire -stage capsuleInsideCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_capsuleFrontfaceCullWireframe.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_capsuleFrontfaceCullWireframe.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_capsuleFrontfaceCullWireOnSurf
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle front -offscreen -lighting -shading wireOnSurface -stage capsuleInsideCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_capsuleFrontfaceCullWireOnSurf.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_capsuleFrontfaceCullWireOnSurf.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_sphereBehindEyeWireframe
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wire -stage sphereBehindEye.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_sphereBehindEyeWireframe.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_sphereBehindEyeWireframe.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_sphereBehindEyeWireOnSurf
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wireOnSurface -stage sphereBehindEye.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_sphereBehindEyeWireOnSurf.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_sphereBehindEyeWireOnSurf.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_clippedCapsuleWireframe
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wire -times 1 2 3 4 5 -stage clippedCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_clippedCapsuleWireframe.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_clippedCapsuleWireframe_001.png
        testUsdImagingGLNativeImplicits_clippedCapsuleWireframe_002.png
        testUsdImagingGLNativeImplicits_clippedCapsuleWireframe_003.png
        testUsdImagingGLNativeImplicits_clippedCapsuleWireframe_004.png
        testUsdImagingGLNativeImplicits_clippedCapsuleWireframe_005.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_clippedCapsuleWireOnSurf
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wireOnSurface -times 1 2 3 4 5 -stage clippedCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_clippedCapsuleWireOnSurf.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_clippedCapsuleWireOnSurf_001.png
        testUsdImagingGLNativeImplicits_clippedCapsuleWireOnSurf_002.png
        testUsdImagingGLNativeImplicits_clippedCapsuleWireOnSurf_003.png
        testUsdImagingGLNativeImplicits_clippedCapsuleWireOnSurf_004.png
        testUsdImagingGLNativeImplicits_clippedCapsuleWireOnSurf_005.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_piCapsulesWireframe
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wire -stage piCapsules.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_piCapsulesWireframe.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_piCapsulesWireframe.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_piCapsulesWireOnSurf
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading wireOnSurface -stage piCapsules.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_piCapsulesWireOnSurf.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_piCapsulesWireOnSurf.png
    FAIL_PERCENT 0.25
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_points
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading points -stage intersectingImplicits.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_points.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_points.png
    FAIL_PERCENT 0.02
    FAIL 0.05
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_pointsClipped
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading points -stage intersectingImplicitsClipped.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_pointsClipped.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_pointsClipped.png
    FAIL_PERCENT 0.01
    FAIL 0.05
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_piSpheres
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage piSpheres.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_piSpheres.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_piSpheres.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_niSpheres
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage niSpheres.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_niSpheres.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_niSpheres.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_sphereInsideSphere
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage sphereInsideSphere.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_sphereInsideSphere.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_sphereInsideSphere.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_sphereBackfaceCull
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle back -offscreen -lighting -stage sphereInsideSphere.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_sphereBackfaceCull.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_sphereBackfaceCull.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_sphereFrontfaceCull
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle front -offscreen -lighting -stage sphereInsideSphere.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_sphereFrontfaceCull.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_sphereFrontfaceCull.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_sphereBehindEye
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage sphereBehindEye.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_sphereBehindEye.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_sphereBehindEye.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_clippedSphere
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -times 1 2 3 4 5 -stage clippedSphere.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_clippedSphere.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_clippedSphere_001.png
        testUsdImagingGLNativeImplicits_clippedSphere_002.png
        testUsdImagingGLNativeImplicits_clippedSphere_003.png
        testUsdImagingGLNativeImplicits_clippedSphere_004.png
        testUsdImagingGLNativeImplicits_clippedSphere_005.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_simpleSphere
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage simpleSphere.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_simpleSphere.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_simpleSphere.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_transformedSphere
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage transformedSphere.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_transformedSphere.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_transformedSphere.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_instancedSpheres1Level
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage instancedSpheres1Level.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_instancedSpheres1Level.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_instancedSpheres1Level.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_instancedSpheres2Levels
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage instancedSpheres2Levels.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_instancedSpheres2Levels.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_instancedSpheres2Levels.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_instancedSpheres3Levels
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage instancedSpheres3Levels.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_instancedSpheres3Levels.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_instancedSpheres3Levels.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_piConicalFrustums
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage piConicalFrustums.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_piConicalFrustums.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_piConicalFrustums.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_niConicalFrustums
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage niConicalFrustums.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_niConicalFrustums.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_niConicalFrustums.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_conicalFrustumInsideConicalFrustum
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage conicalFrustumInsideConicalFrustum.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_conicalFrustumInsideConicalFrustum.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_conicalFrustumInsideConicalFrustum.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_conicalFrustumBackfaceCull
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle back -offscreen -lighting -stage conicalFrustumInsideConicalFrustum.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_conicalFrustumBackfaceCull.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_conicalFrustumBackfaceCull.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_conicalFrustumFrontfaceCull
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle front -offscreen -lighting -stage conicalFrustumInsideConicalFrustum.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_conicalFrustumFrontfaceCull.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_conicalFrustumFrontfaceCull.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_clippedConicalFrustum
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -times 1 2 3 4 5 -stage clippedConicalFrustum.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_clippedConicalFrustum.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_clippedConicalFrustum_001.png
        testUsdImagingGLNativeImplicits_clippedConicalFrustum_002.png
        testUsdImagingGLNativeImplicits_clippedConicalFrustum_003.png
        testUsdImagingGLNativeImplicits_clippedConicalFrustum_004.png
        testUsdImagingGLNativeImplicits_clippedConicalFrustum_005.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_simpleConicalFrustums
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage simpleConicalFrustums.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_simpleConicalFrustums.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_simpleConicalFrustums.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_simpleCapsules
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage simpleCapsules.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_simpleCapsules.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_simpleCapsules.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_clippedCapsule
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -times 1 2 3 4 5 -stage clippedCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_clippedCapsule.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_clippedCapsule_001.png
        testUsdImagingGLNativeImplicits_clippedCapsule_002.png
        testUsdImagingGLNativeImplicits_clippedCapsule_003.png
        testUsdImagingGLNativeImplicits_clippedCapsule_004.png
        testUsdImagingGLNativeImplicits_clippedCapsule_005.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_capsuleInsideCapsule
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage capsuleInsideCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_capsuleInsideCapsule.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_capsuleInsideCapsule.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_capsuleBackfaceCull
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle back -offscreen -lighting -stage capsuleInsideCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_capsuleBackfaceCull.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_capsuleBackfaceCull.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_capsuleFrontfaceCull
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle front -offscreen -lighting -stage capsuleInsideCapsule.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_capsuleFrontfaceCull.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_capsuleFrontfaceCull.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_piCapsules
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage piCapsules.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_piCapsules.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_piCapsules.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLNativeImplicits_niCapsules
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage niCapsules.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_niCapsules.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNativeImplicits_niCapsules.png
    FAIL_PERCENT 0.05
    FAIL 0.2
    TESTENV testenv/testUsdImagingGLNativeImplicits
    ENV
        HDST_ENABLE_NATIVE_IMPLICITS=1
)

pxr_register_test(testUsdImagingGLHoleFaces
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -stage holeFaces.usda -write testUsdImagingGLHoleFaces.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLHoleFaces.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLHoleFaces
)

pxr_register_test(testUsdImagingGLSubdivision_1_1
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -stage subdivMesh.usda -write testUsdImagingGLSubdivision_1_1.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSubdivision_1_1.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSubdivisionOsd3
)

pxr_register_test(testUsdImagingGLSubdivision_1_2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.2 -offscreen -lighting -stage subdivMesh.usda -write testUsdImagingGLSubdivision_1_2.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSubdivision_1_2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSubdivisionOsd3
)

pxr_register_test(testUsdImagingGLSubdivision_1_3
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.3 -offscreen -lighting -stage subdivMesh.usda -write testUsdImagingGLSubdivision_1_3.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSubdivision_1_3.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSubdivisionOsd3
)

pxr_register_test(testUsdImagingGLSubdivision_lefthanded_1_1
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -frameAll -cullStyle back -offscreen -lighting -stage lefthandedMesh.usda -write testUsdImagingGLSubdivision_lefthanded_1_1.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSubdivision_lefthanded_1_1.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSubdivisionOsd3
)

pxr_register_test(testUsdImagingGLSubdivision_lefthanded_1_2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.2 -frameAll -cullStyle back -offscreen -lighting -stage lefthandedMesh.usda -write testUsdImagingGLSubdivision_lefthanded_1_2.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSubdivision_lefthanded_1_2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSubdivisionOsd3
)

pxr_register_test(testUsdImagingGLComplexityOsd3
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexities 1.0 1.1 1.2 -offscreen -lighting -stage subdivMesh.usda -write testUsdImagingGLComplexity.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLComplexity_1.png
        testUsdImagingGLComplexity_1.1.png
        testUsdImagingGLComplexity_1.2.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLComplexityOsd3
)

pxr_register_test(testUsdImagingGLBasisCurvesWithColor
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexities 1.0 1.1 1.2 1.3 -offscreen -frameAll -stage curveWithVertexColor.usda -write testUsdImagingGLBasisCurvesWithColor.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasisCurvesWithColor_1.png
        testUsdImagingGLBasisCurvesWithColor_1.1.png
        testUsdImagingGLBasisCurvesWithColor_1.2.png
        testUsdImagingGLBasisCurvesWithColor_1.3.png
    FAIL .05
    FAIL_PERCENT .1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasisCurvesWithColor
)

pxr_register_test(testUsdImagingGLBasisCurvesWithScale
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexities 1.1 -offscreen -lighting -stage curve-scales-flat.usd -write testUsdImagingGLBasisCurvesWithScale.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasisCurvesWithScale_1.1.png
    FAIL .05
    FAIL_PERCENT .3
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasisCurvesWithScale
)

pxr_register_test(testUsdImagingGLBasisCurvesWithNormals
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexities 1.1 -frameAll -offscreen -lighting -stage curve-authored-normals.usd -write testUsdImagingGLBasisCurvesWithNormals.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasisCurvesWithNormals_1.1.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasisCurvesWithNormals
)

pxr_register_test(testUsdImagingGLSubdivisionSchemeNone
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -complexities 1.0 1.3 -offscreen -lighting -stage ring.usda -write testUsdImagingGLSubdivisionSchemeNone.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSubdivisionSchemeNone_1.png
        testUsdImagingGLSubdivisionSchemeNone_1.3.png
    FAIL 0.3
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSubdivisionSchemeNone
)

pxr_register_test(testUsdImagingGLSubdivisionSchemeNone_NoLights
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -complexities 1.0 1.3 -offscreen -shading wireOnSurface -stage ring.usda -write testUsdImagingGLSubdivisionSchemeNone_NoLights.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSubdivisionSchemeNone_NoLights_1.png
        testUsdImagingGLSubdivisionSchemeNone_NoLights_1.3.png
    FAIL 0.2
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSubdivisionSchemeNone
)

pxr_register_test(testUsdImagingGLVaryingTopology
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -times 1 2 3 -stage varying.usda -write testUsdImagingGLVaryingTopology.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLVaryingTopology_001.png
        testUsdImagingGLVaryingTopology_002.png
        testUsdImagingGLVaryingTopology_003.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLVaryingTopology
)

pxr_register_test(testUsdImagingGLVaryingSharedMeshTopology
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -camlight -times 1 2 3 1 2 3 -stage meshVaryingTopologyWithSharing.usda -camera /MainCamera -write testUsdImagingGLVaryingSharedMeshTopology.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLVaryingSharedMeshTopology_001.png
        testUsdImagingGLVaryingSharedMeshTopology_002.png
        testUsdImagingGLVaryingSharedMeshTopology_003.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLVaryingSharedMeshTopology
)

pxr_register_test(testUsdImagingGLEmptyMesh
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -times 1 5 3 7 -stage test.usda -write testUsdImagingGLEmptyMesh.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLEmptyMesh_001.png
        testUsdImagingGLEmptyMesh_005.png
        testUsdImagingGLEmptyMesh_003.png
        testUsdImagingGLEmptyMesh_007.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLEmptyMesh
)

pxr_register_test(testUsdImagingGLTetMesh
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading flat -offscreen -times 0 10 -stage tetMesh.usda -camera /Camera -write testUsdImagingGLTetMesh.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLTetMesh_000.png
        testUsdImagingGLTetMesh_010.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLTetMesh
)

pxr_register_test(testUsdImagingGLTetMesh_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading flat -offscreen -times 0 10 -stage tetMesh.usda -camera /Camera -write testUsdImagingGLTetMesh.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLTetMesh_000.png
        testUsdImagingGLTetMesh_010.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLTetMesh
)

pxr_register_test(testUsdImagingGLPrimitiveDrawing
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage primitives.usda -write testUsdImagingGLPrimitiveDrawing.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPrimitiveDrawing.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimitiveDrawing
)

pxr_register_test(testUsdImagingGLFlatShading
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -shading flat -stage primitives.usda -write testUsdImagingGLFlatShading.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFlatShading.png
    FAIL 0.1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFlatShading
)

pxr_register_test(testUsdImagingGLShadeMaterial
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage coloredCubes.usda -write testUsdImagingGLShadeMaterial.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLShadeMaterial.png
    FAIL 0.3
    FAIL_PERCENT 0.9
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLShadeMaterial
)

pxr_register_test(testUsdImagingGLSphere
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage sphere.usda -camera /main_cam -times 1 6 10 -write testUsdImagingGLSphere.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSphere_001.png
        testUsdImagingGLSphere_010.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSphere
)

pxr_register_test(testUsdImagingGLSphere_transformed
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage transformedSphere.usda -camera /main_cam -write testUsdImagingGLSphere_transformed.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSphere_transformed.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSphere
)

pxr_register_test(testUsdImagingGLNurbsCurves
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -times 0 50 150 -stage testCurves.usda -write testUsdImagingGLNurbsCurves.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNurbsCurves_000.png
        testUsdImagingGLNurbsCurves_050.png
        testUsdImagingGLNurbsCurves_150.png
    FAIL .05
    FAIL_PERCENT .3
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLNurbsCurves
)

pxr_register_test(testUsdImagingGLNurbsCurves_refined
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -times 0 50 150 -complexity 1.1 -stage testCurves.usda -write testUsdImagingGLNurbsCurves_refined.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNurbsCurves_refined_000.png
        testUsdImagingGLNurbsCurves_refined_050.png
        testUsdImagingGLNurbsCurves_refined_150.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLNurbsCurves
)

pxr_register_test(testUsdImagingGLNurbsPatch
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -stage bendyNurbs.usda -camera /main_cam -times 1 5 10 -write testUsdImagingGLNurbsPatch.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNurbsPatch_001.png
        testUsdImagingGLNurbsPatch_005.png
        testUsdImagingGLNurbsPatch_010.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLNurbsPatch
)

pxr_register_test(testUsdImagingGLFramingBBox_proxy
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -stage framing.usda -write testUsdImagingGLFramingBBox_proxy.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFramingBBox_proxy.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFramingBBox
)

pxr_register_test(testUsdImagingGLFramingBBox_proxy_render
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -stage framing.usda -renderPurpose show -write testUsdImagingGLFramingBBox_proxy_render.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFramingBBox_proxy_render.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFramingBBox
)

pxr_register_test(testUsdImagingGLInstancing_instancedCubes
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage instancedCubes.usda -write testUsdImagingGLInstancing_instancedCubes.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_instancedCubes.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_instancedCubes2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage instancedCubes2.usda -write testUsdImagingGLInstancing_instancedCubes2.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_instancedCubes2.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_instancedCubes2NoInstancing
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage instancedCubes2NoInstancing.usda -write testUsdImagingGLInstancing_instancedCubes2NoInstancing.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_instancedCubes2NoInstancing.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_nestedInstancedCubes
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -stage nestedInstancedCubes.usda -write testUsdImagingGLInstancing_nestedInstancedCubes.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_nestedInstancedCubes.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_ni_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage ni_pi.usda -write testUsdImagingGLInstancing_ni_pi.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_ni_pi.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_internal_ni
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage internal_ni.usda -write testUsdImagingGLInstancing_internal_ni.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_internal_ni.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_pi_ni_xform
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -camera /main_cam -lighting -stage pi_ni_xform.usda -write testUsdImagingGLInstancing_pi_ni_xform.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_pi_ni_xform.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_SceneIndex_instancedCubes
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage instancedCubes.usda -write testUsdImagingGLInstancing_instancedCubes.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_instancedCubes.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_SceneIndex_instancedCubes2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage instancedCubes2.usda -write testUsdImagingGLInstancing_instancedCubes2.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_instancedCubes2.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_SceneIndex_instancedCubes2NoInstancing
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage instancedCubes2NoInstancing.usda -write testUsdImagingGLInstancing_instancedCubes2NoInstancing.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_instancedCubes2NoInstancing.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_SceneIndex_nestedInstancedCubes
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -stage nestedInstancedCubes.usda -write testUsdImagingGLInstancing_nestedInstancedCubes.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_nestedInstancedCubes.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_SceneIndex_ni_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage ni_pi.usda -write testUsdImagingGLInstancing_ni_pi.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_ni_pi.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_SceneIndex_internal_ni
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage internal_ni.usda -write testUsdImagingGLInstancing_internal_ni.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_internal_ni.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_SceneIndex_pi_ni_xform
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -camera /main_cam -lighting -stage pi_ni_xform.usda -write testUsdImagingGLInstancing_pi_ni_xform.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancing_pi_ni_xform.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)

pxr_register_test(testUsdImagingGLInstancing_SceneIndex_pi_outside
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -camera /main_cam -stage usd-12231/pi_outside.usda -write usd-12231/testUsdImagingGLInstancing_pi_outside.png"
    IMAGE_DIFF_COMPARE
        usd-12231/testUsdImagingGLInstancing_pi_outside.png
    FAIL 0.01
    FAIL_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancing
)


# Disabled for now because of a bug in usdImaging 2.0.
#
#pxr_register_test(testUsdImagingGLInstancing_SceneIndex_ni_pi_outside
#    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -camera /main_cam -stage usd-12231/ni_pi_outside.usda -write usd-12231/testUsdImagingGLInstancing_ni_pi_outside.png"
#    IMAGE_DIFF_COMPARE
#        usd-12231/testUsdImagingGLInstancing_ni_pi_outside.png
#    FAIL 0.01
#    FAIL_PERCENT 0.01
#    EXPECTED_RETURN_CODE 0
#    TESTENV testenv/testUsdImagingGLInstancing
#)

if (NOT APPLE)

pxr_register_test(testUsdImagingGLPickAndHighlight_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLPickAndHighlight -offscreen -frameAll -stage instance.usda -write testUsdImagingGLPickAndHighlight.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPickAndHighlight_000.png
        testUsdImagingGLPickAndHighlight_001.png
        testUsdImagingGLPickAndHighlight_002.png
        testUsdImagingGLPickAndHighlight_003.png
        testUsdImagingGLPickAndHighlight_004.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPickAndHighlight
    ENV
        USD_IMAGING_GL_PICK_TEST_SKIP_INSTANCER_DETAILS=true
)
endif()

pxr_register_test(testUsdImagingGLInstancePicking_scene0
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLInstancePicking -offscreen -camera /main_cam -pickCamera /pick_cam -skipTestPlugins -stage scene0.usda -write testUsdImagingGLInstancePicking_scene0.png"
    STDOUT_REDIRECT pickhits_scene0.txt
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancePicking_scene0_000.png
    FAIL_PERCENT 0.01
    FAIL 0.01
    DIFF_COMPARE
        pickhits_scene0.txt
    TESTENV testenv/testUsdImagingGLInstancePicking
)

pxr_register_test(testUsdImagingGLInstancePicking_scene1
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLInstancePicking -offscreen -camera /main_cam -pickCamera /pick_cam -skipTestPlugins -stage scene1.usda -write testUsdImagingGLInstancePicking_scene1.png"
    STDOUT_REDIRECT pickhits_scene1.txt
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancePicking_scene1_000.png
    FAIL_PERCENT 0.01
    FAIL 0.01
    DIFF_COMPARE
        pickhits_scene1.txt
    TESTENV testenv/testUsdImagingGLInstancePicking
)

# XXX 
# UsdImaging 2.0 does not yet support selection highlighting of individual
# instances. So, abunch of baseline compares have been disabled below.
#
pxr_register_test(testUsdImagingGLHighlight
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLHighlight -offscreen -frameAll -stage instance.usda -write testUsdImagingGLHighlight.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLHighlight_000.png
        testUsdImagingGLHighlight_001.png
        testUsdImagingGLHighlight_002.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLHighlight
)

pxr_register_test(testUsdImagingGLHighlight_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLHighlight -offscreen -frameAll -stage pi.usda -write testUsdImagingGLHighlight_pi.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLHighlight_pi_000.png
        testUsdImagingGLHighlight_pi_001.png
        # XXX All instances of the point instancer show up as selected. 
        # testUsdImagingGLHighlight_pi_002.png
        # testUsdImagingGLHighlight_pi_003.png
        # testUsdImagingGLHighlight_pi_004.png
        # testUsdImagingGLHighlight_pi_005.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLHighlight
)

pxr_register_test(testUsdImagingGLHighlight_pi_ni
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLHighlight -offscreen -frameAll -stage pi_ni.usda -write testUsdImagingGLHighlight_pi_ni.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLHighlight_pi_ni_000.png
        testUsdImagingGLHighlight_pi_ni_001.png
        testUsdImagingGLHighlight_pi_ni_002.png
        testUsdImagingGLHighlight_pi_ni_003.png
        testUsdImagingGLHighlight_pi_ni_004.png
        testUsdImagingGLHighlight_pi_ni_005.png
        testUsdImagingGLHighlight_pi_ni_006.png
        testUsdImagingGLHighlight_pi_ni_007.png
        # XXX Nested instancing and prototype selection doesn't work yet.
        # testUsdImagingGLHighlight_pi_ni_008.png
        # testUsdImagingGLHighlight_pi_ni_009.png
        # testUsdImagingGLHighlight_pi_ni_010.png
        # testUsdImagingGLHighlight_pi_ni_011.png
        testUsdImagingGLHighlight_pi_ni_012.png
        # testUsdImagingGLHighlight_pi_ni_013.png
        # testUsdImagingGLHighlight_pi_ni_014.png
        # testUsdImagingGLHighlight_pi_ni_015.png
        # testUsdImagingGLHighlight_pi_ni_016.png
        # testUsdImagingGLHighlight_pi_ni_017.png
        # testUsdImagingGLHighlight_pi_ni_018.png
        # testUsdImagingGLHighlight_pi_ni_019.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLHighlight
)

pxr_register_test(testUsdImagingGLHighlight_ni_ni_ni
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLHighlight -offscreen -frameAll -stage ni_ni_ni.usda -write testUsdImagingGLHighlight_ni_ni_ni.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLHighlight_ni_ni_ni_000.png
        testUsdImagingGLHighlight_ni_ni_ni_001.png
        testUsdImagingGLHighlight_ni_ni_ni_002.png
        testUsdImagingGLHighlight_ni_ni_ni_003.png
        testUsdImagingGLHighlight_ni_ni_ni_004.png
        testUsdImagingGLHighlight_ni_ni_ni_005.png
        testUsdImagingGLHighlight_ni_ni_ni_006.png
        testUsdImagingGLHighlight_ni_ni_ni_007.png
        testUsdImagingGLHighlight_ni_ni_ni_008.png
        testUsdImagingGLHighlight_ni_ni_ni_009.png
        testUsdImagingGLHighlight_ni_ni_ni_010.png
        testUsdImagingGLHighlight_ni_ni_ni_011.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLHighlight
)

pxr_register_test(testUsdImagingGLSurfaceShader_1_2_5
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLSurfaceShader -offscreen -frameAll -stage shader_change.usda -lighting"
    IMAGE_DIFF_COMPARE
        out1.png
        out2.png
        out5.png
    FAIL 1
    FAIL_PERCENT 1.5
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSurfaceShader
)

pxr_register_test(testUsdImagingGLSurfaceShader_3_4
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLSurfaceShader -offscreen -frameAll -stage shader_change.usda -lighting"
    IMAGE_DIFF_COMPARE
        out3.png
        out4.png
    FAIL 0.8
    FAIL_PERCENT 0.5
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSurfaceShader
)

pxr_register_test(testUsdImagingGLShadeBadTexture
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLSurfaceShader -offscreen -frameAll -numErrorsAllowed 1 -stage shader_change.usda -lighting"
    IMAGE_DIFF_COMPARE
        out1.png
        out2.png
        out3.png
        out4.png
        out5.png
    FAIL .05
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLShadeBadTexture
)

pxr_register_test(testUsdImagingGLShadeBool
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLSurfaceShader -offscreen -frameAll -stage shadebool.usda -lighting"
    IMAGE_DIFF_COMPARE
        out1.png
        out2.png
        out3.png
        out4.png
        out5.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLShadeBool
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_basic
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_basic.usda -times 1 2 -write pi_basic.png"
    IMAGE_DIFF_COMPARE
        pi_basic_001.png
        pi_basic_002.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi.usda -write pi.png"
    IMAGE_DIFF_COMPARE
        pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_pi.usda -write pi_pi.png"
    IMAGE_DIFF_COMPARE
        pi_pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_pi_which_rot
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_pi_which_rot.usda -write pi_pi_which_rot.png"
    IMAGE_DIFF_COMPARE
        pi_pi_which_rot.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

# XXX This test demonstrates a failed TF_VERIFY when nested point instancers
# are combined with drawMode.  Leaving disabled until we can fix this case.
#
# pxr_register_test(testUsdImagingGLPointInstancer_pi_pi_withDrawMode
#     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_pi_withDrawMode.usda -write pi_pi_withDrawMode.png"
#    IMAGE_DIFF_COMPARE
#        pi_pi_withDrawMode.png
#    FAIL 1
#    FAIL_PERCENT 1
#    EXPECTED_RETURN_CODE 0
#    TESTENV testenv/testUsdImagingGLPointInstancer
#)

pxr_register_test(testUsdImagingGLPointInstancer_pi_pi2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_pi2.usda -write pi_pi2.png"
    IMAGE_DIFF_COMPARE
        pi_pi2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_ni_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage ni_pi.usda -write ni_pi.png"
    IMAGE_DIFF_COMPARE
        ni_pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_ni
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni.usda -write pi_ni.png"
    IMAGE_DIFF_COMPARE
        pi_ni.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_ni2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni2.usda -write pi_ni2.png"
    IMAGE_DIFF_COMPARE
        pi_ni2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_ni_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni_pi.usda -write pi_ni_pi.png"
    IMAGE_DIFF_COMPARE
        pi_ni_pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_root_prototype
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_root_prototype.usda -write pi_root_prototype.png"
    IMAGE_DIFF_COMPARE
        pi_root_prototype.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_sibling_prototype
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_sibling_prototype.usda -write pi_sibling_prototype.png"
    IMAGE_DIFF_COMPARE
        pi_sibling_prototype.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_sibling_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_sibling_pi.usda -write pi_sibling_pi.png"
    IMAGE_DIFF_COMPARE
        pi_sibling_pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_sibling_pi_over
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_sibling_pi_over.usda -write pi_sibling_pi_over.png"
    IMAGE_DIFF_COMPARE
        pi_sibling_pi_over.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_varying
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -translate 0 -10 -40 -clear 0.2 0.2 0.2 1 -stage pi_varying.usda -times 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 18 19 20 21 22 23 24 25 26 27 28 29 30 -write pi_varying.png"
    IMAGE_DIFF_COMPARE
        pi_varying_000.png
        pi_varying_001.png
        pi_varying_002.png
        pi_varying_003.png
        pi_varying_004.png
        pi_varying_005.png
        pi_varying_006.png
        pi_varying_007.png
        pi_varying_008.png
        pi_varying_009.png
        pi_varying_010.png
        pi_varying_011.png
        pi_varying_012.png
        pi_varying_013.png
        pi_varying_014.png
        pi_varying_015.png
        pi_varying_018.png
        pi_varying_019.png
        pi_varying_020.png
        pi_varying_021.png
        pi_varying_022.png
        pi_varying_023.png
        pi_varying_024.png
        pi_varying_025.png
        pi_varying_026.png
        pi_varying_027.png
        pi_varying_028.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_pi_varying
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -translate 0 -10 -40 -clear 0.2 0.2 0.2 1 -stage pi_pi_varying.usda -times 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 -write pi_pi_varying.png"
    IMAGE_DIFF_COMPARE
        pi_pi_varying_000.png
        pi_pi_varying_001.png
        pi_pi_varying_002.png
        pi_pi_varying_003.png
        pi_pi_varying_004.png
        pi_pi_varying_005.png
        pi_pi_varying_006.png
        pi_pi_varying_007.png
        pi_pi_varying_008.png
        pi_pi_varying_009.png
        pi_pi_varying_010.png
        pi_pi_varying_011.png
        pi_pi_varying_012.png
        pi_pi_varying_013.png
        pi_pi_varying_014.png
        pi_pi_varying_015.png
        pi_pi_varying_016.png
        pi_pi_varying_017.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_pi_time
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -translate 0 -10 -40 -clear 0.2 0.2 0.2 1 -stage pi_pi_time.usda -times 0 1 2 -write pi_pi_time.png"
    IMAGE_DIFF_COMPARE        # Skipping pi_pi_time_002.png because there is a bug where the prototype root transform is not taking into account for Proto3 and Proto4.
        pi_pi_time_000.png    # This bug appears when using the UsdImaging delegate but is fixed in the scene index implementation (using UsdImagingPiPrototypePropagatingSceneIndex).
        pi_pi_time_001.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_masking
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_masking.usda -times 0 1 2 3 4 -write pi_masking.png"
    IMAGE_DIFF_COMPARE
        pi_masking_000.png
        pi_masking_001.png
        pi_masking_002.png
        pi_masking_003.png
        pi_masking_004.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_bad_schema_input
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_bad_schema_input.usda -write pi_bad_schema_input.png"
    IMAGE_DIFF_COMPARE
        pi_bad_schema_input.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_ni_material
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni_material.usda -write pi_ni_material.png"
    IMAGE_DIFF_COMPARE
        pi_ni_material.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_ni_material2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni_material2.usda -write pi_ni_material2.png"
    IMAGE_DIFF_COMPARE
        pi_ni_material2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_basic
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_basic.usda -times 1 2 -write pi_basic.png"
    IMAGE_DIFF_COMPARE
        pi_basic_001.png
        pi_basic_002.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi.usda -write pi.png"
    IMAGE_DIFF_COMPARE
        pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_pi.usda -write pi_pi.png"
    IMAGE_DIFF_COMPARE
        pi_pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_pi_which_rot
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_pi_which_rot.usda -write pi_pi_which_rot.png"
    IMAGE_DIFF_COMPARE
        pi_pi_which_rot.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_pi2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_pi2.usda -write pi_pi2.png"
    IMAGE_DIFF_COMPARE
        pi_pi2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_ni_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage ni_pi.usda -write ni_pi.png"
    IMAGE_DIFF_COMPARE
        ni_pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_ni
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni.usda -write pi_ni.png"
    IMAGE_DIFF_COMPARE
        pi_ni.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_ni2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni2.usda -write pi_ni2.png"
    IMAGE_DIFF_COMPARE
        pi_ni2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_ni_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni_pi.usda -write pi_ni_pi.png"
    IMAGE_DIFF_COMPARE
        pi_ni_pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_root_prototype
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_root_prototype.usda -write pi_root_prototype.png"
    IMAGE_DIFF_COMPARE
        pi_root_prototype.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_sibling_prototype
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_sibling_prototype.usda -write pi_sibling_prototype.png"
    IMAGE_DIFF_COMPARE
        pi_sibling_prototype.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_sibling_pi
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_sibling_pi.usda -write pi_sibling_pi.png"
    IMAGE_DIFF_COMPARE
        pi_sibling_pi.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_sibling_pi_over
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_sibling_pi.usda -write pi_sibling_pi_over.png"
    IMAGE_DIFF_COMPARE
        pi_sibling_pi_over.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

# UsdImagingPiPrototypePropagtingSceneIndex does not support yet some visibility aspects.
#pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_varying
#    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -translate 0 -10 -40 -clear 0.2 0.2 0.2 1 -stage pi_varying.usda -times 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 18 19 20 21 22 23 24 25 26 27 28 29 30 -write pi_varying.png"
#    IMAGE_DIFF_COMPARE
#        pi_varying_000.png
#        pi_varying_001.png
#        pi_varying_002.png
#        pi_varying_003.png
#        pi_varying_004.png
#        pi_varying_005.png
#        pi_varying_006.png
#        pi_varying_007.png
#        pi_varying_008.png
#        pi_varying_009.png
#        pi_varying_010.png
#        pi_varying_011.png
#        pi_varying_012.png
#        pi_varying_013.png
#        pi_varying_014.png
#        pi_varying_015.png
#        pi_varying_018.png
#        pi_varying_019.png
#        pi_varying_020.png
#        pi_varying_021.png
#        pi_varying_022.png
#        pi_varying_023.png
#        pi_varying_024.png
#        pi_varying_025.png
#        pi_varying_026.png
#        pi_varying_027.png
#        pi_varying_028.png
#    FAIL .05
#    FAIL_PERCENT .03
#    EXPECTED_RETURN_CODE 0
#    TESTENV testenv/testUsdImagingGLPointInstancer
#)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_pi_varying
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -translate 0 -10 -40 -clear 0.2 0.2 0.2 1 -stage pi_pi_varying.usda -times 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 -write pi_pi_varying.png"
    IMAGE_DIFF_COMPARE
        pi_pi_varying_000.png
        pi_pi_varying_001.png
        pi_pi_varying_002.png
        pi_pi_varying_003.png
        pi_pi_varying_004.png
        pi_pi_varying_005.png
        pi_pi_varying_006.png
        pi_pi_varying_007.png
        pi_pi_varying_008.png
        pi_pi_varying_009.png
        pi_pi_varying_010.png
        pi_pi_varying_011.png
        pi_pi_varying_012.png
        pi_pi_varying_013.png
        pi_pi_varying_014.png
        pi_pi_varying_015.png
        pi_pi_varying_016.png
        pi_pi_varying_017.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_pi_pi_varyingf
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -translate 0 -10 -40 -clear 0.2 0.2 0.2 1 -stage pi_pi_varyingf.usda -times 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 -write pi_pi_varyingf.png"
    IMAGE_DIFF_COMPARE
        pi_pi_varyingf_000.png
        pi_pi_varyingf_001.png
        pi_pi_varyingf_002.png
        pi_pi_varyingf_003.png
        pi_pi_varyingf_004.png
        pi_pi_varyingf_005.png
        pi_pi_varyingf_006.png
        pi_pi_varyingf_007.png
        pi_pi_varyingf_008.png
        pi_pi_varyingf_009.png
        pi_pi_varyingf_010.png
        pi_pi_varyingf_011.png
        pi_pi_varyingf_012.png
        pi_pi_varyingf_013.png
        pi_pi_varyingf_014.png
        pi_pi_varyingf_015.png
        pi_pi_varyingf_016.png
        pi_pi_varyingf_017.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_pi_time
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -translate 0 -10 -40 -clear 0.2 0.2 0.2 1 -stage pi_pi_time.usda -times 0 1 2 -write pi_pi_time.png"
    IMAGE_DIFF_COMPARE        # Skipping pi_pi_time_002.png because there is a bug where the prototype root transform is not taking into account for Proto3 and Proto4.
        pi_pi_time_000.png
        pi_pi_time_001.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_masking
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_masking.usda -times 0 1 2 3 4 -write pi_masking.png"
    IMAGE_DIFF_COMPARE
        pi_masking_000.png
        pi_masking_001.png
        pi_masking_002.png
        pi_masking_003.png
        pi_masking_004.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

# UsdImagingPiPrototypePropagatingSceneIndex does not yet implement
# rejection of bad schemas.
#pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_bad_schema_input
#    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_bad_schema_input.usda -write pi_bad_schema_input.png"
#    IMAGE_DIFF_COMPARE
#        pi_bad_schema_input.png
#    FAIL 1
#    FAIL_PERCENT 1
#    EXPECTED_RETURN_CODE 0
#    TESTENV testenv/testUsdImagingGLPointInstancer
#)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_ni_material
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni_material.usda -write pi_ni_material.png"
    IMAGE_DIFF_COMPARE
        pi_ni_material.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLPointInstancer_SceneIndex_pi_ni_material2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -stage pi_ni_material2.usda -write pi_ni_material2.png"
    IMAGE_DIFF_COMPARE
        pi_ni_material2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPointInstancer
)

pxr_register_test(testUsdImagingGLResync
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLResync --stage world.usda --unload /World/Model --write world.png"
    IMAGE_DIFF_COMPARE
        world_0.png
        world_1.png
        world_2.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLResync
)

pxr_register_test(testUsdImagingGLResync_instancer
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLResync --stage instancer.usda --unload /Root/PI/prototypes/proto1 --write instancer.png"
    IMAGE_DIFF_COMPARE
        instancer_0.png
        instancer_1.png
        instancer_2.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLResync
)

pxr_register_test(testUsdImagingGLSublayerOperations
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLSublayerOperations"
    IMAGE_DIFF_COMPARE
        initial.png
        mute_attr.png
        remove_sublayer_with_sub.png
        unmute_attr.png
        add_sublayer_with_sub.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSublayerOperations
)

pxr_register_test(testUsdImagingGLPurpose
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLPurpose --stage world.usda --purpose /World/Model --write world.png"
    IMAGE_DIFF_COMPARE
        world_0.png
        world_1.png
        world_2.png
        world_3.png
    FAIL .1
    FAIL_PERCENT 10
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPurpose
)

pxr_register_test(testUsdImagingGLPrimvarSharing
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -frameAll -stage primvar_sharing.usda -times 0 1 2 -write default.png"
    IMAGE_DIFF_COMPARE
        default_000.png
        default_001.png
        default_002.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimvarSharing
    ENV
        HDST_ENABLE_SHARED_VERTEX_PRIMVAR=1
)

pxr_register_test(testUsdImagingGLPrimvarSharing_refined
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -complexity 1.1 -lighting -camlight -frameAll -stage primvar_sharing.usda -times 0 1 2 -write refined.png"
    IMAGE_DIFF_COMPARE
        refined_000.png
        refined_001.png
        refined_002.png
    FAIL 0.1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimvarSharing
    ENV
        HDST_ENABLE_SHARED_VERTEX_PRIMVAR=1
)

pxr_register_test(testUsdImagingGLPrimvarSharing_colors
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage primvar_sharing_colors.usda -times 0 1 2 -write default_colors.png"
    IMAGE_DIFF_COMPARE
        default_colors_000.png
        default_colors_001.png
        default_colors_002.png
    FAIL .05
    FAIL_PERCENT .03
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimvarSharing
    ENV
        HDST_ENABLE_SHARED_VERTEX_PRIMVAR=1
)

pxr_register_test(testUsdImagingGLPrimvarSharing_refined_colors
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -complexity 1.1 -frameAll -stage primvar_sharing_colors.usda -times 0 1 2 -write refined_colors.png"
    IMAGE_DIFF_COMPARE
        refined_colors_000.png
        refined_colors_001.png
        refined_colors_002.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimvarSharing
    ENV
        HDST_ENABLE_SHARED_VERTEX_PRIMVAR=1
)

pxr_register_test(testUsdImagingGLTriangleSubdivisionRuleOsd3
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -complexity 1.5 -stage catmark_and_smooth_tris.usda -write testUsdImagingGLTriangleSubdivisionRuleOsd3.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLTriangleSubdivisionRuleOsd3.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLTriangleSubdivisionRuleOsd3
)

pxr_register_test(testUsdImagingGLWireframeOpacity
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -shading wire -frameAll -complexity 1 -stage wireframe_opacity.usda -write testUsdImagingGLWireframeOpacity.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLWireframeOpacity.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLWireframeOpacity
)

# XXX: Commenting out while failures are being investigated.
# 
# pxr_register_test(testUsdImagingGLCards_SceneIndex
#     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testCards.usda -write testCards.png"
#     IMAGE_DIFF_COMPARE
#         testCards.png
#     FAIL 0.01
#     FAIL_PERCENT 0.1
#     WARN 0.02
#     WARN_PERCENT 0.05
#     EXPECTED_RETURN_CODE 0
#     TESTENV testenv/testUsdImagingGLCards
# )

pxr_register_test(testUsdImagingGLCards_SceneIndex_anim
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testAnim.usda -times 1 2 -write testAnim.png"
    IMAGE_DIFF_COMPARE
        testAnim_001.png
        testAnim_002.png
    FAIL 0.01
    FAIL_PERCENT 0.1
    WARN 0.02
    WARN_PERCENT 0.05
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCards
)

pxr_register_test(testUsdImagingGLCards_SceneIndex_bounds
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -unloadedAsBounds -offscreen -lighting -shading smooth -frameAll -stage testUnloadedAsBounds.usda -write testUnloadedAsBounds.png"
    IMAGE_DIFF_COMPARE
        testUnloadedAsBounds.png
    FAIL 0.01
    FAIL_PERCENT 0.1
    WARN 0.02
    WARN_PERCENT 0.05
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCards
)

pxr_register_test(testUsdImagingGLCards_SceneIndex_basic
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testCardsBasic.usda -camera /MainCamera -write testCardsBasic.png"
    IMAGE_DIFF_COMPARE
        testCardsBasic.png
    FAIL 0.1
    FAIL_PERCENT 0.1
    WARN 0.2
    WARN_PERCENT 0.05
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCards
)

pxr_register_test(testUsdImagingGLCards_SceneIndex_visibility
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testCardsVisibility.usda -camera /MainCamera -write testCardsVisibility.png"
    IMAGE_DIFF_COMPARE
        testCardsVisibility.png
    FAIL 0.1
    FAIL_PERCENT 0.1
    WARN 0.2
    WARN_PERCENT 0.05
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCards
)

pxr_register_test(testUsdImagingGLMeshQuadrangulation
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -shading wireOnSurface -frameAll -stage meshQuadrangulation.usda -write testUsdImagingGLMeshQuadrangulation_default.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLMeshQuadrangulation_default.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLMeshQuadrangulation
    ENV
        HD_ENABLE_FORCE_QUADRANGULATE=1
)

pxr_register_test(testUsdImagingGLMeshQuadrangulation_refined
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -shading wireOnSurface -frameAll -stage meshQuadrangulation.usda -complexity 1.1 -write testUsdImagingGLMeshQuadrangulation_refined.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLMeshQuadrangulation_refined.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLMeshQuadrangulation
    ENV
        HD_ENABLE_FORCE_QUADRANGULATE=1
)

pxr_register_test(testUsdImagingGLSkeleton
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -guidesPurpose show -shading wire -stage skeleton.usda -times 1 2 3 -write skeleton.png"
    IMAGE_DIFF_COMPARE
        skeleton_001.png
        skeleton_002.png
        skeleton_003.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSkeleton
)

pxr_register_test(testUsdImagingGLSkelBlendShapes
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage blendshapes.usda -times 1 2 3 -write blendshapes.png"
    IMAGE_DIFF_COMPARE
        blendshapes_001.png
        blendshapes_002.png
        blendshapes_003.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSkelBlendShapes
)

pxr_register_test(testUsdImagingGLNormals
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testNormals.usda -write testNormals.png"
    IMAGE_DIFF_COMPARE
        testNormals.png
    FAIL 0.1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLNormals
)

pxr_register_test(testUsdImagingGLPreviewSurface_Fallback
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceFallback.usda -write testPreviewSurfaceFallback.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceFallback.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_Primvars
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfacePrimvars.usda -write testPreviewSurfacePrimvars.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfacePrimvars.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_PrimvarReaderOpacity
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfacePrimvarReaderOpacity.usda -write testPreviewSurfacePrimvarReaderOpacity.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfacePrimvarReaderOpacity.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_Specular
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceSpecular.usda -write testPreviewSurfaceSpecular.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceSpecular.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_MaterialInterface
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceMaterialInterface.usda -write testPreviewSurfaceMaterialInterface.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceMaterialInterface.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_Texture
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTexture.usda -write testPreviewSurfaceTexture.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTexture.png
    FAIL 0.1
    FAIL_PERCENT 0.02
    WARN 0.05
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_Translucent
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle back -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTranslucent.usda -write testPreviewSurfaceTranslucent.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTranslucent.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_Displacement
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -complexity 1.4 -stage testPreviewSurfaceDisplacement.usda -write testPreviewSurfaceDisplacement.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceDisplacement.png
    FAIL 0.04
    FAIL_PERCENT 0.5
    WARN 0.02
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_TextureOpacity
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTextureOpacity.usda -write testPreviewSurfaceTextureOpacity.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureOpacity.png
    FAIL 0.15
    FAIL_PERCENT 0.1
    WARN 0.025
    WARN_PERCENT 0.05
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_TextureScaleAndBias
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -camera /Scene/Camera -stage testPreviewSurfaceTextureScaleAndBias.usda -write testPreviewSurfaceTextureScaleAndBias.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureScaleAndBias.png
    FAIL 0.04
    FAIL_PERCENT 0.03
    WARN 0.02
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_Transform2d
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -camera /Scene/Camera -stage testPreviewSurfaceTransform2d.usda -write testPreviewSurfaceTransform2d.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTransform2d.png
    FAIL 0.1
    FAIL_PERCENT 0.02
    WARN 0.05
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_SourceColorSpace
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceSourceColorSpace.usda -write testPreviewSurfaceSourceColorSpace.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceSourceColorSpace.png
    FAIL 0.05
    FAIL_PERCENT 0.025
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_NormalMap
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -camera /Scene/Camera -stage testPreviewSurfaceNormalMap.usda -write testPreviewSurfaceNormalMap.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceNormalMap.png
    FAIL 0.05
    FAIL_PERCENT 0.12
    WARN 0.02
    WARN_PERCENT 0.05
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)


pxr_register_test(testUsdImagingGLPreviewSurface_OpacityThreshold
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceOpacityThreshold.usda -write testPreviewSurfaceOpacityThreshold.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceOpacityThreshold.png
    FAIL 0.04
    FAIL_PERCENT 0.02
    WARN 0.02
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_Animated
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -times 1 2 3 4 -shading smooth -frameAll -stage testPreviewSurfaceAnimated.usda -write testPreviewSurfaceAnimated.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceAnimated_001.png
        testPreviewSurfaceAnimated_002.png
        testPreviewSurfaceAnimated_003.png
        testPreviewSurfaceAnimated_004.png
    FAIL 0.1
    FAIL_PERCENT 0.02
    WARN 0.05
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_FallbackPrimvar
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceFallbackPrimvar.usda -write testPreviewSurfaceFallbackPrimvar.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceFallbackPrimvar.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_FallbackTexture
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceFallbackTexture.usda -write testPreviewSurfaceFallbackTexture.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceFallbackTexture.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_PrimvarFallback
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfacePrimvarFallback.usda -write testPreviewSurfacePrimvarFallback.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfacePrimvarFallback.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_TextureFallback
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTextureFallback.usda -write testPreviewSurfaceTextureFallback.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureFallback.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_TextureNoFile
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTextureNoFile.usda -write testPreviewSurfaceTextureNoFile.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureNoFile.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_TextureWithToken
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTextureWithToken.usda -write testPreviewSurfaceTextureWithToken.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureWithToken.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_OpacityModeTransparent
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -renderSetting domeLightCameraVisibility bool false -stage testPreviewSurfaceOpacityModeTransparent.usda -write testPreviewSurfaceOpacityModeTransparent.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceOpacityModeTransparent.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_OpacityModePresence
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -renderSetting domeLightCameraVisibility bool false -stage testPreviewSurfaceOpacityModePresence.usda -write testPreviewSurfaceOpacityModePresence.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceOpacityModePresence.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurface_DomeLight
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -shading smooth -frameAll -renderSetting domeLightCameraVisibility bool false -camera /Scene/Top -stage testPreviewSurfaceDomeLight.usda -write testPreviewSurfaceDomeLight.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceDomeLight.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_Fallback
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceFallback.usda -write testPreviewSurfaceFallback.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceFallback.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_Primvars
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfacePrimvars.usda -write testPreviewSurfacePrimvars.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfacePrimvars.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_Specular
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceSpecular.usda -write testPreviewSurfaceSpecular.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceSpecular.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_MaterialInterface
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceMaterialInterface.usda -write testPreviewSurfaceMaterialInterface.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceMaterialInterface.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_Texture
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTexture.usda -write testPreviewSurfaceTexture.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTexture.png
    FAIL 0.1
    FAIL_PERCENT 0.02
    WARN 0.05
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_Translucent
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -cullStyle back -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTranslucent.usda -write testPreviewSurfaceTranslucent.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTranslucent.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_Displacement
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -complexity 1.4 -stage testPreviewSurfaceDisplacement.usda -write testPreviewSurfaceDisplacement.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceDisplacement.png
    FAIL 0.04
    FAIL_PERCENT 0.5
    WARN 0.02
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_TextureOpacity
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTextureOpacity.usda -write testPreviewSurfaceTextureOpacity.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureOpacity.png
    FAIL 0.15
    FAIL_PERCENT 0.1
    WARN 0.025
    WARN_PERCENT 0.05
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_TextureScaleAndBias
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -camera /Scene/Camera -stage testPreviewSurfaceTextureScaleAndBias.usda -write testPreviewSurfaceTextureScaleAndBias.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureScaleAndBias.png
    FAIL 0.04
    FAIL_PERCENT 0.03
    WARN 0.02
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_Transform2d
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -camera /Scene/Camera -stage testPreviewSurfaceTransform2d.usda -write testPreviewSurfaceTransform2d.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTransform2d.png
    FAIL 0.1
    FAIL_PERCENT 0.02
    WARN 0.05
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_SourceColorSpace
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceSourceColorSpace.usda -write testPreviewSurfaceSourceColorSpace.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceSourceColorSpace.png
    FAIL 0.05
    FAIL_PERCENT 0.025
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_NormalMap
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -camera /Scene/Camera -stage testPreviewSurfaceNormalMap.usda -write testPreviewSurfaceNormalMap.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceNormalMap.png
    FAIL 0.05
    FAIL_PERCENT 0.12
    WARN 0.02
    WARN_PERCENT 0.05
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_OpacityThreshold
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceOpacityThreshold.usda -write testPreviewSurfaceOpacityThreshold.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceOpacityThreshold.png
    FAIL 0.04
    FAIL_PERCENT 0.02
    WARN 0.02
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_Animated
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -times 1 2 3 4 -shading smooth -frameAll -stage testPreviewSurfaceAnimated.usda -write testPreviewSurfaceAnimated.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceAnimated_001.png
        testPreviewSurfaceAnimated_002.png
        testPreviewSurfaceAnimated_003.png
        testPreviewSurfaceAnimated_004.png
    FAIL 0.1
    FAIL_PERCENT 0.02
    WARN 0.05
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_FallbackPrimvar
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceFallbackPrimvar.usda -write testPreviewSurfaceFallbackPrimvar.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceFallbackPrimvar.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_FallbackTexture
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceFallbackTexture.usda -write testPreviewSurfaceFallbackTexture.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceFallbackTexture.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_PrimvarFallback
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfacePrimvarFallback.usda -write testPreviewSurfacePrimvarFallback.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfacePrimvarFallback.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_TextureFallback
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTextureFallback.usda -write testPreviewSurfaceTextureFallback.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureFallback.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_TextureNoFile
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTextureNoFile.usda -write testPreviewSurfaceTextureNoFile.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureNoFile.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)


pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_TextureWithToken
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPreviewSurfaceTextureWithToken.usda -write testPreviewSurfaceTextureWithToken.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceTextureWithToken.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)

pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_OpacityModeTransparent
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -renderSetting domeLightCameraVisibility bool false -stage testPreviewSurfaceOpacityModeTransparent.usda -write testPreviewSurfaceOpacityModeTransparent.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceOpacityModeTransparent.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)

pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_OpacityModePresence
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -renderSetting domeLightCameraVisibility bool false -stage testPreviewSurfaceOpacityModePresence.usda -write testPreviewSurfaceOpacityModePresence.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceOpacityModePresence.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)

pxr_register_test(testUsdImagingGLPreviewSurfaceNonBindless_DomeLight
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -shading smooth -frameAll -renderSetting domeLightCameraVisibility bool false -camera /Scene/Top -stage testPreviewSurfaceDomeLight.usda -write testPreviewSurfaceDomeLight.png"
    IMAGE_DIFF_COMPARE
        testPreviewSurfaceDomeLight.png
    FAIL 0.02
    FAIL_PERCENT 0.01
    WARN 0.01
    WARN_PERCENT 0.005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPreviewSurface
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)

pxr_register_test(testUsdImagingGLPremultiplyAlpha
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPremultiplyAlpha.usda -write testPremultiplyAlpha.png"
    IMAGE_DIFF_COMPARE
        testPremultiplyAlpha.png
    FAIL 0.01
    FAIL_PERCENT 0.75
    WARN 0.01
    WARN_PERCENT 0.72
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPremultiplyAlpha
)

pxr_register_test(testUsdImagingGLPremultiplyAlpha_udims
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -camera /Scene/Camera -stage testPremultiplyAlphaUdims.usda -write testPremultiplyAlphaUdims.png"
    IMAGE_DIFF_COMPARE
        testPremultiplyAlphaUdims.png
    FAIL 0.01
    FAIL_PERCENT 0.75
    WARN 0.01
    WARN_PERCENT 0.66
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPremultiplyAlpha
)

pxr_register_test(testUsdImagingGLInstancingWithMaterials_ni_2instances
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage ni_2instances.usda -write testUsdImagingGLInstancingWithMaterials_ni_2instances.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_2instances.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)


pxr_register_test(testUsdImagingGLInstancingWithMaterials_ni_2instances_per_instance_overrides_noshading
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage ni_2instances_per_instance_overrides_noshading.usda -write testUsdImagingGLInstancingWithMaterials_ni_2instances_per_instance_overrides_noshading.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_2instances_per_instance_overrides_noshading.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)


pxr_register_test(testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage ni_2instances_shaded.usda -write testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)


pxr_register_test(testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded_overrides
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage ni_2instances_shaded_overrides.usda -write testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded_overrides.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded_overrides.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)

pxr_register_test(testUsdImagingGLInstancingWithMaterials_ni_ni_material_outside_prototype
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -shading wireOnSurface -camera /main_cam -stage ni_ni_material_outside_prototype.usda -write testUsdImagingGLInstancingWithMaterials_ni_ni_material_outside_prototype.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_ni_material_outside_prototype.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)

pxr_register_test(testUsdImagingGLInstancingWithMaterials_SceneIndex_ni_2instances
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage ni_2instances.usda -write testUsdImagingGLInstancingWithMaterials_ni_2instances.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_2instances.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)


pxr_register_test(testUsdImagingGLInstancingWithMaterials_SceneIndex_ni_2instances_per_instance_overrides_noshading
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage ni_2instances_per_instance_overrides_noshading.usda -write testUsdImagingGLInstancingWithMaterials_ni_2instances_per_instance_overrides_noshading.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_2instances_per_instance_overrides_noshading.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)


pxr_register_test(testUsdImagingGLInstancingWithMaterials_SceneIndex_ni_2instances_shaded
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage ni_2instances_shaded.usda -write testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)


pxr_register_test(testUsdImagingGLInstancingWithMaterials_SceneIndex_ni_2instances_shaded_overrides
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage ni_2instances_shaded_overrides.usda -write testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded_overrides.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_2instances_shaded_overrides.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)

pxr_register_test(testUsdImagingGLInstancingWithMaterials_SceneIndex_ni_ni_material_outside_prototype
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -shading wireOnSurface -camera /main_cam -stage ni_ni_material_outside_prototype.usda -write testUsdImagingGLInstancingWithMaterials_ni_ni_material_outside_prototype.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancingWithMaterials_ni_ni_material_outside_prototype.png
    FAIL 0.01
    FAIL_PERCENT 0.005
    WARN 0.02
    WARN_PERCENT 0.0025
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancingWithMaterials
)

# Disabled because of a bug in usdImaging 2.0.

# pxr_register_test(testUsdImagingGLInstancingWithMaterials_SceneIndex_ni_ni_material_binding_resolution
#     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -shading wireOnSurface -frameAll -stage ni_ni_material_binding_resolution.usda -write testUsdImagingGLInstancingWithMaterials_ni_ni_material_binding_resolution.png"
#     IMAGE_DIFF_COMPARE
#     testUsdImagingGLInstancingWithMaterials_ni_ni_material_binding_resolution.png
#     FAIL 0.01
#     FAIL_PERCENT 0.005
#     WARN 0.02
#     WARN_PERCENT 0.0025
#     EXPECTED_RETURN_CODE 0
#     TESTENV testenv/testUsdImagingGLInstancingWithMaterials
# )

pxr_register_test(testUsdImagingGLFaceVarying_Uniform_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVarying.usda -write testUsdImagingGLFaceVarying_Uniform_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVarying_Uniform_Low.png
    FAIL 1
    FAIL_PERCENT 1.5
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
)


pxr_register_test(testUsdImagingGLFaceVarying_Uniform_Medium
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.2 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVarying.usda -write testUsdImagingGLFaceVarying_Uniform_Medium.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVarying_Uniform_Medium.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
)


pxr_register_test(testUsdImagingGLFaceVaryingLinearInterp_Uniform_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVaryingLinearInterp.usda -write testUsdImagingGLFaceVaryingLinearInterp_Uniform_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVaryingLinearInterp_Uniform_Low.png
    FAIL 1
    FAIL_PERCENT 1.5
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
)


pxr_register_test(testUsdImagingGLFaceVaryingLinearInterp_Uniform_Medium
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.2 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVaryingLinearInterp.usda -write testUsdImagingGLFaceVaryingLinearInterp_Uniform_Medium.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVaryingLinearInterp_Uniform_Medium.png
    FAIL 1
    FAIL_PERCENT 1.5
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
)


pxr_register_test(testUsdImagingGLFaceVaryingLeftHanded_Uniform_None
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.0 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVaryingLeftHanded.usda -write testUsdImagingGLFaceVaryingLeftHanded_Uniform_None.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVaryingLeftHanded_Uniform_None.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
)


pxr_register_test(testUsdImagingGLFaceVaryingLeftHanded_Uniform_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVaryingLeftHanded.usda -write testUsdImagingGLFaceVaryingLeftHanded_Uniform_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVaryingLeftHanded_Uniform_Low.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
)

pxr_register_test(testUsdImagingGLFaceVarying_Adaptive_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVarying.usda -write testUsdImagingGLFaceVarying_Adaptive_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVarying_Adaptive_Low.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)


pxr_register_test(testUsdImagingGLFaceVarying_Adaptive_Medium
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.2 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVarying.usda -write testUsdImagingGLFaceVarying_Adaptive_Medium.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVarying_Adaptive_Medium.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)


pxr_register_test(testUsdImagingGLFaceVaryingLinearInterp_Adaptive_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVaryingLinearInterp.usda -write testUsdImagingGLFaceVaryingLinearInterp_Adaptive_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVaryingLinearInterp_Adaptive_Low.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)


pxr_register_test(testUsdImagingGLFaceVaryingLinearInterp_Adaptive_Medium
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.2 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVaryingLinearInterp.usda -write testUsdImagingGLFaceVaryingLinearInterp_Adaptive_Medium.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVaryingLinearInterp_Adaptive_Medium.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)


pxr_register_test(testUsdImagingGLFaceVaryingLeftHanded_Adaptive_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLFaceVaryingLeftHanded.usda -write testUsdImagingGLFaceVaryingLeftHanded_Adaptive_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFaceVaryingLeftHanded_Adaptive_Low.png
    FAIL 1
    FAIL_PERCENT 1.5
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFaceVarying
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)

pxr_register_test(testUsdImagingGLShadingPrimvars
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage testPrimvarNameHandlingInGL.usda -write testUsdImagingGLShadingPrimvars.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLShadingPrimvars.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLShadingPrimvars
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)

# The following tests are disabled since the stages are unable to load any .tx files
# In theory these image files should be able to load through the hioOiio plugin but I have not
# been able to get that to work. I did try to convert these images through OIIO's iconvert tool
# but it also fails trying to open the .tx files
#pxr_register_test(testUsdImagingGLTextureWrap
#    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage textureWrap.usda -write textureWrap.png"
#    IMAGE_DIFF_COMPARE
#        textureWrap.png
#    FAIL 1
#    FAIL_PERCENT 1
#    EXPECTED_RETURN_CODE 0
#    TESTENV testenv/testUsdImagingGLTextureWrap
#    ENV
#        HGIGL_ENABLE_BINDLESS_TEXTURE=1
#)
#
#pxr_register_test(testUsdImagingGLTextureWrapNonBindless
#    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage textureWrap.usda -write textureWrap.png"
#    IMAGE_DIFF_COMPARE
#        textureWrap.png
#    FAIL 1
#    FAIL_PERCENT 1
#    EXPECTED_RETURN_CODE 0
#    TESTENV testenv/testUsdImagingGLTextureWrap
#    ENV
#        HGIGL_ENABLE_BINDLESS_TEXTURE=0
#)

pxr_register_test(testUsdImagingGLUsdLux
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdLux.usda -write usdLux.png"
    IMAGE_DIFF_COMPARE
        usdLux.png
    FAIL 0.1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdLux
)

# TODO: Requires create_symlinks.py to run properly
#pxr_register_test(testUsdImagingGLUsdUdims_Symlinked
#    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdimsSymlinked.usda -write usdUdimsSymlinked.png"
#    IMAGE_DIFF_COMPARE
#        usdUdimsSymlinked.png
#    FAIL_PERCENT 1
#    EXPECTED_RETURN_CODE 0
#    TESTENV testenv/testUsdImagingGLUsdUdims
#    ENV
#        HGIGL_ENABLE_BINDLESS_TEXTURE=1
#)

pxr_register_test(testUsdImagingGLUsdUdims
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdims.usda -write usdUdims.png"
    IMAGE_DIFF_COMPARE
        usdUdims.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLUsdUdims_Usdz
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdims.usdz -write usdUdimsUsdz.png"
    IMAGE_DIFF_COMPARE
        usdUdimsUsdz.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLUsdUdims_ScaleAndBias
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdimsScaleAndBias.usda -write usdUdimsScaleAndBias.png"
    IMAGE_DIFF_COMPARE
        usdUdimsScaleAndBias.png
    FAIL 1
    FAIL_PERCENT 1.5
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLUsdUdims_TextureFallback
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdimsTextureFallback.usda -write usdUdimsTextureFallback.png"
    IMAGE_DIFF_COMPARE
        usdUdimsTextureFallback.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

pxr_register_test(testUsdImagingGLUsdUdims_DifferentDir
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage dir/usdUdimsDifferentDir.usda -write usdUdimsDifferentDir.png"
    IMAGE_DIFF_COMPARE
    usdUdimsDifferentDir.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
)

# TODO: Requires create_symlinks.py to run properly
#pxr_register_test(testUsdImagingGLUsdUdimsNonBindless_Symlinked
#    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdimsSymlinked.usda -write usdUdimsSymlinked.png"
#    IMAGE_DIFF_COMPARE
#        usdUdimsSymlinked.png
#    FAIL_PERCENT 1
#    EXPECTED_RETURN_CODE 0
#    TESTENV testenv/testUsdImagingGLUsdUdimsNonBindless
#    ENV
#        HGIGL_ENABLE_BINDLESS_TEXTURE=0
#)

pxr_register_test(testUsdImagingGLUsdUdims_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdims.usda -write usdUdims.png"
    IMAGE_DIFF_COMPARE
        usdUdims.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
        USDIMAGGINGGL_ENGINE_ENABLE_SCENE_INDEX=1
)

pxr_register_test(testUsdImagingGLUsdUdims_Usdz_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdims.usdz -write usdUdimsUsdz.png"
    IMAGE_DIFF_COMPARE
        usdUdimsUsdz.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
        USDIMAGGINGGL_ENGINE_ENABLE_SCENE_INDEX=1
)

pxr_register_test(testUsdImagingGLUsdUdims_ScaleAndBias_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdimsScaleAndBias.usda -write usdUdimsScaleAndBias.png"
    IMAGE_DIFF_COMPARE
        usdUdimsScaleAndBias.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
        USDIMAGGINGGL_ENGINE_ENABLE_SCENE_INDEX=1
)

pxr_register_test(testUsdImagingGLUsdUdims_TextureFallback_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdimsTextureFallback.usda -write usdUdimsTextureFallback.png"
    IMAGE_DIFF_COMPARE
        usdUdimsTextureFallback.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
        USDIMAGGINGGL_ENGINE_ENABLE_SCENE_INDEX=1
)

pxr_register_test(testUsdImagingGLUsdUdims_DifferentDir_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage dir/usdUdimsDifferentDir.usda -write usdUdimsDifferentDir.png"
    IMAGE_DIFF_COMPARE
    usdUdimsDifferentDir.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=1
        USDIMAGGINGGL_ENGINE_ENABLE_SCENE_INDEX=1
)

pxr_register_test(testUsdImagingGLUsdUdimsNonBindless
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdims.usda -write usdUdims.png"
    IMAGE_DIFF_COMPARE
        usdUdims.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)

pxr_register_test(testUsdImagingGLUsdUdimsNonBindless_ScaleAndBias
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdimsScaleAndBias.usda -write usdUdimsScaleAndBias.png"
    IMAGE_DIFF_COMPARE
        usdUdimsScaleAndBias.png
    FAIL 1
    FAIL_PERCENT 1.5
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)

pxr_register_test(testUsdImagingGLUsdUdimsNonBindless_TextureFallback
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage usdUdimsTextureFallback.usda -write usdUdimsTextureFallback.png"
    IMAGE_DIFF_COMPARE
        usdUdimsTextureFallback.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)

pxr_register_test(testUsdImagingGLUsdUdimsNonBindless_DifferentDir
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -stage dir/usdUdimsDifferentDir.usda -write usdUdimsDifferentDir.png"
    IMAGE_DIFF_COMPARE
    usdUdimsDifferentDir.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdUdims
    ENV
        HGIGL_ENABLE_BINDLESS_TEXTURE=0
)

pxr_register_test(testUsdImagingGLUsdSkelExtCompCPU_arm_baked
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -shading wireOnSurface -stage arm_baked.usda -times 1 3 7 -write usdSkel_arm_baked.png"
    IMAGE_DIFF_COMPARE
        usdSkel_arm_baked_001.png
        usdSkel_arm_baked_003.png
        usdSkel_arm_baked_007.png
    FAIL 0.1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdSkel
    ENV
        USDSKELIMAGING_FORCE_CPU_COMPUTE=1
)

pxr_register_test(testUsdImagingGLUsdSkelExtCompCPU_arm
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -shading wireOnSurface -stage arm.usda -times 1 3 7 -write usdSkel_arm_extComp_CPU.png"
    IMAGE_DIFF_COMPARE
        usdSkel_arm_extComp_CPU_001.png
        usdSkel_arm_extComp_CPU_003.png
        usdSkel_arm_extComp_CPU_007.png
    FAIL 0.1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdSkel
    ENV
        USDSKELIMAGING_FORCE_CPU_COMPUTE=1
)

pxr_register_test(testUsdImagingGLUsdSkelExtCompCPU_twoBends
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -shading wireOnSurface -stage twoBends.usda -write usdSkel_twoBends_extComp_CPU.png"
    IMAGE_DIFF_COMPARE
        usdSkel_twoBends_extComp_CPU.png
    FAIL 0.1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdSkel
    ENV
        USDSKELIMAGING_FORCE_CPU_COMPUTE=1
)

pxr_register_test(testUsdImagingGLUsdSkelExtCompGPU_arm_baked
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -shading wireOnSurface -stage arm_baked.usda -times 1 3 7 -write usdSkel_arm_baked.png"
    IMAGE_DIFF_COMPARE
        usdSkel_arm_baked_001.png
        usdSkel_arm_baked_003.png
        usdSkel_arm_baked_007.png
    FAIL 0.1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdSkel
    ENV
        USDSKELIMAGING_FORCE_CPU_COMPUTE=0
)

pxr_register_test(testUsdImagingGLUsdSkelExtCompGPU_arm
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -shading wireOnSurface -stage arm.usda -times 1 3 7 -write usdSkel_arm_extComp_GPU.png"
    IMAGE_DIFF_COMPARE
        usdSkel_arm_extComp_GPU_001.png
        usdSkel_arm_extComp_GPU_003.png
        usdSkel_arm_extComp_GPU_007.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdSkel
    ENV
        USDSKELIMAGING_FORCE_CPU_COMPUTE=0
)

pxr_register_test(testUsdImagingGLUsdSkelExtCompGPU_twoBends
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -camlight -shading wireOnSurface -stage twoBends.usda -write usdSkel_twoBends_extComp_GPU.png"
    IMAGE_DIFF_COMPARE
        usdSkel_twoBends_extComp_GPU.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdSkel
    ENV
        USDSKELIMAGING_FORCE_CPU_COMPUTE=0
)

pxr_register_test(testUsdImagingGLMaterialTag
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -cullStyle back -offscreen -frameAll -stage materialTag.usda -write testUsdImagingGLMaterialTag.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLMaterialTag.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLMaterialTag
)

pxr_register_test(testUsdImagingGLMaterialStrengthOrder
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -camera /camera -lighting -offscreen -stage bindingStrength.usda -write bindingStrength.png"
    IMAGE_DIFF_COMPARE
        bindingStrength.png
    FAIL 0.1
    FAIL_PERCENT 0.002
    WARN 0.01
    WARN_PERCENT 0.0075
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLMaterialStrengthOrder
    # The UsdImagingDelegate did not apply the material override to native instances.
)

pxr_register_test(testUsdImagingGLInstancePrimvars
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage test.usda -write testUsdImagingGLInstancePrimvars.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancePrimvars.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancePrimvars
)

pxr_register_test(testUsdImagingGLInstancePrimvars_Filtering
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage testFiltering.usda -write testUsdImagingGLInstancePrimvarsFiltering.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancePrimvarsFiltering.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancePrimvars
)

pxr_register_test(testUsdImagingGLInstancePrimvars_Animated
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -times 1 2 3 -stage testAnimated.usda -write testUsdImagingGLInstancePrimvarsAnimated.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInstancePrimvarsAnimated_001.png
        testUsdImagingGLInstancePrimvarsAnimated_002.png
        testUsdImagingGLInstancePrimvarsAnimated_003.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInstancePrimvars
)

pxr_register_test(testUsdImagingGLSimpleVolumes
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage simpleVolumes.usda -write testUsdImagingGLSimpleVolumes.png -clear 0 0 0 1 -lighting -camera /main_cam -renderSetting volumeRaymarchingStepSize float 0.04 -renderSetting volumeRaymarchingStepSizeLighting float 0.05"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSimpleVolumes.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSimpleVolumes
)

pxr_register_test(testUsdImagingGLSimpleVolumes_Glow
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage simpleVolumeGlow.usda -write testUsdImagingGLSimpleVolumeGlow.png -clear 0 0 0 1 -lighting -camera /main_cam -renderSetting volumeRaymarchingStepSize float 0.05 -renderSetting volumeRaymarchingStepSizeLighting float 0.05"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSimpleVolumeGlow.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSimpleVolumes
)

pxr_register_test(testUsdImagingGLVolumeMaterial
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage volumeMaterial.usda -write testUsdImagingGLVolumeMaterial.png -clear 0 0 0 1 -lighting -camera /main_cam -renderSetting volumeRaymarchingStepSize float 0.05 -renderSetting volumeRaymarchingStepSizeLighting float 0.05"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLVolumeMaterial.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLVolumeMaterial
)

pxr_register_test(testUsdImagingGLBasisCurvesVaryingTopology
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -frameAll -offscreen -lighting -times 1 3 4 5 4 -stage bunnyCurves.usda -write testUsdImagingGLBasisCurvesVaryingTopology.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLBasisCurvesVaryingTopology_003.png
        testUsdImagingGLBasisCurvesVaryingTopology_004.png
        testUsdImagingGLBasisCurvesVaryingTopology_005.png
    FAIL .05
    FAIL_PERCENT .2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLBasisCurvesVaryingTopology
)

# Disable this test temporarily due to issue where test runs forever
pxr_register_test(testUsdImagingGLClippingPlanes
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -camera /World/main_cam -times 1 2 -stage clippingPlanes.usda -write testUsdImagingGLClippingPlanes.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLClippingPlanes_001.png
        testUsdImagingGLClippingPlanes_002.png
    FAIL 0.01
    FAIL_PERCENT 0.02
    WARN 0.02
    WARN_PERCENT 0.01
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLClippingPlanes
)

pxr_register_test(testUsdImagingGLAnimatedCamera
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -camera /World/main_cam -times 1 2 3 -stage cameraMoving.usda -write testUsdImagingGLAnimatedCamera.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLAnimatedCamera_001.png
        testUsdImagingGLAnimatedCamera_002.png
        testUsdImagingGLAnimatedCamera_003.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLAnimatedCamera
)

pxr_register_test(testUsdImagingGLCameraExposure
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -camera /World/main_cam -times 1 2 3 -stage cameraExposure.usda -write testUsdImagingGLCameraExposure.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLCameraExposure_001.png
        testUsdImagingGLCameraExposure_002.png
        testUsdImagingGLCameraExposure_003.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLCameraExposure
)

pxr_register_test(testUsdImagingGLAnimatedLights
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -times 1 2 3 -stage lightMoving.usda -write testUsdImagingGLAnimatedLights.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLAnimatedLights_001.png
        testUsdImagingGLAnimatedLights_002.png
        testUsdImagingGLAnimatedLights_003.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLAnimatedLights
)

pxr_register_test(testUsdImagingGLSdr_1
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -stage object.usda -write testUsdImagingGLSdr1.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSdr1.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSdr
)

pxr_register_test(testUsdImagingGLSdr_2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -stage usdGlslfxEmbedded.usda -write testUsdImagingGLSdr2.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLSdr2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLSdr
)

pxr_register_test(testUsdImagingGLInvalidInfoId
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -stage invalid_infoid.usda -write testUsdImagingGLInvalidInfoId1.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInvalidInfoId1.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInvalidInfoId
)

pxr_register_test(testUsdImagingGLInheritedPurpose_none
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose hide -renderPurpose hide -proxyPurpose hide -offscreen -lighting -frameAll -stage InheritedPurposes.usd -write testUsdImagingGLInheritedPurpose_none.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_none.png
    FAIL 0.1
    FAIL_PERCENT 0.2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)


pxr_register_test(testUsdImagingGLInheritedPurpose_guides
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose show -renderPurpose hide -proxyPurpose hide -offscreen -lighting -frameAll -stage InheritedPurposes.usd -write testUsdImagingGLInheritedPurpose_guides.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_guides.png
    FAIL 0.1
    FAIL_PERCENT 0.4
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)


pxr_register_test(testUsdImagingGLInheritedPurpose_render
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose hide -renderPurpose show -proxyPurpose hide -offscreen -lighting -frameAll -stage InheritedPurposes.usd -write testUsdImagingGLInheritedPurpose_render.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_render.png
    FAIL 0.1
    FAIL_PERCENT 0.4
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)


pxr_register_test(testUsdImagingGLInheritedPurpose_proxy
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose hide -renderPurpose hide -proxyPurpose show -offscreen -lighting -frameAll -stage InheritedPurposes.usd -write testUsdImagingGLInheritedPurpose_proxy.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_proxy.png
    FAIL 0.1
    FAIL_PERCENT 0.35
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)


pxr_register_test(testUsdImagingGLInheritedPurpose_all
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose show -renderPurpose show -proxyPurpose show -offscreen -lighting -frameAll -stage InheritedPurposes.usd -write testUsdImagingGLInheritedPurpose_all.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_all.png
    FAIL 0.1
    FAIL_PERCENT 0.4
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)

pxr_register_test(testUsdImagingGLInheritedPurpose_Instanced_none
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose hide -renderPurpose hide -proxyPurpose hide -offscreen -lighting -frameAll -stage InheritedPurposes_Instanced.usd -write testUsdImagingGLInheritedPurpose_none.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_none.png
    FAIL 0.1
    FAIL_PERCENT 0.2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)


pxr_register_test(testUsdImagingGLInheritedPurpose_Instanced_guides
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose show -renderPurpose hide -proxyPurpose hide -offscreen -lighting -frameAll -stage InheritedPurposes_Instanced.usd -write testUsdImagingGLInheritedPurpose_guides.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_guides.png
    FAIL 0.1
    FAIL_PERCENT 0.4
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)


pxr_register_test(testUsdImagingGLInheritedPurpose_Instanced_render
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose hide -renderPurpose show -proxyPurpose hide -offscreen -lighting -frameAll -stage InheritedPurposes_Instanced.usd -write testUsdImagingGLInheritedPurpose_render.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_render.png
    FAIL 0.1
    FAIL_PERCENT 0.4
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)


pxr_register_test(testUsdImagingGLInheritedPurpose_Instanced_proxy
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose hide -renderPurpose hide -proxyPurpose show -offscreen -lighting -frameAll -stage InheritedPurposes_Instanced.usd -write testUsdImagingGLInheritedPurpose_proxy.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_proxy.png
    FAIL 0.1
    FAIL_PERCENT 0.4
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)


pxr_register_test(testUsdImagingGLInheritedPurpose_Instanced_all
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -guidesPurpose show -renderPurpose show -proxyPurpose show -offscreen -lighting -frameAll -stage InheritedPurposes_Instanced.usd -write testUsdImagingGLInheritedPurpose_all.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInheritedPurpose_all.png
    FAIL 0.1
    FAIL_PERCENT 0.4
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInheritedPurpose
)

# Note that in the stage scene index, the displayColor authored on a material is ignored if there is a displayColor primvar authored on the prim using that material.
pxr_register_test(testUsdImagingGLInvalidUniversalSurface_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -frameAll -stage invalid_universal_surface.usda -write testUsdImagingGLInvalidUniversalSurface_SceneIndex.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLInvalidUniversalSurface_SceneIndex.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInvalidUniversalSurface
)

pxr_register_test(testUsdImagingGLNoFallbacks
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage primitives.usda -write testUsdImagingGLNoFallbacks.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLNoFallbacks.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFallbackPrimTypes
)


pxr_register_test(testUsdImagingGLFallbacks_1
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage fallbacks1.usda -write testUsdImagingGLFallbacks_1.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFallbacks_1.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFallbackPrimTypes
)


pxr_register_test(testUsdImagingGLFallbacks_2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage fallbacks2.usda -write testUsdImagingGLFallbacks_2.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFallbacks_2.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFallbackPrimTypes
)


pxr_register_test(testUsdImagingGLFallbacks_3
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -stage fallbacks3.usda -write testUsdImagingGLFallbacks_3.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFallbacks_3.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFallbackPrimTypes
)

pxr_register_test(testUsdImagingGLPrimvarProcessing
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -times 0 1 2 3   -stage points_widths.usda -write testUsdImagingGLPrimvarProcessing_points_widths.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPrimvarProcessing_points_widths_000.png
        testUsdImagingGLPrimvarProcessing_points_widths_001.png
        testUsdImagingGLPrimvarProcessing_points_widths_002.png
        testUsdImagingGLPrimvarProcessing_points_widths_003.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimvarProcessing
)

if (NOT APPLE)
pxr_register_test(testUsdImagingGLComposite
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -times 0 1 2 -stage moving_cubes.usda -camera /main_cam -presentComposite -write testUsdImagingGLComposite.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLComposite_000.png
        testUsdImagingGLComposite_001.png
        testUsdImagingGLComposite_002.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLComposite
)

pxr_register_test(testUsdImagingGLPresentDisabled
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -presentDisabled -offscreen -lighting -frameAll -stage sphere.usda -write testUsdImagingGLPresentDisabled.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPresentDisabled.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPresentDisabled
)
endif()

pxr_register_test(testUsdImagingGLFraming_1
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 0 0 640 480 -displayWindow 0 0 640 480 -windowPolicy fit -write testUsdImagingGLFraming1.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFraming1.png
    FAIL 0.01
    FAIL_PERCENT 0.04
    WARN 0.02
    WARN_PERCENT 0.02
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFraming
)


pxr_register_test(testUsdImagingGLFraming_2
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 0 40 640 430 -displayWindow 0 0 1280 960 -windowPolicy fit -write testUsdImagingGLFraming2.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFraming2.png
    FAIL 0.01
    FAIL_PERCENT 0.04
    WARN 0.02
    WARN_PERCENT 0.02
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFraming
)


pxr_register_test(testUsdImagingGLFraming_3
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 0 0 640 480 -displayWindow 0 0 320 480 -windowPolicy fit -write testUsdImagingGLFraming3.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFraming3.png
    FAIL 0.01
    FAIL_PERCENT 0.04
    WARN 0.02
    WARN_PERCENT 0.02
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFraming
)


pxr_register_test(testUsdImagingGLFraming_4
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 0 0 640 480 -displayWindow 0 0 320 480 -windowPolicy fit -pixelAspectRatio 1.5 -write testUsdImagingGLFraming4.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFraming4.png
    FAIL 0.01
    FAIL_PERCENT 0.04
    WARN 0.02
    WARN_PERCENT 0.02
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFraming
)


pxr_register_test(testUsdImagingGLFraming_5
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 25 136 367 298 -displayWindow 50 80 320 400 -windowPolicy fit -write testUsdImagingGLFraming5.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFraming5.png
    FAIL 0.01
    FAIL_PERCENT 0.04
    WARN 0.02
    WARN_PERCENT 0.02
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFraming
)


pxr_register_test(testUsdImagingGLFraming_6
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /OrthoCam -dataWindow 25 136 367 298 -displayWindow 50 80 320 400 -windowPolicy fit -write testUsdImagingGLFraming6.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLFraming6.png
    FAIL 0.01
    FAIL_PERCENT 0.04
    WARN 0.02
    WARN_PERCENT 0.02
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLFraming
)

pxr_register_test(testUsdImagingGLHWFaceCulling
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -times 0 1 2 3 -cullStyle backUnlessDoubleSided -shading smooth -frameAll -stage testHWFaceCulling.usda -write testHWFaceCulling.png"
    IMAGE_DIFF_COMPARE
        testHWFaceCulling_000.png
        testHWFaceCulling_001.png
        testHWFaceCulling_002.png
        testHWFaceCulling_003.png
    FAIL 0.05
    FAIL_PERCENT 0.001
    WARN 0.05
    WARN_PERCENT 0.0005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLHWFaceCulling
)

# The following test is disabled since the stages are unable to load any .tx files
# In theory these image files should be able to load through the hioOiio plugin but I have not
# been able to get that too work. I did try to convert these images through OIIO's iconvert tool
# but it also fails trying to open the .tx files
#pxr_register_test(testUsdImagingGLMipmap
#    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage testUsdImagingGLMipmap.usda -write testUsdImagingGLMipmap.png -times 3 6 10 14 17 -clear 0 0 0 1 -lighting -camera /main_cam"
#    IMAGE_DIFF_COMPARE
#        testUsdImagingGLMipmap_003.png
#        testUsdImagingGLMipmap_006.png
#        testUsdImagingGLMipmap_010.png
#        testUsdImagingGLMipmap_014.png
#        testUsdImagingGLMipmap_017.png
#    FAIL 0.05
#    FAIL_PERCENT 0.001
#    WARN 0.025
#    WARN_PERCENT 0.002
#    EXPECTED_RETURN_CODE 0
#    TESTENV testenv/testUsdImagingGLMipmap
#)

pxr_register_test(testUsdImagingGLPrimvarRefinement_Uniform_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLPrimvarRefinement.usda -write testUsdImagingGLPrimvarRefinement_Uniform_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPrimvarRefinement_Uniform_Low.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimvarRefinement
)


pxr_register_test(testUsdImagingGLPrimvarRefinement_Uniform_Medium
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.2 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLPrimvarRefinement.usda -write testUsdImagingGLPrimvarRefinement_Uniform_Medium.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPrimvarRefinement_Uniform_Medium.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimvarRefinement
)

pxr_register_test(testUsdImagingGLDisplacement_uniform_veryhigh_vertex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.4 -offscreen -lighting -shading wireOnSurface -camera /Camera -stage testUsdImagingGLDisplacement_vertex.usda -write testUsdImagingGLDisplacement_uniform_veryhigh_vertex.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDisplacement_uniform_veryhigh_vertex.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLDisplacement
)

pxr_register_test(testUsdImagingGLDisplacement_uniform_veryhigh_varying
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.4 -offscreen -lighting -shading wireOnSurface -camera /Camera -stage testUsdImagingGLDisplacement_varying.usda -write testUsdImagingGLDisplacement_uniform_veryhigh_varying.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDisplacement_uniform_veryhigh_varying.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLDisplacement
)

pxr_register_test(testUsdImagingGLDisplacement_uniform_veryhigh_faceVarying
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.4 -offscreen -lighting -shading wireOnSurface -camera /Camera -stage testUsdImagingGLDisplacement_faceVarying.usda -write testUsdImagingGLDisplacement_uniform_veryhigh_faceVarying.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDisplacement_uniform_veryhigh_faceVarying.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLDisplacement
)

pxr_register_test(testUsdImagingGLPrimvarRefinement_Adaptive_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLPrimvarRefinement.usda -write testUsdImagingGLPrimvarRefinement_Adaptive_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPrimvarRefinement_Adaptive_Low.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimvarRefinement
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)


pxr_register_test(testUsdImagingGLPrimvarRefinement_Adaptive_Medium
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.2 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLPrimvarRefinement.usda -write testUsdImagingGLPrimvarRefinement_Adaptive_Medium.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLPrimvarRefinement_Adaptive_Medium.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLPrimvarRefinement
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)

if (NOT APPLE)
pxr_register_test(testUsdImagingGLDisplacement_adaptive_veryhigh_vertex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.4 -offscreen -lighting -shading wireOnSurface -camera /Camera -stage testUsdImagingGLDisplacement_vertex.usda -write testUsdImagingGLDisplacement_adaptive_veryhigh_vertex.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDisplacement_adaptive_veryhigh_vertex.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLDisplacement
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)

pxr_register_test(testUsdImagingGLDisplacement_adaptive_veryhigh_varying
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.4 -offscreen -lighting -shading wireOnSurface -camera /Camera -stage testUsdImagingGLDisplacement_varying.usda -write testUsdImagingGLDisplacement_adaptive_veryhigh_varying.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDisplacement_adaptive_veryhigh_varying.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLDisplacement
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)
endif()

pxr_register_test(testUsdImagingGLDisplacement_adaptive_veryhigh_faceVarying
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.4 -offscreen -lighting -shading wireOnSurface -camera /Camera -stage testUsdImagingGLDisplacement_faceVarying.usda -write testUsdImagingGLDisplacement_adaptive_veryhigh_faceVarying.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLDisplacement_adaptive_veryhigh_faceVarying.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLDisplacement
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)

pxr_register_test(testUsdImagingGLGeomSubsets_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.0 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_Low.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
)


pxr_register_test(testUsdImagingGLGeomSubsets_Medium
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_Medium.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_Medium.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
)

pxr_register_test(testUsdImagingGLGeomSubsets_Points
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading points -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_Points.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_Points.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
)

pxr_register_test(testUsdImagingGLGeomSubsets_Quadrangulated
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_Quadrangulated.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_Quadrangulated.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
    ENV
        HD_ENABLE_FORCE_QUADRANGULATE=1
)


pxr_register_test(testUsdImagingGLGeomSubsets_QuadrangulatedPoints
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading points -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_QuadrangulatedPoints.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_QuadrangulatedPoints.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
    ENV
        HD_ENABLE_FORCE_QUADRANGULATE=1
)

pxr_register_test(testUsdImagingGLGeomSubsets_Low_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.0 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_Low.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
)


pxr_register_test(testUsdImagingGLGeomSubsets_Medium_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_Medium.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_Medium.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
)

pxr_register_test(testUsdImagingGLGeomSubsets_Points_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading points -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_Points.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_Points.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
)

pxr_register_test(testUsdImagingGLGeomSubsets_Quadrangulated_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_Quadrangulated.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_Quadrangulated.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
    ENV
        HD_ENABLE_FORCE_QUADRANGULATE=1
)


pxr_register_test(testUsdImagingGLGeomSubsets_QuadrangulatedPoints_SceneIndex
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading points -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_QuadrangulatedPoints.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_QuadrangulatedPoints.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
    ENV
        HD_ENABLE_FORCE_QUADRANGULATE=1
)

# Geom subsets on a subdivision surface with two face-varying primvars that have
# different index buffers (two face-varying topology channels). Each draw item
# (the remainder faces and each subset) must get the indices of every channel.
pxr_register_test(testUsdImagingGLGeomSubsets_MultiFvar_Low
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.0 -offscreen -lighting -camlight -shading smooth -camera /World/Cam -stage multiFvar.usda -write testUsdImagingGLGeomSubsets_MultiFvar_Low.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_MultiFvar_Low.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
)

pxr_register_test(testUsdImagingGLGeomSubsets_MultiFvar_Medium
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading smooth -camera /World/Cam -stage multiFvar.usda -write testUsdImagingGLGeomSubsets_MultiFvar_Medium.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_MultiFvar_Medium.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
)

pxr_register_test(testUsdImagingGLGeomSubsets_MultiFvar_Adaptive
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading smooth -camera /World/Cam -stage multiFvar.usda -write testUsdImagingGLGeomSubsets_MultiFvar_Adaptive.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLGeomSubsets_MultiFvar_Adaptive.png
    FAIL 1
    FAIL_PERCENT 2
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLGeomSubsets
    ENV
        HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
)

pxr_register_test(testUsdImagingGLAovVisualization_Storm_depth
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage viz_aov.usda -rendererAov depth -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLAovVisualization_Storm_depth.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLAovVisualization_Storm_depth.png
    FAIL 0.05
    FAIL_PERCENT 0.001
    WARN 0.025
    WARN_PERCENT 0.002
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLAovVisualization
)

if (NOT APPLE)
pxr_register_test(testUsdImagingGLAovVisualization_Storm_primId
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage viz_aov.usda -rendererAov primId -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLAovVisualization_Storm_primId.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLAovVisualization_Storm_primId.png
    FAIL 0.001
    FAIL_PERCENT 0.6
    WARN 0.025
    WARN_PERCENT 0.002
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLAovVisualization
)
endif()

pxr_register_test(testUsdImagingGLAovVisualization_Storm_Neye
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage viz_aov.usda -rendererAov Neye -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLAovVisualization_Storm_Neye.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLAovVisualization_Storm_Neye.png
    FAIL 0.05
    FAIL_PERCENT 0.02
    WARN 0.025
    WARN_PERCENT 0.002
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLAovVisualization
)

pxr_register_test(testUsdImagingGLInvalidMaterial
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth  -frameAll -numErrorsAllowed 1 -stage invalidMaterial.usda -write testUsdImagingGLInvalidMaterial.png"
    IMAGE_DIFF_COMPARE
    testUsdImagingGLInvalidMaterial.png
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLInvalidMaterial
    ENV
        HDST_ENABLE_BROKEN_SHADER_VISUAL_FEEDBACK=1
)

pxr_register_test(testUsdImagingGLDomeLightTaskController
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLTaskController --lightTexture testImage.png --stage test.usda"
    IMAGE_DIFF_COMPARE
        initialDome.png
        rotatedDome.png
    FAIL_PERCENT 0.2
    FAIL 0.01
    TESTENV testenv/testUsdImagingGLDomeLightTaskController
)

pxr_register_test(testUsdImagingGLVelocityMotion_24
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -camera /World/main_cam -stage scene.usda -times 1 2.5 4 -write testUsdImagingGLVelocityMotion.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLVelocityMotion_001.png
        testUsdImagingGLVelocityMotion_2.5.png
        testUsdImagingGLVelocityMotion_004.png
    FAIL_PERCENT 0.0004
    FAIL 0.008
    TESTENV testenv/testUsdImagingGLVelocityMotion
    ENV
        TF_DEBUG=HDSI_VELOCITY_MOTION
)

pxr_register_test(testUsdImagingGLVelocityMotion_48
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -shading wireOnSurface -camera /World/main_cam -stage scene48.usda -times 1 2.5 4 -write testUsdImagingGLVelocityMotion48.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLVelocityMotion48_001.png
        testUsdImagingGLVelocityMotion48_2.5.png
        testUsdImagingGLVelocityMotion48_004.png
    FAIL_PERCENT 0.0004
    FAIL 0.008
    TESTENV testenv/testUsdImagingGLVelocityMotion
    ENV
        TF_DEBUG=HDSI_VELOCITY_MOTION
)

pxr_register_test(testUsdImagingGLMaterialPrimvars
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -camera /main_cam -stage materialPrimvars.usda -write testUsdImagingGLMaterialPrimvars.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLMaterialPrimvars.png
    FAIL 0.04
    WARN 0.02
    FAIL_PERCENT 0.02
    WARN_PERCENT 0.01
    TESTENV testenv/testUsdImagingGLMaterialPrimvars)

pxr_register_test(testUsdImagingGLMaterialsAndInstancers_materialAsPiDescendant
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -shading smooth -frameAll -renderSetting domeLightCameraVisibility bool false -stage materialAsPiDescendant.usda -write materialAsPiDescendant.png"
    IMAGE_DIFF_COMPARE
        materialAsPiDescendant.png
        FAIL 0.008
        FAIL_PERCENT 0.001
    TESTENV testenv/testUsdImagingGLMaterialsAndInstancers)

#
# # Disabled pending Hydra 2 support
#
# pxr_register_test(testUsdImagingGLMaterialsAndInstancers_materialInNiPrototype
#     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -shading smooth -frameAll -renderSetting domeLightCameraVisibility bool false -stage materialInNiPrototype.usda -write materialInNiPrototype.png"
#     IMAGE_DIFF_COMPARE
#         materialInNiPrototype.png
#         FAIL 0.008
#         FAIL_PERCENT 0.001
#     TESTENV testenv/testUsdImagingGLMaterialsAndInstancers)

pxr_register_test(testUsdImagingGLMaterialsAndInstancers_materialAsNiInstance
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -shading smooth -frameAll -renderSetting domeLightCameraVisibility bool false -stage materialAsNiInstance.usda -write materialAsNiInstance.png"
    IMAGE_DIFF_COMPARE
        materialAsNiInstance.png
        FAIL 0.008
        FAIL_PERCENT 0.001
    TESTENV testenv/testUsdImagingGLMaterialsAndInstancers)

pxr_register_test(testUsdImagingGLUsdRenderPass_prune
    PYTHON
    COMMAND "${CMAKE_INSTALL_PREFIX}/bin/usdrecord --renderer HdStormRendererPlugin --renderPassPrimPath /Render/Passes/nospheres input.usda nospheres.exr"
    IMAGE_DIFF_COMPARE
        nospheres.exr
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdRenderPass)

pxr_register_test(testUsdImagingGLUsdRenderPass_visibility
    PYTHON
    COMMAND "${CMAKE_INSTALL_PREFIX}/bin/usdrecord --renderer HdStormRendererPlugin --renderPassPrimPath /Render/Passes/onlyspheres input.usda onlyspheres.exr"
    IMAGE_DIFF_COMPARE
        onlyspheres.exr
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdRenderPass)

pxr_register_test(testUsdImagingGLUsdRenderPassWithInstances_default
    PYTHON
    COMMAND "${CMAKE_INSTALL_PREFIX}/bin/usdrecord --renderer HdStormRendererPlugin --renderPassPrimPath /Render/Passes/default renderPassWithInstances.usda renderPassWithInstances_default.exr"
    IMAGE_DIFF_COMPARE
        renderPassWithInstances_default.exr
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdRenderPass)

pxr_register_test(testUsdImagingGLUsdRenderPassWithInstances_prune_test
    PYTHON
    COMMAND "${CMAKE_INSTALL_PREFIX}/bin/usdrecord --renderer HdStormRendererPlugin --renderPassPrimPath /Render/Passes/prune_test renderPassWithInstances.usda renderPassWithInstances_prune_test.exr"
    IMAGE_DIFF_COMPARE
        renderPassWithInstances_prune_test.exr
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdRenderPass)

pxr_register_test(testUsdImagingGLUsdRenderPassWithInstances_renderVisibility_test
    PYTHON
    COMMAND "${CMAKE_INSTALL_PREFIX}/bin/usdrecord --renderer HdStormRendererPlugin --renderPassPrimPath /Render/Passes/renderVisibility_test renderPassWithInstances.usda renderPassWithInstances_renderVisibility_test.exr"
    IMAGE_DIFF_COMPARE
        renderPassWithInstances_renderVisibility_test.exr
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdRenderPass)

pxr_register_test(testUsdImagingGLUsdRenderPassWithInstances_renderVisibility_test2
    PYTHON
    COMMAND "${CMAKE_INSTALL_PREFIX}/bin/usdrecord --renderer HdStormRendererPlugin --renderPassPrimPath /Render/Passes/renderVisibility_test2 renderPassWithInstances.usda renderPassWithInstances_renderVisibility_test2.exr"
    IMAGE_DIFF_COMPARE
        renderPassWithInstances_renderVisibility_test2.exr
    FAIL 1
    FAIL_PERCENT 1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLUsdRenderPass)

pxr_register_test(testUsdImagingGLTextureResync
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLTextureResync --stage testUsdImagingGLTextureResync.usda --deactivate /Scene/Looks/Material1/Texture --deactivate /Scene/Looks/Material2/Texture --write testUsdImagingGLTextureResync.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLTextureResync.png
    FAIL .05
    FAIL_PERCENT .1
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLTextureResync)

pxr_register_test(testUsdImagingGLOIT
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -frameAll -camera /Root/FrontCamera -stage scene.usda -write testUsdImagingGLOIT.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLOIT.png
    FAIL 0.008
    FAIL_PERCENT 0.001
    WARN 0.005
    WARN_PERCENT 0.0005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLOIT)

pxr_register_test(testUsdImagingGLOITPacked
    COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -camlight -frameAll -camera /Root/FrontCamera -stage scene.usda -write testUsdImagingGLOIT.png"
    IMAGE_DIFF_COMPARE
        testUsdImagingGLOIT.png
    FAIL 0.008
    FAIL_PERCENT 0.001
    WARN 0.004
    WARN_PERCENT 0.0005
    EXPECTED_RETURN_CODE 0
    TESTENV testenv/testUsdImagingGLOIT
    ENV
        HDX_ENABLE_OIT_PACKED_DATA=1)

#
# Conditionally install and register MaterialX tests
#
if (MaterialX_FOUND AND ${PXR_ENABLE_MATERIALX_SUPPORT})
    pxr_register_test(testUsdImagingGLMaterialXBasic_mxSimple
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxSimple.usda -write mxSimple.png"
        IMAGE_DIFF_COMPARE
            mxSimple.png
        FAIL 0.3
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.03
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_standardSurface
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage standardSurface.usda -write standardSurface.png"
        IMAGE_DIFF_COMPARE
            standardSurface.png
        FAIL 0.3
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_standardSurfaceMarble
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage standardSurfaceMarble.usda -write standardSurfaceMarble.png"
        IMAGE_DIFF_COMPARE
            standardSurfaceMarble.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.01
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_usdPreviewSurface
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage usdPreviewSurface.usda -write usdPreviewSurface.png"
        IMAGE_DIFF_COMPARE
            usdPreviewSurface.png
        FAIL 0.3
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.09
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_mxGlass
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxGlass.usda -write mxGlass.png"
        IMAGE_DIFF_COMPARE
            mxGlass.png
        FAIL 0.3
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_basicMxYup
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -stage basicMxYup.usda -camera /FrontCamera -write basicMxYup.png"
        IMAGE_DIFF_COMPARE
            basicMxYup.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.0025
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_basicMxZup
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -stage basicMxZup.usda -camera /FrontCamera -write basicMxZup.png"
        IMAGE_DIFF_COMPARE
            basicMxZup.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.0025
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_mxDirectLights
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage mxDirectLights.usda -write mxDirectLights.png"
        IMAGE_DIFF_COMPARE
            mxDirectLights.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.0025
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_mxDirectLightsCameraLight
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -camlight -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage mxDirectLights.usda -write mxDirectLightsCameraLight.png"
        IMAGE_DIFF_COMPARE
            mxDirectLightsCameraLight.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.0025
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_mxLights
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage mxLights.usda -write mxLights.png"
        IMAGE_DIFF_COMPARE
            mxLights.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_mxColorspaces
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxColorspaces.usda -write mxColorspaces.png"
        IMAGE_DIFF_COMPARE
            mxColorspaces.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    pxr_register_test(testUsdImagingGLMaterialXBasic_normalMap
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxNormalMap.usda -write mxNormalMap.png"
        IMAGE_DIFF_COMPARE
            mxNormalMap.png
        FAIL 0.15
        FAIL_PERCENT 0.1
        WARN 0.05
        WARN_PERCENT 0.03
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXBasic
    )

    # MaterialX materials using texture, texture coordinates, and geompropvalues.
    pxr_register_test(testUsdImagingGLMaterialXTextured_mxTextured
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxTextured.usda -write mxTextured.png"
        IMAGE_DIFF_COMPARE
            mxTextured.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.05
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
    )

    pxr_register_test(testUsdImagingGLMaterialXTextured_mxTextured2
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxTextured2.usda -write mxTextured2.png"
        IMAGE_DIFF_COMPARE
            mxTextured2.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.0025
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
    )

    pxr_register_test(testUsdImagingGLMaterialXTextured_mxGeomprop
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxGeomprop.usda -write mxGeomprop.png"
        IMAGE_DIFF_COMPARE
            mxGeomprop.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
    )

    pxr_register_test(testUsdImagingGLMaterialXTextured_mxTexcoord
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxTexcoord.usda -write mxTexcoord.png"
        IMAGE_DIFF_COMPARE
            mxTexcoord.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
    )

    pxr_register_test(testUsdImagingGLMaterialXTextured_mxDefaultTextureVals
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxDefaultTextureVals.usda -write mxDefaultTextureVals.png"
        IMAGE_DIFF_COMPARE
            mxDefaultTextureVals.png
        FAIL 0.5
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
    )

    pxr_register_test(testUsdImagingGLMaterialXTextured_mxFallbackDome
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxFallbackDome.usda -write mxFallbackDome.png"
        IMAGE_DIFF_COMPARE
            mxFallbackDome.png
        FAIL 0.5
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
    )

    pxr_register_test(testUsdImagingGLMaterialXTextured_mxDefaultGemopropVal
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage mxDefaultGeompropVal.usda -write mxDefaultGeompropVal.png"
        IMAGE_DIFF_COMPARE
            mxDefaultGeompropVal.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
    )

    pxr_register_test(testUsdImagingGLMaterialXTextured_mxTexColorspaces
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxTexColorspaces.usda -write mxTexColorspaces.png"
        IMAGE_DIFF_COMPARE
            mxTexColorspaces.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
    )

    pxr_register_test(testUsdImagingGLMaterialXTextured_udim
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage udim.usda -write udim.png"
        IMAGE_DIFF_COMPARE
            udim.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
    )
    pxr_register_test(testUsdImagingGLMaterialXTexturedBindless_mxTextured
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxTextured.usda -write mxTextured.png"
        IMAGE_DIFF_COMPARE
            mxTextured.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.05
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )

    pxr_register_test(testUsdImagingGLMaterialXTexturedBindless_mxTextured2
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage mxTextured2.usda -write mxTextured2.png"
        IMAGE_DIFF_COMPARE
            mxTextured2.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.0025
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )

    pxr_register_test(testUsdImagingGLMaterialXTexturedBindless_udim
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -frameAll -stage udim.usda -write udim.png"
        IMAGE_DIFF_COMPARE
            udim.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXTextured
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )

# These two tests are to provide direct comparisons between the Native and
# MaterialX implementations of PreviewSurface Materials.
# The first test is using purely Native PreviewSurface materials.
# The second uses identical scenes with equivalent MaterialX PreviewSurface
# materials.
# Native UsdPreviewSurface Materials:
    # pxr_register_test(testUsdImagingGLMaterialXvsNative_nativeDefault
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage nativeDefault.usda -write default.png"
    #     IMAGE_DIFF_COMPARE
    #         default.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.0075
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_nativeMmetallic
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage nativeMmetallic.usda -write metallic.png"
    #     IMAGE_DIFF_COMPARE
    #         metallic.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.6
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_nativeWorkflow
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage nativeWorkflow.usda -write workflow.png"
    #     IMAGE_DIFF_COMPARE
    #         workflow.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.2
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_nativeOpacity
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage nativeOpacity.usda -write opacity.png"
    #     IMAGE_DIFF_COMPARE
    #         opacity.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.2
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_nativeClearcoat
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage clearcoatNative.usda -write clearcoat.png"
    #     IMAGE_DIFF_COMPARE
    #         clearcoat.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.6
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_nativeEmissive
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage nativeEmissive.usda -write emissive.png"
    #     IMAGE_DIFF_COMPARE
    #         emissive.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.2
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_nativeNormalMap
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage nativeNormalMap.usda -write normalMapped.png"
    #     IMAGE_DIFF_COMPARE
    #         normalMapped.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.2
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

# MaterialX UsdPreviewSurface Materials:
    # pxr_register_test(testUsdImagingGLMaterialXvsNative_materialXdefault
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage materialXdefault.usda -write materialXdefault.png"
    #     IMAGE_DIFF_COMPARE
    #         default.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.0075
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_materialXmetallic
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage materialXmetallic.usda -write materialXmetallic.png"
    #     IMAGE_DIFF_COMPARE
    #         metallic.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.6
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_materialXworkflow
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage materialXworkflow.usda -write materialXworkflow.png"
    #     IMAGE_DIFF_COMPARE
    #         workflow.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.2
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_materialXopacity
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage materialXopacity.usda -write materialXopacity.png"
    #     IMAGE_DIFF_COMPARE
    #         opacity.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.2
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_materialXclearcoat
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage materialXclearcoat.usda -write materialXclearcoat.png"
    #     IMAGE_DIFF_COMPARE
    #         clearcoat.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.6
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_materialXemissive
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage materialXemissive.usda -write materialXemissive.png"
    #     IMAGE_DIFF_COMPARE
    #         emissive.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.2
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    # pxr_register_test(testUsdImagingGLMaterialXvsNative_materialXnormalMap
    #     COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage materialXnormalMap.usda -write materialXnormalMap.png"
    #     IMAGE_DIFF_COMPARE
    #         normalMapped.png
    #     FAIL 0.5
    #     FAIL_PERCENT 0.005
    #     WARN 0.05
    #     WARN_PERCENT 0.2
    #     EXPECTED_RETURN_CODE 0
    #     TESTENV testenv/testUsdImagingGLMaterialXvsNative
    # )

    pxr_register_test(testUsdImagingGLMaterialXLocalCustomNodes_simpleNodes
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage simpleNodes.usda -write simpleNodes.png"
        IMAGE_DIFF_COMPARE
            simpleNodes.png
        FAIL 0.1
        FAIL_PERCENT 0.1
        WARN 0.05
        WARN_PERCENT 0.2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXLocalCustomNodes
    )

    pxr_register_test(testUsdImagingGLMaterialXLocalCustomNodes_nestedNodes
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage nestedNodes.usda -write nestedNodes.png"
        IMAGE_DIFF_COMPARE
            nestedNodes.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXLocalCustomNodes
    )

    if (NOT APPLE)
    pxr_register_test(testUsdImagingGLMaterialXLocalCustomNodes_surfaceShaderNodes
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage surfaceShaderNodes.usda -write surfaceShaderNodes.png"
        IMAGE_DIFF_COMPARE
            surfaceShaderNodes.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXLocalCustomNodes
    )
    endif()

    if (NOT WIN32)
    pxr_register_test(testUsdImagingGLMaterialXLibraryCustomNodes_colorNode
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage colorNode.usda -write colorNode.png"
        IMAGE_DIFF_COMPARE
            colorNode.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXLibraryCustomNodes
        ENV
            PXR_MTLX_PLUGIN_SEARCH_PATHS=./libraryNodes
    )
    endif()

    pxr_register_test(testUsdImagingGLMaterialXLibraryCustomNodes_nestedNodes
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage nestedNodes.usda -write nestedNodes.png"
        IMAGE_DIFF_COMPARE
            nestedNodes.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXLibraryCustomNodes
        ENV
            PXR_MTLX_PLUGIN_SEARCH_PATHS=./libraryNodes
    )

    pxr_register_test(testUsdImagingGLMaterialXLibraryCustomNodes_texcoordNodes
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage texcoordNodes.usda -write texcoordNodes.png"
        IMAGE_DIFF_COMPARE
            texcoordNodes.png
        FAIL 0.5
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXLibraryCustomNodes
        ENV
            PXR_MTLX_PLUGIN_SEARCH_PATHS=./libraryNodes
    )

    if (NOT APPLE)
    pxr_register_test(testUsdImagingGLMaterialXLibraryCustomNodes_surfaceShaderNodes
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -sceneLights -shading smooth -complexity 1.3 -offscreen -camera /Camera -stage surfaceShaderNodes.usda -write surfaceShaderNodes.png"
        IMAGE_DIFF_COMPARE
            surfaceShaderNodes.png
        FAIL 0.1
        FAIL_PERCENT 0.005
        WARN 0.05
        WARN_PERCENT 0.2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLMaterialXLibraryCustomNodes
        ENV
            PXR_MTLX_PLUGIN_SEARCH_PATHS=./libraryNodes
    )
    endif()

    # Not a MaterialX test as such, but requires MaterialX support
    pxr_register_test(testUsdImagingGLGeomSubsets_Primvars_SceneIndex
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -shading wireOnSurface -stage primvars.usda -camera /World/main_cam -write testUsdImagingGLGeomSubsets_Primvars.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLGeomSubsets_Primvars.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLGeomSubsets
    )

    # Not a MaterialX test as such, but requires MaterialX support
    pxr_register_test(testUsdImagingGLNativeImplicits_implicitsWithMaterials
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -sceneLights -stage implicitsWithMaterials.usda -camera /main_cam -write testUsdImagingGLNativeImplicits_implicitsWithMaterials.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLNativeImplicits_implicitsWithMaterials.png
        FAIL_PERCENT 0.05
        FAIL 0.2
        TESTENV testenv/testUsdImagingGLNativeImplicits
        ENV
            HDST_ENABLE_NATIVE_IMPLICITS=1
    )

endif() # MaterialX tests

#
# Conditionally install and register Embree tests
#
if (EMBREE_FOUND AND ${PXR_BUILD_EMBREE_PLUGIN})
    pxr_register_test(testUsdImagingGLHdEmbreePickAndHighlight
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLPickAndHighlight -renderer HdEmbreeRendererPlugin -offscreen -frameAll -stage test.usda -write testUsdImagingGLHdEmbreePickAndHighlight.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLHdEmbreePickAndHighlight_000.png
            testUsdImagingGLHdEmbreePickAndHighlight_001.png
            testUsdImagingGLHdEmbreePickAndHighlight_002.png
            testUsdImagingGLHdEmbreePickAndHighlight_003.png
            testUsdImagingGLHdEmbreePickAndHighlight_004.png
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLHdEmbreePickAndHighlight
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )

    pxr_register_test(testUsdImagingGLHdEmbree
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -renderer HdEmbreeRendererPlugin -stage primitives.usda -write default.png"
        IMAGE_DIFF_COMPARE
            default.png
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLHdEmbree
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )

    pxr_register_test(testUsdImagingGLHdEmbree_refined
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -lighting -shading smooth -frameAll -complexity 1.1 -renderer HdEmbreeRendererPlugin -stage primitives.usda -write refined.png"
        IMAGE_DIFF_COMPARE
            refined.png
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLHdEmbree
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )

    pxr_register_test(testUsdImagingGLFramingEmbree_1
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -renderer HdEmbreeRendererPlugin -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 0 0 640 480 -displayWindow 0 0 640 480 -windowPolicy fit -write testUsdImagingGLFramingEmbree1.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLFramingEmbree1.png
        FAIL 1
        FAIL_PERCENT 0.1
        WARN 0.02
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLFraming
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )


    pxr_register_test(testUsdImagingGLFramingEmbree_2
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -renderer HdEmbreeRendererPlugin -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 0 40 640 430 -displayWindow 0 0 1280 960 -windowPolicy fit -write testUsdImagingGLFramingEmbree2.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLFramingEmbree2.png
        FAIL 1
        FAIL_PERCENT 0.1
        WARN 0.02
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLFraming
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )


    pxr_register_test(testUsdImagingGLFramingEmbree_3
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -renderer HdEmbreeRendererPlugin -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 0 0 640 480 -displayWindow 0 0 320 480 -windowPolicy fit -write testUsdImagingGLFramingEmbree3.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLFramingEmbree3.png
        FAIL 1
        FAIL_PERCENT 0.1
        WARN 0.02
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLFraming
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )


    pxr_register_test(testUsdImagingGLFramingEmbree_4
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -renderer HdEmbreeRendererPlugin -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 0 0 640 480 -displayWindow 0 0 320 480 -windowPolicy fit -pixelAspectRatio 1.5 -write testUsdImagingGLFramingEmbree4.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLFramingEmbree4.png
        FAIL 1
        FAIL_PERCENT 0.1
        WARN 0.02
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLFraming
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )


    pxr_register_test(testUsdImagingGLFramingEmbree_5
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -renderer HdEmbreeRendererPlugin -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /main_cam -dataWindow 25 136 367 298 -displayWindow 50 80 320 400 -windowPolicy fit -write testUsdImagingGLFramingEmbree5.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLFramingEmbree5.png
        FAIL 1
        FAIL_PERCENT 0.1
        WARN 0.02
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLFraming
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )


    pxr_register_test(testUsdImagingGLFramingEmbree_6
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -renderer HdEmbreeRendererPlugin -offscreen -stage framing.usda -clear 0 0 0 1 -lighting -camera /OrthoCam -dataWindow 25 136 367 298 -displayWindow 50 80 320 400 -windowPolicy fit -write testUsdImagingGLFramingEmbree6.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLFramingEmbree6.png
        FAIL 1
        FAIL_PERCENT 0.1
        WARN 0.02
        WARN_PERCENT 0.02
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLFraming
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )

    pxr_register_test(testUsdImagingGLAovVisualization_Embree_depth
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage viz_aov.usda -renderer HdEmbreeRendererPlugin -rendererAov depth -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLAovVisualization_Embree_depth.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLAovVisualization_Embree_depth.png
        FAIL 0.05
        FAIL_PERCENT 0.025
        WARN 0.025
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLAovVisualization
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )


    pxr_register_test(testUsdImagingGLAovVisualization_Embree_primId
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage viz_aov.usda -renderer HdEmbreeRendererPlugin -rendererAov primId -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLAovVisualization_Embree_primId.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLAovVisualization_Embree_primId.png
        FAIL 0.05
        FAIL_PERCENT 0.025
        WARN 0.025
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLAovVisualization
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )


    pxr_register_test(testUsdImagingGLAovVisualization_Embree_normal
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage viz_aov.usda -renderer HdEmbreeRendererPlugin -rendererAov normal -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLAovVisualization_Embree_normal.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLAovVisualization_Embree_normal.png
        FAIL 0.05
        FAIL_PERCENT 0.025
        WARN 0.025
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLAovVisualization
        ENV
            HDEMBREE_JITTER_CAMERA=0
            HDEMBREE_AMBIENT_OCCLUSION_SAMPLES=0
            HDEMBREE_SAMPLES_TO_CONVERGENCE=1
    )
endif() # Embree tests

#
# Conditionally install and register tests that rely on PTEX.
#
if (PTEX_FOUND AND ${PXR_ENABLE_PTEX_SUPPORT})
    pxr_register_test(testUsdImagingGLBasicDrawing_shaders
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -offscreen -stage basicDrawing/shaders.usd -frameAll -write testUsdImagingGLBasicDrawing_shaders.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLBasicDrawing_shaders.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLBasicDrawing
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )

    pxr_register_test(testUsdImagingGLBasicDrawing_shadersBindings
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -offscreen -stage basicDrawing/shaders_bindings.usd -frameAll -write testUsdImagingGLBasicDrawing_shadersBindings.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLBasicDrawing_shadersBindings.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLBasicDrawing
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )

    pxr_register_test(testUsdImagingGLBasicDrawing_shadersRelative
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -offscreen -stage basicDrawing/shaders-relative.usd -frameAll -write testUsdImagingGLBasicDrawing_shadersRelative.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLBasicDrawing_shadersRelative.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLBasicDrawing
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )

    pxr_register_test(testUsdImagingGLBasicDrawing_shadersAnim
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -offscreen -times 1 2 3 -stage basicDrawing/shaders_anim.usd -frameAll -write testUsdImagingGLBasicDrawing_shadersAnim.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLBasicDrawing_shadersAnim_001.png
            testUsdImagingGLBasicDrawing_shadersAnim_002.png
            testUsdImagingGLBasicDrawing_shadersAnim_003.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLBasicDrawing
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )

    pxr_register_test(testUsdImagingGLGeomSubsets_Adaptive
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.1 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_Adaptive.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLGeomSubsets_Adaptive.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLGeomSubsets
        ENV
            HD_ENABLE_OPENSUBDIV3_ADAPTIVE=1
    )

    pxr_register_test(testUsdImagingGLGeomSubsets_High
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.2 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_High.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLGeomSubsets_High.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLGeomSubsets
    )


    pxr_register_test(testUsdImagingGLGeomSubsets_VeryHigh
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -complexity 1.3 -offscreen -lighting -camlight -shading wireOnSurface -frameAll -stage testUsdImagingGLGeomSubsets.usda -write testUsdImagingGLGeomSubsets_VeryHigh.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLGeomSubsets_VeryHigh.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLGeomSubsets
    )

    pxr_register_test(testUsdImagingGLInstancing_instance
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage instance.usda -write testUsdImagingGLInstancing_instance.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLInstancing_instance.png
        FAIL 0.02
        FAIL_PERCENT 0.075
        WARN 0.01
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLInstancing
    )

    pxr_register_test(testUsdImagingGLInstancing_instance2
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage instance2.usda -write testUsdImagingGLInstancing_instance2.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLInstancing_instance2.png
        FAIL 0.02
        FAIL_PERCENT 0.075
        WARN 0.01
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLInstancing
    )

    pxr_register_test(testUsdImagingGLInstancing_instance3
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage instance3.usda -write testUsdImagingGLInstancing_instance3.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLInstancing_instance3.png
        FAIL 0.02
        FAIL_PERCENT 0.075
        WARN 0.01
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLInstancing
    )

    pxr_register_test(testUsdImagingGLInstancing_nestedInstance
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage nestedInstance.usda -write testUsdImagingGLInstancing_nestedInstance.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLInstancing_nestedInstance.png
        FAIL 0.02
        FAIL_PERCENT 0.075
        WARN 0.01
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLInstancing
    )

    pxr_register_test(testUsdImagingGLInstancing_SceneIndex_instance
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage instance.usda -write testUsdImagingGLInstancing_instance.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLInstancing_instance.png
        FAIL 0.02
        FAIL_PERCENT 0.075
        WARN 0.01
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLInstancing
    )

    pxr_register_test(testUsdImagingGLInstancing_SceneIndex_instance2
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage instance2.usda -write testUsdImagingGLInstancing_instance2.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLInstancing_instance2.png
        FAIL 0.02
        FAIL_PERCENT 0.075
        WARN 0.01
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLInstancing
    )

    pxr_register_test(testUsdImagingGLInstancing_SceneIndex_instance3
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage instance3.usda -write testUsdImagingGLInstancing_instance3.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLInstancing_instance3.png
        FAIL 0.02
        FAIL_PERCENT 0.075
        WARN 0.01
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLInstancing
    )

    pxr_register_test(testUsdImagingGLInstancing_SceneIndex_nestedInstance
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -frameAll -lighting -stage nestedInstance.usda -write testUsdImagingGLInstancing_nestedInstance.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLInstancing_nestedInstance.png
        FAIL 0.02
        FAIL_PERCENT 0.075
        WARN 0.01
        WARN_PERCENT 0.005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLInstancing
    )

    pxr_register_test(testUsdImagingGLBasicDrawingNonBindless_shaders
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -offscreen -stage shaders.usd -frameAll -write testUsdImagingGLBasicDrawingNonBindless_shaders.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLBasicDrawingNonBindless_shaders.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLBasicDrawingNonBindless
        ENV
           HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )

    pxr_register_test(testUsdImagingGLBasicDrawingNonBindless_shadersRelative
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -lighting -offscreen -stage shaders-relative.usd -frameAll -write testUsdImagingGLBasicDrawingNonBindless_shadersRelative.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLBasicDrawingNonBindless_shadersRelative.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLBasicDrawingNonBindless
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )
endif() # PTEX tests

#
# Conditionally install and register tests that rely on OpenVDB.
#
if (OPENVDB_FOUND AND ${PXR_ENABLE_OPENVDB_SUPPORT})
    pxr_register_test(testUsdImagingGLVdbVolume
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolume.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolume.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolume.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )


    pxr_register_test(testUsdImagingGLVdbVolume_DisableSceneMaterials
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -disableSceneMaterials -offscreen -stage vdbVolume.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeDisableSceneMaterials.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeDisableSceneMaterials.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )


    pxr_register_test(testUsdImagingGLVdbVolume_Large
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeLarge.usda -clear 0 0 0 1 -lighting -camera /World/main_cam -write testUsdImagingGLVdbVolumeLarge.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeLarge.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )


    pxr_register_test(testUsdImagingGLVdbVolume_Flipped
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeFlipped.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeFlipped.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeFlipped.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )


    pxr_register_test(testUsdImagingGLVdbVolume_FallbackMaterial
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeFallbackMaterial.usda -times 1 2 3 -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeFallbackMaterial.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeFallbackMaterial_001.png
            testUsdImagingGLVdbVolumeFallbackMaterial_002.png
            testUsdImagingGLVdbVolumeFallbackMaterial_003.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )


    pxr_register_test(testUsdImagingGLVdbVolume_Inside
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeInside.usda -times 1 13 -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeInside.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeInside_001.png
            testUsdImagingGLVdbVolumeInside_013.png
        FAIL 0.005
        FAIL_PERCENT 1
        WARN 0.005
        WARN_PERCENT 0.0005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )


    pxr_register_test(testUsdImagingGLVdbVolume_Ortho
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeOrtho.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeOrtho.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeOrtho.png
        FAIL 0.005
        FAIL_PERCENT 2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )


    pxr_register_test(testUsdImagingGLVdbVolume_TwoFields
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeTwoFields.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeTwoFields.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeTwoFields.png
        FAIL_PERCENT 2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )


    pxr_register_test(testUsdImagingGLVdbVolume_TargetMemory
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeTargetMemory.usda -times 2 -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeTargetMemory.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeTargetMemory_002.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=1
    )

    pxr_register_test(testUsdImagingGLVdbVolumeNonBindless
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolume.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolume.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolume.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )


    pxr_register_test(testUsdImagingGLVdbVolumeNonBindless_DisableSceneMaterials
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -disableSceneMaterials -offscreen -stage vdbVolume.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeDisableSceneMaterials.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeDisableSceneMaterials.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )


    pxr_register_test(testUsdImagingGLVdbVolumeNonBindless_Large
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeLarge.usda -clear 0 0 0 1 -lighting -camera /World/main_cam -write testUsdImagingGLVdbVolumeLarge.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeLarge.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )


    pxr_register_test(testUsdImagingGLVdbVolumeNonBindless_Flipped
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeFlipped.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeFlipped.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeFlipped.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )


    pxr_register_test(testUsdImagingGLVdbVolumeNonBindless_FallbackMaterial
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeFallbackMaterial.usda -times 1 2 3 -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeFallbackMaterial.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeFallbackMaterial_001.png
            testUsdImagingGLVdbVolumeFallbackMaterial_002.png
            testUsdImagingGLVdbVolumeFallbackMaterial_003.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )


    pxr_register_test(testUsdImagingGLVdbVolumeNonBindless_Inside
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeInside.usda -times 1 13 -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeInside.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeInside_001.png
            testUsdImagingGLVdbVolumeInside_013.png
        FAIL 0.005
        FAIL_PERCENT 1
        WARN 0.005
        WARN_PERCENT 0.0005
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )


    pxr_register_test(testUsdImagingGLVdbVolumeNonBindless_Ortho
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeOrtho.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeOrtho.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeOrtho.png
        FAIL 0.005
        FAIL_PERCENT 2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )


    pxr_register_test(testUsdImagingGLVdbVolumeNonBindless_TwoFields
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeTwoFields.usda -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeTwoFields.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeTwoFields.png
        FAIL_PERCENT 2
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )


    pxr_register_test(testUsdImagingGLVdbVolumeNonBindless_TargetMemory
        COMMAND "${CMAKE_INSTALL_PREFIX}/tests/testUsdImagingGLBasicDrawing -offscreen -stage vdbVolumeTargetMemory.usda -times 2 -clear 0 0 0 1 -lighting -camera /main_cam -write testUsdImagingGLVdbVolumeTargetMemory.png"
        IMAGE_DIFF_COMPARE
            testUsdImagingGLVdbVolumeTargetMemory_002.png
        FAIL 1
        FAIL_PERCENT 1
        EXPECTED_RETURN_CODE 0
        TESTENV testenv/testUsdImagingGLVdbVolume
        ENV
            HGIGL_ENABLE_BINDLESS_TEXTURE=0
    )
endif()
