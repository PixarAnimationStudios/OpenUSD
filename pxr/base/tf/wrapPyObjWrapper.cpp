//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"

#include "pxr/base/tf/pyObjWrapper.h"
#include "pxr/base/tf/pyLock.h"

#include "pxr/external/boost/python.hpp"

#include <optional>
#include <utility>

PXR_NAMESPACE_USING_DIRECTIVE

using namespace pxr_boost::python;

namespace {

struct Tf_PyObjWrapperFromPython {
    Tf_PyObjWrapperFromPython() {
        converter::registry::
            push_back(&_convertible, &_construct,
                      pxr_boost::python::type_id<TfPyObjWrapper>());
    }

private:

    static void*
    _convertible(PyObject *o) {
        // Can always put a python object in a TfPyObjWrapper.
        return o;
    }

    static void
    _construct(PyObject *obj_ptr,
               converter::rvalue_from_python_stage1_data *data) {
        void *storage =
            ((converter::rvalue_from_python_storage<TfPyObjWrapper>*)data)
            ->storage.bytes;
        // Make a TfPyObjWrapper holding the Python object.
        new (storage) TfPyObjWrapper(object(borrowed(obj_ptr)));
        data->convertible = storage;
    }
};

struct Tf_PyObjWrapperToPython {
    static PyObject *
    convert(TfPyObjWrapper const &val) {
        return incref(val.Get().ptr());
    }
};

static TfPyObjWrapper
_RoundTripWrapperTest(TfPyObjWrapper const &wrapper)
{
    return wrapper;
}

static TfPyObjWrapper
_RoundTripWrapperCallTest(TfPyObjWrapper const &wrapper)
{
    return wrapper();
}

static TfPyObjWrapper
_RoundTripWrapperIndexTest(TfPyObjWrapper const &wrapper, int index)
{
    return pxr_boost::python::object(wrapper[index]);
}

// Exercise the operations that TfPyObjWrapper supports without the GIL held.
// Return a list of descriptions of failed checks.
static list
_TestPyObjWrapper()
{
    list failures;
    auto check = [&failures](bool ok, const char *what) {
        if (!ok) {
            failures.append(what);
        }
    };

    object obj((handle<>(PyList_New(0))));
    PyObject * const raw = obj.ptr();
    const Py_ssize_t baseRefs = Py_REFCNT(raw);

    std::optional<TfPyObjWrapper> wrapped(std::in_place, obj);
    check(Py_REFCNT(raw) == baseRefs + 1,
          "constructing a wrapper did not add one reference");

    bool defaultIsNone, defaultGetIsNone, copyIsSame, copiesAreEqual,
        copiesHashEqual, copiesRefShared, movedFromCtorIsNone,
        movedToCtorIsSame, movedFromAssignIsNone, movedToAssignIsSame,
        movedFromEqualsNone, releasedByMovedTo;
    {
        TF_PY_ALLOW_THREADS_IN_SCOPE();

        // These are destroyed before the GIL is reacquired.
        TfPyObjWrapper none;
        defaultIsNone = none.ptr() == Py_None;
        defaultGetIsNone = none.Get().ptr() == Py_None;

        TfPyObjWrapper copy(*wrapped);
        copyIsSame = copy.ptr() == raw;

        // Copies share the underlying object, so comparison does not need
        // the GIL.
        copiesAreEqual = copy == *wrapped && !(copy != *wrapped);
        copiesHashEqual = hash_value(copy) == hash_value(*wrapped);

        // Copies share a single Python reference.
        copiesRefShared = Py_REFCNT(raw) == baseRefs + 1;

        // Leave copy as the only owner.
        wrapped.reset();

        TfPyObjWrapper movedToCtor(std::move(copy));
        movedFromCtorIsNone = copy.ptr() == Py_None;
        movedToCtorIsSame = movedToCtor.ptr() == raw;
        {
            TfPyObjWrapper movedToAssign;
            movedToAssign = std::move(movedToCtor);
            movedFromAssignIsNone = movedToCtor.ptr() == Py_None;
            movedToAssignIsSame = movedToAssign.ptr() == raw;
            movedFromEqualsNone = movedToCtor == none && copy == none;
        }
        // The moved-from wrappers are still alive but hold no reference.
        releasedByMovedTo = Py_REFCNT(raw) == baseRefs;
    }

    check(defaultIsNone, "default-constructed ptr() is not None");
    check(defaultGetIsNone, "default-constructed Get() is not None");
    check(copyIsSame, "copy does not refer to the original object");
    check(copiesAreEqual, "copies do not compare equal");
    check(copiesHashEqual, "copies do not hash equal");
    check(copiesRefShared, "copies do not share a single reference");
    check(movedFromCtorIsNone, "move construction source is not None");
    check(movedToCtorIsSame,
          "move construction target does not refer to the original object");
    check(movedFromAssignIsNone, "move assignment source is not None");
    check(movedToAssignIsSame,
          "move assignment target does not refer to the original object");
    check(movedFromEqualsNone,
          "moved-from wrappers do not equal a default-constructed wrapper");
    check(releasedByMovedTo, "destroying the move target without the GIL "
          "did not release the reference");

    // A wrapper explicitly holding None equals a default-constructed one.
    check(TfPyObjWrapper(object()) == TfPyObjWrapper(),
          "explicit None does not equal a default-constructed wrapper");

    return failures;
}

} // anonymous namespace

void wrapPyObjWrapper()
{
    to_python_converter<TfPyObjWrapper, Tf_PyObjWrapperToPython>();
    Tf_PyObjWrapperFromPython();

    def("_RoundTripWrapperTest", _RoundTripWrapperTest);
    def("_RoundTripWrapperCallTest", _RoundTripWrapperCallTest);
    def("_RoundTripWrapperIndexTest", _RoundTripWrapperIndexTest);
    def("_TestPyObjWrapper", _TestPyObjWrapper);
}
