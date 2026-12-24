#!/pxrpythonsubst
#
# Copyright 2026 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

from pxr import Gf, Sdf, Usd, UsdGeom, UsdSkel, Vt
import unittest


class TestUsdSkelInstancedAnimationSourcesAPI(unittest.TestCase):

    def test_CanApply(self):
        """The API can only be applied to PointInstancer prims."""

        stage = Usd.Stage.CreateInMemory()
        instancer = UsdGeom.PointInstancer.Define(stage, '/Instancer')
        xform = UsdGeom.Xform.Define(stage, '/Xform')
        mesh = UsdGeom.Mesh.Define(stage, '/Mesh')
        skelRoot = UsdSkel.Root.Define(stage, '/SkelRoot')

        self.assertTrue(UsdSkel.InstancedAnimationSourcesAPI.CanApply(
            instancer.GetPrim()))

        for prim in [xform.GetPrim(), mesh.GetPrim(), skelRoot.GetPrim()]:
            result = UsdSkel.InstancedAnimationSourcesAPI.CanApply(prim)
            self.assertFalse(result)
            self.assertEqual(result.whyNot, 
                "API schema 'SkelInstancedAnimationSourcesAPI' can only be "
                "applied to prims that are of following type, or have " 
                "following API schema applied: PointInstancer.")

    def test_ApplyAndGet(self):
        """Tests Apply, Get, HasAPI and RemoveAPI."""

        stage = Usd.Stage.CreateInMemory()
        prim = UsdGeom.PointInstancer.Define(stage, '/Instancer').GetPrim()

        self.assertFalse(prim.HasAPI(UsdSkel.InstancedAnimationSourcesAPI))
        self.assertFalse(UsdSkel.InstancedAnimationSourcesAPI.Get(
            stage, '/Instancer'))

        api = UsdSkel.InstancedAnimationSourcesAPI.Apply(prim)
        self.assertTrue(api)
        self.assertEqual(api.GetPrim(), prim)
        self.assertTrue(prim.HasAPI(UsdSkel.InstancedAnimationSourcesAPI))
        self.assertIn('SkelInstancedAnimationSourcesAPI',
                      prim.GetAppliedSchemas())
        self.assertTrue(UsdSkel.InstancedAnimationSourcesAPI.Get(
            stage, '/Instancer'))

        # Constructing from a prim does not apply the API, and the schema
        # object is invalid until it is applied.
        other = UsdGeom.PointInstancer.Define(stage, '/Other').GetPrim()
        self.assertFalse(UsdSkel.InstancedAnimationSourcesAPI(other))
        self.assertFalse(other.HasAPI(UsdSkel.InstancedAnimationSourcesAPI))

        prim.RemoveAPI(UsdSkel.InstancedAnimationSourcesAPI)
        self.assertFalse(prim.HasAPI(UsdSkel.InstancedAnimationSourcesAPI))

    def test_SchemaProperties(self):
        """Tests the schema property names, tokens and types."""

        self.assertEqual(UsdSkel.Tokens.skelAnimationSources,
                         'skel:animationSources')
        self.assertEqual(UsdSkel.Tokens.skelAnimationSourceIndices,
                         'skel:animationSourceIndices')
        self.assertEqual(UsdSkel.Tokens.skelAnimationOffsets,
                         'skel:animationOffsets')
        self.assertEqual(UsdSkel.Tokens.SkelInstancedAnimationSourcesAPI,
                         'SkelInstancedAnimationSourcesAPI')

        # The relationship is not an attribute, so only the indices and
        # offsets are reported.
        self.assertEqual(
            set(UsdSkel.InstancedAnimationSourcesAPI.GetSchemaAttributeNames(
                includeInherited=False)),
            {'skel:animationSourceIndices', 'skel:animationOffsets'})

        stage = Usd.Stage.CreateInMemory()
        prim = UsdGeom.PointInstancer.Define(stage, '/Instancer').GetPrim()
        api = UsdSkel.InstancedAnimationSourcesAPI.Apply(prim)

        # Applying the API defines the properties without authoring them.
        indicesAttr = api.GetSourceIndicesAttr()
        offsetsAttr = api.GetOffsetsAttr()
        sourcesRel = api.GetSourcesRel()
        self.assertTrue(indicesAttr)
        self.assertTrue(offsetsAttr)
        self.assertTrue(sourcesRel)
        self.assertFalse(indicesAttr.HasAuthoredValue())
        self.assertFalse(offsetsAttr.HasAuthoredValue())
        self.assertFalse(sourcesRel.HasAuthoredTargets())

        self.assertEqual(indicesAttr.GetName(), 'skel:animationSourceIndices')
        self.assertEqual(indicesAttr.GetTypeName(), Sdf.ValueTypeNames.IntArray)
        self.assertEqual(offsetsAttr.GetName(), 'skel:animationOffsets')
        self.assertEqual(offsetsAttr.GetTypeName(),
                         Sdf.ValueTypeNames.DurationArray)
        self.assertEqual(sourcesRel.GetName(), 'skel:animationSources')

    def test_Authoring(self):
        """Tests authoring and reading back sources, indices and offsets."""

        stage = Usd.Stage.CreateInMemory()
        UsdSkel.Animation.Define(stage, '/Anim/Walk')
        UsdSkel.Animation.Define(stage, '/Anim/Run')
        prim = UsdGeom.PointInstancer.Define(stage, '/Instancer').GetPrim()
        api = UsdSkel.InstancedAnimationSourcesAPI.Apply(prim)

        sources = [Sdf.Path('/Anim/Walk'), Sdf.Path('/Anim/Run')]
        sourcesRel = api.CreateSourcesRel()
        self.assertTrue(sourcesRel.SetTargets(sources))
        self.assertEqual(sourcesRel.GetTargets(), sources)

        indicesAttr = api.CreateSourceIndicesAttr(Vt.IntArray([0, 1, 0]))
        self.assertEqual(indicesAttr.Get(), Vt.IntArray([0, 1, 0]))

        offsetsAttr = api.CreateOffsetsAttr(
            Vt.DurationArray([0.0, 5.0, 10.0]))
        self.assertEqual(offsetsAttr.Get(), Vt.DurationArray([0.0, 5.0, 10.0]))
        self.assertEqual(offsetsAttr.Get()[1], Gf.Duration(5.0))

        # Create* on an existing attribute replaces the default value.
        api.CreateSourceIndicesAttr(Vt.IntArray([1, 1, 1]))
        self.assertEqual(indicesAttr.Get(), Vt.IntArray([1, 1, 1]))

        # Indices are documented as animatable.
        indicesAttr.Set(Vt.IntArray([0, 0, 1]), 10.0)
        indicesAttr.Set(Vt.IntArray([1, 0, 0]), 20.0)
        self.assertEqual(indicesAttr.Get(10.0), Vt.IntArray([0, 0, 1]))
        self.assertEqual(indicesAttr.Get(20.0), Vt.IntArray([1, 0, 0]))
        self.assertTrue(indicesAttr.ValueMightBeTimeVarying())

    def test_FromUsda(self):
        """Tests reading the API from usda text, like the CL example."""

        layer = Sdf.Layer.CreateAnonymous('.usda')
        layer.ImportFromString('''#usda 1.0
def SkelAnimation "Walk" {}
def SkelAnimation "KA" {}
def PointInstancer "Crowd" (
    prepend apiSchemas = ["SkelInstancedAnimationSourcesAPI"]
)
{
    rel skel:animationSources = [</Walk>, </KA>]
    int[] skel:animationSourceIndices = [0, 0, 1]
    duration[] skel:animationOffsets = [0, 5, 0]
}
''')
        stage = Usd.Stage.Open(layer)
        prim = stage.GetPrimAtPath('/Crowd')
        self.assertTrue(prim.HasAPI(UsdSkel.InstancedAnimationSourcesAPI))

        api = UsdSkel.InstancedAnimationSourcesAPI(prim)
        self.assertEqual(api.GetSourcesRel().GetTargets(),
                         [Sdf.Path('/Walk'), Sdf.Path('/KA')])
        self.assertEqual(api.GetSourceIndicesAttr().Get(),
                         Vt.IntArray([0, 0, 1]))
        self.assertEqual(api.GetOffsetsAttr().Get(),
                         Vt.DurationArray([0.0, 5.0, 0.0]))

    def _MakeRetimedStage(self, arcType, scale, offset):
        """Returns a stage whose /Crowd gets the API values through a
        sublayer or reference with the given layer offset."""

        inner = Sdf.Layer.CreateAnonymous('inner.usda')
        inner.ImportFromString('''#usda 1.0
(
    defaultPrim = "Crowd"
)
def PointInstancer "Crowd" (
    prepend apiSchemas = ["SkelInstancedAnimationSourcesAPI"]
)
{
    int[] skel:animationSourceIndices.timeSamples = {
        0: [0, 1],
        10: [1, 0],
    }
    duration[] skel:animationOffsets = [2, 6]
    duration[] skel:animationOffsets.timeSamples = {
        0: [1, 3],
        10: [4, 8],
    }
}
''')
        layerOffset = Sdf.LayerOffset(offset=offset, scale=scale)
        root = Sdf.Layer.CreateAnonymous('root.usda')
        if arcType == 'sublayer':
            root.subLayerPaths.append(inner.identifier)
            root.subLayerOffsets[0] = layerOffset
        else:
            stage = Usd.Stage.Open(root)
            stage.DefinePrim('/Crowd').GetReferences().AddReference(
                inner.identifier, layerOffset)
        return Usd.Stage.Open(root)

    def test_OffsetsUnderLayerOffset(self):
        """Offsets are durations: a layer offset's scale applies to them but
        its offset does not. Sample times are retimed as usual."""

        for arcType in ['sublayer', 'reference']:
            with self.subTest(arcType=arcType):
                stage = self._MakeRetimedStage(arcType, scale=2.0,
                                               offset=100.0)
                api = UsdSkel.InstancedAnimationSourcesAPI(
                    stage.GetPrimAtPath('/Crowd'))
                self.assertTrue(api.GetPrim().HasAPI(
                    UsdSkel.InstancedAnimationSourcesAPI))
                offsetsAttr = api.GetOffsetsAttr()
                indicesAttr = api.GetSourceIndicesAttr()

                # Default value: scaled, not shifted.
                self.assertEqual(offsetsAttr.Get(Usd.TimeCode.Default()),
                                 Vt.DurationArray([4.0, 12.0]))

                # Sample times map through the full layer offset
                # (t * 2 + 100), values are only scaled.
                self.assertEqual(offsetsAttr.GetTimeSamples(),
                                 [100.0, 120.0])
                self.assertEqual(offsetsAttr.Get(100.0),
                                 Vt.DurationArray([2.0, 6.0]))
                self.assertEqual(offsetsAttr.Get(120.0),
                                 Vt.DurationArray([8.0, 16.0]))

                # Indices are ints: only their sample times are retimed.
                self.assertEqual(indicesAttr.GetTimeSamples(),
                                 [100.0, 120.0])
                self.assertEqual(indicesAttr.Get(100.0), Vt.IntArray([0, 1]))
                self.assertEqual(indicesAttr.Get(120.0), Vt.IntArray([1, 0]))


if __name__ == "__main__":
    unittest.main()
