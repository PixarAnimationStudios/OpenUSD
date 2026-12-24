//
// Copyright 2017 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"

#include "pxr/external/boost/python/def.hpp"
#include "pxr/external/boost/python/tuple.hpp"

#include <string>

PXR_NAMESPACE_USING_DIRECTIVE

using namespace pxr_boost::python;

void wrapVersion()
{
    def("GetMajorVersion", +[]() { return 0; },
        "This function is deprecated. Use GetFullVersion() instead.");
    def("GetMinorVersion", +[]() { return PXR_VERSION_YEAR; },
        "This function is deprecated. Use GetFullVersion() instead.");
    def("GetPatchVersion", +[]() { return PXR_VERSION_MONTH; },
        "This function is deprecated. Use GetFullVersion() instead.");

    def("GetVersion",
        +[]() { 
            return make_tuple(0, PXR_VERSION_YEAR, PXR_VERSION_MONTH);
        },
        "Returns (0, year, month) tuple representing the version of this "
        "OpenUSD release. All values are integers, and the year is given "
        "as a two-digit year. The first value is always 0 for backwards "
        "compatibility with previous versions of this function. ");

    def("GetFullVersion",
        +[]() {
            return make_tuple(
                PXR_VERSION_YEAR, PXR_VERSION_MONTH, PXR_VERSION_PATCH);
        },
        "Returns (year, month, patch) tuple representing the version of this "
        "OpenUSD release. All values are integers, and the year is given "
        "as a two-digit year. This is the same value as pxr.OPENUSD_VERSION.");
}
