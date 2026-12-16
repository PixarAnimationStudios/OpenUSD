//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/arch/error.h"
#include "pxr/base/arch/process.h"

#include <cstdio>

PXR_NAMESPACE_USING_DIRECTIVE

static bool handlerRan = false;

static void
_Handler()
{
    printf("Exit handler running\n");
    handlerRan = true;
}

struct _CheckHandlerRan {
    ~_CheckHandlerRan() {
        printf("Checking that the exit handler ran\n");
        ARCH_AXIOM(handlerRan);
    }
};
static _CheckHandlerRan checkHandlerRan;

int
main(int /*argc*/, char** /*argv*/)
{
    // A null handler is rejected
    ARCH_AXIOM(!ArchRegisterProcessExitHandler(nullptr));

    // The handler runs at exit, before checkHandlerRan's destructor
    ARCH_AXIOM(ArchRegisterProcessExitHandler(&_Handler));

    // Handler not run yet
    ARCH_AXIOM(!handlerRan);

    printf("Returning from main\n");
    return 0;
}
