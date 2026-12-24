#!/pxrpythonsubst
#
# Copyright 2026 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

# This test deliberately does not import UsdSkel. The extent override for
# UsdSkelInstancedAnimationSourcesAPI must be found by loading the usdSkel
# plugin on demand, so that the very first extent computed for an instancer
# already reflects its per-instance animation sources.

from pxr import Gf, Sdf, Usd, UsdGeom
import sys
import unittest

_STAGE = '''#usda 1.0
def SkelAnimation "Still"
{
    uniform token[] joints = ["a"]
    float3[] translations = [(0, 0, 0)]
    quatf[] rotations = [(1, 0, 0, 0)]
    half3[] scales = [(1, 1, 1)]
}
def SkelAnimation "Slide"
{
    uniform token[] joints = ["a"]
    float3[] translations.timeSamples = {
        0: [(0, 0, 0)],
        10: [(100, 0, 0)],
    }
    quatf[] rotations = [(1, 0, 0, 0)]
    half3[] scales = [(1, 1, 1)]
}
def PointInstancer "Crowd" (
    prepend apiSchemas = ["SkelInstancedAnimationSourcesAPI"]
)
{
    rel prototypes = </Crowd/Prototypes/Agent>
    int[] protoIndices = [0, 0]
    point3f[] positions = [(0, 0, 0), (0, 10, 0)]
    rel skel:animationSources = [</Still>, </Slide>]
    int[] skel:animationSourceIndices = [0, 1]

    def Scope "Prototypes"
    {
        def SkelRoot "Agent"
        {
            def Skeleton "Skel"
            {
                uniform token[] joints = ["a"]
                uniform matrix4d[] bindTransforms = [
                    ((1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1))]
                uniform matrix4d[] restTransforms = [
                    ((1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1))]
            }
        }
    }
}
'''


class TestUsdSkelInstancedExtentLazyLoad(unittest.TestCase):

    def test_FirstExtentLoadsProvider(self):
        # Precondition: nothing has loaded usdSkel yet. (Loading its plugin
        # imports the module, so this cannot be asserted afterwards.)
        self.assertNotIn('pxr.UsdSkel', sys.modules)

        layer = Sdf.Layer.CreateAnonymous('.usda')
        layer.ImportFromString(_STAGE)
        stage = Usd.Stage.Open(layer)
        instancer = UsdGeom.PointInstancer(stage.GetPrimAtPath('/Crowd'))

        # Instance 1 is posed by Slide, which is at x=100 at time 10. The
        # fallback (no override) would give a maximum x of 0.
        for _ in range(2):
            extent = instancer.ComputeExtentAtTime(10.0, 10.0)
            self.assertIsNotNone(extent)
            self.assertTrue(Gf.IsClose(extent[0], Gf.Vec3f(0, 0, 0), 1e-4))
            self.assertTrue(Gf.IsClose(extent[1], Gf.Vec3f(100, 10, 0), 1e-4),
                            str(extent[1]))


if __name__ == '__main__':
    unittest.main()
