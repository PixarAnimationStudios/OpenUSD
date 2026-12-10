//
// Copyright 2026 Apple
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/imaging/hgi/blitCmds.h"
#include "pxr/imaging/hgi/blitCmdsOps.h"
#include "pxr/imaging/hgi/computeCmds.h"
#include "pxr/imaging/hgi/computeCmdsDesc.h"
#include "pxr/imaging/hgi/shaderFunctionDesc.h"
#include "pxr/imaging/hgi/tokens.h"
#include "pxr/imaging/hgiMetal/hgi.h"
#include "pxr/imaging/hgiMetal/computePipeline.h"

#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/errorMark.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

// Upper bound on the threadgroup size used by the test.
static const int _maxThreads = 32;

// Each thread stores a value in the shared array, reads another thread's
// value back after a barrier, then the threadgroup performs a tree reduction
// of the shared array and thread 0 publishes the sum in a shared scalar.
static const char *_computeShaderCode =
    "void main() {\n"
    "    const int i = int(hd_GlobalInvocationID.x);\n"
    "    sharedValues[i] = float(i + 1);\n"
    "    threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "\n"
    "    const float neighbor = sharedValues[numThreads - 1 - i];\n"
    "    threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "\n"
    "    for (int stride = numThreads / 2; stride > 0; stride /= 2) {\n"
    "        if (i < stride) {\n"
    "            sharedValues[i] += sharedValues[i + stride];\n"
    "        }\n"
    "        threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "    }\n"
    "    if (i == 0) {\n"
    "        sharedTotal = int(sharedValues[0]);\n"
    "    }\n"
    "    threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "\n"
    "    outValues[2 * i] = neighbor;\n"
    "    outValues[2 * i + 1] = float(sharedTotal);\n"
    "}\n";

static bool
_Contains(const std::string &source, const std::string &text)
{
    if (source.find(text) == std::string::npos) {
        TF_CODING_ERROR("Generated shader source is missing '%s'",
                        text.c_str());
        return false;
    }
    return true;
}

static bool
TestWorkGroupMembers(HgiMetal &hgi)
{
    std::string generatedCode;

    HgiShaderFunctionDesc csDesc;
    csDesc.debugName = "testHgiMetalWorkGroupMembers";
    csDesc.shaderStage = HgiShaderStageCompute;
    csDesc.computeDescriptor.localSize = GfVec3i(_maxThreads, 1, 1);
    csDesc.shaderCode = _computeShaderCode;
    csDesc.generatedShaderCodeOut = &generatedCode;

    HgiShaderFunctionAddWorkGroupMember(
        &csDesc, "sharedValues", "float", std::to_string(_maxThreads));
    HgiShaderFunctionAddWorkGroupMember(
        &csDesc, "sharedTotal", "int");
    HgiShaderFunctionAddConstantParam(
        &csDesc, "numThreads", "int");
    HgiShaderFunctionAddWritableBuffer(
        &csDesc, "outValues", "float", /* bindIndex = */ 1);
    HgiShaderFunctionAddStageInput(
        &csDesc, "hd_GlobalInvocationID", "uvec3",
        HgiShaderKeywordTokens->hdGlobalInvocationID);

    HgiShaderFunctionHandle cs = hgi.CreateShaderFunction(csDesc);

    // Check the generated declarations.
    const std::string size = "[" + std::to_string(_maxThreads) + "]";
    const bool sourceOk =
        _Contains(generatedCode, "threadgroup float sharedValues" + size +
                                 ";") &&
        _Contains(generatedCode, "threadgroup int sharedTotal;") &&
        _Contains(generatedCode, "threadgroup float (&sharedValues)" + size +
                                 ";") &&
        _Contains(generatedCode, "threadgroup int &sharedTotal;");

    if (!cs || !cs->IsValid()) {
        TF_CODING_ERROR("Failed to compile compute shader: %s\n%s",
                        cs ? cs->GetCompileErrors().c_str() : "",
                        generatedCode.c_str());
        if (cs) {
            hgi.DestroyShaderFunction(&cs);
        }
        return false;
    }
    if (!sourceOk) {
        std::printf("%s\n", generatedCode.c_str());
        hgi.DestroyShaderFunction(&cs);
        return false;
    }

    HgiShaderProgramDesc programDesc;
    programDesc.debugName = csDesc.debugName;
    programDesc.shaderFunctions.push_back(cs);
    HgiShaderProgramHandle program = hgi.CreateShaderProgram(programDesc);

    struct Uniforms {
        int numThreads;
    } uniforms;

    HgiComputePipelineDesc pipelineDesc;
    pipelineDesc.debugName = csDesc.debugName;
    pipelineDesc.shaderProgram = program;
    pipelineDesc.shaderConstantsDesc.byteSize = sizeof(uniforms);
    HgiComputePipelineHandle pipeline =
        hgi.CreateComputePipeline(pipelineDesc);

    if (!program || !program->IsValid() || !pipeline ||
        !static_cast<HgiMetalComputePipeline *>(pipeline.Get())->
            GetMetalPipelineState()) {
        TF_CODING_ERROR("Failed to create the compute program or pipeline");
        if (pipeline) {
            hgi.DestroyComputePipeline(&pipeline);
        }
        if (program) {
            hgi.DestroyShaderProgram(&program);
        }
        hgi.DestroyShaderFunction(&cs);
        return false;
    }

    // Run a single threadgroup: keep the number of threads within localSize,
    // the SIMD-group width and the pipeline's threadgroup limit, so that
    // HgiMetalComputeCmds::Dispatch() does not split the dispatch. Use the
    // largest power of two that fits, as required by the tree reduction.
    id<MTLComputePipelineState> pso =
        static_cast<HgiMetalComputePipeline *>(pipeline.Get())->
            GetMetalPipelineState();
    const int limit = std::min({_maxThreads,
        static_cast<int>([pso maxTotalThreadsPerThreadgroup]),
        static_cast<int>([pso threadExecutionWidth])});
    int numThreads = 1;
    while (numThreads * 2 <= limit) {
        numThreads *= 2;
    }
    uniforms.numThreads = numThreads;

    const size_t outByteSize = 2 * numThreads * sizeof(float);
    std::vector<float> initialData(2 * numThreads, -1.0f);

    HgiBufferDesc bufferDesc;
    bufferDesc.debugName = "outValues";
    bufferDesc.usage = HgiBufferUsageStorage;
    bufferDesc.byteSize = outByteSize;
    bufferDesc.initialData = initialData.data();
    HgiBufferHandle outBuffer = hgi.CreateBuffer(bufferDesc);

    HgiBufferBindDesc bufferBind;
    bufferBind.bindingIndex = 1;
    bufferBind.resourceType = HgiBindResourceTypeStorageBuffer;
    bufferBind.stageUsage = HgiShaderStageCompute;
    bufferBind.writable = true;
    bufferBind.offsets.push_back(0);
    bufferBind.buffers.push_back(outBuffer);

    HgiResourceBindingsDesc bindingsDesc;
    bindingsDesc.debugName = csDesc.debugName;
    bindingsDesc.buffers.push_back(bufferBind);
    HgiResourceBindingsHandle bindings =
        hgi.CreateResourceBindings(bindingsDesc);

    HgiComputeCmdsUniquePtr computeCmds = hgi.CreateComputeCmds({});
    computeCmds->BindResources(bindings);
    computeCmds->BindPipeline(pipeline);
    computeCmds->SetConstantValues(
        pipeline, 0, sizeof(uniforms), &uniforms);
    computeCmds->Dispatch(numThreads, 1);
    hgi.SubmitCmds(computeCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);

    std::vector<float> result(2 * numThreads, 0.0f);
    HgiBufferGpuToCpuOp copyOp;
    copyOp.gpuSourceBuffer = outBuffer;
    copyOp.sourceByteOffset = 0;
    copyOp.byteSize = outByteSize;
    copyOp.cpuDestinationBuffer = result.data();
    copyOp.destinationByteOffset = 0;
    HgiBlitCmdsUniquePtr blitCmds = hgi.CreateBlitCmds();
    blitCmds->CopyBufferGpuToCpu(copyOp);
    hgi.SubmitCmds(blitCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);

    hgi.DestroyResourceBindings(&bindings);
    hgi.DestroyBuffer(&outBuffer);
    hgi.DestroyComputePipeline(&pipeline);
    hgi.DestroyShaderProgram(&program);
    hgi.DestroyShaderFunction(&cs);

    // sum(1..numThreads)
    const float expectedTotal = numThreads * (numThreads + 1) / 2;
    bool resultOk = true;
    for (int i = 0; i < numThreads; ++i) {
        const float expectedNeighbor = static_cast<float>(numThreads - i);
        if (result[2 * i] != expectedNeighbor ||
            result[2 * i + 1] != expectedTotal) {
            TF_CODING_ERROR("Thread %d: got (%g, %g), expected (%g, %g)",
                            i, result[2 * i], result[2 * i + 1],
                            expectedNeighbor, expectedTotal);
            resultOk = false;
        }
    }

    std::printf("Ran %d threads, total %g\n", numThreads, expectedTotal);
    return resultOk;
}

int main(int argc, char **argv)
{
    bool success = false;
    TfErrorMark mark;

    @autoreleasepool {
        HgiMetal hgi;
        if (!hgi.GetPrimaryDevice()) {
            TF_CODING_ERROR("No Metal device available");
        } else {
            hgi.StartFrame();
            success = TestWorkGroupMembers(hgi);
            hgi.EndFrame();
        }
    }

    success = success && mark.IsClean();
    if (success) {
        std::printf("OK\n");
        return 0;
    }
    std::printf("FAILED\n");
    return 1;
}
