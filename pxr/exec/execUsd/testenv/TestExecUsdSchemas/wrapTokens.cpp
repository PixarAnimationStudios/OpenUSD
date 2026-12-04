//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
// GENERATED FILE.  DO NOT EDIT.
#include "pxr/external/boost/python/class.hpp"
#include "pxr/exec/execUsd/testenv/TestExecUsdSchemas/tokens.h"

PXR_NAMESPACE_USING_DIRECTIVE

#define _ADD_TOKEN(cls, name) \
    cls.add_static_property(#name, +[]() { return TestExecUsdSchemasTokens->name.GetString(); });

void wrapTestExecUsdSchemasTokens()
{
    pxr_boost::python::class_<TestExecUsdSchemasTokensType, pxr_boost::python::noncopyable>
        cls("Tokens", pxr_boost::python::no_init);
    _ADD_TOKEN(cls, TestAdHocAPI);
    _ADD_TOKEN(cls, TestAdHocTyped);
}
