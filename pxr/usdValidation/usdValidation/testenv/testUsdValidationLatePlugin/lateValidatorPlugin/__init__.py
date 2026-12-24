#
# Copyright 2026 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.
#

"""Python validator plugin whose plugInfo is registered after the
ValidationRegistry has been initialized. Registers its validator when imported
by Plug."""

from pxr import UsdValidation

UsdValidation.ValidationRegistry().RegisterPluginStageValidator(
    "lateValidatorPlugin:LateStageValidator", lambda stage, timeRange: [])
