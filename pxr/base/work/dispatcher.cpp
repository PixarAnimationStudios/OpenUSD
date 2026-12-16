//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/work/dispatcher.h"

PXR_WORK_IMPL_NAMESPACE_USING_DIRECTIVE

PXR_NAMESPACE_OPEN_SCOPE

template <class Impl>
Work_Dispatcher<Impl>::Work_Dispatcher()
    : _isCancelled(false)
{
    _waitCleanupFlag.clear();
}

template <class Impl>
Work_Dispatcher<Impl>::~Work_Dispatcher() noexcept
{
    Wait();
}

template <class Impl>
void
Work_Dispatcher<Impl>::Wait()
{
    const auto cleanup = [this]() {
        // If we take the flag from false -> true, we do the cleanup.
        if (_waitCleanupFlag.test_and_set() == false) {
            _dispatcher.Reset();

            // Post all diagnostics to this thread's list.
            for (auto &dt: _diagnostics) {
                dt.Post();
            }
            _diagnostics.clear();
            _waitCleanupFlag.clear();
            _isCancelled = false;
        }
    };

    // Wait for tasks to complete.  If a task threw, the impl rethrows its
    // exception here.  Clean up in that case too, so that the dispatcher is
    // reusable and the diagnostics are posted, then propagate the exception.
    try {
        _dispatcher.Wait();
    }
    catch (...) {
        cleanup();
        throw;
    }
    cleanup();
}

template <class Impl>
bool
Work_Dispatcher<Impl>::IsCancelled() const
{
    return _isCancelled;
}

template <class Impl>
void
Work_Dispatcher<Impl>::Cancel()
{
    _isCancelled = true;
    _dispatcher.Cancel();
}

void
Work_TransportDiagnostics(
    TfDiagnosticTrap *trap, Work_DiagnosticTransports *diagnostics)
{
    *diagnostics->grow_by(1) = trap->Transport();
}

// Explicitly instantiate Work_Dispatchers
template class Work_Dispatcher<PXR_WORK_IMPL_NS::WorkImpl_Dispatcher>;
#if defined WORK_IMPL_HAS_ISOLATING_DISPATCHER
template class Work_Dispatcher<PXR_WORK_IMPL_NS::WorkImpl_IsolatingDispatcher>;
#endif

PXR_NAMESPACE_CLOSE_SCOPE
