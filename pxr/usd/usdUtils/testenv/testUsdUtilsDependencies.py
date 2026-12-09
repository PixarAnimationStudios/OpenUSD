#!/pxrpythonsubst
#
# Copyright 2020 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

from pxr import Ar, Tf, UsdUtils, Sdf, Usd, Plug
from pathlib import Path
import os, shutil
import unittest

class TestUsdUtilsDependencies(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Register test file format plugin
        # Test plugins are installed relative to this script
        testRoot = os.path.join(
            os.path.dirname(os.path.abspath(__file__)), "UsdUtilsPlugins")

        pr = Plug.Registry()

        testFileFormatPath = os.path.join(testRoot,
            "lib/TestUsdUtilsLocalizeExternalAssetDependencies*/Resources/")
        pr.RegisterPlugins(testFileFormatPath)

    def test_ComputeAllDependencies(self):
        """Basic test for UsdUtils.ComputeAllDependencies"""

        def _testLayer(rootLayer, processingFunc):
            layers, assets, unresolved = \
                UsdUtils.ComputeAllDependencies(rootLayer, processingFunc)

            self.assertEqual(
               set(layers),
               set([Sdf.Layer.Find(rootLayer)] + 
                   [Sdf.Layer.Find("computeAllDependencies/" + l)
                    for l in ["base_a.usd",
                              "sub_a.usd",
                              "meta_a.usd",
                              "meta_b.usd",
                              "payload_a.usd",
                              "attr_b.usd",
                              "ref_a.usd",
                              "v_meta_a.usd",
                              "v_meta_b.usd",
                              "v_ref_a.usd",
                              "v_attr_b.usd",
                              "clip.1.usd",
                              "clip.010.usd"]]))

            # Canonicalize all paths being compared with os.path.normcase
            # to avoid issues on Windows.
            
            self.assertEqual(
                set([os.path.normcase(f) for f in assets]),
                set([os.path.normcase(
                        os.path.abspath("computeAllDependencies/" + f))
                     for f in ["attr_a.txt", "v_attr_a.txt"]]))

            self.assertEqual(
                set([os.path.normcase(f) for f in unresolved]),
                set([os.path.normcase(
                        os.path.abspath("computeAllDependencies/" + f) )
                     for f in ["base_nonexist.usd",
                               "sub_nonexist.usd",
                               "meta_a_nonexist.usd",
                               "meta_nonexist.usd",
                               "payload_nonexist.usd",
                               "attr_a_nonexist.txt",
                               "attr_nonexist.usd",
                               "ref_nonexist.usd",
                               "v_meta_a_nonexist.usd",
                               "v_meta_nonexist.usd",
                               "v_attr_a_nonexist.txt",
                               "v_attr_nonexist.usd"]]))

        def _test(rootLayer, processingFunc = None):
            _testLayer(rootLayer, processingFunc)

            layer = Sdf.Layer.FindOrOpen(rootLayer)
            layer.SetPermissionToEdit(False)
            _testLayer(rootLayer, processingFunc)

        _test("computeAllDependencies/ascii.usda")
        _test("computeAllDependencies/ascii.usd")
        _test("computeAllDependencies/crate.usdc")
        _test("computeAllDependencies/crate.usd")

        # test identity processing func
        _test("computeAllDependencies/ascii.usda", lambda _, info: info)

    def test_ComputeAllDependenciesInvalidClipTemplate(self):
        """Test that an invalid clip template asset path does not
        cause an exception in UsdUtils.ComputeAllDependencies."""
        stage = Usd.Stage.CreateNew('testInvalidClipTemplate.usda')
        prim = stage.DefinePrim('/clip')
        Usd.ClipsAPI(prim).SetClipTemplateAssetPath('bogus')
        stage.Save()
        UsdUtils.ComputeAllDependencies(stage.GetRootLayer().identifier)

    def test_ComputeAllDependenciesUdims(self):
        """Test for catching UDIMs with UsdUtils.ComputeAllDependencies.
        Not included in the main test to keep it cleaner."""

        rootLayer = "computeAllDependenciesUdims/layer.usda"
        layers, assets, unresolved = \
            UsdUtils.ComputeAllDependencies(rootLayer)

        self.assertEqual(
            set(layers), 
            set([Sdf.Layer.Find(rootLayer)]))

        self.assertEqual(
            set([os.path.normcase(f) for f in assets]),
            set([os.path.normcase(
                    os.path.abspath("computeAllDependenciesUdims/" + f))
                    for f in ["image_a.1001.exr", 
                            "image_b.1002.exr", 
                            "image_c.1003.exr"]]))

        self.assertEqual(
            set([os.path.normcase(f) for f in unresolved]),
            set([os.path.normcase(
                    os.path.abspath("computeAllDependenciesUdims/" + f))
                    for f in ["image_d.<UDIM>.exr",
                            "image_e.<UDIM>.exr"]]))

    def test_ComputeAllDependenciesSdfFormatArgs(self):
        """Test that SDF_FORMAT_ARGS are stripped before resolving assets."""

        rootLayer = "computeAllDependenciesFormatArgs/root.usda"
        layers, assets, unresolved = \
            UsdUtils.ComputeAllDependencies(rootLayer)

        self.assertEqual(set(layers), set([Sdf.Layer.Find(rootLayer)]))

        expectedAsset = os.path.abspath(
            "computeAllDependenciesFormatArgs/material.sbsar")
        self.assertEqual(
            set([os.path.normcase(f) for f in assets]),
            set([os.path.normcase(expectedAsset)]))

        self.assertEqual(unresolved, [])

    def test_ComputeAllDependenciesAnonymousLayer(self):
        """Test for resolving dependencies of anonymous layers"""
        layer = Sdf.Layer.CreateAnonymous(".usda")
        Sdf.Layer.CreateAnonymous(".usda").Export("anon_sublayer.usda")

        layer.subLayerPaths.append("anon_sublayer.usda")
        layer.subLayerPaths.append("unresolved.usda")

        layers, _, unresolved = UsdUtils.ComputeAllDependencies(layer.identifier)
        self.assertEqual(layers, [
            Sdf.Layer.Find(layer.identifier), 
            Sdf.Layer.Find("anon_sublayer.usda")])
        self.assertEqual(unresolved, ["unresolved.usda"])
    
    def test_ComputeAllDependenciesMultipleReferences(self):
        """Tests that identical paths only appear once in result arrays"""

        def TestDirPath(path):
            return os.path.normcase(
                os.path.abspath(os.path.join(testDir, path)))
        
        testDir = "computeAllDependenciesMultipleReferences"
        rootLayer = TestDirPath("root.usda")
        layers, assets, unresolved = \
            UsdUtils.ComputeAllDependencies(rootLayer)
        
        self.assertEqual(len(layers), 3)
        self.assertSetEqual(
            set(layers), 
            {Sdf.Layer.Find(TestDirPath("common.usda")),
             Sdf.Layer.Find(TestDirPath("reference.usda")),
             Sdf.Layer.Find(rootLayer)})

        self.assertEqual(
            [os.path.normcase(f) for f in assets],
            [TestDirPath("asset.txt")])

        self.assertEqual(
            [os.path.normcase(f) for f in unresolved],
            [TestDirPath("missing.usda")])

    def test_ComputeAllDependenciesUserFuncFilterPaths(self):
        """Tests paths that are filtered by the processing func 
        do not appear in results"""

        stagePath = "test_filter.usda"
        assetDirPath = "./asset_dep_dir"
        assetFilePath = "./non_dir_dep.usda"

        if not os.path.exists(assetDirPath): os.mkdir(assetDirPath)
        assetDepLayer = Sdf.Layer.CreateNew(assetFilePath)
        assetDepLayer.Save()

        stage = Usd.Stage.CreateNew(stagePath)
        prim = stage.DefinePrim("/test")
        dirAttr = prim.CreateAttribute("dirAsset", Sdf.ValueTypeNames.Asset)
        dirAttr.Set(assetDirPath)
        nonDirAttr = prim.CreateAttribute("depAsset", Sdf.ValueTypeNames.Asset)
        nonDirAttr.Set(assetFilePath)
        stage.GetRootLayer().Save()

        def FilterDirectories(layer, depInfo):
            if (os.path.isdir(depInfo.assetPath)):
                return UsdUtils.DependencyInfo()
            else:
                return depInfo

        layers, references, unresolved = \
            UsdUtils.ComputeAllDependencies(stagePath, FilterDirectories)
        
        self.assertEqual(layers, [stage.GetRootLayer(), assetDepLayer])
        self.assertEqual(references, [])
        self.assertEqual(unresolved, [])

    def test_ComputeAllDependenciesUserFuncAdditionalPaths(self):
        """Tests additional paths that are specified by the user processing func
        appear in results"""

        stagePath = "test_additional_deps.usda"
        assetPath = "additional_dep.txt"
        assetPathDep = "additional_dep.txt2"
        Path(assetPath).touch()
        Path(assetPathDep).touch()
        stage = Usd.Stage.CreateNew(stagePath)
        prim = stage.DefinePrim("/test")
        attr = prim.CreateAttribute("depAsset", Sdf.ValueTypeNames.Asset)
        attr.Set(assetPath)
        stage.GetRootLayer().Save()

        def AddAdditionalDeps(layer, depInfo):
            return UsdUtils.DependencyInfo(
                depInfo.assetPath, [depInfo.assetPath + "2"])


        layers, references, unresolved = \
            UsdUtils.ComputeAllDependencies(stagePath, AddAdditionalDeps)
        
        self.assertEqual(layers, [stage.GetRootLayer()])
        self.assertEqual([os.path.normcase(f) for f in references], 
                         [os.path.normcase(os.path.abspath(assetPath)), 
                          os.path.normcase(os.path.abspath(assetPathDep))])
        self.assertEqual(unresolved, [])

    def test_ComputeAllDependenciesUserFuncModifyPaths(self):
        """Tests assets paths which are modified by the processing func
        appear correctly in returned vectors"""

        stagePath = "test_modified_deps.usda"
        assetPath = "modified_dep.txt"
        Path(assetPath).touch()
        stage = Usd.Stage.CreateNew(stagePath)
        prim = stage.DefinePrim("/test")
        attr = prim.CreateAttribute("depAsset", Sdf.ValueTypeNames.Asset)
        attr.Set("dep.txt")
        stage.GetRootLayer().Save()

        def ModifyDeps(layer, depInfo):
            return UsdUtils.DependencyInfo("modified_" + depInfo.assetPath)


        layers, references, unresolved = \
            UsdUtils.ComputeAllDependencies(stagePath, ModifyDeps)
        
        self.assertEqual(layers, [stage.GetRootLayer()])
        self.assertEqual([os.path.normcase(f) for f in references],
            [os.path.normcase(os.path.abspath(assetPath))])
        self.assertEqual(unresolved, [])

    def test_ComputeAllDependenciesParseAdditionalLayers(self):
        """Tests that layers that are specified as additional dependencies are
        themselves processed for additional assets"""

        def CreateStageWithDep(stagePath, depPath):
            stage = Usd.Stage.CreateNew(stagePath)
            prim = stage.DefinePrim("/test")
            if depPath is not None:
                attr = prim.CreateAttribute("depAsset", Sdf.ValueTypeNames.Asset)
                attr.Set(depPath)
            stage.GetRootLayer().Save()
            return stage
        
        stagePath = "test_process_deps.usda"
        asset = CreateStageWithDep(stagePath, "dep.usda")
        dep = CreateStageWithDep("dep.usda", None)
        extra = CreateStageWithDep("extra_dep.usda", "file.txt")
        Path("file.txt").touch()

        def AddExtra(layer, depInfo):
            if depInfo.assetPath.startswith("dep"):
                return UsdUtils.DependencyInfo(
                    depInfo.assetPath, ["extra_" + depInfo.assetPath])
            else:
                return depInfo
            
        layers, references, unresolved = \
            UsdUtils.ComputeAllDependencies(stagePath, AddExtra)
        
        self.assertEqual(layers, [asset.GetRootLayer(), dep.GetRootLayer(), 
                                  extra.GetRootLayer()])
        self.assertEqual([os.path.normcase(f) for f in references],
            [os.path.normcase(os.path.abspath("file.txt"))])
        self.assertEqual(unresolved, [])

    def test_ComputeAllDependenciesMissingExternalDep(self):
        """Tests detecting missing external dependencies from package files"""
        packageFile = "computeAllDependenciesUsdz/package_missing_external.usdz"
        layers, references, unresolved = \
            UsdUtils.ComputeAllDependencies(packageFile)

        expectedLayers = [ Ar.JoinPackageRelativePath(p) for p in [
            [packageFile],
            [packageFile, "missing_in_package.usdz"],
            [packageFile, "missing_in_reference.usda"]
        ]]

        self.assertEqual(layers, 
                             [Sdf.Layer.FindOrOpen(l) for l in expectedLayers])
        self.assertEqual(len(references), 0)
        self.assertEqual(unresolved, ["missing.png",
                                      "missing_in_package.png", 
                                      "missing_in_reference.png"])
        
    def test_ComputeAllDependenciesInvalidPayload(self):
        """Tests that invalid payloads are detected and reported"""

        def TestDirPath(path):
            return os.path.normcase(
                os.path.abspath(os.path.join(testDir, path)))

        testDir = "computeAllDependenciesInvalidPayload"
        stagePath = "root.usda"

        delegate = UsdUtils.CoalescingDiagnosticDelegate()

        layers, references, unresolved = UsdUtils.ComputeAllDependencies(TestDirPath(stagePath))
        self.assertEqual(len(layers), 1)
        self.assertEqual(os.path.normcase(layers[0].identifier), TestDirPath(stagePath))
        self.assertEqual(len(references), 0)
        self.assertEqual(len(unresolved), 0)

        unfiltered = delegate.TakeUncoalescedDiagnostics()
        self.assertEqual(len(unfiltered), 1)
        self.assertTrue(unfiltered[0].commentary.startswith("Failed to open dependency layer: ./invalid.usd "))

    def test_ComputeAllDependenciesExternalAssets(self):
        """Tests that external asset dependencies are included in the output"""
        testFolder = "computeAllDependenciesExternalAssets"

        layers, assets, unresolved = \
            UsdUtils.ComputeAllDependencies(f"{testFolder}/root.usda")

        expectedLayers = [
            Sdf.Layer.FindOrOpen(os.path.join(testFolder, "root.usda")),
            Sdf.Layer.FindOrOpen(
                os.path.join(testFolder, "asset", "asset.testformat"))]
        self.assertEqual(layers, expectedLayers)

        expectedAssets = [
            os.path.normcase(os.path.abspath(
                os.path.join(testFolder, "aboveAssetRoot.external"))),
            os.path.normcase(os.path.abspath(
                os.path.join(testFolder, "asset", "file1.external"))),
            os.path.normcase(os.path.abspath(
                os.path.join(testFolder,"asset", "subdir", "file2.external")))
        ]

        self.assertEqual([os.path.normcase(f) for f in assets], expectedAssets)
        self.assertEqual(unresolved, [])

    def test_ComputeAllDependenciesVariableExpressions(self):
        """Tests that external asset dependencies are included in the output"""
        testFolder = "computeAllDependenciesVariableExpressions"

        layers, assets, unresolved = \
            UsdUtils.ComputeAllDependencies(f"{testFolder}/root.usda")

        expectedLayers = [
            Sdf.Layer.FindOrOpen(os.path.join(testFolder, "root.usda")),
            Sdf.Layer.FindOrOpen(os.path.join(testFolder, "compose_pay.usda")),
            Sdf.Layer.FindOrOpen(os.path.join(testFolder, "compose_ref.usda")),
            Sdf.Layer.FindOrOpen(os.path.join(testFolder, "payload.usda")),
            Sdf.Layer.FindOrOpen(os.path.join(testFolder, "ref.usda")),
            Sdf.Layer.FindOrOpen(os.path.join(testFolder, "sub.usda"))]
        self.assertEqual(layers, expectedLayers)

        expectedAssets = [
            os.path.join(testFolder, "attr.txt"),
            os.path.join(testFolder, "metadata.txt"),
            os.path.join(testFolder, "metadata_arr.txt")
        ]

        self.assertEqual(
            set([os.path.normcase(f) for f in assets]),
            set([os.path.normcase(os.path.abspath(f)) for f in expectedAssets]))

        expectedUnresolved = [
        ]

        self.assertEqual(expectedUnresolved, unresolved)

    def test_ComputeAllDependenciesUserFuncFilterSkipsTraversal(self):
        """Tests that layers filtered by the processing func are not
        traversed for further dependencies"""

        def CreateLayerWithRef(layerPath, refPath):
            layer = Sdf.Layer.CreateNew(layerPath)
            prim = Sdf.CreatePrimInLayer(layer, "/test")
            prim.specifier = Sdf.SpecifierDef
            prim.referenceList.Prepend(Sdf.Reference(refPath))
            layer.Save()
            return layer

        # Each filtered layer references a missing layer, which would be
        # reported as unresolved if the filtered layer were traversed.
        testDir = "filterSkipsTraversal"
        if os.path.exists(testDir):
            shutil.rmtree(testDir)
        os.mkdir(testDir)
        CreateLayerWithRef(f"{testDir}/kept.usda", "./keptMissing.usda")
        CreateLayerWithRef(f"{testDir}/excluded.usda", "./missing.usda")
        CreateLayerWithRef(f"{testDir}/excludedExpr.usda", "./missingExpr.usda")

        CreateLayerWithRef(
            f"{testDir}/keptPayload.usda", "./keptMissingPayload.usda")
        CreateLayerWithRef(
            f"{testDir}/excludedPayload.usda", "./missingPayload.usda")
        CreateLayerWithRef(
            f"{testDir}/excludedExprPayload.usda", "./missingExprPayload.usda")

        CreateLayerWithRef(
            f"{testDir}/keptSublayer.usda", "./keptMissingSublayer.usda")
        CreateLayerWithRef(
            f"{testDir}/excludedSublayer.usda", "./missingSublayer.usda")
        CreateLayerWithRef(
            f"{testDir}/excludedExprSublayer.usda",
            "./missingExprSublayer.usda")

        CreateLayerWithRef(
            f"{testDir}/keptAttr.usda", "./keptMissingAttr.usda")
        CreateLayerWithRef(
            f"{testDir}/excludedAttr.usda", "./missingAttr.usda")
        CreateLayerWithRef(
            f"{testDir}/excludedExprAttr.usda", "./missingExprAttr.usda")

        CreateLayerWithRef(
            f"{testDir}/keptArr.usda", "./keptMissingArr.usda")
        CreateLayerWithRef(
            f"{testDir}/excludedArr.usda", "./missingArr.usda")
        CreateLayerWithRef(
            f"{testDir}/excludedExprArr.usda", "./missingExprArr.usda")

        root = Sdf.Layer.CreateNew(f"{testDir}/root.usda")
        root.expressionVariables = {"NAME": "excludedExpr"}
        root.subLayerPaths.append("./keptSublayer.usda")
        root.subLayerPaths.append("./excludedSublayer.usda")
        root.subLayerPaths.append('`"./${NAME}Sublayer.usda"`')

        prim = Sdf.CreatePrimInLayer(root, "/test")
        prim.specifier = Sdf.SpecifierDef
        prim.referenceList.Prepend(Sdf.Reference("./kept.usda"))
        prim.referenceList.Prepend(Sdf.Reference("./excluded.usda"))
        prim.referenceList.Prepend(Sdf.Reference('`"./${NAME}.usda"`'))

        prim.payloadList.Prepend(Sdf.Payload("./keptPayload.usda"))
        prim.payloadList.Prepend(Sdf.Payload("./excludedPayload.usda"))
        prim.payloadList.Prepend(Sdf.Payload('`"./${NAME}Payload.usda"`'))

        attr = Sdf.AttributeSpec(prim, 'assetAttrKept', 
                                 Sdf.ValueTypeNames.Asset)
        attr.default = 'keptAttr.usda'

        attr = Sdf.AttributeSpec(prim, 'attrAssetExcluded', 
                                 Sdf.ValueTypeNames.Asset)
        attr.default = 'excludedAttr.usda'
        attr = Sdf.AttributeSpec(prim, 'attrAssetExpExcluded', 
                                 Sdf.ValueTypeNames.Asset)
        attr.default = '`"./${NAME}Attr.usda"`'

        attr = Sdf.AttributeSpec(prim, 'attrAssetArray',
                                 Sdf.ValueTypeNames.AssetArray)
        attr.default = Sdf.AssetPathArray(
            ['keptArr.usda', 'excludedArr.usda', '`"./${NAME}Arr.usda"`'])

        root.Save()

        def FilterExcluded(layer, depInfo):
            if "excluded" in depInfo.assetPath:
                return UsdUtils.DependencyInfo()
            return depInfo

        layers, references, unresolved = \
            UsdUtils.ComputeAllDependencies(root.identifier, FilterExcluded)

        self.assertEqual(
            [os.path.normcase(l.realPath) for l in layers],
            [os.path.normcase(os.path.abspath(p)) for p in
             (f"{testDir}/root.usda",
              f"{testDir}/kept.usda",
              f"{testDir}/keptArr.usda",
              f"{testDir}/keptAttr.usda",
              f"{testDir}/keptPayload.usda",
              f"{testDir}/keptSublayer.usda")])
        self.assertEqual(references, [])
        self.assertEqual(
            [os.path.normcase(p) for p in unresolved],
            [os.path.normcase(os.path.abspath(f"{testDir}/keptMissing.usda")),
             os.path.normcase(
                 os.path.abspath(f"{testDir}/keptMissingArr.usda")),
             os.path.normcase(
                 os.path.abspath(f"{testDir}/keptMissingAttr.usda")),
             os.path.normcase(
                 os.path.abspath(f"{testDir}/keptMissingPayload.usda")),
             os.path.normcase(
                 os.path.abspath(f"{testDir}/keptMissingSublayer.usda"))])

if __name__=="__main__":
    unittest.main()
