//
// Copyright 2026 Pixar
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/external/boost/python/module.hpp"
#include "pxr/external/boost/python/def.hpp"
#include "pxr/external/boost/python/class.hpp"
#include "pxr/external/boost/python/iterator.hpp"
#include "pxr/external/boost/python/list.hpp"
#include "pxr/external/boost/python/scope.hpp"
#include "pxr/external/boost/python/object/function.hpp"

#include <string>
#include <vector>

using namespace PXR_BOOST_NAMESPACE::python;

namespace {

// Names of the functions the hook has seen, as "module.namespace.name",
// skipping parts that are not set.  Not a python list, since it must not
// outlive the interpreter.
std::vector<std::string> g_calls;
bool g_fail_after_call = false;

void append_name(std::string* s, object const& o)
{
    if (PyUnicode_Check(o.ptr())) {
        if (!s->empty())
            s->push_back('.');
        s->append(PyUnicode_AsUTF8(o.ptr()));
    }
}

PyObject* hook(objects::function const* f, PyObject* args, PyObject* kw,
               objects::function_call_fn call)
{
    std::string name;
    append_name(&name, f->get_module());
    append_name(&name, f->get_namespace());
    append_name(&name, f->name());
    g_calls.push_back(name);

    PyObject* ret = call(f, args, kw);
    if (ret && g_fail_after_call) {
        Py_DECREF(ret);
        PyErr_SetString(PyExc_RuntimeError, "failed by hook");
        return 0;
    }
    return ret;
}

void install() { objects::set_function_call_hook(hook); }
void uninstall() { objects::set_function_call_hook(0); }
void set_fail_after_call(bool fail) { g_fail_after_call = fail; }

// Return and clear the calls recorded so far.
list calls()
{
    list ret;
    for (std::string const& name : g_calls)
        ret.append(name);
    g_calls.clear();
    return ret;
}

int add(int a, int b) { return a + b; }
int bypassed() { return 1; }

struct X
{
    X() : value(0), items{1, 2} {}
    int get() const { return value; }
    int get_value() const { return value; }
    void set_value(int v) { value = v; }
    std::vector<int>::iterator begin() { return items.begin(); }
    std::vector<int>::iterator end() { return items.end(); }

    static int get_count() { return count; }
    static void set_count(int c) { count = c; }

    int value;
    std::vector<int> items;
    static int count;
};

int X::count = 0;

void bypass(char const* name)
{
    static_cast<objects::function*>(object(scope().attr(name)).ptr())
        ->set_bypass_call_hook(true);
}

}

PXR_BOOST_PYTHON_MODULE(function_call_hook_ext)
{
    def("install", install);
    def("uninstall", uninstall);
    def("set_fail_after_call", set_fail_after_call);
    def("calls", calls);
    def("add", add);
    def("bypassed", bypassed);

    // The control functions bypass the hook so they don't record themselves.
    bypass("install");
    bypass("uninstall");
    bypass("set_fail_after_call");
    bypass("calls");
    bypass("bypassed");

    class_<X>("X")
        .def("get", &X::get)
        .add_property("value", &X::get_value, &X::set_value)
        .add_static_property("count", &X::get_count, &X::set_count)
        .def("__iter__", range(&X::begin, &X::end))
        ;
}
