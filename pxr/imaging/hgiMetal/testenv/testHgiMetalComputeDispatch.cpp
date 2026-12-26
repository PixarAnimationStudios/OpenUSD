//
// Copyright 2026 Apple
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

// Verifies that HgiMetal's compute Dispatch honors the localSize declared by
// the compute shader: Dispatch(dimX, dimY) launches
// ceil(dimX / localSize.x) x ceil(dimY / localSize.y) whole threadgroups of
// localSize threads each.
// Shaders that do not declare a localSize keep launching exactly
// dimX x dimY threads.
//
// Each test shader writes 1 into a buffer cell for every invocation whose
// global invocation id is inside the buffer, so the set of written cells
// shows exactly which invocations were launched. With whole threadgroups the
// launched ids span ceil(dim / localSize) * localSize in X and Y and
// localSize.z in Z, so the id pattern reflects the threadgroup shape. (There
// is no Hgi keyword for the local invocation id to observe it directly.)

#include "pxr/imaging/hgi/blitCmds.h"
#include "pxr/imaging/hgi/blitCmdsOps.h"
#include "pxr/imaging/hgi/computeCmds.h"
#include "pxr/imaging/hgi/computeCmdsDesc.h"
#include "pxr/imaging/hgi/computePipeline.h"
#include "pxr/imaging/hgi/hgi.h"
#include "pxr/imaging/hgi/resourceBindings.h"
#include "pxr/imaging/hgi/shaderFunction.h"
#include "pxr/imaging/hgi/shaderProgram.h"
#include "pxr/imaging/hgi/tokens.h"

#include "pxr/base/gf/vec3i.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/stringUtils.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

// A compute pipeline whose shader marks the invocations it was run for.
struct _Pipeline
{
    HgiShaderFunctionHandle function;
    HgiShaderProgramHandle program;
    HgiComputePipelineHandle pipeline;
};

// One dispatch to record and the expected set of launched invocations.
struct _Case
{
    std::string name;
    _Pipeline const* pipeline;
    int dimX;
    int dimY;
    // Invocations with id.x < expectedX, id.y < expectedY and
    // id.z < expectedZ must have run, and no others.
    int expectedX;
    int expectedY;
    int expectedZ;

    HgiBufferHandle buffer;
    HgiResourceBindingsHandle bindings;
    std::vector<int32_t> result;
};

// The output buffer is a bufferWidth x bufferHeight x bufferDepth grid of
// int.
constexpr int bufferWidth = 256;
constexpr int bufferHeight = 16;
constexpr int bufferDepth = 4;
constexpr int bufferCount = bufferWidth * bufferHeight * bufferDepth;
constexpr uint32_t outputBindIndex = 0;

bool
_CreatePipeline(
    Hgi* hgi,
    std::string const& name,
    GfVec3i const& localSize,
    _Pipeline* result)
{
    const std::string shaderCode = TfStringPrintf(
        "void main() {\n"
        "    const int x = int(hd_GlobalInvocationID.x);\n"
        "    const int y = int(hd_GlobalInvocationID.y);\n"
        "    const int z = int(hd_GlobalInvocationID.z);\n"
        "    if (x < %d && y < %d && z < %d) {\n"
        "        invocations[(z * %d + y) * %d + x] = 1;\n"
        "    }\n"
        "}\n",
        bufferWidth, bufferHeight, bufferDepth, bufferHeight, bufferWidth);

    HgiShaderFunctionDesc desc;
    desc.debugName = name;
    desc.shaderStage = HgiShaderStageCompute;
    desc.computeDescriptor.localSize = localSize;
    HgiShaderFunctionAddWritableBuffer(
        &desc, "invocations", "int", outputBindIndex);
    HgiShaderFunctionAddStageInput(
        &desc, "hd_GlobalInvocationID", "uvec3",
        HgiShaderKeywordTokens->hdGlobalInvocationID);
    desc.shaderCode = shaderCode.c_str();

    result->function = hgi->CreateShaderFunction(desc);
    if (!result->function || !result->function->IsValid()) {
        TF_CODING_ERROR("Failed to compile '%s': %s", name.c_str(),
            result->function
                ? result->function->GetCompileErrors().c_str() : "");
        return false;
    }

    HgiShaderProgramDesc programDesc;
    programDesc.debugName = name;
    programDesc.shaderFunctions.push_back(result->function);
    result->program = hgi->CreateShaderProgram(programDesc);
    if (!result->program || !result->program->IsValid()) {
        TF_CODING_ERROR("Failed to link '%s'", name.c_str());
        return false;
    }

    HgiComputePipelineDesc pipelineDesc;
    pipelineDesc.debugName = name;
    pipelineDesc.shaderProgram = result->program;
    result->pipeline = hgi->CreateComputePipeline(pipelineDesc);
    if (!result->pipeline) {
        TF_CODING_ERROR("Failed to create pipeline '%s'", name.c_str());
        return false;
    }

    return true;
}

void
_DestroyPipeline(Hgi* hgi, _Pipeline* pipeline)
{
    if (pipeline->pipeline) {
        hgi->DestroyComputePipeline(&pipeline->pipeline);
    }
    if (pipeline->program) {
        hgi->DestroyShaderProgram(&pipeline->program);
    }
    if (pipeline->function) {
        hgi->DestroyShaderFunction(&pipeline->function);
    }
}

void
_CreateResources(Hgi* hgi, _Case* c)
{
    const std::vector<int32_t> zeros(bufferCount, 0);

    HgiBufferDesc bufferDesc;
    bufferDesc.debugName = c->name;
    bufferDesc.usage = HgiBufferUsageStorage;
    bufferDesc.byteSize = zeros.size() * sizeof(int32_t);
    bufferDesc.initialData = zeros.data();
    c->buffer = hgi->CreateBuffer(bufferDesc);

    HgiBufferBindDesc bufferBind;
    bufferBind.bindingIndex = outputBindIndex;
    bufferBind.buffers.push_back(c->buffer);
    bufferBind.offsets.push_back(0);
    bufferBind.resourceType = HgiBindResourceTypeStorageBuffer;
    bufferBind.stageUsage = HgiShaderStageCompute;
    bufferBind.writable = true;

    HgiResourceBindingsDesc bindingsDesc;
    bindingsDesc.debugName = c->name;
    bindingsDesc.buffers.push_back(bufferBind);
    c->bindings = hgi->CreateResourceBindings(bindingsDesc);
}

void
_DestroyResources(Hgi* hgi, _Case* c)
{
    if (c->bindings) {
        hgi->DestroyResourceBindings(&c->bindings);
    }
    if (c->buffer) {
        hgi->DestroyBuffer(&c->buffer);
    }
}

bool
_Verify(_Case const& c)
{
    int launched = 0;
    int unexpected = 0;
    int missing = 0;
    int maxX = -1;
    int maxY = -1;
    int maxZ = -1;
    for (int z = 0; z < bufferDepth; ++z) {
        for (int y = 0; y < bufferHeight; ++y) {
            for (int x = 0; x < bufferWidth; ++x) {
                const bool ran =
                    c.result[(z * bufferHeight + y) * bufferWidth + x] != 0;
                const bool expected =
                    x < c.expectedX && y < c.expectedY && z < c.expectedZ;
                if (ran) {
                    ++launched;
                    maxX = std::max(maxX, x);
                    maxY = std::max(maxY, y);
                    maxZ = std::max(maxZ, z);
                }
                if (ran && !expected) {
                    ++unexpected;
                }
                if (!ran && expected) {
                    ++missing;
                }
            }
        }
    }

    const bool passed = (unexpected == 0 && missing == 0);
    std::cout << (passed ? "PASS: " : "FAIL: ") << c.name
              << ": Dispatch(" << c.dimX << ", " << c.dimY << ") launched "
              << launched << " invocations (max id " << maxX << ", " << maxY
              << ", " << maxZ << "), expected " << c.expectedX << " x "
              << c.expectedY << " x " << c.expectedZ << " (" << missing
              << " missing, " << unexpected << " unexpected)" << std::endl;
    return passed;
}

bool
TestComputeDispatch(Hgi* hgi)
{
    hgi->StartFrame();

    _Pipeline local64;
    _Pipeline local8x8;
    _Pipeline local4x4x2;
    _Pipeline noLocalSize;
    bool success =
        _CreatePipeline(hgi, "localSize64", GfVec3i(64, 1, 1), &local64) &&
        _CreatePipeline(hgi, "localSize8x8", GfVec3i(8, 8, 1), &local8x8) &&
        _CreatePipeline(
            hgi, "localSize4x4x2", GfVec3i(4, 4, 2), &local4x4x2) &&
        _CreatePipeline(hgi, "noLocalSize", GfVec3i(0, 0, 0), &noLocalSize);

    // All cases are recorded into the same compute cmds, so the last case
    // also verifies that a pipeline without localSize does not inherit the
    // localSize of a previously bound pipeline.
    std::vector<_Case> cases = {
        // dim smaller than localSize: one whole threadgroup.
        { "localSize64 dim < localSize", &local64, 10, 1, 64, 1, 1 },
        // dim not a multiple of localSize: rounded up to whole threadgroups.
        { "localSize64 dim % localSize != 0", &local64, 100, 1, 128, 1, 1 },
        // 2D localSize.
        { "localSize8x8 2D", &local8x8, 10, 3, 16, 8, 1 },
        // localSize.z > 1 is the threadgroup depth; one threadgroup in Z.
        { "localSize4x4x2 3D", &local4x4x2, 5, 1, 8, 4, 2 },
        // No localSize: exactly dimX x dimY invocations, as before.
        { "noLocalSize", &noLocalSize, 10, 1, 10, 1, 1 },
    };

    if (success) {
        for (_Case& c : cases) {
            _CreateResources(hgi, &c);
            c.result.assign(bufferCount, 0);
        }

        HgiComputeCmdsUniquePtr computeCmds =
            hgi->CreateComputeCmds(HgiComputeCmdsDesc());
        for (_Case const& c : cases) {
            computeCmds->BindPipeline(c.pipeline->pipeline);
            computeCmds->BindResources(c.bindings);
            computeCmds->Dispatch(c.dimX, c.dimY);
        }
        hgi->SubmitCmds(
            computeCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);

        HgiBlitCmdsUniquePtr blitCmds = hgi->CreateBlitCmds();
        for (_Case& c : cases) {
            HgiBufferGpuToCpuOp copyOp;
            copyOp.gpuSourceBuffer = c.buffer;
            copyOp.sourceByteOffset = 0;
            copyOp.byteSize = c.result.size() * sizeof(int32_t);
            copyOp.cpuDestinationBuffer = c.result.data();
            copyOp.destinationByteOffset = 0;
            blitCmds->CopyBufferGpuToCpu(copyOp);
        }
        hgi->SubmitCmds(blitCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);

        for (_Case const& c : cases) {
            success = _Verify(c) && success;
        }
    }

    for (_Case& c : cases) {
        _DestroyResources(hgi, &c);
    }
    _DestroyPipeline(hgi, &local64);
    _DestroyPipeline(hgi, &local8x8);
    _DestroyPipeline(hgi, &local4x4x2);
    _DestroyPipeline(hgi, &noLocalSize);

    hgi->EndFrame();

    return success;
}

} // anonymous namespace

int
main(int argc, char** argv)
{
    TfErrorMark mark;

    HgiUniquePtr hgi = Hgi::CreateNamedHgi(HgiTokens->Metal);
    if (!hgi || !hgi->IsBackendSupported()) {
        std::cout << "FAILED: Could not create a Metal Hgi" << std::endl;
        return EXIT_FAILURE;
    }

    const bool success = TestComputeDispatch(hgi.get());

    TF_VERIFY(mark.IsClean());

    if (success && mark.IsClean()) {
        std::cout << "OK" << std::endl;
        return EXIT_SUCCESS;
    }

    std::cout << "FAILED" << std::endl;
    return EXIT_FAILURE;
}
