//
// Copyright 2017 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef TESTEXECUSDSCHEMAS_API_H
#define TESTEXECUSDSCHEMAS_API_H

#include "pxr/base/arch/export.h"

#if defined(PXR_STATIC)
#   define TESTEXECUSDSCHEMAS_API
#   define TESTEXECUSDSCHEMAS_API_TEMPLATE_CLASS(...)
#   define TESTEXECUSDSCHEMAS_API_TEMPLATE_STRUCT(...)
#   define TESTEXECUSDSCHEMAS_LOCAL
#else
#   if defined(TESTEXECUSDSCHEMAS_EXPORTS)
#       define TESTEXECUSDSCHEMAS_API ARCH_EXPORT
#       define TESTEXECUSDSCHEMAS_API_TEMPLATE_CLASS(...) ARCH_EXPORT_TEMPLATE(class, __VA_ARGS__)
#       define TESTEXECUSDSCHEMAS_API_TEMPLATE_STRUCT(...) ARCH_EXPORT_TEMPLATE(struct, __VA_ARGS__)
#   else
#       define TESTEXECUSDSCHEMAS_API ARCH_IMPORT
#       define TESTEXECUSDSCHEMAS_API_TEMPLATE_CLASS(...) ARCH_IMPORT_TEMPLATE(class, __VA_ARGS__)
#       define TESTEXECUSDSCHEMAS_API_TEMPLATE_STRUCT(...) ARCH_IMPORT_TEMPLATE(struct, __VA_ARGS__)
#   endif
#   define TESTEXECUSDSCHEMAS_LOCAL ARCH_HIDDEN
#endif

#endif
