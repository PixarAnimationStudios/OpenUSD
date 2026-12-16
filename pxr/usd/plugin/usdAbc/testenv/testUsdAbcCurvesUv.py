#!/pxrpythonsubst
#
# Copyright 2026 Apple
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

import unittest

from pxr import Gf, Sdf, Usd, UsdAbc, UsdGeom

# curvesUv.abc contains two linear, non-periodic ICurves objects, each with
# two curves of three vertices. Both author texture coordinates in the
# Alembic curves schema ("uv" geom param) with vertex scope:
#   /curvesUv        - non-indexed, 6 values
#   /curvesIndexedUv - indexed, 3 values and 6 indices
class TestUsdAbcCurvesUv(unittest.TestCase):
    def _GetStPrimvar(self, stage, path):
        curves = UsdGeom.BasisCurves.Get(stage, path)
        self.assertTrue(curves)
        st = UsdGeom.PrimvarsAPI(curves).GetPrimvar('st')
        self.assertTrue(st, 'primvars:st missing on <%s>' % path)
        self.assertEqual(st.GetTypeName(), Sdf.ValueTypeNames.TexCoord2fArray)
        self.assertEqual(st.GetInterpolation(), UsdGeom.Tokens.vertex)
        return st

    def test_NonIndexed(self):
        stage = Usd.Stage.Open('curvesUv.abc')
        self.assertTrue(stage)
        st = self._GetStPrimvar(stage, '/curvesUv')
        self.assertFalse(st.IsIndexed())
        self.assertEqual(list(st.Get(0)),
                         [Gf.Vec2f(0, 0), Gf.Vec2f(0, 0.5), Gf.Vec2f(0, 1),
                          Gf.Vec2f(1, 0), Gf.Vec2f(1, 0.5), Gf.Vec2f(1, 1)])

    def test_Indexed(self):
        stage = Usd.Stage.Open('curvesUv.abc')
        self.assertTrue(stage)
        st = self._GetStPrimvar(stage, '/curvesIndexedUv')
        self.assertTrue(st.IsIndexed())
        self.assertEqual(list(st.Get(0)),
                         [Gf.Vec2f(0, 0), Gf.Vec2f(0, 0.5), Gf.Vec2f(0, 1)])
        self.assertEqual(list(st.GetIndices(0)), [0, 1, 2, 0, 1, 2])
        self.assertEqual(len(st.ComputeFlattened(0)), 6)

if __name__ == '__main__':
    unittest.main()
