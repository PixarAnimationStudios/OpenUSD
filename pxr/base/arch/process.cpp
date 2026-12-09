//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/arch/process.h"
#include "pxr/base/arch/defines.h"

#include <cstdlib>

#if defined(ARCH_OS_WINDOWS)
#  include <Windows.h>
#  include <corecrt_startup.h>
#elif defined(ARCH_OS_LINUX) || defined(ARCH_OS_DARWIN)
#  include <dlfcn.h>
#endif

PXR_NAMESPACE_OPEN_SCOPE

// Keep the shared library containing address loaded until process exit.
static void
_PinLibraryContaining(const void *address)
{
#if defined(ARCH_OS_WINDOWS)
    HMODULE module;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<LPCWSTR>(address),
                       &module);
#elif defined(ARCH_OS_LINUX) || defined(ARCH_OS_DARWIN)
    // RTLD_NOLOAD returns the library only if it is already loaded, and
    // RTLD_NODELETE keeps it loaded.  The handle is deliberately not closed.
    Dl_info info;
    if (dladdr(address, &info) && info.dli_fname) {
        dlopen(info.dli_fname, RTLD_LAZY | RTLD_NOLOAD | RTLD_NODELETE);
    }
#endif
}

bool
ArchRegisterProcessExitHandler(void (*handler)())
{
    if (!handler) {
        return false;
    }

    _PinLibraryContaining(reinterpret_cast<const void *>(handler));

#if defined(ARCH_OS_WINDOWS)
    // With the dynamic C runtime, std::atexit called from a DLL registers
    // with that DLL's own table, which runs when the DLL is unloaded, after
    // ExitProcess has terminated the other threads.  _crt_atexit registers
    // with the process-wide table that exit() runs before ExitProcess.  That
    // table outlives the DLL containing handler, which is why that DLL is
    // pinned above.
    return _crt_atexit(handler) == 0;
#else
    // std::atexit called from a shared library ties the entry to that
    // library, here this one, and runs it when the library is unloaded.  Pin
    // this library too so that the entry runs only at process exit.
    _PinLibraryContaining(
        reinterpret_cast<const void *>(&ArchRegisterProcessExitHandler));
    return std::atexit(handler) == 0;
#endif
}

PXR_NAMESPACE_CLOSE_SCOPE
