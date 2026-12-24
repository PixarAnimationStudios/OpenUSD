#!/pxrpythonsubst
#
# Copyright 2026 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

from pxr import Gf, Sdf, Usd, UsdGeom, UsdSkel, Vt
import unittest

# A single-joint skeleton prototype and two animations. "Still" leaves the
# joint at the origin, while "Slide" moves it along +X from 0 at time 0 to
# 100 at time 10. The skeleton extent is therefore the joint position.
_STAGE = '''#usda 1.0
(
    startTimeCode = 0
    endTimeCode = 10
)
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
    int[] protoIndices = [0, 0, 0]
    point3f[] positions = [(0, 0, 0), (0, 10, 0), (0, 0, 20)]
    rel skel:animationSources = [</Still>, </Slide>]
    int[] skel:animationSourceIndices = [0, 1, 0]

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


class TestUsdSkelInstancedExtent(unittest.TestCase):

    def _Stage(self):
        layer = Sdf.Layer.CreateAnonymous('.usda')
        layer.ImportFromString(_STAGE)
        return Usd.Stage.Open(layer)

    def _Extent(self, stage, time=Usd.TimeCode.Default()):
        instancer = UsdGeom.PointInstancer(stage.GetPrimAtPath('/Crowd'))
        extent = instancer.ComputeExtentAtTime(time, time)
        self.assertIsNotNone(extent)
        return extent

    def _AssertExtent(self, extent, expectedMin, expectedMax):
        self.assertEqual(len(extent), 2)
        self.assertTrue(Gf.IsClose(extent[0], Gf.Vec3f(*expectedMin), 1e-4),
                        '%s != %s' % (extent[0], expectedMin))
        self.assertTrue(Gf.IsClose(extent[1], Gf.Vec3f(*expectedMax), 1e-4),
                        '%s != %s' % (extent[1], expectedMax))

    def test_PerInstanceAnimationSources(self):
        """Each instance's extent is posed by its own animation source."""
        stage = self._Stage()

        # Instance 1 is posed by Slide, which is at x=100 at time 10.
        self._AssertExtent(self._Extent(stage, 10.0),
                           (0, 0, 0), (100, 10, 20))
        # At time 0 Slide is at the origin.
        self._AssertExtent(self._Extent(stage, 0.0), (0, 0, 0), (0, 10, 20))

    def test_SkelRootExtentPlugin(self):
        """The SkelRoot extent plugin, with and without a transform."""
        layer = Sdf.Layer.CreateAnonymous('.usda')
        layer.ImportFromString('''#usda 1.0
def SkelRoot "Root"
{
    def Skeleton "Skel"
    {
        uniform token[] joints = ["a"]
        uniform matrix4d[] bindTransforms = [
            ((1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0), (5, 2, 3, 1))]
        uniform matrix4d[] restTransforms = [
            ((1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0), (5, 2, 3, 1))]
    }
}
''')
        stage = Usd.Stage.Open(layer)
        root = UsdGeom.Boundable(stage.GetPrimAtPath('/Root'))

        # No transform: the joint position, not a degenerate extent at the
        # origin.
        extent = UsdGeom.Boundable.ComputeExtentFromPlugins(
            root, Usd.TimeCode.Default())
        self._AssertExtent(extent, (5, 2, 3), (5, 2, 3))

        extent = UsdGeom.Boundable.ComputeExtentFromPlugins(
            root, Usd.TimeCode.Default(),
            Gf.Matrix4d(1).SetTranslate(Gf.Vec3d(10, 0, 0)))
        self._AssertExtent(extent, (15, 2, 3), (15, 2, 3))

    def test_AuthoredPrototypeExtent(self):
        """An authored SkelRoot extent takes precedence over the pose."""
        stage = self._Stage()
        UsdGeom.Boundable(stage.GetPrimAtPath(
            '/Crowd/Prototypes/Agent')).GetExtentAttr().Set(
                Vt.Vec3fArray([(-1, -2, -1), (1, 2, 1)]))

        # The authored extent bounds every instance, whatever its animation.
        self._AssertExtent(self._Extent(stage, 10.0),
                           (-1, -2, -1), (1, 12, 21))

    def test_NoAPIFallsBack(self):
        """Without the API, the prototype is bounded at rest."""
        stage = self._Stage()
        stage.GetPrimAtPath('/Crowd').RemoveAPI(
            UsdSkel.InstancedAnimationSourcesAPI)
        self._AssertExtent(self._Extent(stage, 10.0), (0, 0, 0), (0, 10, 20))

    def test_Offsets(self):
        """Offsets shift the time at which an animation is sampled."""
        stage = self._Stage()
        api = UsdSkel.InstancedAnimationSourcesAPI(
            stage.GetPrimAtPath('/Crowd'))
        api.CreateOffsetsAttr().Set(Vt.DurationArray([0, 4, 0]))

        # Instance 1 samples Slide at 10 - 4 = 6, where x = 60.
        self._AssertExtent(self._Extent(stage, 10.0), (0, 0, 0), (60, 10, 20))

    def test_OutOfRangeIndexIsRest(self):
        """An index with no source poses the instance at rest."""
        stage = self._Stage()
        api = UsdSkel.InstancedAnimationSourcesAPI(
            stage.GetPrimAtPath('/Crowd'))
        api.GetSourceIndicesAttr().Set(Vt.IntArray([0, 5, -1]))
        self._AssertExtent(self._Extent(stage, 10.0), (0, 0, 0), (0, 10, 20))

    def test_MaskedInstance(self):
        """Masked instances do not contribute to the extent."""
        stage = self._Stage()
        instancer = UsdGeom.PointInstancer(stage.GetPrimAtPath('/Crowd'))
        # Hide instance 1, the one that is posed by Slide.
        instancer.GetInvisibleIdsAttr().Set(Vt.Int64Array([1]), 0.0)
        self._AssertExtent(self._Extent(stage, 10.0), (0, 0, 0), (0, 0, 20))

    def test_SizeMismatchFallsBack(self):
        """Mismatched indices are ignored (with a warning)."""
        stage = self._Stage()
        api = UsdSkel.InstancedAnimationSourcesAPI(
            stage.GetPrimAtPath('/Crowd'))
        api.GetSourceIndicesAttr().Set(Vt.IntArray([0, 1]))
        self._AssertExtent(self._Extent(stage, 10.0), (0, 0, 0), (0, 10, 20))


if __name__ == '__main__':
    unittest.main()
