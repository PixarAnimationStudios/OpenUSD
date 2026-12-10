//
// Copyright 2026 Apple
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

// Verifies HgiShaderFunctionDesc::stageWorkGroupMembers on HgiGL:
// variables shared by all invocations of a compute work group (GLSL
// "shared"). A shared float array and a shared int scalar are used for a work
// group tree reduction with barriers, and the results are read back from the
// GPU. The generated declarations are checked as well.

#include "pxr/imaging/hgi/blitCmds.h"
#include "pxr/imaging/hgi/blitCmdsOps.h"
#include "pxr/imaging/hgi/buffer.h"
#include "pxr/imaging/hgi/computeCmds.h"
#include "pxr/imaging/hgi/computeCmdsDesc.h"
#include "pxr/imaging/hgi/computePipeline.h"
#include "pxr/imaging/hgi/hgi.h"
#include "pxr/imaging/hgi/resourceBindings.h"
#include "pxr/imaging/hgi/shaderFunction.h"
#include "pxr/imaging/hgi/shaderFunctionDesc.h"
#include "pxr/imaging/hgi/shaderProgram.h"
#include "pxr/imaging/hgi/tokens.h"

#include "pxr/imaging/garch/glApi.h"
#include "pxr/imaging/garch/glDebugWindow.h"
#include "pxr/imaging/hgiGL/hgi.h"

#include "pxr/base/gf/vec3i.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/errorMark.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

// Number of invocations of the single work group that is dispatched (the
// declared localSize). A power of two, as required by the tree reduction.
constexpr int numThreads = 32;

// Each invocation stores a value in the shared array, reads another
// invocation's value back after a barrier, then the work group does a tree
// reduction of the shared array and invocation 0 publishes the sum in a
// shared scalar.
const char* const computeShaderCode =
    "void main() {\n"
    "    const int i = int(hd_GlobalInvocationID.x);\n"
    "    sharedValues[i] = float(i + 1);\n"
    "    barrier();\n"
    "\n"
    "    const float neighbor = sharedValues[numThreads - 1 - i];\n"
    "    barrier();\n"
    "\n"
    "    for (int stride = numThreads / 2; stride > 0; stride /= 2) {\n"
    "        if (i < stride) {\n"
    "            sharedValues[i] += sharedValues[i + stride];\n"
    "        }\n"
    "        barrier();\n"
    "    }\n"
    "    if (i == 0) {\n"
    "        sharedTotal = int(sharedValues[0]);\n"
    "    }\n"
    "    barrier();\n"
    "\n"
    "    outValues[2 * i] = neighbor;\n"
    "    outValues[2 * i + 1] = float(sharedTotal);\n"
    "}\n";

bool
_Contains(std::string const& source, std::string const& text)
{
    if (source.find(text) == std::string::npos) {
        std::cout << "FAIL: generated shader source is missing '" << text
                  << "'" << std::endl;
        return false;
    }
    return true;
}

// Checks the declarations generated for the work group members.
bool
_CheckGeneratedSource(std::string const& source)
{
    const std::string size = "[" + std::to_string(numThreads) + "]";
    return _Contains(source, "shared float sharedValues" + size + ";") &&
           _Contains(source, "shared int sharedTotal;");
}

bool
_TestWorkGroupMembers(Hgi* hgi)
{
    std::string generatedCode;

    HgiShaderFunctionDesc csDesc;
    csDesc.debugName = "testHgiGLWorkGroupMembers";
    csDesc.shaderStage = HgiShaderStageCompute;
    csDesc.computeDescriptor.localSize = GfVec3i(numThreads, 1, 1);
    csDesc.shaderCode = computeShaderCode;
    csDesc.generatedShaderCodeOut = &generatedCode;

    HgiShaderFunctionAddWorkGroupMember(
        &csDesc, "sharedValues", "float", std::to_string(numThreads));
    HgiShaderFunctionAddWorkGroupMember(
        &csDesc, "sharedTotal", "int");
    HgiShaderFunctionAddConstantParam(
        &csDesc, "numThreads", "int");
    HgiShaderFunctionAddWritableBuffer(
        &csDesc, "outValues", "float", /* bindIndex = */ 0);
    HgiShaderFunctionAddStageInput(
        &csDesc, "hd_GlobalInvocationID", "uvec3",
        HgiShaderKeywordTokens->hdGlobalInvocationID);

    HgiShaderFunctionHandle cs = hgi->CreateShaderFunction(csDesc);
    if (!cs || !cs->IsValid()) {
        std::cout << "FAIL: could not compile the compute shader: "
                  << (cs ? cs->GetCompileErrors() : std::string())
                  << "\n" << generatedCode << std::endl;
        if (cs) {
            hgi->DestroyShaderFunction(&cs);
        }
        return false;
    }
    if (!_CheckGeneratedSource(generatedCode)) {
        std::cout << generatedCode << std::endl;
        hgi->DestroyShaderFunction(&cs);
        return false;
    }

    HgiShaderProgramDesc programDesc;
    programDesc.debugName = csDesc.debugName;
    programDesc.shaderFunctions.push_back(cs);
    HgiShaderProgramHandle program = hgi->CreateShaderProgram(programDesc);

    struct Uniforms {
        int numThreads;
    } uniforms;
    uniforms.numThreads = numThreads;

    HgiComputePipelineDesc pipelineDesc;
    pipelineDesc.debugName = csDesc.debugName;
    pipelineDesc.shaderProgram = program;
    pipelineDesc.shaderConstantsDesc.byteSize = sizeof(uniforms);
    HgiComputePipelineHandle pipeline =
        hgi->CreateComputePipeline(pipelineDesc);

    if (!program || !program->IsValid() || !pipeline) {
        std::cout << "FAIL: could not create the compute program or "
                  << "pipeline: "
                  << (program ? program->GetCompileErrors() : std::string())
                  << std::endl;
        if (pipeline) {
            hgi->DestroyComputePipeline(&pipeline);
        }
        if (program) {
            hgi->DestroyShaderProgram(&program);
        }
        hgi->DestroyShaderFunction(&cs);
        return false;
    }

    const size_t outByteSize = 2 * numThreads * sizeof(float);
    std::vector<float> initialData(2 * numThreads, -1.0f);

    HgiBufferDesc bufferDesc;
    bufferDesc.debugName = "outValues";
    bufferDesc.usage = HgiBufferUsageStorage;
    bufferDesc.byteSize = outByteSize;
    bufferDesc.initialData = initialData.data();
    HgiBufferHandle outBuffer = hgi->CreateBuffer(bufferDesc);
    if (!outBuffer) {
        std::cout << "FAIL: could not create the output buffer" << std::endl;
        hgi->DestroyComputePipeline(&pipeline);
        hgi->DestroyShaderProgram(&program);
        hgi->DestroyShaderFunction(&cs);
        return false;
    }

    HgiBufferBindDesc bufferBind;
    bufferBind.bindingIndex = 0;
    bufferBind.resourceType = HgiBindResourceTypeStorageBuffer;
    bufferBind.stageUsage = HgiShaderStageCompute;
    bufferBind.writable = true;
    bufferBind.offsets.push_back(0);
    bufferBind.buffers.push_back(outBuffer);

    HgiResourceBindingsDesc bindingsDesc;
    bindingsDesc.debugName = csDesc.debugName;
    bindingsDesc.buffers.push_back(bufferBind);
    HgiResourceBindingsHandle bindings =
        hgi->CreateResourceBindings(bindingsDesc);

    HgiComputeCmdsUniquePtr computeCmds = hgi->CreateComputeCmds({});
    computeCmds->BindResources(bindings);
    computeCmds->BindPipeline(pipeline);
    computeCmds->SetConstantValues(
        pipeline, 0, sizeof(uniforms), &uniforms);
    computeCmds->Dispatch(numThreads, 1);
    // Make the shader storage writes visible to the readback below.
    computeCmds->InsertMemoryBarrier(HgiMemoryBarrierAll);
    hgi->SubmitCmds(computeCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);

    std::vector<float> result(2 * numThreads, 0.0f);
    HgiBufferGpuToCpuOp copyOp;
    copyOp.gpuSourceBuffer = outBuffer;
    copyOp.sourceByteOffset = 0;
    copyOp.byteSize = outByteSize;
    copyOp.cpuDestinationBuffer = result.data();
    copyOp.destinationByteOffset = 0;
    HgiBlitCmdsUniquePtr blitCmds = hgi->CreateBlitCmds();
    blitCmds->CopyBufferGpuToCpu(copyOp);
    hgi->SubmitCmds(blitCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);

    hgi->DestroyResourceBindings(&bindings);
    hgi->DestroyBuffer(&outBuffer);
    hgi->DestroyComputePipeline(&pipeline);
    hgi->DestroyShaderProgram(&program);
    hgi->DestroyShaderFunction(&cs);

    // sum(1..numThreads)
    const float expectedTotal = numThreads * (numThreads + 1) / 2;
    bool success = true;
    for (int i = 0; i < numThreads; ++i) {
        const float expectedNeighbor = static_cast<float>(numThreads - i);
        if (result[2 * i] != expectedNeighbor ||
            result[2 * i + 1] != expectedTotal) {
            std::cout << "FAIL: invocation " << i << ": got ("
                      << result[2 * i] << ", " << result[2 * i + 1]
                      << "), expected (" << expectedNeighbor << ", "
                      << expectedTotal << ")" << std::endl;
            success = false;
        }
    }

    std::cout << "Ran " << numThreads << " invocations, total "
              << expectedTotal << std::endl;
    return success;
}

// HgiGL needs an OpenGL context, as in testHgiGL.
class HgiGLUnitTestWindow : public GarchGLDebugWindow
{
public:
    HgiGLUnitTestWindow()
        : GarchGLDebugWindow("testHgiGLWorkGroupMembers", 64, 64)
    {}

    void OnInitializeGL() override {
        GarchGLApiLoad();
    }
};

} // anonymous namespace

int
main()
{
    TfErrorMark mark;

    HgiGLUnitTestWindow window;
    window.Init();

    HgiGL hgiGL;
    if (!hgiGL.IsBackendSupported()) {
        std::cout << "FAILED: HgiGL is not supported" << std::endl;
        return EXIT_FAILURE;
    }

    hgiGL.StartFrame();
    const bool success = _TestWorkGroupMembers(&hgiGL);
    hgiGL.EndFrame();

    if (success && mark.IsClean()) {
        std::cout << "OK" << std::endl;
        return EXIT_SUCCESS;
    }

    for (auto it = mark.begin(); it != mark.end(); ++it) {
        std::cout << it->GetCommentary() << std::endl;
    }
    std::cout << "FAILED" << std::endl;
    return EXIT_FAILURE;
}
