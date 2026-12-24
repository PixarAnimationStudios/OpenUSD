#!/pxrpythonsubst
#
# Copyright 2026 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

import os
import sys
import unittest

from pxr import Plug, Tf, UsdValidation

# The test runs in its TESTENV directory, which holds the plugin packages.
# Plug loads a python plugin with "import <pluginName>", so the directory must
# be on sys.path.
sys.path.insert(0, os.getcwd())

def _RegisterPlugin(pluginName):
    Plug.Registry().RegisterPlugins(os.path.abspath(pluginName))

class _MetadataNoticeListener:
    """Records the validator names of DidRegisterPluginValidatorMetadata notices
    sent while active."""
    def __enter__(self):
        self.notices = []
        self._key = Tf.Notice.RegisterGlobally(
            UsdValidation.Notice.DidRegisterPluginValidatorMetadata,
            lambda notice, sender: self.notices.append(
                list(notice.GetValidatorNames())))
        return self

    def __exit__(self, *args):
        self._key.Revoke()

class TestUsdValidationLatePlugin(unittest.TestCase):

    def test_LatePlugin(self):
        """Validator metadata from a plugin registered after the registry is
        initialized is added and notified without loading the plugin, and
        GetOrLoadValidatorByName then loads it."""
        pluginName = "lateValidatorPlugin"
        validatorName = pluginName + ":LateStageValidator"
        registry = UsdValidation.ValidationRegistry()
        self.assertIsNone(registry.GetValidatorMetadata(validatorName))

        with _MetadataNoticeListener() as listener:
            _RegisterPlugin(pluginName)
        self.assertIsNotNone(registry.GetValidatorMetadata(validatorName))
        self.assertEqual(listener.notices, [[validatorName]])

        plugin = Plug.Registry().GetPluginWithName(pluginName)
        self.assertFalse(plugin.isLoaded)
        self.assertIsNotNone(registry.GetOrLoadValidatorByName(validatorName))

    def test_NameCollision(self):
        """A plugInfo validator whose name was already registered dynamically
        is dropped with a coding error; the plugin's other validators are
        added."""
        pluginName = "lateCollidePlugin"
        collideName = pluginName + ":CollideValidator"
        otherName = pluginName + ":OtherValidator"
        registry = UsdValidation.ValidationRegistry()

        dynamicDoc = "Dynamically registered before the plugin."
        registry.RegisterStageValidator(
            UsdValidation.ValidatorMetadata(name=collideName, doc=dynamicDoc),
            lambda stage, timeRange: [])

        with _MetadataNoticeListener() as listener:
            with self.assertRaises(Tf.ErrorException):
                _RegisterPlugin(pluginName)
        self.assertEqual(listener.notices, [[otherName]])

        self.assertEqual(registry.GetValidatorMetadata(collideName).doc,
                         dynamicDoc)
        self.assertEqual(
            [m.name for m in
             registry.GetValidatorMetadataForPlugin(pluginName)],
            [otherName])


if __name__ == "__main__":
    unittest.main()
