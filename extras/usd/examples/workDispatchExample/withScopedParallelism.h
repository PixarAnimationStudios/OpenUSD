//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_SCOPED_PARALLELISM_H
#define PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_SCOPED_PARALLELISM_H

#include <utility>

/// Implements WorkWithScopedParallelism
///
/// This implementation never runs unrelated work on a waiting thread:
/// WorkImpl_Dispatcher::Wait() runs only its own dispatcher's tasks, and the
/// parallel algorithms run only their own callbacks on the calling thread.  So
/// the work that fn starts is already isolated.
template <class Fn>
auto
WorkImpl_WithScopedParallelism(Fn &&fn)
{
    return std::forward<Fn>(fn)();
}

#endif // PXR_EXTRAS_USD_EXAMPLES_WORK_DISPATCH_EXAMPLE_SCOPED_PARALLELISM_H
