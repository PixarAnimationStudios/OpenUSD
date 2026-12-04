//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hd/engine.h"

#include "pxr/imaging/hd/debugCodes.h"
#include "pxr/imaging/hd/driver.h"
#include "pxr/imaging/hd/material.h"
#include "pxr/imaging/hd/perfLog.h"
#include "pxr/imaging/hd/renderDelegate.h"
#include "pxr/imaging/hd/renderIndex.h"
#include "pxr/imaging/hd/renderPass.h"
#include "pxr/imaging/hd/renderPassState.h"
#include "pxr/imaging/hd/resourceRegistry.h"
#include "pxr/imaging/hd/rprim.h"
#include "pxr/imaging/hd/task.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/base/arch/defines.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

PXR_NAMESPACE_OPEN_SCOPE

static std::string
_GetTimestamp()
{
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(
        now.time_since_epoch()) % 1000;
    const std::time_t t = system_clock::to_time_t(now);
    std::tm tm = {};
#if defined(ARCH_OS_WINDOWS)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm, "%H:%M:%S")
        << '.' << std::setfill('0') << std::setw(3) << ms.count();
    return oss.str();
}

HdEngine::HdEngine()
 : _taskContext()
{
}

HdEngine::~HdEngine() = default;

void
HdEngine::SetTaskContextData(const TfToken &id, const VtValue &data)
{
    // See if the token exists in the context and if not add it.
    std::pair<HdTaskContext::iterator, bool> result =
                                                 _taskContext.emplace(id, data);
    if (!result.second) {
        // Item wasn't new, so need to update it
        result.first->second = data;
    }
}

bool
HdEngine::GetTaskContextData(const TfToken &id, VtValue *data) const
{
    if (!TF_VERIFY(data)) {
        return false;
    }

    auto const& it = _taskContext.find(id);
    if (it != _taskContext.end()) {
        *data = it->second;
        return true;
    }

    return false;
}

void
HdEngine::RemoveTaskContextData(const TfToken &id)
{
    _taskContext.erase(id);
}

void
HdEngine::ClearTaskContextData()
{
    _taskContext.clear();
}

void
HdEngine::Execute(HdRenderIndex *index, HdTaskSharedPtrVector *tasks)
{
    TRACE_FUNCTION();

    if ((index == nullptr) || (tasks == nullptr)) {
        TF_CODING_ERROR("Passed nullptr to HdEngine::Execute()");
        return;
    }

    // Some render tasks may need access to the same rendering context / driver
    // as the render delegate. For example some tasks use Hgi.
    _taskContext[HdTokens->drivers] = VtValue(index->GetDrivers());

    HdRenderDelegate *renderDelegate = index->GetRenderDelegate();
    renderDelegate->BeginExecute();

    // --------------------------------------------------------------------- //
    // DATA DISCOVERY PHASE
    // --------------------------------------------------------------------- //
    // Discover all required input data needed to render the required render
    // prim representations. At this point, we must read enough data to
    // establish the resource dependency graph, but we do not yet populate CPU-
    // or GPU-memory with data.

    // As a result of the next call, the resource registry will be populated
    // with both BufferSources that need to be resolved (possibly generating
    // data on the CPU) and computations to run on the CPU/GPU.

    TF_DEBUG(HD_ENGINE_PHASE_INFO).Msg(
            "\n"
            "==============================================================\n"
            "  HdEngine [Data Discovery Phase](RenderIndex::SyncAll)  %s\n"
            "--------------------------------------------------------------\n",
            _GetTimestamp().c_str());
    index->SyncAll(tasks, &_taskContext);

    const size_t numTasks = tasks->size();

    // --------------------------------------------------------------------- //
    // PREPARE PHASE
    // --------------------------------------------------------------------- //
    // Now that all Prims have obtained obtained their current states
    // we can now prepare the task system for rendering.
    //
    // While sync operations are change-tracked, so are only performed if
    // something is dirty, prepare operations are done for every execution.
    //
    // As tasks are synced first, they cannot resolve their bindings at sync
    // time, so this is where tasks perform their inter-prim communication.
    //
    // The prepare phase is also where a task manages the resources it needs
    // for the render phase.
    TF_DEBUG(HD_ENGINE_PHASE_INFO).Msg(
            "\n"
            "==============================================================\n"
            "          HdEngine [Prepare Phase](Task::Prepare)  %s\n"
            "--------------------------------------------------------------\n",
            _GetTimestamp().c_str());
    {
        TRACE_FUNCTION_SCOPE("Task Prepare");
        for (size_t taskNum = 0; taskNum < numTasks; ++taskNum) {
            const HdTaskSharedPtr &task = (*tasks)[taskNum];

            task->Prepare(&_taskContext, index);
        }
    }

    // --------------------------------------------------------------------- //
    // DATA COMMIT PHASE
    // --------------------------------------------------------------------- //
    // Having acquired handles to the data needed to update various resources,
    // we let the render delegate 'commit' these resources. These resources may
    // reside either on the CPU/GPU/both; that depends on the render delegate
    // implementation.
    TF_DEBUG(HD_ENGINE_PHASE_INFO).Msg(
            "\n"
            "==============================================================\n"
            " HdEngine [Data Commit Phase](RenderDelegate::CommitResources)  %s\n"
            "--------------------------------------------------------------\n",
            _GetTimestamp().c_str());
    renderDelegate->CommitResources(&index->GetChangeTracker());

    // --------------------------------------------------------------------- //
    // EXECUTE PHASE
    // --------------------------------------------------------------------- //
    // Having updated all the necessary data buffers, we can finally execute
    // the rendering tasks.
    {
        TRACE_FUNCTION_SCOPE("Task Execution");
        TF_DEBUG(HD_ENGINE_PHASE_INFO).Msg(
            "\n"
            "==============================================================\n"
            "          HdEngine [Execute Phase](Task::Execute)  %s\n"
            "--------------------------------------------------------------\n",
            _GetTimestamp().c_str());

        for (size_t taskNum = 0; taskNum < numTasks; ++taskNum) {
            const HdTaskSharedPtr &task = (*tasks)[taskNum];

            task->Execute(&_taskContext);
        }
    }

    renderDelegate->EndExecute();
}

void
HdEngine::Execute(HdRenderIndex * const index,
                  const SdfPathVector &taskPaths)
{
    HdTaskSharedPtrVector tasks;
    tasks.reserve(taskPaths.size());
    for (const SdfPath &taskPath : taskPaths) {
        if (taskPath.IsEmpty()) {
            TF_CODING_ERROR(
                "Empty task path given to HdEngine::Execute()");
            continue;
        }
        HdTaskSharedPtr task = index->GetTask(taskPath);
        if (!task) {
            TF_CODING_ERROR(
                "No task at %s in render index in HdEngine::Execute()",
                taskPath.GetText());
            continue;
        }
        tasks.push_back(std::move(task));
    }
    Execute(index, &tasks);
}

bool
HdEngine::AreTasksConverged(HdRenderIndex * const index,
                            const SdfPathVector &taskPaths)
{
    for (const SdfPath &taskPath : taskPaths) {
        if (taskPath.IsEmpty()) {
            TF_CODING_ERROR(
                "Empty task path given to HdEngine::Execute()");
            continue;
        }
        HdTaskSharedPtr const task = index->GetTask(taskPath);
        if (!task) {
            TF_CODING_ERROR(
                "No task at %s in render index in HdEngine::Execute()",
                taskPath.GetText());
            continue;
        }
        if (!task->IsConverged()) {
            return false;
        }
    }

    return true;
}


PXR_NAMESPACE_CLOSE_SCOPE
