//
// Copyright 2026 Apple
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

// Verifies that HgiVulkan honors HgiRasterizationState::depthRange, i.e. the
// mapping of NDC depth to window depth configured on the graphics pipeline.
// Vulkan specifies the depth range as part of the viewport, so the depth
// range must be applied regardless of whether SetViewport is recorded before
// or after BindPipeline, or not at all (HgiVulkan then sets a full
// framebuffer viewport), and must be updated when a pipeline with a
// different depth range is bound. The backend must also advertise
// HgiDeviceCapabilitiesBitsCustomDepthRange.
//
// Run with HGI_ENABLE_VULKAN=1.
//
// Each case draws a full screen triangle at a constant NDC depth into a depth
// attachment (depth compare "always") and reads back the depth values.

#include "pxr/imaging/hgi/blitCmds.h"
#include "pxr/imaging/hgi/blitCmdsOps.h"
#include "pxr/imaging/hgi/buffer.h"
#include "pxr/imaging/hgi/capabilities.h"
#include "pxr/imaging/hgi/graphicsCmds.h"
#include "pxr/imaging/hgi/graphicsCmdsDesc.h"
#include "pxr/imaging/hgi/graphicsPipeline.h"
#include "pxr/imaging/hgi/hgi.h"
#include "pxr/imaging/hgi/shaderFunction.h"
#include "pxr/imaging/hgi/shaderProgram.h"
#include "pxr/imaging/hgi/texture.h"
#include "pxr/imaging/hgiVulkan/hgi.h"

#include "pxr/base/arch/align.h"
#include "pxr/base/gf/vec2f.h"
#include "pxr/base/gf/vec3i.h"
#include "pxr/base/gf/vec4i.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/errorMark.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

constexpr int renderWidth = 64;
constexpr int renderHeight = 64;

// NDC depth of the full screen triangle.
constexpr float ndcDepth = 0.8f;

const GfVec2f defaultDepthRange(0.0f, 1.0f);
const GfVec2f narrowDepthRange(0.0f, 0.5f);

const GfVec4i fullViewport(0, 0, renderWidth, renderHeight);
const GfVec4i leftViewport(0, 0, renderWidth / 2, renderHeight);
const GfVec4i rightViewport(
    renderWidth / 2, 0, renderWidth - renderWidth / 2, renderHeight);

const char* const vertexShaderCode =
    "void main(void)\n"
    "{\n"
    "    gl_Position = position;\n"
    "    uvOut = uvIn;\n"
    "}\n";

const char* const fragmentShaderCode =
    "void main(void)\n"
    "{\n"
    "    hd_FragColor = vec4(uvOut, 0.0, 1.0);\n"
    "}\n";

class _DepthRangeTest
{
public:
    explicit _DepthRangeTest(Hgi* hgi) : _hgi(hgi) {}
    ~_DepthRangeTest();

    bool Init();
    bool Run();

private:
    using _RecordFn = void (*)(
        _DepthRangeTest const& test, HgiGraphicsCmds* cmds);

    bool _CreateShaderProgram();
    HgiGraphicsPipelineHandle _CreatePipeline(
        GfVec2f const& depthRange, bool loadAttachments);
    bool _CreateResources();
    void _Bind(
        HgiGraphicsCmds* cmds,
        HgiGraphicsPipelineHandle const& pipeline) const;
    void _Clear();
    bool _RunCase(
        std::string const& name,
        bool clearAttachments,
        _RecordFn record,
        float expectedLeft,
        float expectedRight);
    bool _ReadDepth(std::vector<float>* depth);
    float _ExpectedDepth(GfVec2f const& depthRange) const;

    Hgi* _hgi;
    HgiShaderFunctionHandle _vertFn;
    HgiShaderFunctionHandle _fragFn;
    HgiShaderProgramHandle _program;
    HgiAttachmentDesc _colorAtt;
    HgiAttachmentDesc _depthAtt;
    HgiGraphicsPipelineHandle _defaultPipeline;
    HgiGraphicsPipelineHandle _narrowPipeline;
    HgiGraphicsPipelineHandle _defaultPipelineLoad;
    HgiGraphicsPipelineHandle _narrowPipelineLoad;
    HgiBufferHandle _vertexBuffer;
    HgiTextureHandle _colorTarget;
    HgiTextureHandle _depthTarget;
};

_DepthRangeTest::~_DepthRangeTest()
{
    if (_vertexBuffer) {
        _hgi->DestroyBuffer(&_vertexBuffer);
    }
    if (_colorTarget) {
        _hgi->DestroyTexture(&_colorTarget);
    }
    if (_depthTarget) {
        _hgi->DestroyTexture(&_depthTarget);
    }
    if (_narrowPipelineLoad) {
        _hgi->DestroyGraphicsPipeline(&_narrowPipelineLoad);
    }
    if (_defaultPipelineLoad) {
        _hgi->DestroyGraphicsPipeline(&_defaultPipelineLoad);
    }
    if (_narrowPipeline) {
        _hgi->DestroyGraphicsPipeline(&_narrowPipeline);
    }
    if (_defaultPipeline) {
        _hgi->DestroyGraphicsPipeline(&_defaultPipeline);
    }
    if (_program) {
        _hgi->DestroyShaderProgram(&_program);
    }
    if (_vertFn) {
        _hgi->DestroyShaderFunction(&_vertFn);
    }
    if (_fragFn) {
        _hgi->DestroyShaderFunction(&_fragFn);
    }
}

bool
_DepthRangeTest::_CreateShaderProgram()
{
    HgiShaderFunctionDesc vertDesc;
    vertDesc.debugName = "DepthRangeVertex";
    vertDesc.shaderStage = HgiShaderStageVertex;
    HgiShaderFunctionAddStageInput(
        &vertDesc, "position", "vec4", "position");
    HgiShaderFunctionAddStageInput(
        &vertDesc, "uvIn", "vec2");
    HgiShaderFunctionAddStageOutput(
        &vertDesc, "gl_Position", "vec4", "position");
    HgiShaderFunctionAddStageOutput(
        &vertDesc, "uvOut", "vec2");
    vertDesc.shaderCode = vertexShaderCode;
    _vertFn = _hgi->CreateShaderFunction(vertDesc);

    HgiShaderFunctionDesc fragDesc;
    fragDesc.debugName = "DepthRangeFragment";
    fragDesc.shaderStage = HgiShaderStageFragment;
    HgiShaderFunctionAddStageInput(
        &fragDesc, "uvOut", "vec2");
    HgiShaderFunctionAddStageOutput(
        &fragDesc, "hd_FragColor", "vec4", "color");
    fragDesc.shaderCode = fragmentShaderCode;
    _fragFn = _hgi->CreateShaderFunction(fragDesc);

    if (!_vertFn || !_vertFn->IsValid() || !_fragFn || !_fragFn->IsValid()) {
        TF_CODING_ERROR("Failed to compile shaders: %s %s",
            _vertFn ? _vertFn->GetCompileErrors().c_str() : "",
            _fragFn ? _fragFn->GetCompileErrors().c_str() : "");
        return false;
    }

    HgiShaderProgramDesc programDesc;
    programDesc.debugName = "DepthRangeProgram";
    programDesc.shaderFunctions.push_back(_vertFn);
    programDesc.shaderFunctions.push_back(_fragFn);
    _program = _hgi->CreateShaderProgram(programDesc);
    if (!_program || !_program->IsValid()) {
        TF_CODING_ERROR("Failed to link shader program: %s",
            _program ? _program->GetCompileErrors().c_str() : "");
        return false;
    }

    return true;
}

HgiGraphicsPipelineHandle
_DepthRangeTest::_CreatePipeline(
    GfVec2f const& depthRange, bool loadAttachments)
{
    HgiVertexAttributeDesc posAttr;
    posAttr.format = HgiFormatFloat32Vec4;
    posAttr.offset = 0;
    posAttr.shaderBindLocation = 0;

    HgiVertexAttributeDesc uvAttr;
    uvAttr.format = HgiFormatFloat32Vec2;
    uvAttr.offset = sizeof(float) * 4;
    uvAttr.shaderBindLocation = 1;

    HgiVertexBufferDesc vboDesc;
    vboDesc.bindingIndex = 0;
    vboDesc.vertexStride = sizeof(float) * 6;
    vboDesc.vertexAttributes = { posAttr, uvAttr };

    HgiGraphicsPipelineDesc desc;
    desc.debugName = "DepthRangePipeline";
    desc.shaderProgram = _program;
    desc.colorAttachmentDescs.push_back(_colorAtt);
    desc.depthAttachmentDesc = _depthAtt;
    if (loadAttachments) {
        // HgiVulkan takes the load ops of its render passes from the
        // pipeline, and binding a pipeline ends the current render pass.
        // Cases that bind more than one pipeline, or that start from
        // cleared attachments, need pipelines that load instead of clear,
        // or the next draw would clear the earlier results.
        desc.colorAttachmentDescs[0].loadOp = HgiAttachmentLoadOpDontCare;
        desc.depthAttachmentDesc.loadOp = HgiAttachmentLoadOpLoad;
    }
    desc.vertexBuffers = { vboDesc };
    desc.depthState.depthTestEnabled = true;
    desc.depthState.depthWriteEnabled = true;
    desc.depthState.depthCompareFn = HgiCompareFunctionAlways;
    desc.rasterizationState.cullMode = HgiCullModeNone;
    desc.rasterizationState.polygonMode = HgiPolygonModeFill;
    desc.rasterizationState.depthRange = depthRange;

    return _hgi->CreateGraphicsPipeline(desc);
}

bool
_DepthRangeTest::_CreateResources()
{
    // Full screen triangle at constant NDC depth: position (vec4), uv (vec2).
    const float vertData[] = {
        -1.0f,  3.0f, ndcDepth, 1.0f,     0.0f, 2.0f,
        -1.0f, -1.0f, ndcDepth, 1.0f,     0.0f, 0.0f,
         3.0f, -1.0f, ndcDepth, 1.0f,     2.0f, 0.0f };

    HgiBufferDesc vboDesc;
    vboDesc.debugName = "DepthRangeVertexBuffer";
    vboDesc.usage = HgiBufferUsageVertex;
    vboDesc.initialData = vertData;
    vboDesc.byteSize = sizeof(vertData);
    vboDesc.vertexStride = sizeof(float) * 6;
    _vertexBuffer = _hgi->CreateBuffer(vboDesc);

    HgiTextureDesc colorDesc;
    colorDesc.debugName = "DepthRangeColor";
    colorDesc.format = _colorAtt.format;
    colorDesc.usage = _colorAtt.usage;
    colorDesc.dimensions = GfVec3i(renderWidth, renderHeight, 1);
    _colorTarget = _hgi->CreateTexture(colorDesc);

    HgiTextureDesc depthDesc;
    depthDesc.debugName = "DepthRangeDepth";
    depthDesc.format = _depthAtt.format;
    depthDesc.usage = _depthAtt.usage;
    depthDesc.dimensions = GfVec3i(renderWidth, renderHeight, 1);
    _depthTarget = _hgi->CreateTexture(depthDesc);

    return _vertexBuffer && _colorTarget && _depthTarget;
}

bool
_DepthRangeTest::Init()
{
    _colorAtt.format = HgiFormatUNorm8Vec4;
    _colorAtt.usage = HgiTextureUsageBitsColorTarget;
    _colorAtt.loadOp = HgiAttachmentLoadOpClear;
    _colorAtt.storeOp = HgiAttachmentStoreOpStore;
    _colorAtt.clearValue = GfVec4f(0.0f);

    _depthAtt.format = HgiFormatFloat32;
    _depthAtt.usage = HgiTextureUsageBitsDepthTarget;
    _depthAtt.loadOp = HgiAttachmentLoadOpClear;
    _depthAtt.storeOp = HgiAttachmentStoreOpStore;
    _depthAtt.clearValue = GfVec4f(1.0f, 0.0f, 0.0f, 0.0f);

    if (!_CreateShaderProgram()) {
        return false;
    }

    _defaultPipeline = _CreatePipeline(defaultDepthRange, false);
    _narrowPipeline = _CreatePipeline(narrowDepthRange, false);
    _defaultPipelineLoad = _CreatePipeline(defaultDepthRange, true);
    _narrowPipelineLoad = _CreatePipeline(narrowDepthRange, true);
    if (!_defaultPipeline || !_narrowPipeline ||
        !_defaultPipelineLoad || !_narrowPipelineLoad) {
        TF_CODING_ERROR("Failed to create graphics pipelines");
        return false;
    }

    if (!_CreateResources()) {
        TF_CODING_ERROR("Failed to create resources");
        return false;
    }

    return true;
}

float
_DepthRangeTest::_ExpectedDepth(GfVec2f const& depthRange) const
{
    const bool minusOneToOne = _hgi->GetCapabilities()->IsSet(
        HgiDeviceCapabilitiesBitsDepthRangeMinusOnetoOne);
    const float t = minusOneToOne ? 0.5f * (ndcDepth + 1.0f) : ndcDepth;
    return depthRange[0] + t * (depthRange[1] - depthRange[0]);
}

bool
_DepthRangeTest::_ReadDepth(std::vector<float>* depth)
{
    // Use a page aligned CPU destination whose size is a multiple of the
    // page size, as some backends require.
    const size_t dataSize = sizeof(float) * renderWidth * renderHeight;
    const size_t alignment =
        _hgi->GetCapabilities()->GetPageSizeAlignment();
    const size_t bufferSize =
        (dataSize + alignment - 1) / alignment * alignment;
    void* const buffer = ArchAlignedAlloc(alignment, bufferSize);
    if (!buffer) {
        return false;
    }
    memset(buffer, 0, bufferSize);

    HgiTextureGpuToCpuOp copyOp;
    copyOp.gpuSourceTexture = _depthTarget;
    copyOp.sourceTexelOffset = GfVec3i(0);
    copyOp.mipLevel = 0;
    copyOp.cpuDestinationBuffer = buffer;
    copyOp.destinationByteOffset = 0;
    copyOp.destinationBufferByteSize = bufferSize;

    HgiBlitCmdsUniquePtr blitCmds = _hgi->CreateBlitCmds();
    blitCmds->CopyTextureGpuToCpu(copyOp);
    _hgi->SubmitCmds(blitCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);

    depth->resize(renderWidth * renderHeight);
    memcpy(depth->data(), buffer, dataSize);
    ArchAlignedFree(buffer);

    return true;
}

void
_DepthRangeTest::_Bind(
    HgiGraphicsCmds* cmds,
    HgiGraphicsPipelineHandle const& pipeline) const
{
    cmds->BindPipeline(pipeline);
    cmds->BindVertexBuffers({ { _vertexBuffer, 0, 0 } });
}

void
_DepthRangeTest::_Clear()
{
    HgiGraphicsCmdsDesc gfxDesc;
    gfxDesc.colorAttachmentDescs.push_back(_colorAtt);
    gfxDesc.depthAttachmentDesc = _depthAtt;
    gfxDesc.colorTextures.push_back(_colorTarget);
    gfxDesc.depthTexture = _depthTarget;

    HgiGraphicsCmdsUniquePtr gfxCmds = _hgi->CreateGraphicsCmds(gfxDesc);
    _hgi->SubmitCmds(gfxCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);
}

bool
_DepthRangeTest::_RunCase(
    std::string const& name,
    bool clearAttachments,
    _RecordFn record,
    float expectedLeft,
    float expectedRight)
{
    HgiAttachmentDesc colorAtt = _colorAtt;
    HgiAttachmentDesc depthAtt = _depthAtt;
    if (!clearAttachments) {
        // Without a clear the render pass only begins at the first draw.
        // Clear in a separate cmds so that stale depth values of a previous
        // case cannot pass.
        _Clear();
        colorAtt.loadOp = HgiAttachmentLoadOpDontCare;
        depthAtt.loadOp = HgiAttachmentLoadOpLoad;
    }

    HgiGraphicsCmdsDesc gfxDesc;
    gfxDesc.colorAttachmentDescs.push_back(colorAtt);
    gfxDesc.depthAttachmentDesc = depthAtt;
    gfxDesc.colorTextures.push_back(_colorTarget);
    gfxDesc.depthTexture = _depthTarget;

    HgiGraphicsCmdsUniquePtr gfxCmds = _hgi->CreateGraphicsCmds(gfxDesc);
    gfxCmds->PushDebugGroup(name.c_str());
    record(*this, gfxCmds.get());
    gfxCmds->PopDebugGroup();
    _hgi->SubmitCmds(gfxCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);

    std::vector<float> depth;
    if (!_ReadDepth(&depth)) {
        std::cout << "FAIL: " << name << ": depth readback failed"
                  << std::endl;
        return false;
    }

    constexpr float tolerance = 1e-3f;
    int mismatches = 0;
    float firstLeft = depth[0];
    float firstRight = depth[renderWidth - 1];
    for (int y = 0; y < renderHeight; ++y) {
        for (int x = 0; x < renderWidth; ++x) {
            const float expected =
                x < renderWidth / 2 ? expectedLeft : expectedRight;
            if (std::fabs(depth[y * renderWidth + x] - expected) >
                    tolerance) {
                ++mismatches;
            }
        }
    }

    const bool passed = mismatches == 0;
    std::cout << (passed ? "PASS: " : "FAIL: ") << name
              << ": depth left " << firstLeft << " (expected "
              << expectedLeft << "), right " << firstRight << " (expected "
              << expectedRight << "), " << mismatches
              << " mismatching texels" << std::endl;
    return passed;
}

bool
_DepthRangeTest::Run()
{
    const float narrowDepth = _ExpectedDepth(narrowDepthRange);
    const float defaultDepth = _ExpectedDepth(defaultDepthRange);

    bool success = true;

    if (!_hgi->GetCapabilities()->IsSet(
            HgiDeviceCapabilitiesBitsCustomDepthRange)) {
        std::cout << "FAIL: HgiDeviceCapabilitiesBitsCustomDepthRange is not "
                  << "set" << std::endl;
        success = false;
    }

    // The viewport is set before the pipeline is bound, as HdSt_RenderPass
    // does.
    success = _RunCase(
        "viewport before pipeline", /* clearAttachments = */ true,
        [](_DepthRangeTest const& test, HgiGraphicsCmds* cmds) {
            cmds->SetViewport(fullViewport);
            test._Bind(cmds, test._narrowPipeline);
            cmds->Draw(3, 0, 1, 0);
        },
        narrowDepth, narrowDepth) && success;

    // The viewport is set after the pipeline is bound.
    success = _RunCase(
        "viewport after pipeline", /* clearAttachments = */ true,
        [](_DepthRangeTest const& test, HgiGraphicsCmds* cmds) {
            test._Bind(cmds, test._narrowPipeline);
            cmds->SetViewport(fullViewport);
            cmds->Draw(3, 0, 1, 0);
        },
        narrowDepth, narrowDepth) && success;

    // Binding a pipeline with a different depth range after the viewport
    // was set must update the depth range, here back to the default.
    success = _RunCase(
        "pipeline change", /* clearAttachments = */ false,
        [](_DepthRangeTest const& test, HgiGraphicsCmds* cmds) {
            test._Bind(cmds, test._narrowPipelineLoad);
            cmds->SetViewport(leftViewport);
            cmds->Draw(3, 0, 1, 0);
            cmds->SetViewport(rightViewport);
            test._Bind(cmds, test._defaultPipelineLoad);
            cmds->Draw(3, 0, 1, 0);
        },
        narrowDepth, defaultDepth) && success;

    // No viewport is set, so HgiVulkan sets a full framebuffer viewport. It
    // must use the depth range of the pipeline.
    success = _RunCase(
        "no viewport", /* clearAttachments = */ true,
        [](_DepthRangeTest const& test, HgiGraphicsCmds* cmds) {
            test._Bind(cmds, test._narrowPipeline);
            cmds->Draw(3, 0, 1, 0);
        },
        narrowDepth, narrowDepth) && success;

    // The same without clearing the attachments, so that the render pass
    // begins after the pipeline was bound.
    success = _RunCase(
        "viewport before pipeline, no clear", /* clearAttachments = */ false,
        [](_DepthRangeTest const& test, HgiGraphicsCmds* cmds) {
            cmds->SetViewport(fullViewport);
            test._Bind(cmds, test._narrowPipelineLoad);
            cmds->Draw(3, 0, 1, 0);
        },
        narrowDepth, narrowDepth) && success;

    return success;
}

} // anonymous namespace

int
main(int argc, char** argv)
{
    TfErrorMark mark;

    HgiUniquePtr hgi(new HgiVulkan());
    if (!hgi || !hgi->IsBackendSupported()) {
        std::cout << "FAILED: Could not create a Vulkan Hgi" << std::endl;
        return EXIT_FAILURE;
    }
    std::cout << "Hgi backend: " << hgi->GetAPIName() << std::endl;

    bool success = false;
    hgi->StartFrame();
    {
        _DepthRangeTest test(hgi.get());
        success = test.Init() && test.Run();
    }
    hgi->EndFrame();

    TF_VERIFY(mark.IsClean());

    if (success && mark.IsClean()) {
        std::cout << "OK" << std::endl;
        return EXIT_SUCCESS;
    }

    std::cout << "FAILED" << std::endl;
    return EXIT_FAILURE;
}
