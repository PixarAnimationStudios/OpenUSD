//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_BASE_ARCH_PROCESS_H
#define PXR_BASE_ARCH_PROCESS_H

/// \file arch/process.h
/// \ingroup group_arch_SystemFunctions
/// Architecture-specific process functions.

#include "pxr/pxr.h"
#include "pxr/base/arch/api.h"

PXR_NAMESPACE_OPEN_SCOPE

/// Register \p handler to be called by exit() before process teardown begins.
///
/// Handlers run in reverse order of registration, interleaved with the
/// destructors of the main program's static objects, as with std::atexit
/// called from the main program.
///
/// Unlike std::atexit called from a shared library, \p handler runs only at
/// process exit, never when a library is unloaded.  The shared library that
/// contains the code of \p handler is pinned, so that library stays loaded
/// until the process exits.
///
/// Return true if \p handler was registered.
/// \ingroup group_arch_SystemFunctions
ARCH_API
bool ArchRegisterProcessExitHandler(void (*handler)());

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_BASE_ARCH_PROCESS_H
