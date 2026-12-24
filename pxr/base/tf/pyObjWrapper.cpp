//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"

#include "pxr/base/tf/pyObjWrapper.h"

#ifdef PXR_PYTHON_SUPPORT_ENABLED
#include "pxr/base/tf/pyLock.h"
#include "pxr/base/tf/type.h"

#include "pxr/external/boost/python/object.hpp"

PXR_NAMESPACE_OPEN_SCOPE

TF_REGISTRY_FUNCTION(TfType)
{
    TfType::Define<TfPyObjWrapper>();
}

namespace {

// A custom deleter for shared_ptr<pxr_boost::python::object> that takes the
// python lock before deleting the python object.  This is necessary since it's
// invalid to decrement the python refcount without holding the lock.
struct _DeleteObjectWithLock {
    void operator()(pxr_boost::python::object *obj) const {
        PXR_NS::TfPyLock lock;
        delete obj;
    }
};

// Return a None object for TfPyObjWrappers with a null _objectPtr.  It takes
// ownership of a reference to None that is never released, since the object is
// never destroyed.  So creating it touches no reference counts and does not
// need the GIL.
pxr_boost::python::object const &
_GetNone()
{
    static pxr_boost::python::object const *none =
        new pxr_boost::python::object(
            pxr_boost::python::detail::new_reference(Py_None));
    return *none;
}
}

TfPyObjWrapper::TfPyObjWrapper() = default;

TfPyObjWrapper::TfPyObjWrapper(pxr_boost::python::object obj)
    : _objectPtr(new object(obj), _DeleteObjectWithLock())
{
}

pxr_boost::python::object const &
TfPyObjWrapper::Get() const
{
    return _objectPtr ? *_objectPtr : _GetNone();
}

PyObject *
TfPyObjWrapper::ptr() const
{
    return _objectPtr ? _objectPtr->ptr() : Py_None;
}

bool
TfPyObjWrapper::operator==(TfPyObjWrapper const &other) const
{
    // If they refer to the exact same object instance, we know they're equal.
    if (ptr() == other.ptr())
        return true;

    // Otherwise lock and let python determine equality.
    TfPyLock lock;
    return Get() == other.Get();
}

bool
TfPyObjWrapper::operator!=(TfPyObjWrapper const &other) const
{
    return !(*this == other);
}

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_PYTHON_SUPPORT_ENABLED
