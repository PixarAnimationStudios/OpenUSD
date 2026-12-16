//
// Copyright 2017 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef USDVOL_API_H
#define USDVOL_API_H

#include "pxr/base/arch/export.h"

#if defined(PXR_STATIC)
#   define USDVOL_API
#   define USDVOL_API_TYPE
#   define USDVOL_API_TEMPLATE_CLASS(...)
#   define USDVOL_API_TEMPLATE_STRUCT(...)
#   define USDVOL_LOCAL
#else
#   if defined(USDVOL_EXPORTS)
#       define USDVOL_API ARCH_EXPORT
#       define USDVOL_API_TYPE ARCH_EXPORT_TYPE
#       define USDVOL_API_TEMPLATE_CLASS(...) ARCH_EXPORT_TEMPLATE(class, __VA_ARGS__)
#       define USDVOL_API_TEMPLATE_STRUCT(...) ARCH_EXPORT_TEMPLATE(struct, __VA_ARGS__)
#   else
#       define USDVOL_API ARCH_IMPORT
#       define USDVOL_API_TYPE
#       define USDVOL_API_TEMPLATE_CLASS(...) ARCH_IMPORT_TEMPLATE(class, __VA_ARGS__)
#       define USDVOL_API_TEMPLATE_STRUCT(...) ARCH_IMPORT_TEMPLATE(struct, __VA_ARGS__)
#   endif
#   define USDVOL_LOCAL ARCH_HIDDEN
#endif

#endif
