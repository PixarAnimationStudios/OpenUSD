#
# Copyright 2016 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.
#

# Save the current value of BUILD_SHARED_LIBS and restore it at
# the end of this file, since some of the Find* modules invoked
# below may wind up stomping over this value.
set(build_shared_libs "${BUILD_SHARED_LIBS}")

# Core USD Package Requirements 
# ----------------------------------------------

if (PXR_ALLOW_FETCH_CONTENT)
    include(FetchContent)
endif()


# Threads.  Save the libraries needed in PXR_THREAD_LIBS;  we may modify
# them later.  We need the threads package because some platforms require
# it when using C++ functions from #include <thread>.
set(CMAKE_THREAD_PREFER_PTHREAD TRUE)
find_package(Threads REQUIRED)
set(PXR_THREAD_LIBS "${CMAKE_THREAD_LIBS_INIT}")

if (PXR_ALLOW_FETCH_CONTENT)
    # NOTE: Disabling `TBB_FIND_PACKAGE`, `TBB_STRICT` and `TBB_TEST` are recommended
    # when `PXR_ALLOW_FETCH_CONTENT` is enabled.
    FetchContent_Declare(
        TBB
        URL https://github.com/oneapi-src/oneTBB/archive/refs/tags/v2021.13.4.zip
        URL_HASH SHA256=43525a1b83272b3eaed6e3d17ef29a5b6f150595fd053d4626d3e8012a2be7ad
        # OneTBB declares `AnyNewerVersion` compatability so newer packages
        # than 2021.13 will satsify the `find_package` call. 2021.13 is
        # required because 2021.12 and earlier was incompatible with
        # FetchContent due to its setting of `TBB_DIR`.
        FIND_PACKAGE_ARGS 2021.13 COMPONENTS tbb CONFIG
    )
    FetchContent_Declare(
        MaterialX
        URL https://github.com/AcademySoftwareFoundation/MaterialX/archive/v1.39.5.zip
        URL_HASH SHA256=830b33e96069a69440df175d8ab0951b292893030d825235fbb3b3f846604dda
        # Satisfied by any MaterialX 1.X version newer than 1.39.5
        FIND_PACKAGE_ARGS 1.39.5...<2 CONFIG
    )
endif()

if(PXR_ENABLE_PYTHON_SUPPORT)
    # 1--Python.
    macro(setup_python_package package)
        find_package(${package} COMPONENTS Interpreter Development REQUIRED)

        # Set up versionless variables so that downstream libraries don't
        # have to worry about which Python version is being used.
        set(PYTHON_EXECUTABLE "${${package}_EXECUTABLE}")
        set(PYTHON_INCLUDE_DIRS "${${package}_INCLUDE_DIRS}")
        set(PYTHON_VERSION_MAJOR "${${package}_VERSION_MAJOR}")
        set(PYTHON_VERSION_MINOR "${${package}_VERSION_MINOR}")

        # PXR_PY_UNDEFINED_DYNAMIC_LOOKUP might be explicitly set when 
        # packaging wheels, or when cross compiling to a Python environment 
        # that is not the current interpreter environment.
        # If it was not explicitly set to ON or OFF, then determine whether 
        # Python was statically linked to its runtime library by fetching the
        # sysconfig variable LDLIBRARY, and set the variable accordingly.
        # If the variable does not exist, PXR_PY_UNDEFINED_DYNAMIC_LOOKUP will
        # default to OFF. On Windows, LDLIBRARY does not exist, as the default
        # will always be OFF.
        if((NOT WIN32) AND (NOT DEFINED PXR_PY_UNDEFINED_DYNAMIC_LOOKUP))
            execute_process(COMMAND ${PYTHON_EXECUTABLE} "-c" "import sysconfig;print(sysconfig.get_config_var('LDLIBRARY'))"
                OUTPUT_STRIP_TRAILING_WHITESPACE
                OUTPUT_VARIABLE PXR_PYTHON_LINKED_LIBRARY
            )
            get_filename_component(PXR_PYTHON_LINKED_LIBRARY_EXT ${PXR_PYTHON_LINKED_LIBRARY} LAST_EXT)
            if(PXR_PYTHON_LINKED_LIBRARY_EXT STREQUAL ".a")
                set(PXR_PY_UNDEFINED_DYNAMIC_LOOKUP ON)
                message(STATUS 
                        "PXR_PY_UNDEFINED_DYNAMIC_LOOKUP wasn't specified, forced ON because Python statically links ${PXR_PYTHON_LINKED_LIBRARY}")
            endif()
        endif()

        # This option indicates that we don't want libraries to explicitly link
        # to the Python libraries. However, executables must link to the Python
        # libraries to avoid missing symbol errors. See BUILDING.md for details.
        if(PXR_PY_UNDEFINED_DYNAMIC_LOOKUP AND NOT WIN32)
            set(PYTHON_LIBRARIES "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:${package}::Python>")
        else()
            set(PYTHON_LIBRARIES "${package}::Python")
        endif()
    endmacro()

    # USD builds only work with Python3
    setup_python_package(Python3)

    # Set the default Python bindings install directory if the user has not
    # provided an explicit value. The default is "lib/pythonX.Y/site-packages"
    # relative to the install prefix, matching the directory where the USD
    # shared libraries are installed. On Windows the convention is simply
    # "Lib/site-packages" (no version component).
    if(NOT PXR_PYTHON_INSTALL_DIR)
        if(WIN32)
            set(_pxr_default_python_install_dir "Lib/site-packages")
        else()
            set(_pxr_default_python_install_dir
                "lib/python${PYTHON_VERSION_MAJOR}.${PYTHON_VERSION_MINOR}/site-packages")
        endif()
        set(PXR_PYTHON_INSTALL_DIR "${_pxr_default_python_install_dir}"
            CACHE STRING
            "Directory for installing Python bindings."
            FORCE)
        unset(_pxr_default_python_install_dir)
    endif()

    message(STATUS "Installing Python bindings to ${PXR_PYTHON_INSTALL_DIR}")

    # --Jinja2
    find_package(Jinja2)
else()
    # -- Python
    # A Python interpreter is still required for certain build options.
    if (PXR_BUILD_DOCUMENTATION OR PXR_BUILD_TESTS
        OR PXR_VALIDATE_GENERATED_CODE)

        # We only need to check for Python3 components
        find_package(Python3 COMPONENTS Interpreter)
        set(PYTHON_EXECUTABLE ${Python3_EXECUTABLE})
    endif()
endif()

# Convert paths to CMake path format on Windows to avoid string parsing
# issues when we pass PYTHON_EXECUTABLE or PYTHON_INCLUDE_DIRS to
# pxr_library or other functions.
if(WIN32)
    if(PYTHON_EXECUTABLE)
        file(TO_CMAKE_PATH ${PYTHON_EXECUTABLE} PYTHON_EXECUTABLE)
    endif()

    if(PYTHON_INCLUDE_DIRS)
        file(TO_CMAKE_PATH ${PYTHON_INCLUDE_DIRS} PYTHON_INCLUDE_DIRS)
    endif()
endif()

# --TBB
if (PXR_ALLOW_FETCH_CONTENT)
    message(STATUS "Resolving OneTBB Via FetchContent_MakeAvailable."
                   "Setting `PXR_FIND_TBB_IN_CONFIG` to `ON`.")
    set(PXR_FIND_TBB_IN_CONFIG ON)
    block(PROPAGATE TBB_VERSION)
        # TODO: OpenUSD forces `CMAKE_INCLUDE_CURRENT_DIR` on but OneTBB
        # requires it to be off. OpenUSD should be updated to not require
        # it.
        set(CMAKE_INCLUDE_CURRENT_DIR OFF)
        FetchContent_MakeAvailable(TBB)
        get_target_property(_pxr_tbb_imported TBB::tbb IMPORTED)
        # If TBB::tbb isn't imported, assume that it's been fetched and
        # built from source
        if (NOT _pxr_tbb_imported)
            FetchContent_GetProperties(TBB SOURCE_DIR _pxr_fetched_source_dir)
            # Extract TBB_VERSION from the fetched source for propagation
            get_directory_property(
                TBB_VERSION
                DIRECTORY ${_pxr_fetched_source_dir}
                DEFINITION TBB_VERSION
            )
        endif()
    endblock()
    # Ensure that `TBB_VERSION` is propagated for `pxrConfig.cmake`.
    if (NOT DEFINED TBB_VERSION)
        message(SEND_ERROR "`TBB_VERSION` was not propagated and will be "
                           "missing in the generated config.")
    endif()
elseif (DEFINED PXR_FIND_TBB_IN_CONFIG)
    if (PXR_FIND_TBB_IN_CONFIG)
        find_package(TBB CONFIG REQUIRED COMPONENTS tbb)
    else()
        find_package(TBB REQUIRED COMPONENTS tbb)
    endif()
else()
    # Set PXR_FIND_TBB_IN_CONFIG appropriately so that downstream
    # pxrConfig knows how TBB was found and appropriately encodes the 
    # dependency.
    find_package(TBB CONFIG COMPONENTS tbb)
    if (TBB_FOUND)
        set(PXR_FIND_TBB_IN_CONFIG ON)
    else()
        find_package(TBB REQUIRED COMPONENTS tbb)
        set(PXR_FIND_TBB_IN_CONFIG OFF)
    endif()
endif()

# --math
if(WIN32)
    # Math functions are linked automatically by including math.h on Windows.
    set(M_LIB "")
else()
    set(M_LIB m)
endif()

if (NOT PXR_MALLOC_LIBRARY)
    if (NOT WIN32)
        message(STATUS "Using default system allocator because PXR_MALLOC_LIBRARY is unspecified")
    endif()
endif()

# Developer Options Package Requirements
# ----------------------------------------------
if (PXR_BUILD_DOCUMENTATION)
    find_program(DOXYGEN_EXECUTABLE
        NAMES doxygen
    )
    if (EXISTS ${DOXYGEN_EXECUTABLE})                                        
        message(STATUS "Found doxygen: ${DOXYGEN_EXECUTABLE}") 
    else()
        message(FATAL_ERROR 
                "doxygen not found, required for PXR_BUILD_DOCUMENTATION")
    endif()

    if (PXR_BUILD_HTML_DOCUMENTATION)
        find_program(DOT_EXECUTABLE
            NAMES dot
        )
        if (EXISTS ${DOT_EXECUTABLE})
            message(STATUS "Found dot: ${DOT_EXECUTABLE}") 
        else()
            message(FATAL_ERROR
                    "dot not found, required for PXR_BUILD_DOCUMENTATION")
        endif()
    endif()
endif()

# Imaging Components Package Requirements
# ----------------------------------------------

if (PXR_BUILD_IMAGING)
    # --OpenImageIO
    if (PXR_BUILD_OPENIMAGEIO_PLUGIN)
        find_package(OpenImageIO 3 REQUIRED CONFIG OPTIONAL_COMPONENTS idiff)
        add_definitions(-DPXR_OIIO_PLUGIN_ENABLED)
    elseif(PXR_BUILD_TESTS AND NOT IMAGE_DIFF_TOOL)
        find_package(OpenImageIO 3 CONFIG OPTIONAL_COMPONENTS idiff)
    endif()
    if (PXR_BUILD_TESTS)
        if (IMAGE_DIFF_TOOL)
            message(STATUS "Resolved IMAGE_DIFF_TOOL to $IMAGE_DIFF_TOOL")
        elseif (TARGET OpenImageIO::idiff)
            message(STATUS "Found idiff in OpenImageIO package")
        else()
            message(WARN
                    "Tests were enabled, but OpenImageIO was built "
                    "without idiff and IMAGE_DIFF_TOOL was unset.")
        endif()
    endif()
    # --OpenColorIO
    if (PXR_BUILD_OPENCOLORIO_PLUGIN)
        find_package(OpenColorIO REQUIRED CONFIG)
        add_definitions(-DPXR_OCIO_PLUGIN_ENABLED)
    endif()
    # --OpenGL
    if (PXR_ENABLE_GL_SUPPORT AND NOT PXR_APPLE_EMBEDDED)
        # Prefer legacy GL library over GLVND libraries if both
        # are installed.
        if (POLICY CMP0072)
            cmake_policy(SET CMP0072 OLD)
        endif()
        find_package(OpenGL REQUIRED)
        add_definitions(-DPXR_GL_SUPPORT_ENABLED)
    endif()
    # --Metal
    if (PXR_ENABLE_METAL_SUPPORT)
        add_definitions(-DPXR_METAL_SUPPORT_ENABLED)
    endif()
    if (PXR_ENABLE_VULKAN_SUPPORT)
        message(STATUS "Enabling experimental feature Vulkan support")
        if (EXISTS $ENV{VULKAN_SDK})
            find_package(Vulkan REQUIRED COMPONENTS shaderc_combined)
            list(APPEND VULKAN_LIBS Vulkan::Vulkan Vulkan::shaderc_combined)

            # Find the OS specific libs we need
            if (UNIX AND NOT APPLE)
                find_package(X11 REQUIRED)
                list(APPEND VULKAN_LIBS ${X11_LIBRARIES})
            elseif (WIN32)
                # No extra libs required
            endif()

            add_definitions(-DPXR_VULKAN_SUPPORT_ENABLED)
        else()
            message(FATAL_ERROR "VULKAN_SDK not valid")
        endif()
    endif()
    # --Opensubdiv
    find_package(OpenSubdiv 3.6...<4 REQUIRED CONFIG)
    # First check the shared, then the static library, just like find_library() in FindOpenSubdiv.cmake.
    foreach(postfix "" "_static")
        if(NOT TARGET OpenSubdiv::osdCPU${postfix})
            continue()
        endif()
        set(OPENSUBDIV_LIBRARIES OpenSubdiv::osdCPU${postfix})
        if(${PXR_BUILD_GPU_SUPPORT})
            list(APPEND OPENSUBDIV_LIBRARIES OpenSubdiv::osdGPU${postfix})
        endif()
        break()
    endforeach()
    list(GET OPENSUBDIV_LIBRARIES 0 OPENSUBDIV_OSDCPU_LIBRARY)
    # TODO: Remove in a future version. Nothing internal depends on it anymore.
    set(PXR_FIND_OPENSUBDIV_IN_CONFIG ON)
    # --Ptex
    if (PXR_ENABLE_PTEX_SUPPORT)
        find_package(PTex REQUIRED)
        add_definitions(-DPXR_PTEX_SUPPORT_ENABLED)
    endif()
    # --OpenVDB
    if (PXR_ENABLE_OPENVDB_SUPPORT)
        find_package(OpenVDB REQUIRED)
        add_definitions(-DPXR_OPENVDB_SUPPORT_ENABLED)
    endif()
    # --X11
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(X11)
        add_definitions(-DPXR_X11_SUPPORT_ENABLED)
    endif()
    # --Embree
    if (PXR_BUILD_EMBREE_PLUGIN)
        find_package(Embree 4 REQUIRED CONFIG)
        add_library(Embree::embree ALIAS embree)
    endif()
endif()

if (PXR_BUILD_USDVIEW)
    # --PySide
    find_package(PySide REQUIRED)
    # --PyOpenGL
    find_package(PyOpenGL REQUIRED)
endif()

# Third Party Plugin Package Requirements
# ----------------------------------------------
if (PXR_BUILD_PRMAN_PLUGIN)
    find_package(Renderman REQUIRED)
endif()

if (PXR_BUILD_ALEMBIC_PLUGIN)
    find_package(Alembic 1.8.9...<1.9 REQUIRED CONFIG)
    if (PXR_ENABLE_HDF5_SUPPORT)
        find_package(HDF5 REQUIRED
            COMPONENTS
                HL
            REQUIRED
        )
    endif()
endif()

if (PXR_BUILD_DRACO_PLUGIN)
    find_package(Draco 1.5.6...<1.6 REQUIRED CONFIG)
endif()

if (PXR_ENABLE_MATERIALX_SUPPORT)
    if (PXR_ALLOW_FETCH_CONTENT)
        block()
            # TODO: MaterialX should use the `PROJECT_NAME` to define
            # its config name since `CMAKE_PROJECT_NAME` is locked to the
            # top level project name. We temporarily set the top level
            # project name until that change is adopted.
            set(CMAKE_PROJECT_NAME "MaterialX")
            FetchContent_MakeAvailable(MaterialX)
        endblock()
    else()
        find_package(MaterialX REQUIRED)
    endif()
    add_definitions(-DPXR_MATERIALX_SUPPORT_ENABLED)
endif()

if(PXR_ENABLE_OSL_SUPPORT)
    # The OSL package config also locates OpenImageIO, which the OSL targets
    # link transitively, so this works regardless of PXR_BUILD_IMAGING.
    find_package(OSL REQUIRED CONFIG)
    set(REQUIRES_Imath TRUE)
    add_definitions(-DPXR_OSL_SUPPORT_ENABLED)
endif()

if (PXR_BUILD_PMC_PLUGIN)
    find_package(Pmc REQUIRED)
endif()

# Try and find Imath
# Use ImathConfig.cmake
if(REQUIRES_Imath)
    find_package(Imath CONFIG REQUIRED)
endif()

set(BUILD_SHARED_LIBS "${build_shared_libs}")
