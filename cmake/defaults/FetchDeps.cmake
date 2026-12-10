# Experimental FetchContent declaration of dependencies. Uses `OVERRIDE_FIND_PACKAGE`
# so that the first `find_package` call behaves like `FetchContent_MakeAvailable`.
# This can be injected via `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`.
include(FetchContent)

set(PXR_FIND_TBB_IN_CONFIG ON)

# NOTE: TBB_DIR must be set to "" in OneTBB 2021 for FetchContent to configure
# and build oneTBB via FetchContent. This
# seems no longer necessary in OneTBB 2022 and setting TBB_FIND_PACKAGE to OFF
# should be sufficient.
FetchContent_Declare(
    TBB
    URL https://github.com/oneapi-src/oneTBB/archive/refs/tags/v2021.12.0.zip
    URL_HASH SHA256=fe6ca052b5bdd2c6e0616b360c9b0dcbcc46e01bbd0aa8fd0517c17fc58931db
    OVERRIDE_FIND_PACKAGE
)

FetchContent_Declare(
    MaterialX
    URL https://github.com/AcademySoftwareFoundation/MaterialX/archive/v1.39.5.zip
    URL_HASH SHA256=830b33e96069a69440df175d8ab0951b292893030d825235fbb3b3f846604dda
    OVERRIDE_FIND_PACKAGE
)