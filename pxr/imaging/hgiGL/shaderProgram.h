//
// Copyright 2020 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_IMAGING_HGIGL_SHADERPROGRAM_H
#define PXR_IMAGING_HGIGL_SHADERPROGRAM_H

#include "pxr/imaging/hgi/shaderProgram.h"

#include "pxr/imaging/hgiGL/api.h"
#include "pxr/imaging/hgiGL/shaderFunction.h"

#include <vector>

PXR_NAMESPACE_OPEN_SCOPE


///
/// \class HgiGLShaderProgram
///
/// OpenGL implementation of HgiShaderProgram
///
class HgiGLShaderProgram final : public HgiShaderProgram
{
public:
    HGIGL_API
    ~HgiGLShaderProgram() override;

    /// Returns whether the shaders compiled to a valid program.
    /// Blocks on completion of program link.
    HGIGL_API
    bool IsValid() const override;

    /// Returns any compile errors generated during program link.
    /// Blocks on completion of program link.
    HGIGL_API
    std::string const& GetCompileErrors() override;

    /// Returns input shader functions.
    /// This does *not* block on program link.
    HGIGL_API
    HgiShaderFunctionHandleVector const& GetShaderFunctions() const override;

    /// Returns the byte size of the shader program object.
    /// Blocks on completion of program link.
    HGIGL_API
    size_t GetByteSizeOfResource() const override;

    /// Returns the raw resource id of the program.
    /// This does *not* block on program link.
    HGIGL_API
    uint64_t GetRawResource() const override;

    /// Returns the gl resource id of the program.
    /// This does *not* block on program link.
    HGIGL_API
    uint32_t GetProgramId() const;

    /// Returns the gl resource for the uniform block of this shader program.
    /// This uniform block is used to store some per-shader values, such as
    /// indices or offsets into other buffers.
    /// See also Hgi::SetConstantValues.
    /// 'sizeHint' is used to store the byte size of the uniform buffer, but
    /// this fn does not actually allocate the data storage for the buffer.
    /// This does *not* block on program link.
    HGIGL_API
    uint32_t GetUniformBuffer(size_t sizeHint);

protected:
    friend class HgiGL;

    HGIGL_API
    HgiGLShaderProgram(HgiShaderProgramDesc const& desc);

private:
    HgiGLShaderProgram() = delete;
    HgiGLShaderProgram & operator=(const HgiGLShaderProgram&) = delete;
    HgiGLShaderProgram(const HgiGLShaderProgram&) = delete;

private:
    // Queries link status the first time it is needed, so that the
    // driver may link in the background (KHR_parallel_shader_compile).
    void _ResolveLinkStatus() const;

    mutable std::string _errors;
    mutable uint32_t _programId;
    mutable size_t _programByteSize;
    uint32_t _uniformBuffer;
    size_t _uboByteSize;
    mutable bool _linkStatusResolved;
};


PXR_NAMESPACE_CLOSE_SCOPE

#endif
