//
// Copyright 2024 Pixar
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
// Copyright David Abrahams 2001.
// Distributed under the Boost Software License, Version 1.0. (See
// accompanying file LICENSE_1_0.txt or copy at
// http://www.boost.org/LICENSE_1_0.txt)
#ifndef PXR_EXTERNAL_BOOST_PYTHON_OBJECT_FUNCTION_HPP
# define PXR_EXTERNAL_BOOST_PYTHON_OBJECT_FUNCTION_HPP

#include "pxr/pxr.h"
#include "pxr/external/boost/python/common.hpp"

# include "pxr/external/boost/python/detail/prefix.hpp"
# include "pxr/external/boost/python/args_fwd.hpp"
# include "pxr/external/boost/python/handle.hpp"
# include "pxr/external/boost/python/object_core.hpp"
# include "pxr/external/boost/python/object/py_function.hpp"

namespace PXR_BOOST_NAMESPACE { namespace python { namespace objects { 

struct function;

// Invokes \p f with \p args and \p kw, translating C++ exceptions to Python
// exceptions.  Returns a new reference, or null with a Python error set.
typedef PyObject* (*function_call_fn)(
    function const* f, PyObject* args, PyObject* kw);

// A hook that, if installed, intercepts every Python call to a function
// object, except those marked with set_bypass_call_hook().  The hook must
// invoke \p call to perform the call and has the same return contract.
typedef PyObject* (*function_call_hook)(
    function const* f, PyObject* args, PyObject* kw, function_call_fn call);

// Install \p hook, replacing any previously installed hook.  Pass null to
// uninstall.  The GIL must be held.
PXR_BOOST_PYTHON_DECL void set_function_call_hook(function_call_hook hook);

struct PXR_BOOST_PYTHON_DECL function : PyObject
{
    function(
        py_function const&
        , python::detail::keyword const* names_and_defaults
        , unsigned num_keywords);
      
    ~function();
    
    PyObject* call(PyObject*, PyObject*) const;

    // Add an attribute to the name_space with the given name. If it is
    // a function object (this class), and an existing function is
    // already there, add it as an overload.
    static void add_to_namespace(
        object const& name_space, char const* name, object const& attribute);

    static void add_to_namespace(
        object const& name_space, char const* name, object const& attribute, char const* doc);

    static object const& add_doc(object const& attribute, char const* doc);

    // If attribute is a function object, set its name, namespace, and module
    // as add_to_namespace() would, but do not add it to name_space.
    static void name_in_namespace(
        object const& name_space, char const* name, object const& attribute);

    object const& doc() const;
    void doc(object const& x);
    
    object const& name() const;

    object const& get_namespace() const { return m_namespace; }
    
    object const& get_module() const { return m_module; }

    // If true, calls to this function do not go through the installed
    // function_call_hook.
    bool bypass_call_hook() const { return m_bypass_call_hook; }
    void set_bypass_call_hook(bool bypass) { m_bypass_call_hook = bypass; }

 private: // helper functions
    object signature(bool show_return_type=false) const;
    object signatures(bool show_return_type=false) const;
    void argument_error(PyObject* args, PyObject* keywords) const;
    void add_overload(handle<function> const&);
    void set_name_in_namespace(object const& name_space, object const& name);
    
 private: // data members
    py_function m_fn;
    handle<function> m_overloads;
    object m_name;
    object m_namespace;
    object m_module;
    object m_doc;
    object m_arg_names;
    unsigned m_nkeyword_values;
    bool m_bypass_call_hook;
    friend class function_doc_signature_generator;
};

//
// implementations
//
inline object const& function::doc() const
{
    return this->m_doc;
}

inline void function::doc(object const& x)
{
    this->m_doc = x;
}

inline object const& function::name() const
{
    return this->m_name;
}
  
}}} // namespace PXR_BOOST_NAMESPACE::python::objects

#endif // PXR_EXTERNAL_BOOST_PYTHON_OBJECT_FUNCTION_HPP
