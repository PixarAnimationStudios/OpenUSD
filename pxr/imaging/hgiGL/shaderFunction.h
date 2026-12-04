//
// Copyright 2020 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_IMAGING_HGIGL_SHADERFUNCTION_H
#define PXR_IMAGING_HGIGL_SHADERFUNCTION_H

#include "pxr/imaging/hgi/shaderFunction.h"
#include "pxr/imaging/hgiGL/api.h"

PXR_NAMESPACE_OPEN_SCOPE

class Hgi;

///
/// \class HgiGLShaderFunction
///
/// OpenGL implementation of HgiShaderFunction
///
class HgiGLShaderFunction final : public HgiShaderFunction
{
public:
    HGIGL_API
    ~HgiGLShaderFunction() override;

    /// Returns whether the function compiled to a valid shader.
    /// Blocks on completion of shader compile.
    HGIGL_API
    bool IsValid() const override;

    /// Returns any compile errors generated during shader
    /// compilation. Blocks on completion of shader compile.
    HGIGL_API
    std::string const& GetCompileErrors() override;

    /// Returns the byte-size of this resource. No-op
    /// for shader functions (we can only report for
    /// shader programs), so it does not block on
    /// the shader compile.
    HGIGL_API
    size_t GetByteSizeOfResource() const override;

    /// Returns the raw resource id of the shader.
    /// This does *not* block on shader compilation, to allow
    /// the caller to link shaders that may still be compiling.
    HGIGL_API
    uint64_t GetRawResource() const override;

    /// Returns the gl resource id of the shader.
    /// This does *not* block on shader compilation, to allow
    /// the caller to link shaders that may still be compiling.
    HGIGL_API
    uint32_t GetShaderId() const;

protected:
    friend class HgiGL;

    HGIGL_API
    HgiGLShaderFunction(Hgi const* hgi, HgiShaderFunctionDesc const& desc);

private:
    HgiGLShaderFunction() = delete;
    HgiGLShaderFunction & operator=(const HgiGLShaderFunction&) = delete;
    HgiGLShaderFunction(const HgiGLShaderFunction&) = delete;

private:
    // Queries compile status the first time it is needed, so that the
    // driver may compile in the background (KHR_parallel_shader_compile).
    void _ResolveCompileStatus() const;

    mutable std::string _errors;
    mutable uint32_t _shaderId;
    mutable bool _compileStatusResolved;
};


PXR_NAMESPACE_CLOSE_SCOPE

#endif
