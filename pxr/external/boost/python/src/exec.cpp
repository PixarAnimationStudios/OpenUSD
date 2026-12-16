//
// Copyright 2024 Pixar
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
// Copyright Stefan Seefeld 2005.
// Distributed under the Boost Software License, Version 1.0. (See
// accompanying file LICENSE_1_0.txt or copy at
// http://www.boost.org/LICENSE_1_0.txt)

#include "pxr/external/boost/python/exec.hpp"
#include "pxr/external/boost/python/borrowed.hpp"
#include "pxr/external/boost/python/dict.hpp"
#include "pxr/external/boost/python/extract.hpp"
#include "pxr/external/boost/python/handle.hpp"

#include <cstring>

namespace PXR_BOOST_NAMESPACE 
{ 
namespace python 
{

object PXR_BOOST_PYTHON_DECL eval(str string, object global, object local)
{
    return eval(python::extract<char const *>(string), global, local);
}

object PXR_BOOST_PYTHON_DECL eval(char const *string, object global, object local)
{
  // Set suitable default values for global and local dicts.
  if (global.is_none())
  {
    if (PyObject *g = PyEval_GetGlobals())
      global = object(detail::borrowed_reference(g));
    else
      global = dict();
  }
  if (local.is_none()) local = global;
  // should be 'char const *' but older python versions don't use 'const' yet.
  char *s = const_cast<char *>(string);
  PyObject* result = PyRun_String(s, Py_eval_input, global.ptr(), local.ptr());
  if (!result) throw_error_already_set();
  return object(detail::new_reference(result));
}

object PXR_BOOST_PYTHON_DECL exec(str string, object global, object local)
{
    return exec(python::extract<char const *>(string), global, local);
}

object PXR_BOOST_PYTHON_DECL exec(char const *string, object global, object local)
{
  // Set suitable default values for global and local dicts.
  if (global.is_none())
  {
    if (PyObject *g = PyEval_GetGlobals())
      global = object(detail::borrowed_reference(g));
    else
      global = dict();
  }
  if (local.is_none()) local = global;
  // should be 'char const *' but older python versions don't use 'const' yet.
  char *s = const_cast<char *>(string);
  PyObject* result = PyRun_String(s, Py_file_input, global.ptr(), local.ptr());
  if (!result) throw_error_already_set();
  return object(detail::new_reference(result));
}

object PXR_BOOST_PYTHON_DECL exec_statement(str string, object global, object local)
{
    return exec_statement(python::extract<char const *>(string), global, local);
}

object PXR_BOOST_PYTHON_DECL exec_statement(char const *string, object global, object local)
{
  // Set suitable default values for global and local dicts.
  if (global.is_none())
  {
    if (PyObject *g = PyEval_GetGlobals())
      global = object(detail::borrowed_reference(g));
    else
      global = dict();
  }
  if (local.is_none()) local = global;
  // should be 'char const *' but older python versions don't use 'const' yet.
  char *s = const_cast<char *>(string);
  PyObject* result = PyRun_String(s, Py_single_input, global.ptr(), local.ptr());
  if (!result) throw_error_already_set();
  return object(detail::new_reference(result));
}

// Execute python source code from file filename.
// global and local are the global and local scopes respectively,
// used during execution.
object PXR_BOOST_PYTHON_DECL exec_file(str filename, object global, object local)
{
    return exec_file(python::extract<char const *>(filename), global, local);
}

object PXR_BOOST_PYTHON_DECL exec_file(char const *filename, object global, object local)
{
  // Set suitable default values for global and local dicts.
  if (global.is_none())
  {
    if (PyObject *g = PyEval_GetGlobals())
      global = object(detail::borrowed_reference(g));
    else
      global = dict();
  }
  if (local.is_none()) local = global;

  // Open and read the file via Python rather than passing a FILE* to
  // PyRun_File.  A FILE* cannot cross DLL boundaries on Windows when this
  // library and Python use different CRTs (e.g. debug vs. release).  Letting
  // Python open the file also handles path encoding and invokes the open_code
  // audit hook.  Use handle<> without allow_null so any errors automatically
  // throw.
  handle<> file(PyFile_OpenCode(filename));
  handle<> source(PyObject_CallMethod(file.get(), "read", nullptr));
  handle<>(PyObject_CallMethod(file.get(), "close", nullptr));

  char *buf;
  Py_ssize_t len;
  if (PyBytes_AsStringAndSize(source.get(), &buf, &len) < 0)
    throw_error_already_set();
  // Py_CompileString would silently truncate at an embedded null byte.
  if (static_cast<Py_ssize_t>(strlen(buf)) != len)
  {
    PyErr_SetString(PyExc_SyntaxError,
                    "source code cannot contain null bytes");
    throw_error_already_set();
  }

  // Compile with the real filename so tracebacks and linecache refer to it.
  handle<> code(Py_CompileString(buf, filename, Py_file_input));

  // Like PyRun_File, insert __builtins__ into global if it is absent.
  if (!PyDict_GetItemString(global.ptr(), "__builtins__") &&
      PyDict_SetItemString(global.ptr(), "__builtins__",
                           PyEval_GetBuiltins()) < 0)
    throw_error_already_set();

  PyObject* result = PyEval_EvalCode(code.get(), global.ptr(), local.ptr());
  if (!result) throw_error_already_set();
  return object(detail::new_reference(result));
}

}  // namespace PXR_BOOST_NAMESPACE::python
}  // namespace PXR_BOOST_NAMESPACE
