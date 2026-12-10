//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/arch/process.h"

#include <cstdio>

PXR_NAMESPACE_USING_DIRECTIVE

static void
_Handler()
{
    printf("Exit handler running\n");
}

// Register the exit handler when the test loads this library.
static const bool registered = []() {
    printf("Plugin loaded\n");
    return ArchRegisterProcessExitHandler(&_Handler);
}();
