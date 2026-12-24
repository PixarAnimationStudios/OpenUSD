//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
// Do not include pyModule.h or we'd need an implementation of WrapModule().
//#include "pxr/base/tf/pyModule.h"

#include "pxr/pxr.h"
#include "pxr/base/arch/hints.h"

#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/mallocTag.h"
#include "pxr/base/tf/pyError.h"
#include "pxr/base/tf/pyModuleNotice.h"
#include "pxr/base/tf/pyTracing.h"
#include "pxr/base/tf/pyWrapContext.h"
#include "pxr/base/tf/scriptModuleLoader.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/tf/token.h"

#include "pxr/external/boost/python/docstring_options.hpp"
#include "pxr/external/boost/python/errors.hpp"
#include "pxr/external/boost/python/extract.hpp"
#include "pxr/external/boost/python/object.hpp"
#include "pxr/external/boost/python/object/function.hpp"
#include "pxr/external/boost/python/scope.hpp"

#include <string>

using std::string;

PXR_NAMESPACE_OPEN_SCOPE

using namespace pxr_boost::python;

namespace {

// Append "." and the string \p o to \p s, if \p o is a string.
void
_AppendName(string *s, object const &o)
{
    if (PyUnicode_Check(o.ptr())) {
        if (!s->empty()) {
            s->push_back('.');
        }
        s->append(PyUnicode_AsUTF8(o.ptr()));
    }
}

// Installed as the pxr_boost function call hook, so every call from python
// into a wrapped C++ function runs here.  Converts Tf errors posted during the
// call to python exceptions, and fabricates python tracing events to record
// the python -> c++ -> python transition.
PyObject *
_CallWithErrorHandling(objects::function const *f,
                       PyObject *args, PyObject *kw,
                       objects::function_call_fn call)
{
    try {
        TfPyTraceInfo info;
        string funcName, fileName;
        const bool tracing = Tf_PyIsTraceFnInstalled();
        if (ARCH_UNLIKELY(tracing)) {
            _AppendName(&fileName, f->get_module());
            _AppendName(&fileName, f->get_namespace());
            funcName = fileName;
            _AppendName(&funcName, f->name());
            info.arg = NULL;
            info.funcName = funcName.c_str();
            info.fileName = fileName.c_str();
            info.funcLine = 0;
            info.what = PyTrace_CALL;
            Tf_PyFabricateTraceEvent(info);
        }

        TfErrorMark m;

        PyObject *ret = call(f, args, kw);

        if (ARCH_UNLIKELY(tracing)) {
            info.what = PyTrace_RETURN;
            Tf_PyFabricateTraceEvent(info);
        }

        // If the call did not complete successfully, just return the python
        // exception.
        if (ARCH_UNLIKELY(!ret)) {
            TF_VERIFY(PyErr_Occurred());
            return nullptr;
        }

        // If the call completed successfully, then we need to see if any tf
        // errors occurred, and if so, convert them to python exceptions.
        if (ARCH_UNLIKELY(!m.IsClean() &&
                          TfPyConvertTfErrorsToPythonException(m))) {
            Py_DECREF(ret);
            return nullptr;
        }

        return ret;
    }
    catch (...) {
        handle_exception();
        return nullptr;
    }
}

// Sets the module's __name__ to \p name for this object's lifetime.
class _ModuleNameOverride
{
public:
    _ModuleNameOverride(object const &module, string const &name)
        : _module(module)
        , _oldName(module.attr("__name__"))
    {
        _module.attr("__name__") = name;
    }

    ~_ModuleNameOverride() {
        // Preserve any in-flight python error (e.g. if wrapping threw), and
        // don't let a failure here escape or leave an error set.
        PyObject *type, *value, *trace;
        PyErr_Fetch(&type, &value, &trace);
        if (PyObject_SetAttrString(
                _module.ptr(), "__name__", _oldName.ptr()) != 0) {
            PyErr_Clear();
        }
        PyErr_Restore(type, value, trace);
    }

private:
    object _module;
    object _oldName;
};

} // anon

TF_API
void Tf_PyInitWrapModule(
    void (*wrapModule)(),                     
    const char* packageModule,
    const char* packageName,
    const char* packageTag,
    const char* packageTag2)
{
    // Starting with Python 3.7, the GIL is initialized as part of
    // Py_Initialize(). Python 3.9 deprecated explicit GIL initialization.
#if PY_VERSION_HEX < 0x03070000
    // Ensure the python GIL is created.
    PyEval_InitThreads();
#endif

    // Tell the tracing mechanism that python is alive.
    Tf_PyTracingPythonInitialized();

    // Route all calls to wrapped functions through error handling.  The GIL
    // is held here, so this is safe.
    static const bool installedHook =
        (objects::set_function_call_hook(_CallWithErrorHandling), true);
    (void)installedHook;

    // Load module dependencies.
    TfScriptModuleLoader::GetInstance().
        LoadModulesForLibrary(TfToken(packageName));
    if (PyErr_Occurred()) {
        throw_error_already_set();
    }

    TfAutoMallocTag tag(packageTag2, "WrapModule", packageTag);
    
    // Set up the wrap context.
    Tf_PyWrapContextManager::GetInstance().PushContext(packageModule);

    // Provide a way to find the full mfb name of the package.  Can't use the
    // TfToken, because when we get here in loading Tf, TfToken has not yet been
    // wrapped.
    pxr_boost::python::scope().attr("__MFB_FULL_PACKAGE_NAME") = packageName;

    // Disable docstring auto signatures.
    pxr_boost::python::docstring_options docOpts(true /*show user-defined*/,
                                                 false /*show signatures*/);

    // Do the wrapping.  Python names this module like "pxr.Tf._tf", but its
    // contents are published as "pxr.Tf".  Classes and functions take their
    // __module__ from the module's __name__ when they're created, so set it
    // to the public name while wrapping.
    {
        scope module;
        string publicName = TfStringGetBeforeSuffix(
            extract<string>(module.attr("__name__"))());
        _ModuleNameOverride nameOverride(module, publicName);
        wrapModule();
    }

    // Restore wrap context.
    Tf_PyWrapContextManager::GetInstance().PopContext();

    // Notify that a module has been loaded.
    TfPyModuleWasLoaded(packageName).Send();
}

PXR_NAMESPACE_CLOSE_SCOPE
