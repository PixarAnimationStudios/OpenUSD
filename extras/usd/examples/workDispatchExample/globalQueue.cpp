//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "workDispatchExample/globalQueue.h"

#include <dispatch/dispatch.h>

static dispatch_queue_t
_GetGlobalQueue()
{
    return dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0);
}

void
WorkDispatch_ApplyF(size_t count, void *context, void (*fn)(void *, size_t))
{
    dispatch_apply_f(count, _GetGlobalQueue(), context, fn);
}

void
WorkDispatch_AsyncF(void *context, void (*fn)(void *))
{
    dispatch_async_f(_GetGlobalQueue(), context, fn);
}
