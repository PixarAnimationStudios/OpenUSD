//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/arch/systemInfo.h"
#include "pxr/base/arch/errno.h"
#include "pxr/base/arch/error.h"

#include <ctime>
#include <limits>
#include <tuple>

PXR_NAMESPACE_USING_DIRECTIVE

using std::string;

int main(int /*argc*/, char const** /*argv*/)
{
#ifdef ARCH_OS_WASM_VM
    // note: for wasm, we use a hardcoded patch since there is not an
    // inherent way to retrieve this path.
    ARCH_AXIOM(ArchGetExecutablePath().find("/wasm", 0) != string::npos);
#else
    ARCH_AXIOM(ArchGetExecutablePath().find("testArch", 0) != string::npos);
#endif

    // ArchLocaltime_r

    std::time_t now = std::time(nullptr);
    std::tm* t1 = std::localtime(&now);

    std::tm buf;
    std::tm* t2 = ArchLocaltime_r(&now, &buf);
    ARCH_AXIOM(t2 == &buf);

    auto to_tuple = [](const std::tm& t) {
        return std::tie(
            t.tm_sec, t.tm_min, t.tm_hour, t.tm_mday,
            t.tm_mon, t.tm_year, t.tm_wday, t.tm_yday, t.tm_isdst);
    };

    ARCH_AXIOM(to_tuple(*t1) == to_tuple(*t2));

    // Test error handling. Unfortunately there is no single way to cause
    // an error across platforms, but on Linux and Windows using max
    // time_t leads to an overflow error, reported as EOVERFLOW on Linux
    // and EINVAL on Windows.
#if defined(ARCH_OS_LINUX) || defined(ARCH_OS_WINDOWS)
    errno = 0;
    std::time_t maxTime = std::numeric_limits<std::time_t>::max();
    t2 = ArchLocaltime_r(&maxTime, &buf);
    ARCH_AXIOM(!t2);
    ARCH_AXIOM(errno != 0);
#endif

    printf("PASSED!\n");
    return 0;
}

