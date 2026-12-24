#
# Copyright 2016 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.
#

# NOTE:
# Values must not have a leading zero for non-zero single digits to avoid
# misinterpretation as octal values.
set(PXR_VERSION_YEAR "27")
set(PXR_VERSION_MONTH "2")
set(PXR_VERSION_PATCH "0")

math(EXPR PXR_VERSION "${PXR_VERSION_YEAR} * 100 + ${PXR_VERSION_MONTH}")
math(EXPR PXR_VERSION_FULL "${PXR_VERSION} * 1000 + ${PXR_VERSION_PATCH}")

# Deprecated version variables.
set(PXR_MAJOR_VERSION "0")
set(PXR_MINOR_VERSION "${PXR_VERSION_YEAR}")
set(PXR_PATCH_VERSION "${PXR_VERSION_MONTH}")
