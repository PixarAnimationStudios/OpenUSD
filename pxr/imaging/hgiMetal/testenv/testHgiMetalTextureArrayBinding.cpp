//
// Copyright 2026 Apple
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

// Binds an array of textures followed by a single texture to the vertex and
// fragment stages and verifies that every element samples the expected
// texture in both stages.
//
// Each element of an array of textures occupies its own argument buffer
// slot, so an array of N textures at binding index 0 uses slots 0..N-1 and
// the following texture is at binding index N.

#include "pxr/imaging/hgi/blitCmds.h"
#include "pxr/imaging/hgi/blitCmdsOps.h"
#include "pxr/imaging/hgi/capabilities.h"
#include "pxr/imaging/hgi/graphicsCmds.h"
#include "pxr/imaging/hgi/graphicsCmdsDesc.h"
#include "pxr/imaging/hgi/graphicsPipeline.h"
#include "pxr/imaging/hgi/hgi.h"
#include "pxr/imaging/hgi/resourceBindings.h"
#include "pxr/imaging/hgi/sampler.h"
#include "pxr/imaging/hgi/shaderFunction.h"
#include "pxr/imaging/hgi/shaderProgram.h"
#include "pxr/imaging/hgi/texture.h"
#include "pxr/imaging/hgi/tokens.h"

#include "pxr/base/arch/align.h"
#include "pxr/base/arch/systemInfo.h"
#include "pxr/base/tf/errorMark.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

// Number of textures in the array of textures. The single texture that
// follows is bound at binding index (and Metal id) kNumArrayTextures.
constexpr uint32_t kNumArrayTextures = 4;

// One output pixel per array element plus one for the single texture.
// Row 0 holds the values sampled in the fragment shader, row 1 the values
// sampled in the vertex shader.
constexpr uint32_t kWidth = kNumArrayTextures + 1;
constexpr uint32_t kHeight = 2;

using Texel = std::array<uint8_t, 4>;

Texel
_GetExpectedTexel(uint32_t index)
{
    if (index < kNumArrayTextures) {
        const uint8_t v = static_cast<uint8_t>(40 * (index + 1));
        return { v, static_cast<uint8_t>(255 - v), 64, 255 };
    }
    return { 250, 10, 200, 255 };
}

std::string
_GetVaryingName(uint32_t index)
{
    return "vsColor" + std::to_string(index);
}

// Samples every texture with an explicit LOD and passes the results to the
// fragment shader. The values are the same at every vertex, so they are not
// changed by interpolation.
std::string
_GetVertexShader()
{
    std::string code =
        "void main(void)\n"
        "{\n"
        "    gl_Position = position;\n"
        "    uvOut = uvIn;\n";
    for (uint32_t i = 0; i < kNumArrayTextures; ++i) {
        code += "    " + _GetVaryingName(i) + " = HgiTextureLod_arrayTex(" +
            std::to_string(i) + ", vec2(0.5), 0.0);\n";
    }
    code += "    " + _GetVaryingName(kNumArrayTextures) +
        " = HgiTextureLod_singleTex(vec2(0.5), 0.0);\n"
        "}\n";
    return code;
}

// In row 0, pixel x < kNumArrayTextures samples arrayTex[x] and the last
// pixel samples singleTex. Row 1 shows the values sampled by the vertex
// shader.
std::string
_GetFragmentShader()
{
    std::string code =
        "void main(void)\n"
        "{\n"
        "    const int numArrayTextures = " +
            std::to_string(kNumArrayTextures) + ";\n"
        "    int index = int(uvOut.x * float(numArrayTextures + 1));\n"
        "    if (uvOut.y > 0.5) {\n"
        "        if (index < numArrayTextures) {\n"
        "            hd_FragColor = HgiGet_arrayTex(uint(index), vec2(0.5));\n"
        "        } else {\n"
        "            hd_FragColor = HgiGet_singleTex(vec2(0.5));\n"
        "        }\n"
        "        return;\n"
        "    }\n";
    for (uint32_t i = 0; i < kWidth; ++i) {
        code += "    if (index == " + std::to_string(i) + ") {\n"
            "        hd_FragColor = " + _GetVaryingName(i) + ";\n"
            "    }\n";
    }
    code += "}\n";
    return code;
}

class _TestDriver
{
public:
    explicit _TestDriver(Hgi *hgi) : _hgi(hgi) {}

    ~_TestDriver()
    {
        for (HgiTextureHandle &tex : _textures) {
            _hgi->DestroyTexture(&tex);
        }
        for (HgiSamplerHandle &smp : _samplers) {
            _hgi->DestroySampler(&smp);
        }
        if (_resourceBindings) {
            _hgi->DestroyResourceBindings(&_resourceBindings);
        }
        if (_pipeline) {
            _hgi->DestroyGraphicsPipeline(&_pipeline);
        }
        if (_program) {
            for (HgiShaderFunctionHandle fn : _program->GetShaderFunctions()) {
                _hgi->DestroyShaderFunction(&fn);
            }
            _hgi->DestroyShaderProgram(&_program);
        }
        if (_vertexBuffer) {
            _hgi->DestroyBuffer(&_vertexBuffer);
        }
        if (_colorTarget) {
            _hgi->DestroyTexture(&_colorTarget);
        }
    }

    bool Run()
    {
        return _CreateProgram() &&
               _CreatePipeline() &&
               _CreateResources() &&
               _Draw() &&
               _Verify();
    }

private:
    bool _CreateProgram()
    {
        HgiShaderFunctionDesc vertDesc;
        vertDesc.debugName = "TextureArrayBindingVS";
        vertDesc.shaderStage = HgiShaderStageVertex;
        HgiShaderFunctionAddStageInput(
            &vertDesc, "position", "vec4", "position");
        HgiShaderFunctionAddStageInput(&vertDesc, "uvIn", "vec2");
        HgiShaderFunctionAddStageOutput(
            &vertDesc, "gl_Position", "vec4", "position");
        HgiShaderFunctionAddStageOutput(&vertDesc, "uvOut", "vec2");
        HgiShaderFunctionAddArrayOfTextures(
            &vertDesc, "arrayTex", kNumArrayTextures, /*bindIndex=*/0);
        HgiShaderFunctionAddTexture(
            &vertDesc, "singleTex", /*bindIndex=*/kNumArrayTextures);
        for (uint32_t i = 0; i < kWidth; ++i) {
            HgiShaderFunctionAddStageOutput(
                &vertDesc, _GetVaryingName(i), "vec4");
        }
        const std::string vertexShader = _GetVertexShader();
        vertDesc.shaderCode = vertexShader.c_str();

        HgiShaderFunctionDesc fragDesc;
        fragDesc.debugName = "TextureArrayBindingFS";
        fragDesc.shaderStage = HgiShaderStageFragment;
        HgiShaderFunctionAddStageInput(&fragDesc, "uvOut", "vec2");
        for (uint32_t i = 0; i < kWidth; ++i) {
            HgiShaderFunctionAddStageInput(
                &fragDesc, _GetVaryingName(i), "vec4");
        }
        HgiShaderFunctionAddArrayOfTextures(
            &fragDesc, "arrayTex", kNumArrayTextures, /*bindIndex=*/0);
        HgiShaderFunctionAddTexture(
            &fragDesc, "singleTex", /*bindIndex=*/kNumArrayTextures);
        HgiShaderFunctionAddStageOutput(
            &fragDesc, "hd_FragColor", "vec4", "color");
        const std::string fragmentShader = _GetFragmentShader();
        fragDesc.shaderCode = fragmentShader.c_str();

        HgiShaderFunctionHandle vertFn = _hgi->CreateShaderFunction(vertDesc);
        HgiShaderFunctionHandle fragFn = _hgi->CreateShaderFunction(fragDesc);

        HgiShaderProgramDesc programDesc;
        programDesc.debugName = "TextureArrayBinding";
        programDesc.shaderFunctions.push_back(vertFn);
        programDesc.shaderFunctions.push_back(fragFn);
        _program = _hgi->CreateShaderProgram(programDesc);

        if (!vertFn->IsValid() || !fragFn->IsValid() ||
            !_program->IsValid()) {
            std::cerr << "Failed to create shader program:\n"
                      << vertFn->GetCompileErrors() << "\n"
                      << fragFn->GetCompileErrors() << "\n"
                      << _program->GetCompileErrors() << std::endl;
            return false;
        }
        return true;
    }

    bool _CreatePipeline()
    {
        _colorAttachment.format = HgiFormatUNorm8Vec4;
        _colorAttachment.usage = HgiTextureUsageBitsColorTarget;
        _colorAttachment.loadOp = HgiAttachmentLoadOpClear;
        _colorAttachment.storeOp = HgiAttachmentStoreOpStore;
        _colorAttachment.clearValue = GfVec4f(0.0f);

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
        desc.debugName = "TextureArrayBinding";
        desc.shaderProgram = _program;
        desc.colorAttachmentDescs.push_back(_colorAttachment);
        desc.vertexBuffers = { vboDesc };
        desc.depthState.depthTestEnabled = false;
        desc.depthState.depthWriteEnabled = false;
        desc.rasterizationState.cullMode = HgiCullModeNone;

        _pipeline = _hgi->CreateGraphicsPipeline(desc);
        return bool(_pipeline);
    }

    bool _CreateResources()
    {
        // A triangle that covers the whole viewport: position xyzw, uv.
        const float vertices[] = {
            -1.0f, -1.0f, 0.0f, 1.0f,   0.0f, 0.0f,
             3.0f, -1.0f, 0.0f, 1.0f,   2.0f, 0.0f,
            -1.0f,  3.0f, 0.0f, 1.0f,   0.0f, 2.0f,
        };

        HgiBufferDesc vboDesc;
        vboDesc.debugName = "TextureArrayBindingVertices";
        vboDesc.usage = HgiBufferUsageVertex;
        vboDesc.initialData = vertices;
        vboDesc.byteSize = sizeof(vertices);
        vboDesc.vertexStride = sizeof(float) * 6;
        _vertexBuffer = _hgi->CreateBuffer(vboDesc);
        if (!_vertexBuffer) {
            return false;
        }

        HgiTextureDesc targetDesc;
        targetDesc.debugName = "TextureArrayBindingTarget";
        targetDesc.dimensions = GfVec3i(kWidth, kHeight, 1);
        targetDesc.format = HgiFormatUNorm8Vec4;
        targetDesc.usage = HgiTextureUsageBitsColorTarget;
        _colorTarget = _hgi->CreateTexture(targetDesc);
        if (!_colorTarget) {
            return false;
        }

        HgiSamplerDesc samplerDesc;
        samplerDesc.magFilter = HgiSamplerFilterNearest;
        samplerDesc.minFilter = HgiSamplerFilterNearest;
        samplerDesc.addressModeU = HgiSamplerAddressModeClampToEdge;
        samplerDesc.addressModeV = HgiSamplerAddressModeClampToEdge;

        // One 1x1 texture and one sampler per output pixel.
        for (uint32_t i = 0; i < kWidth; ++i) {
            const Texel texel = _GetExpectedTexel(i);

            HgiTextureDesc texDesc;
            texDesc.debugName = "TextureArrayBinding" + std::to_string(i);
            texDesc.dimensions = GfVec3i(1, 1, 1);
            texDesc.format = HgiFormatUNorm8Vec4;
            texDesc.usage = HgiTextureUsageBitsShaderRead;
            texDesc.initialData = texel.data();
            texDesc.pixelsByteSize = texel.size();
            _textures.push_back(_hgi->CreateTexture(texDesc));

            _samplers.push_back(_hgi->CreateSampler(samplerDesc));

            if (!_textures.back() || !_samplers.back()) {
                return false;
            }
        }

        HgiTextureBindDesc arrayBind;
        arrayBind.textures.assign(
            _textures.begin(), _textures.begin() + kNumArrayTextures);
        arrayBind.samplers.assign(
            _samplers.begin(), _samplers.begin() + kNumArrayTextures);
        arrayBind.resourceType = HgiBindResourceTypeCombinedSamplerImage;
        arrayBind.bindingIndex = 0;
        arrayBind.stageUsage =
            HgiShaderStageVertex | HgiShaderStageFragment;

        HgiTextureBindDesc singleBind;
        singleBind.textures = { _textures.back() };
        singleBind.samplers = { _samplers.back() };
        singleBind.resourceType = HgiBindResourceTypeCombinedSamplerImage;
        singleBind.bindingIndex = kNumArrayTextures;
        singleBind.stageUsage =
            HgiShaderStageVertex | HgiShaderStageFragment;

        HgiResourceBindingsDesc bindingsDesc;
        bindingsDesc.debugName = "TextureArrayBinding";
        bindingsDesc.textures = { arrayBind, singleBind };
        _resourceBindings = _hgi->CreateResourceBindings(bindingsDesc);

        return bool(_resourceBindings);
    }

    bool _Draw()
    {
        HgiGraphicsCmdsDesc gfxDesc;
        gfxDesc.colorAttachmentDescs.push_back(_colorAttachment);
        gfxDesc.colorTextures.push_back(_colorTarget);

        HgiGraphicsCmdsUniquePtr gfxCmds = _hgi->CreateGraphicsCmds(gfxDesc);
        gfxCmds->BindPipeline(_pipeline);
        gfxCmds->BindResources(_resourceBindings);
        gfxCmds->BindVertexBuffers({ { _vertexBuffer, 0, 0 } });
        gfxCmds->SetViewport(GfVec4i(0, 0, kWidth, kHeight));
        gfxCmds->Draw(3, 0, 1, 0);
        _hgi->SubmitCmds(gfxCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);
        return true;
    }

    bool _Verify()
    {
        // Metal requires the CPU readback buffer to be page aligned and a
        // multiple of the page size.
        const size_t dataByteSize = kWidth * kHeight * sizeof(Texel);
        const size_t alignment = std::max(
            _hgi->GetCapabilities()->GetPageSizeAlignment(),
            static_cast<size_t>(ArchGetPageSize()));
        const size_t bufferByteSize =
            (dataByteSize + alignment - 1) & ~(alignment - 1);

        uint8_t * const buffer = static_cast<uint8_t*>(
            ArchAlignedAlloc(alignment, bufferByteSize));

        HgiTextureGpuToCpuOp readbackOp;
        readbackOp.gpuSourceTexture = _colorTarget;
        readbackOp.sourceTexelOffset = GfVec3i(0);
        readbackOp.mipLevel = 0;
        readbackOp.cpuDestinationBuffer = buffer;
        readbackOp.destinationByteOffset = 0;
        readbackOp.destinationBufferByteSize = bufferByteSize;

        HgiBlitCmdsUniquePtr blitCmds = _hgi->CreateBlitCmds();
        blitCmds->CopyTextureGpuToCpu(readbackOp);
        _hgi->SubmitCmds(blitCmds.get(), HgiSubmitWaitTypeWaitUntilCompleted);

        bool success = true;
        for (uint32_t y = 0; y < kHeight; ++y) {
            const char * const stage = (y == 0) ? "fragment" : "vertex";
            for (uint32_t x = 0; x < kWidth; ++x) {
                const uint8_t * const actual =
                    buffer + (y * kWidth + x) * sizeof(Texel);
                const Texel expected = _GetExpectedTexel(x);
                for (size_t c = 0; c < expected.size(); ++c) {
                    if (std::abs(int(actual[c]) - int(expected[c])) > 1) {
                        success = false;
                    }
                }
                const char * const name =
                    (x < kNumArrayTextures) ? "arrayTex[" : "singleTex[";
                std::cout << stage << " " << name
                          << x << "]: got ("
                          << int(actual[0]) << ", " << int(actual[1]) << ", "
                          << int(actual[2]) << ", " << int(actual[3])
                          << "), expected ("
                          << int(expected[0]) << ", " << int(expected[1])
                          << ", " << int(expected[2]) << ", "
                          << int(expected[3]) << ")" << std::endl;
            }
        }

        ArchAlignedFree(buffer);
        return success;
    }

    Hgi *_hgi;
    HgiAttachmentDesc _colorAttachment;
    HgiShaderProgramHandle _program;
    HgiGraphicsPipelineHandle _pipeline;
    HgiBufferHandle _vertexBuffer;
    HgiTextureHandle _colorTarget;
    std::vector<HgiTextureHandle> _textures;
    std::vector<HgiSamplerHandle> _samplers;
    HgiResourceBindingsHandle _resourceBindings;
};

} // anonymous namespace

int
main(int argc, char **argv)
{
    TfErrorMark mark;

    HgiUniquePtr hgi = Hgi::CreateNamedHgi(HgiTokens->Metal);
    if (!hgi || !hgi->IsBackendSupported()) {
        std::cout << "FAILED: could not create a Metal Hgi" << std::endl;
        return EXIT_FAILURE;
    }

    bool success = false;
    {
        _TestDriver driver(hgi.get());
        success = driver.Run();
    }

    TF_VERIFY(mark.IsClean());

    if (success && mark.IsClean()) {
        std::cout << "OK" << std::endl;
        return EXIT_SUCCESS;
    }
    std::cout << "FAILED" << std::endl;
    return EXIT_FAILURE;
}
