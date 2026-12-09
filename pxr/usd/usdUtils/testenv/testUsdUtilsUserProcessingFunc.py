#!/pxrpythonsubst
#
# Copyright 2023 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

from pxr import Ar, Sdf, Tf, Usd, UsdUtils
import os, sys, shutil, tempfile, unittest

class TestUsdUtilsUserProcessFunc(unittest.TestCase):
    def test_TransientDependencies(self):
        """Tests that transient dependencies that result from invocation of the
        user processing function are included in the package"""

        def TestUserFunc(layer, depInfo):
            validPath = depInfo.assetPath.replace('test_', '')
            return UsdUtils.DependencyInfo(validPath)

        rootPath = 'transientDeps/root.usda'
        localizationDir = 'transientDeps_localized'
        localizedRoot = os.path.join(localizationDir, 'root.usda')
        self._Localize(rootPath, localizationDir, TestUserFunc)
        self.assertIsNotNone(Usd.Stage.Open(localizedRoot))

        expectedFiles = [
            'dep_metadata.usda',
            'dep_payload.usda',
            'dep_prop.usda',
            'dep_prop_metadata.usda',
            'dep_reference.usda',
            'dep_sublayer.usda',
            'dep_timesample.usda',
            'metadata.usda',
            'payload.usda',
            'prop.usda',
            'prop_metadata.usda',
            'reference.usda',
            'root.usda',
            'sublayer.usda',
            'timesample.usda'
        ]

        self._CheckLocalizedPackageContents(localizationDir, expectedFiles)

    def test_TransientDependenciesTemplateAssetPath(self):
        """Tests that transient dependencies of clips template asset paths
        that are modified by user processing functions are included"""

        def TestUserFunc(layer, depInfo):
            validPath = depInfo.assetPath.replace('test_', '')
            validDeps = [x.replace('test_', '') for x in depInfo.dependencies]
            return UsdUtils.DependencyInfo(validPath, validDeps)
        
        rootPath = 'transientDepsTemplateAssetPath/root.usda'
        localizationDir = 'transientDepsTemplateAssetPath_localized'
        localizedRoot = os.path.join(localizationDir, 'root.usda')

        self._Localize(rootPath, localizationDir, TestUserFunc)
        self.assertIsNotNone(Usd.Stage.Open(localizedRoot))

        expectedFiles = [
            'clip.001.usda',
            'dep_clip.001.usda',
            'root.usda'
        ]

        self._CheckLocalizedPackageContents(localizationDir, expectedFiles)

    def test_UserProcessingFuncRemove(self):
        """Tests that dependencies can be removed with the user 
        processing func"""
        def TestUserFunc(layer, depInfo):
            return UsdUtils.DependencyInfo()

        rootPath = 'transientDeps/root.usda'
        localizationDir = 'transientDeps_remove_localized'
        localizedRoot = os.path.join(localizationDir, 'root.usda')

        self._Localize(rootPath, localizationDir, TestUserFunc)
        self.assertIsNotNone(Usd.Stage.Open(localizedRoot))

        expectedFiles = [
            'root.usda'
        ]

        self._CheckLocalizedPackageContents(localizationDir, expectedFiles)

    def test_UserProcessingFuncRemoveSkipsTraversal(self):
        """Tests that dependencies removed with the user processing func are
        not traversed for further dependencies"""

        def CreateLayer(layerPath, sublayerPath, refPath, payloadPath):
            layer = Sdf.Layer.CreateNew(layerPath)
            if sublayerPath:
                layer.subLayerPaths.append(sublayerPath)
            prim = Sdf.CreatePrimInLayer(layer, "/test")
            prim.specifier = Sdf.SpecifierDef
            if refPath:
                prim.referenceList.Prepend(Sdf.Reference(refPath))
            if payloadPath:
                prim.payloadList.Prepend(Sdf.Payload(payloadPath))
            layer.Save()

        # Each removed layer has its own dependency, which would be included
        # in the localized output if the removed layer were traversed.
        testDir = "removeSkipsTraversal"
        if os.path.isdir(testDir):
            shutil.rmtree(testDir)
        os.mkdir(testDir)

        for name in ("keepDep", "removedDep"):
            CreateLayer(f"{testDir}/{name}.usda", None, None, None)

        for name in ("keep", "removed"):
            CreateLayer(f"{testDir}/{name}Sublayer.usda",
                        f"./{name}Dep.usda", None, None)
            CreateLayer(f"{testDir}/{name}Reference.usda",
                        None, f"./{name}Dep.usda", None)
            CreateLayer(f"{testDir}/{name}Payload.usda",
                        None, None, f"./{name}Dep.usda")

        root = Sdf.Layer.CreateNew(f"{testDir}/root.usda")
        root.subLayerPaths.append("./keepSublayer.usda")
        root.subLayerPaths.append("./removedSublayer.usda")
        prim = Sdf.CreatePrimInLayer(root, "/test")
        prim.specifier = Sdf.SpecifierDef
        prim.referenceList.Prepend(Sdf.Reference("./keepReference.usda"))
        prim.referenceList.Prepend(Sdf.Reference("./removedReference.usda"))
        prim.payloadList.Prepend(Sdf.Payload("./keepPayload.usda"))
        prim.payloadList.Prepend(Sdf.Payload("./removedPayload.usda"))
        root.Save()

        removedPaths = {
            "./removedSublayer.usda",
            "./removedReference.usda",
            "./removedPayload.usda"
        }

        def TestUserFunc(layer, depInfo):
            if depInfo.assetPath in removedPaths:
                return UsdUtils.DependencyInfo()
            return depInfo

        localizationDir = 'removeSkipsTraversal_localized'
        localizedRoot = os.path.join(localizationDir, 'root.usda')

        self._Localize(root.identifier, localizationDir, TestUserFunc)
        self.assertIsNotNone(Usd.Stage.Open(localizedRoot))

        expectedFiles = [
            'keepDep.usda',
            'keepPayload.usda',
            'keepReference.usda',
            'keepSublayer.usda',
            'root.usda'
        ]

        self._CheckLocalizedPackageContents(localizationDir, expectedFiles)

    def test_FileFormatConversion(self):
        """Tests converting a layer to a crate file in a temp path and
        ensuring the resulting localized package can be loaded correctly"""
        
        with tempfile.TemporaryDirectory() as tempDir:
            def TestUserFunc(layer, depInfo):
                root, ext = os.path.splitext(depInfo.assetPath)
                if ext != '.usda':
                    return depInfo
                
                sourceDepLayer = Sdf.Layer.FindOrOpenRelativeToLayer(
                    layer, depInfo.assetPath)
                crateFileName = root + '.usdc'
                cratePath = os.path.join(tempDir, crateFileName)
                sourceDepLayer.Export(cratePath)
                return UsdUtils.DependencyInfo(cratePath)
        
            rootPath = 'fileFormatConversion/root.usda'
            localizationDir = 'fileFormatConversion_localized'
            localizedRoot = os.path.join(localizationDir, 'root.usda')

            self._Localize(rootPath, localizationDir, TestUserFunc)
            self.assertIsNotNone(Usd.Stage.Open(localizedRoot))

            expectedFiles = [
                '0/sublayer.usdc',
                'root.usda'
            ]

            self._CheckLocalizedPackageContents(localizationDir, expectedFiles)

    def test_CachedProcessingFuncValues(self):
        """Tests that the system caches processed asset path values and only
           invokes the callback once for each layer / path pair"""
        
        processedPaths = set()
        def TestUserFunc(layer, depInfo):
            self.assertTrue(depInfo.assetPath not in processedPaths)
            processedPaths.add(depInfo.assetPath)

            name, _ = os.path.splitext(os.path.basename(depInfo.assetPath))

            if name.startswith('modify'):
                return UsdUtils.DependencyInfo('./modified.usda')
            elif name.startswith('remove'):
                return UsdUtils.DependencyInfo()
            else:
                return depInfo
            
        rootPath = 'duplicatePaths/root.usda'
        localizationDir = 'duplicatePaths_localized'
        localizedRoot = os.path.join(localizationDir, 'root.usda')

        self._Localize(rootPath, localizationDir, TestUserFunc)
        self.assertIsNotNone(Usd.Stage.Open(localizedRoot))

        self.assertSetEqual(processedPaths, 
            {'./default.usda', './modify.usda', './remove.usda'})

        expectedFiles = [
            'default.usda',
            'modified.usda',
            'root.usda'
        ]

        self._CheckLocalizedPackageContents(localizationDir, expectedFiles)

    def test_FilesystemAbsolutePaths(self):
        """Tests that localization works correctly with absolute filesystem 
        paths"""

        def TestUserFunc(layer, depInfo):
            absPath = os.path.abspath(Sdf.ComputeAssetPathRelativeToLayer(
                layer, depInfo.assetPath))
            return UsdUtils.DependencyInfo(absPath)
    
        rootPath = os.path.abspath('fileFormatConversion/root.usda')
        localizationDir = os.path.abspath('abspath_localized')
        localizedRoot = os.path.join(localizationDir, 'root.usda')

        self._Localize(rootPath, localizationDir, TestUserFunc)
        self.assertIsNotNone(Usd.Stage.Open(localizedRoot))

        expectedFiles = [
            '0/sublayer.usda',
            'root.usda'
        ]

        self._CheckLocalizedPackageContents(localizationDir, expectedFiles)

    def test_CodingErrorPackageLayer(self):
        """Tests that a coding error is issued when trying to modify an asset
        path in a layer that is a package"""
        def ModifyPackageLayer(layer, depInfo):
            if layer.GetFileFormat().IsPackage():
                return UsdUtils.DependencyInfo("foo")
            else:
                return depInfo

        with self.assertRaises(Tf.ErrorException):
            self._Localize("package/package.usdz", "package_localized1", 
                           ModifyPackageLayer)
            
    def test_CodingErrorLayerContainedInPackage(self):
        """Tests that a coding error is issued when trying to modify an asset
        path of a layer that is contained in a package"""
        def ModifyLayerInPackage(layer, depInfo):
            if Ar.IsPackageRelativePath(layer.identifier):
                return UsdUtils.DependencyInfo("foo")
            else:
                return depInfo

        with self.assertRaises(Tf.ErrorException):
            self._Localize("package/package.usdz", "package_localized2", 
                           ModifyLayerInPackage)
            
    def test_UpdateExpressionVariables(self):
        """Tests that if expression variables are updated in the callback func
        the new paths are resolved and recursively searched for deps"""

        def UpdateExprVariable(layer, depInfo):
            if Sdf.VariableExpression.IsExpression(depInfo.rawAssetPath):
                return UsdUtils.DependencyInfo('`"${UPDATED}"`')
            else:
                return depInfo
            
        localizationDir = "localize_updateExpVar"
        self._Localize("variableExpressions/root_update.usda", localizationDir, 
                       UpdateExprVariable)
        
        expectedFiles = [
            'pay.usda',
            'ref.usda',
            'root_update.usda'
        ]

        self._CheckLocalizedPackageContents(localizationDir, expectedFiles)
            
    def test_ExpressionVariables(self):
        """Tests that user processing function receives the correct paths
        when expressionVariables are present"""
        results = []

        def RecordDepInfo(layer, depInfo):
            results.append((
                depInfo.assetPath,
                depInfo.rawAssetPath,
                depInfo.expressionVariables
            ))

            return depInfo

        expectedExpressionVars = {
            "ATTR": "./attr.usda",
            "ATTR_ARR": "./attr_arr.usda",
            "META": "./meta.usda",
            "META_ARR": "./meta_arr.usda",
            "PAYLOAD": "./pay.usda",
            "REFERENCE": "./ref.usda",
            "SUBLAYER": "./sub.usda"
        }
        
        expectedResults = [
            ('./sub.usda', '`"${SUBLAYER}"`', expectedExpressionVars),
            ('./meta.usda', '`"${META}"`', expectedExpressionVars),
            ('./meta_arr.usda', '`"${META_ARR}"`', expectedExpressionVars),
            ('./pay.usda', '`"${PAYLOAD}"`', expectedExpressionVars),
            ('./attr.usda', '`"${ATTR}"`', expectedExpressionVars),
            ('./attr_arr.usda', '`"${ATTR_ARR}"`', 
             expectedExpressionVars),
            ('./ref.usda', '`"${REFERENCE}"`', expectedExpressionVars)
        ]

        # ensure writable delegates correctly populate callback func args
        # for cases with expression variables
        self._Localize("variableExpressions/root.usda", "localize_ExpVar", 
                       RecordDepInfo)
        
        self.assertEqual(expectedResults, results)

        results = []

        #ensure that read only delegates populate callback func args
        # for cases with expression variables
        UsdUtils.ComputeAllDependencies("variableExpressions/root.usda", 
                                        RecordDepInfo)
        
        self.assertEqual(expectedResults, results)

    def _Localize(self, rootPath, localizationDir, userFunc):
        if os.path.isdir(localizationDir):
            shutil.rmtree(localizationDir)
        
        result = UsdUtils.LocalizeAsset(
            rootPath, localizationDir, processingFunc=userFunc)
        
        self.assertTrue(result)

    
    def _CheckLocalizedPackageContents(self, packagePath, expectedFiles):
        filesInArchive = self._GetFileList(packagePath)
        self.assertEqual(expectedFiles, filesInArchive)

    def _GetFileList(self, localizedAssetDir):
        rootFolderPathStr = localizedAssetDir + os.sep
        contents = []
        for path, directories, files in os.walk(localizedAssetDir):
            for file in files:
                localizedPath = os.path.join(path,file)
                localizedPath = localizedPath.replace(rootFolderPathStr, '')
                localizedPath = localizedPath.replace('\\', '/')
                contents.append(localizedPath)
        
        contents.sort()

        return contents


if __name__=="__main__":
    unittest.main()
