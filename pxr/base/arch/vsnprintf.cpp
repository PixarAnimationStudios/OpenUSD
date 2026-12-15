//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/arch/error.h"
#include "pxr/base/arch/vsnprintf.h"

#include <memory>
#include <string>

using std::string;

PXR_NAMESPACE_OPEN_SCOPE

int ArchVsnprintf(char *str, size_t size, const char *format, va_list ap)
{
    /*
     * vsnprintf either prints into str, or aborts the print
     * but tells you how much room was needed.  
     */
    return vsnprintf(str, size, format, ap);
}

string
ArchVStringPrintf(const char *fmt, va_list ap)
{
    // Use a copy for the first call in case we need to format again.
    va_list apcopy;
    va_copy(apcopy, ap);

    char buf[4096];
    const int count = ArchVsnprintf(buf, sizeof(buf), fmt, apcopy);
    va_end(apcopy);
    if (count < 0) {
        ARCH_WARNING("ArchVStringPrintf: vsnprintf failed");
        return {};
    }

    const size_t needed = static_cast<size_t>(count) + 1;
    if (needed <= sizeof(buf)) {
        return string(buf);
    }

    auto tmp = std::make_unique<char[]>(needed);
    if (ArchVsnprintf(tmp.get(), needed, fmt, ap) != count) {
        ARCH_WARNING("ArchVStringPrintf: vsnprintf failed on retry");
        return {};
    }
    return string(tmp.get());
}

string
ArchStringPrintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    string s = ArchVStringPrintf(fmt, ap);
    va_end(ap);
    return s;
}

PXR_NAMESPACE_CLOSE_SCOPE
