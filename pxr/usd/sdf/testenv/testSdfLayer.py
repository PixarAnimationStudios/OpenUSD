#!/pxrpythonsubst
#
# Copyright 2017 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.

import os, pathlib, platform, itertools, sys, unittest

# Initialize Ar to use Sdf_TestResolver unless a different implementation
# is specified via the TEST_SDF_LAYER_RESOLVER to allow testing with other
# filesystem-based resolvers.
sdfTestResolver = "Sdf_TestResolver"
preferredResolver = os.environ.get(
    "TEST_SDF_LAYER_RESOLVER", sdfTestResolver)

from pxr import Ar
Ar.SetPreferredResolver(preferredResolver)

# Import other modules from pxr after Ar to ensure we don't pull on Ar
# before the preferred resolver has been specified.
from pxr import Sdf, Tf, Plug, Vt

class TestSdfLayer(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Register dso plugins.
        testRoot = os.path.join(os.path.dirname(__file__), 'SdfPlugins')
        testPluginsDso = testRoot + '/lib'
        testPluginsDsoSearch = testPluginsDso + '/*/Resources/'
        Plug.Registry().RegisterPlugins(testPluginsDsoSearch)

    def test_IdentifierWithArgs(self):
        paths = [
            ("foo.usda", 
             "foo.usda", 
             {}),
            ("foo.usda1!@#$%^*()-_=+[{]}|;:',<.>", 
             "foo.usda1!@#$%^*()-_=+[{]}|;:',<.>", 
             {}),
            ("foo.usda:SDF_FORMAT_ARGS:a=b&c=d", 
             "foo.usda",
             {"a":"b", "c":"d"}),
            ("foo.usda?otherargs&evenmoreargs:SDF_FORMAT_ARGS:a=b&c=d", 
             "foo.usda?otherargs&evenmoreargs",
             {"a":"b", "c":"d"}),
        ]
        
        for (identifier, path, args) in paths:
            splitPath, splitArgs = Sdf.Layer.SplitIdentifier(identifier)
            self.assertEqual(path, splitPath)
            self.assertEqual(args, splitArgs)

            joinedIdentifier = Sdf.Layer.CreateIdentifier(splitPath, splitArgs)
            self.assertEqual(identifier, joinedIdentifier)

    def test_SetIdentifier(self):
        layer = Sdf.Layer.CreateAnonymous(".usda")

        # Can't change a layer's identifier if another layer with the same
        # identifier and resolved path exists.
        existingLayer = Sdf.Layer.CreateNew("testSetIdentifier.usda")
        with self.assertRaises(Tf.ErrorException):
            layer.identifier = existingLayer.identifier

        # Can't change a layer's identifier to the empty string.
        with self.assertRaises(Tf.ErrorException):
            layer.identifier = ""

        # Can't change a layer's identifier to an anonymous layer identifier.
        with self.assertRaises(Tf.ErrorException):
            layer.identifier = "anon:testing"

    def test_SetIdentifierAnonymousLayer(self):
        layer = Sdf.Layer.CreateAnonymous(".usda")
        anonIdentifier = layer.identifier
        nonAnonIdentifier = 'tmp_testSetIdentifierAnonymousLayer.usda'
        layer.identifier = nonAnonIdentifier

        layer = Sdf.Layer.FindOrOpen(nonAnonIdentifier)
        self.assertTrue(layer)
        anonLayer = Sdf.Layer.FindOrOpen(anonIdentifier)
        self.assertFalse(anonLayer)

    def test_SetIdentifierWithArgs(self):
        layer = Sdf.Layer.CreateAnonymous(".usda")
        layer.Export("testSetIdentifierWithArgs.usda")

        layer = Sdf.Layer.FindOrOpen(
            "testSetIdentifierWithArgs.usda", args={"a":"b"})
        self.assertTrue(layer)

        # Can't change arguments when setting a new identifier
        with self.assertRaises(Tf.ErrorException):
            layer.identifier = Sdf.Layer.CreateIdentifier(
                "testSetIdentifierWithArgs.usda", {"a":"c"})

        with self.assertRaises(Tf.ErrorException):
            layer.identifier = Sdf.Layer.CreateIdentifier(
                "testSetIdentifierWithArgs.usda", {"b":"d"})

        # Can change the identifier if we leave the args the same.
        layer.identifier = Sdf.Layer.CreateIdentifier(
            "testSetIdentifierWithArgsNew.usda", {"a":"b"})

    def test_SaveWithArgs(self):
        Sdf.Layer.CreateAnonymous(".usda").Export("testSaveWithArgs.usda")

        # Verify that a layer opened with file format arguments can be saved.
        layer = Sdf.Layer.FindOrOpen("testSaveWithArgs.usda", args={"a":"b"})
        self.assertTrue("a=b" in layer.identifier)
        self.assertTrue("a" in layer.GetFileFormatArguments())

        layer.documentation = "test_SaveWithArgs"
        self.assertTrue(layer.Save())

    def test_OpenWithInvalidFormat(self):
        l = Sdf.Layer.FindOrOpen('foo.invalid')
        self.assertIsNone(l)

        # XXX: 
        # OpenAsAnonymous raises a coding error when it cannot determine a
        # file format. This is inconsistent with FindOrOpen and is purely
        # historical.
        with self.assertRaises(Tf.ErrorException):
            l = Sdf.Layer.OpenAsAnonymous('foo.invalid')

    def test_OpenWithThrownException(self):
        fileFormat = Sdf.FileFormat.FindByExtension(".testexception")
        self.assertTrue(fileFormat)

        layer = Sdf.Layer.CreateAnonymous(".usda")
        layer.Export("test.testexception")

        with self.assertRaises(Tf.ErrorException):
            l = Sdf.Layer.FindOrOpen('test.testexception')
            self.assertIsNone(l)
        
        with self.assertRaises(Tf.ErrorException):
            l = Sdf.Layer.OpenAsAnonymous('test.testexception')
            self.assertIsNone(l)

    def test_FindWithAnonymousIdentifier(self):
        def _TestWithTag(tag):
            layer = Sdf.Layer.CreateAnonymous(tag)
            layerId = layer.identifier
            self.assertEqual(Sdf.Layer.Find(layerId), layer)

            del layer
            self.assertNotIn(
                layerId, [l.identifier for l in Sdf.Layer.GetLoadedLayers()])

            self.assertFalse(Sdf.Layer.Find(layerId))

        _TestWithTag("")
        _TestWithTag(".usda")
        _TestWithTag(".invalid")
        _TestWithTag("test")
        _TestWithTag("test.invalid")
        _TestWithTag("test.usda")

    def test_FindOrOpenWithAnonymousIdentifier(self):
        def _TestWithTag(tag):
            layer = Sdf.Layer.CreateAnonymous(tag)
            layerId = layer.identifier
            self.assertEqual(Sdf.Layer.FindOrOpen(layerId), layer)

            del layer
            self.assertFalse(
                [l for l in Sdf.Layer.GetLoadedLayers() 
                 if l.identifier == layerId])

            self.assertFalse(Sdf.Layer.FindOrOpen(layerId))

        _TestWithTag("")
        _TestWithTag(".usda")
        _TestWithTag(".invalid")
        _TestWithTag("test")
        _TestWithTag("test.invalid")
        _TestWithTag("test.usda")

    def test_AnonymousIdentifiersDisplayName(self):
        # Ensure anonymous identifiers work as expected

        ident = 'anonIdent.usda'
        l = Sdf.Layer.CreateAnonymous(ident)
        self.assertEqual(l.GetDisplayName(), ident)

        identWithColons = 'anonIdent:afterColon.usda'
        l = Sdf.Layer.CreateAnonymous(identWithColons)
        self.assertEqual(l.GetDisplayName(), identWithColons)

        l = Sdf.Layer.CreateAnonymous("")
        self.assertEqual(l.GetDisplayName(), '')

    def test_UpdateAssetInfo(self):
        # Test that calling UpdateAssetInfo on a layer whose resolved
        # path hasn't changed doesn't cause notification to be sent.
        layer = Sdf.Layer.CreateNew('TestUpdateAssetInfo.usda')
        self.assertTrue(layer)

        class _Listener:
            def __init__(self):
                self._listener = Tf.Notice.RegisterGlobally(
                    Sdf.Notice.LayersDidChange, self._HandleNotice)
                self.receivedNotice = False

            def _HandleNotice(self, notice, sender):
                self.receivedNotice = True

        listener = _Listener()

        oldResolvedPath = layer.resolvedPath
        layer.UpdateAssetInfo()
        newResolvedPath = layer.resolvedPath

        self.assertEqual(oldResolvedPath, newResolvedPath)
        self.assertFalse(listener.receivedNotice)

    def test_UpdateCompositionAssetDependency(self):
        srcLayer = Sdf.Layer.CreateAnonymous(".usda")
        srcLayerStr = '''\
#usda 1.0
(
    subLayers = [
        @sublayer_1.usda@,
        @sublayer_2.usda@
    ]
)

def "Root" (
    payload = @payload_1.usda@</Payload>
    references = [
        @ref_1.usda@</Ref>,
        @ref_2.usda@</Ref2>
    ]
)
{
    def "Child" (
        payload = @payload_1.usda@</Payload>
        references = [
            @ref_1.usda@</Ref>,
            @ref_2.usda@</Ref2>
        ]
    )
    {
    }

    variantSet "v" = {
        "x" (
            payload = [
                @payload_1.usda@</Payload>, 
                @payload_2.usda@</Payload2>
            ]
            references = [
                @ref_1.usda@</Ref>,
                @ref_2.usda@</Ref2>
            ]
        ) {
            def "ChildInVariant" (
                payload = [
                    @payload_1.usda@</Payload>, 
                    @payload_2.usda@</Payload2>
                ]
                references = [
                    @ref_1.usda@</Ref>,
                    @ref_2.usda@</Ref2>
                ]
            )
            {
            }
        }
    }
}
        '''
        srcLayer.ImportFromString(srcLayerStr)

        # Calling UpdateCompositionAssetDependency with an empty old layer path
        # is not allowed.
        origLayer = srcLayer.ExportToString()
        self.assertFalse(srcLayer.UpdateCompositionAssetDependency("", ""))
        self.assertEqual(origLayer, srcLayer.ExportToString())

        # Calling UpdateCompositionAssetDependency with an asset path that does
        # not exist should result in no changes to the layer.
        self.assertTrue(srcLayer.UpdateCompositionAssetDependency(
            "nonexistent.usda", "foo.usda"))
        self.assertEqual(origLayer, srcLayer.ExportToString())

        # Test renaming / removing sublayers.
        self.assertTrue(srcLayer.UpdateCompositionAssetDependency(
            "sublayer_1.usda", "new_sublayer_1.usda"))
        self.assertEqual(
            srcLayer.subLayerPaths, ["new_sublayer_1.usda", "sublayer_2.usda"])

        self.assertTrue(srcLayer.UpdateCompositionAssetDependency(
            "sublayer_2.usda", ""))
        self.assertEqual(srcLayer.subLayerPaths, ["new_sublayer_1.usda"])

        # Test renaming / removing payloads.
        primsWithReferences = [
            srcLayer.GetPrimAtPath(p) for p in
            ["/Root", "/Root/Child", "/Root{v=x}", "/Root{v=x}ChildInVariant"]
        ]
        primsWithSinglePayload = [
            srcLayer.GetPrimAtPath(p) for p in
            ["/Root", "/Root/Child"]
        ]
        primsWithPayloadList = [
            srcLayer.GetPrimAtPath(p) for p in
            ["/Root{v=x}", "/Root{v=x}ChildInVariant"]
        ]

        self.assertTrue(srcLayer.UpdateCompositionAssetDependency(
            "payload_1.usda", "new_payload_1.usda"))
        for prim in primsWithSinglePayload:
            self.assertEqual(
                prim.payloadList.explicitItems, 
                [Sdf.Payload("new_payload_1.usda", "/Payload")],
                "Unexpected payloads {0} at {1}".format(prim.payloadList, prim.path))
        for prim in primsWithPayloadList:
            self.assertEqual(
                prim.payloadList.explicitItems, 
                [Sdf.Payload("new_payload_1.usda", "/Payload"),
                 Sdf.Payload("payload_2.usda", "/Payload2")],
                "Unexpected payloads {0} at {1}".format(prim.payloadList, prim.path))

        self.assertTrue(srcLayer.UpdateCompositionAssetDependency(
            "new_payload_1.usda", ""))
        for prim in primsWithSinglePayload:
            self.assertEqual(
                prim.payloadList.explicitItems, [],
                "Unexpected payloads {0} at {1}".format(prim.payloadList, prim.path))
        for prim in primsWithPayloadList:
            self.assertEqual(
                prim.payloadList.explicitItems, 
                [Sdf.Payload("payload_2.usda", "/Payload2")],
                "Unexpected payloads {0} at {1}".format(prim.payloadList, prim.path))

        # Test renaming / removing references.
        self.assertTrue(srcLayer.UpdateCompositionAssetDependency(
            "ref_1.usda", "new_ref_1.usda"))
        for prim in primsWithReferences:
            self.assertEqual(
                prim.referenceList.explicitItems,
                [Sdf.Reference("new_ref_1.usda", "/Ref"),
                 Sdf.Reference("ref_2.usda", "/Ref2")],
                "Unexpected references {0} at {1}"
                .format(prim.referenceList, prim.path))

        self.assertTrue(srcLayer.UpdateCompositionAssetDependency(
            "ref_2.usda", ""))
        for prim in primsWithReferences:
            self.assertEqual(
                prim.referenceList.explicitItems,
                [Sdf.Reference("new_ref_1.usda", "/Ref")],
                "Unexpected references {0} at {1}"
                .format(prim.referenceList, prim.path))

    def test_Traverse(self):
        ''' Tests Sdf.Layer.Traverse '''

        srcLayer = Sdf.Layer.CreateAnonymous(".usda")
        srcLayerStr = '''\
#usda 1.0

def "Root"
{
    double myAttr = 0
    rel myRel

    def "Child"
    {
    }

    variantSet "v" = {
        "x" {
            def "ChildInVariant"
            {
                double myAttr
            }
        }
    }
}
        '''
        srcLayer.ImportFromString(srcLayerStr)

        primPaths = set()
        propPaths = set()
        def visit(path):
            if path.IsPrimPath():
                primPaths.add(path)
            elif path.IsPropertyPath():
                propPaths.add(path)

        srcLayer.Traverse(Sdf.Path('/'), visit)

        self.assertIn(Sdf.Path('/Root'), primPaths)
        self.assertIn(Sdf.Path('/Root/Child'), primPaths)
        self.assertIn(Sdf.Path('/Root{v=x}ChildInVariant'), primPaths)

        self.assertIn(Sdf.Path('/Root.myAttr'), propPaths)
        self.assertIn(Sdf.Path('/Root{v=x}ChildInVariant.myAttr'), propPaths)
        self.assertIn(Sdf.Path('/Root.myRel'), propPaths)

    def test_ExpiredLayerRepr(self):
        l = Sdf.Layer.CreateAnonymous(".usda")
        self.assertTrue(l)
        Sdf._TestTakeOwnership(l)
        self.assertFalse(l)
        self.assertTrue(l.expired)
        self.assertTrue(len(repr(l)))

    def test_Import(self):
        # Create a test layer on disk to import and then verify that
        # we can import its contents into another layer.
        newLayer = Sdf.Layer.CreateNew('TestLayerImport.usda')
        Sdf.PrimSpec(newLayer, 'Root', Sdf.SpecifierDef)
        self.assertTrue(newLayer.Save())

        anonLayer = Sdf.Layer.CreateAnonymous('.usda')
        self.assertTrue(anonLayer)
        self.assertTrue(anonLayer.Import(newLayer.identifier))

        self.assertEqual(newLayer.ExportToString(), anonLayer.ExportToString())

        # Test error cases. These should not affect the contents of the
        # destination layer.
        self.assertFalse(anonLayer.Import(''))
        self.assertEqual(newLayer.ExportToString(), anonLayer.ExportToString())

        self.assertFalse(anonLayer.Import('bogus.usda'))
        self.assertEqual(newLayer.ExportToString(), anonLayer.ExportToString())

    def test_LayersWithEquivalentPaths(self):
        # Test that FindOrOpen and Find return the same layer when
        # given different paths that should point to the same location.
        if not os.path.isdir("eqPaths"):
            os.makedirs("eqPaths")

        # These paths should all be equivalent.
        testPaths = [
            "",
            os.getcwd(),
            "eqPaths/../.",
            os.path.join(os.getcwd(), "eqPaths/../.")
        ]

        # Iterate over all permutations of these paths calling FindOrOpen
        # or Find on each one and verifying that they all return the same
        # layer.
        i = 0
        for paths in itertools.permutations(testPaths):
            i += 1
            testLayerName = "FindOrOpenEqPaths_{}.usda".format(i)
            testLayer = Sdf.Layer.CreateAnonymous(".usda")
            Sdf.CreatePrimInLayer(testLayer, "/TestLayer_{}".format(i))
            self.assertTrue(testLayer.Export(testLayerName))

            paths = [os.path.join(p, testLayerName) for p in paths]
            firstLayer = Sdf.Layer.FindOrOpen(paths[0])
            self.assertTrue(
                firstLayer,
                "Unable to open {} (from {})".format(paths[0], paths))

            for p in paths:
                testLayer = Sdf.Layer.FindOrOpen(p)
                self.assertTrue(
                    testLayer, "Unable to open {} (from {})".format(p, paths))
                self.assertEqual(
                    firstLayer, testLayer,
                    "Layer opened with {} not the same as layer opened "
                    "with {}".format(p, paths[0]))

                testLayer = Sdf.Layer.Find(p)
                self.assertTrue(
                    testLayer, "Unable to find {} (from {})".format(p, paths))
                self.assertEqual(
                    firstLayer, testLayer,
                    "Layer found with {} not the same as layer opened "
                    "with {}".format(p, paths[0]))

    def test_FindRelativeToLayer(self):
        with self.assertRaises(Tf.ErrorException):
            Sdf.Layer.FindRelativeToLayer(None, 'foo.usda')

        anchorLayer = Sdf.Layer.CreateNew('TestFindRelativeToLayer.usda')
        self.assertFalse(Sdf.Layer.FindRelativeToLayer(anchorLayer, ''))

        def _TestWithRelativePath(relLayerPath):
            absLayerPath = os.path.abspath(relLayerPath)
            if os.path.isfile(absLayerPath):
                os.remove(absLayerPath)

            # FindRelativeToLayer and FindOrOpenRelativeToLayer should
            # return an invalid layer since this layer hasn't been opened yet.
            self.assertFalse(Sdf.Layer.FindRelativeToLayer(
                anchorLayer, relLayerPath))
            self.assertFalse(Sdf.Layer.FindOrOpenRelativeToLayer(
                anchorLayer, relLayerPath))

            # Create new layer at the given path. This will also open the
            # layer in the layer registry.
            relLayer = Sdf.Layer.CreateNew(absLayerPath)

            # FindRelativeToLayer and FindOrOpenRelativeToLayer should
            # now find the new layer.
            self.assertTrue(Sdf.Layer.FindRelativeToLayer(
                anchorLayer, relLayerPath))
            self.assertTrue(Sdf.Layer.FindOrOpenRelativeToLayer(
                anchorLayer, relLayerPath))

        _TestWithRelativePath('FindRelativeLayer.usda')
        _TestWithRelativePath('subdir/FindRelativeLayer.usda')

    def test_FindOrOpenRelativeToLayer(self):
        with self.assertRaises(Tf.ErrorException):
            Sdf.Layer.FindOrOpenRelativeToLayer(None, 'foo.usda')

        anchorLayer = Sdf.Layer.CreateNew('TestFindOrOpenRelativeToLayer.usda')
        self.assertFalse(Sdf.Layer.FindOrOpenRelativeToLayer(anchorLayer, ''))

        def _TestWithRelativePath(relLayerPath):
            absLayerPath = os.path.abspath(relLayerPath)
            if os.path.isfile(absLayerPath):
                os.remove(absLayerPath)

            # FindRelativeToLayer and FindOrOpenRelativeToLayer should
            # return an invalid layer since this layer hasn't been opened yet.
            self.assertFalse(Sdf.Layer.FindRelativeToLayer(
                anchorLayer, relLayerPath))
            self.assertFalse(Sdf.Layer.FindOrOpenRelativeToLayer(
                anchorLayer, relLayerPath))

            # Create new layer at the given path. We use Export to create a
            # new layer here as it does not open the new layer immediately.
            self.assertTrue(anchorLayer.Export(absLayerPath))

            # FindRelativeToLayer should fail to find the new layer since it
            # hasn't been opened, but FindOrOpenRelativeToLayer should succeed.
            self.assertFalse(Sdf.Layer.FindRelativeToLayer(
                anchorLayer, relLayerPath))
            self.assertTrue(Sdf.Layer.FindOrOpenRelativeToLayer(
                anchorLayer, relLayerPath))

        _TestWithRelativePath('FindOrOpenRelativeLayer.usda')
        _TestWithRelativePath('subdir/FindOrOpenRelativeLayer.usda')

        srcLayer = Sdf.Layer.CreateAnonymous(".usda")
        assetPath = "test.usd:SDF_FORMAT_ARGS:order=100"
        self.assertEqual(Sdf.ComputeAssetPathRelativeToLayer(
            srcLayer, assetPath), assetPath)

    @unittest.skipIf(preferredResolver != sdfTestResolver,
                     "Test uses search-path functionality specific to "
                     "the default test resolver")
    def test_FindOrOpenDefaultResolverSearchPaths(self):
        # Set up test directory structure by exporting layers. We
        # don't use Sdf.Layer.CreateNew here to avoid populating the
        # layer registry.
        layerA_Orig = Sdf.Layer.CreateAnonymous(".usda")
        Sdf.CreatePrimInLayer(layerA_Orig, "/LayerA")
        layerA_Orig.Export("dir1/sub/searchPath.usda")

        layerB_Orig = Sdf.Layer.CreateAnonymous(".usda")
        Sdf.CreatePrimInLayer(layerB_Orig, "/LayerB")
        layerB_Orig.Export("dir2/sub/searchPath.usda")

        # This should fail since there is no searchPath.usda layer in the
        # current directory and no context is bound.
        self.assertFalse(Sdf.Layer.FindOrOpen("sub/searchPath.usda"))

        # Bind an Ar.DefaultResolverContext with dir1 as a search path.
        # Now sub/searchPath.usda should be discovered in dir1/.
        ctx1 = Ar.DefaultResolverContext([os.path.abspath("dir1/")])
        with Ar.ResolverContextBinder(ctx1):
            layerA = Sdf.Layer.FindOrOpen("sub/searchPath.usda")
            self.assertTrue(layerA)
            self.assertTrue(layerA.GetPrimAtPath("/LayerA"))
            self.assertEqual(layerA.identifier, "sub/searchPath.usda")

        # Do the same as above, but with dir2 as the search path.
        # Now sub/searchPath.usda should be discovered in dir2/.
        ctx2 = Ar.DefaultResolverContext([os.path.abspath("dir2/")])
        with Ar.ResolverContextBinder(ctx2):
            layerB = Sdf.Layer.FindOrOpen("sub/searchPath.usda")
            self.assertTrue(layerB)
            self.assertTrue(layerB.GetPrimAtPath("/LayerB"))
            self.assertEqual(layerB.identifier, "sub/searchPath.usda")

        # Note that layerB has the same identifier as layerA, but
        # different resolved paths.
        self.assertEqual(layerA.identifier, layerB.identifier)
        self.assertNotEqual(layerA.realPath, layerB.realPath)

        # Sdf.Layer.Find should fail since no context is bound.
        self.assertFalse(Sdf.Layer.Find("sub/searchPath.usda"))

        # Binding the contexts from above will allow Sdf.Layer.Find
        # to find the right layers.
        with Ar.ResolverContextBinder(ctx1):
            self.assertEqual(Sdf.Layer.Find("sub/searchPath.usda"), layerA)

        with Ar.ResolverContextBinder(ctx2):
            self.assertEqual(Sdf.Layer.Find("sub/searchPath.usda"), layerB)

        # Anonymous layers should be discoverable regardless of context.
        anonLayerA = Sdf.Layer.CreateAnonymous(".usda")
        with Ar.ResolverContextBinder(ctx1):
            self.assertEqual(Sdf.Layer.Find(anonLayerA.identifier), anonLayerA)

        with Ar.ResolverContextBinder(ctx2):
            anonLayerB = Sdf.Layer.CreateAnonymous(".usda")
        self.assertEqual(Sdf.Layer.Find(anonLayerB.identifier), anonLayerB)

    def test_ComputeAndResolveAssetPathRelativeToLayer(self):
        anchorLayer = Sdf.Layer.CreateNew(
            'TestComputeAndResolveAssetPathRelativeToLayer.usda')

        anonLayer = Sdf.Layer.CreateAnonymous(".usda")

        with self.assertRaises(Tf.ErrorException):
            Sdf.ComputeAssetPathRelativeToLayer(None, 'foo.usda')

        with self.assertRaises(Tf.ErrorException):
            Sdf.ResolveAssetPathRelativeToLayer(None, 'foo.usda')

        with self.assertRaises(Tf.ErrorException):
            Sdf.ComputeAssetPathRelativeToLayer(anchorLayer, '')

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(anchorLayer, ''),
            '')

        self.assertEqual(
            Sdf.ComputeAssetPathRelativeToLayer(
                anchorLayer, anonLayer.identifier),
            anonLayer.identifier)

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(
                anchorLayer, anonLayer.identifier),
            anonLayer.identifier)

        relLayerPath = 'subdir/RelativeLayer.usda'
        absLayerPath = pathlib.Path(os.path.abspath(relLayerPath))
        if absLayerPath.is_file():
            absLayerPath.unlink()

        # Asset paths follow the POSIX convention and always separate path
        # components with forward slashes, so that's what we expect the
        # Compute...() function to return.
        # Resolved paths on the other hand will follow the platform convention,
        # so we preserve that separately for testing the result returned from
        # the Resolve...() function (i.e. to account for backslashes on
        # Windows).
        absLayerPlatformPath = str(absLayerPath)
        absLayerPath = absLayerPath.as_posix()

        layerArgs = ":SDF_FORMAT_ARGS:a=b&c=d"
        relLayerPathWithArgs = "{0}{1}".format(relLayerPath, layerArgs)
        absLayerPathWithArgs = "{0}{1}".format(absLayerPath, layerArgs)
        absLayerPlatformPathWithArgs = "{0}{1}".format(
            absLayerPlatformPath, layerArgs)

        # Before the layer exists, computing its asset path returns the same
        # relative path including any arguments, but resolving it fails and
        # returns an empty path.
        self.assertEqual(
            Sdf.ComputeAssetPathRelativeToLayer(anchorLayer, relLayerPath),
            relLayerPath)

        self.assertEqual(
            Sdf.ComputeAssetPathRelativeToLayer(
                anchorLayer, relLayerPathWithArgs),
            relLayerPathWithArgs)

        self.assertEqual(
            Sdf.ComputeAssetPathRelativeToLayer(anonLayer, relLayerPath),
            relLayerPath)

        self.assertEqual(
            Sdf.ComputeAssetPathRelativeToLayer(
                anonLayer, relLayerPathWithArgs),
            relLayerPathWithArgs)

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(anchorLayer, relLayerPath),
            '')

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(
                anchorLayer, relLayerPathWithArgs),
            '')

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(anonLayer, relLayerPath),
            '')

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(
                anonLayer, relLayerPathWithArgs),
            '')

        Sdf.Layer.CreateNew(relLayerPath)

        # After the layer exists, computing and resolving its asset path
        # returns the layer path.
        self.assertEqual(
            Sdf.ComputeAssetPathRelativeToLayer(anchorLayer, relLayerPath),
            absLayerPath)

        self.assertEqual(
            Sdf.ComputeAssetPathRelativeToLayer(
                anchorLayer, relLayerPathWithArgs),
            absLayerPathWithArgs)

        self.assertEqual(
            Sdf.ComputeAssetPathRelativeToLayer(anonLayer, relLayerPath),
            relLayerPath)

        self.assertEqual(
            Sdf.ComputeAssetPathRelativeToLayer(
                anonLayer, relLayerPathWithArgs),
            relLayerPathWithArgs)

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(anchorLayer, relLayerPath),
            absLayerPlatformPath)

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(
                anchorLayer, relLayerPathWithArgs),
            absLayerPlatformPathWithArgs)

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(anonLayer, relLayerPath),
            absLayerPlatformPath)

        self.assertEqual(
            Sdf.ResolveAssetPathRelativeToLayer(
                anonLayer, relLayerPathWithArgs),
            absLayerPlatformPathWithArgs)

    def test_FindOrOpenNoAssetAnonLayers(self):
        """
        This test case confirms assumptions about how anonymous layers behave 
        for fileformats that can read/generate layers without requiring a 
        resolved asset to read. These assumptions allow anonymous layer 
        identifiers along with file format arguments to be used to refer to 
        fully dynamically generated layers without requiring a placeholder real 
        asset file that is never read.
        """

        # Verify that our test file format exists. This file format doesn't 
        # read any assets and instead creates a simple layer with a pseudoroot
        # and optionally a single prim spec at the root with a name defined by
        # the file format argument "rootName" if the arg is provided.
        fileFormat = Sdf.FileFormat.FindByExtension(".testusdanoasset")
        self.assertTrue(fileFormat)

        # Example anonymous layer identifier of our file format type
        layerId = "anon:placeholder:.testusdanoasset"
        self.assertTrue(Sdf.Layer.IsAnonymousLayerIdentifier(layerId))

        # Layer find should not find this layer.
        self.assertFalse(Sdf.Layer.Find(layerId))

        # FindOrOpen however is able to open an anonymous layer with this
        # identifier because the format's Read function doesn't need an asset
        # to read this file.
        layer1 = Sdf.Layer.FindOrOpen(layerId)
        self.assertTrue(layer1)
        self.assertTrue(layer1.anonymous)
        # No args were provided so no root prim was created.
        self.assertFalse(layer1.rootPrims)

        # Layer find does find the layer now that it's open and it's the only
        # loaded layer.
        self.assertEqual(layer1, Sdf.Layer.Find(layerId))
        self.assertEqual(set(Sdf.Layer.GetLoadedLayers()), set([layer1]))

        # Now we try with layer args that should populate the layer
        layerArgs = {"rootName":"Generated"}
        # Layer find on the existing anonymous layer identifier but with args
        # now should not find the layer
        self.assertFalse(Sdf.Layer.Find(layerId, layerArgs))

        # FindOrOpen is also able to open an anonymous layer with this
        # identifier and the given args.
        layer2 = Sdf.Layer.FindOrOpen(layerId, layerArgs)
        self.assertTrue(layer2)
        self.assertTrue(layer2.anonymous)
        # Since a rootName argument was provided, a root prim with the provided
        # name is generated on the layer.
        self.assertEqual(list(layer2.rootPrims.keys()),
                         list(["Generated"]))

        # Layer find does find the layer with the provided args now too and 
        # both layers are loaded.
        self.assertEqual(layer2, Sdf.Layer.Find(layerId, layerArgs))
        self.assertEqual(set(Sdf.Layer.GetLoadedLayers()),
                         set([layer1, layer2]))

        # Call FindOrOpen using the same identifier and args. Verify that it
        # does not open a new layer and returns the existing layer.
        layer3 = Sdf.Layer.FindOrOpen(layerId, layerArgs)
        self.assertEqual(layer2, layer3)
        layer4 = Sdf.Layer.FindOrOpen(layer2.identifier)
        self.assertEqual(layer2, layer4)
        self.assertEqual(set(Sdf.Layer.GetLoadedLayers()),
                         set([layer1, layer2]))

        # Open another anonymous layer with a different identifier but the 
        # same file format arguments. This is a new layer because the identifier
        # is different
        layer5 = Sdf.Layer.FindOrOpen("anon:placeholder:other.testusdanoasset", 
                                      layerArgs)
        self.assertNotEqual(layer2, layer5)
        self.assertTrue(layer5.anonymous)
        self.assertEqual(list(layer5.rootPrims.keys()),
                         list(["Generated"]))

        # Open another anonymous layer with the same identifier but a different
        # rootName arg. This will also be a new layer
        layer6 = Sdf.Layer.FindOrOpen(layerId, {"rootName":"Other"})
        self.assertNotEqual(layer2, layer6)
        self.assertTrue(layer6.anonymous)
        self.assertEqual(list(layer6.rootPrims.keys()),
                         list(["Other"]))

        self.assertEqual(set(Sdf.Layer.GetLoadedLayers()),
                         set([layer1, layer2, layer5, layer6]))

        # Test muting the anonymous layer. This will removed the generated
        # root prim.
        layer2.SetMuted(True)
        self.assertTrue(layer2.IsMuted())
        self.assertFalse(layer2.rootPrims)
        # Test unmuting the layer, the generated root prim returns.
        layer2.SetMuted(False)
        self.assertFalse(layer2.IsMuted())
        self.assertEqual(list(layer2.rootPrims.keys()),
                         list(["Generated"]))

        # Test reload
        # First reload returns false since layer hasn't changed.
        self.assertFalse(layer2.Reload())
        # Edit the layer adding a prim to dirty it
        Sdf.CreatePrimInLayer(layer2, Sdf.Path("/NewPrim"))
        self.assertEqual(list(layer2.rootPrims.keys()),
                         list(["Generated", "NewPrim"]))
        # Reload now succeeds and the layer is in the state when it was first
        # opened with its args.
        self.assertTrue(layer2.Reload())
        self.assertEqual(list(layer2.rootPrims.keys()),
                         list(["Generated"]))

        # Test CreateAnonymous for layers of this format. CreateAnonymous 
        # does NOT read any layer contents so the layer will be empty after 
        # creation regardless of what file format arguments are provided. While
        # this behavior may not necessarily useful in this context, it's 
        # consistent in that CreateNew and CreateAnonymous should never "read"
        # anything.

        # Create an anonymous layer with no arguments. It generates no prims.
        layer7 = Sdf.Layer.CreateAnonymous(".testusdanoasset")
        self.assertTrue(layer7)
        self.assertTrue(layer7.anonymous)
        self.assertFalse(layer7.rootPrims)

        # Create two new anonymous layers with the same arguments as used for
        # layer2 in Sdf.Layer.FindOrOpen. Both layers will still have no 
        # root prims because we don't "read" the anonymous layer and so don't
        # generate the layer contents.
        layer8 = Sdf.Layer.CreateAnonymous(".testusdanoasset", layerArgs)
        layer9 = Sdf.Layer.CreateAnonymous(".testusdanoasset", layerArgs)
        self.assertTrue(layer8)
        self.assertTrue(layer9)
        self.assertFalse(layer8.rootPrims)
        self.assertFalse(layer9.rootPrims)
        # As with all layers from CreateAnonymous, they will be unique layers
        # even when generated with the same tag and args.
        self.assertNotEqual(layer8, layer9)
        self.assertNotEqual(layer8.identifier, layer9.identifier)
        self.assertEqual(
            set(Sdf.Layer.GetLoadedLayers()),
            set([layer1, layer2, layer5, layer6, layer7, layer8, layer9]))

        # Force reload the created anonymous layers. This will call Read and
        # generate the appropriate layer contents from the original file format
        # args.
        self.assertTrue(layer7.Reload(force=True))
        self.assertTrue(layer8.Reload(force=True))
        self.assertTrue(layer9.Reload(force=True))
        self.assertFalse(layer7.rootPrims)
        self.assertEqual(list(layer8.rootPrims.keys()),
                         list(["Generated"]))
        self.assertEqual(list(layer9.rootPrims.keys()),
                         list(["Generated"]))

    def test_CreatePrimInLayer(self):
        layer = Sdf.Layer.CreateAnonymous(".usda")
        self.assertFalse(layer.GetPrimAtPath("/root"))
        rootSpec = Sdf.CreatePrimInLayer(layer, '/root')
        # Must return new prim spec
        self.assertTrue(rootSpec)
        # Prim spec must match what we retrieve via namespace
        self.assertEqual(rootSpec, layer.GetPrimAtPath('/root'))
        with self.assertRaises(Tf.ErrorException):
            # Must fail with non-prim path
            Sdf.CreatePrimInLayer(layer, '/root.property')
        # Must be able to create variants
        variantSpec = Sdf.CreatePrimInLayer(layer, '/root{x=y}')
        self.assertTrue(variantSpec)
        self.assertEqual(variantSpec, layer.GetPrimAtPath('/root{x=y}'))
        # New variant names use prepend
        self.assertTrue('x' in rootSpec.variantSetNameList.prependedItems)
        self.assertTrue(len(rootSpec.variantSetNameList.addedItems) == 0)

    def test_CreatePropertyInLayer(self):
        layer = Sdf.Layer.CreateAnonymous(".usda")

        # Test creating attribute in layer
        attr = Sdf.CreatePrimAttributeInLayer(layer=layer,
            attrPath='/prim.attr', typeName=Sdf.ValueTypeNames.Float)
        self.assertEqual(attr.name, "attr")
        prim = layer.GetPrimAtPath('/prim')
        self.assertEqual(attr.owner, prim)
        self.assertTrue(attr in prim.properties)
        self.assertEqual(attr.variability, Sdf.VariabilityVarying)
        self.assertEqual(attr.custom, False)

        # Test creating attribute (no handle) in layer
        self.assertTrue(Sdf.JustCreatePrimAttributeInLayer(
            layer=layer, attrPath='/just/an.attributeSpec',
            typeName=Sdf.ValueTypeNames.Float))
        attr2 = layer.GetAttributeAtPath('/just/an.attributeSpec')
        self.assertEqual(attr2.name, 'attributeSpec')
        self.assertEqual(attr2.typeName, Sdf.ValueTypeNames.Float)
        prim = layer.GetPrimAtPath('/just/an')
        self.assertEqual(attr2.owner, prim)
        self.assertTrue(attr2 in prim.properties)
        self.assertTrue(attr2.name in prim.properties)
        self.assertEqual(prim.properties[0], attr2)
        self.assertEqual(prim.properties[attr2.name], attr2)
        self.assertEqual(attr2.variability, Sdf.VariabilityVarying)
        self.assertEqual(prim.properties[0].custom, False)

        self.assertTrue(Sdf.JustCreatePrimAttributeInLayer(
            layer=layer, attrPath='/just/another.attributeSpec',
            typeName=Sdf.ValueTypeNames.Int,
            variability=Sdf.VariabilityUniform,
            isCustom=True))
        attr3 = layer.GetAttributeAtPath('/just/another.attributeSpec')
        self.assertEqual(attr3.name, 'attributeSpec')
        self.assertEqual(attr3.typeName, Sdf.ValueTypeNames.Int)
        prim = layer.GetPrimAtPath('/just/another')
        self.assertEqual(attr3.owner, prim)
        self.assertTrue(attr3 in prim.properties)
        self.assertTrue(attr3.name in prim.properties)
        self.assertEqual(prim.properties[0], attr3)
        self.assertEqual(prim.properties[attr2.name], attr3)
        self.assertEqual(attr3.variability, Sdf.VariabilityUniform)
        self.assertEqual(prim.properties[0].custom, True)

        # Test creating relationship in layer
        rel = Sdf.CreateRelationshipInLayer(layer=layer,
            relPath='/prim.rel')
        self.assertEqual(rel.name, "rel")
        prim = layer.GetPrimAtPath('/prim')
        self.assertEqual(rel.owner, prim)
        self.assertTrue(rel in prim.properties)
        self.assertEqual(rel.variability, Sdf.VariabilityVarying)
        self.assertEqual(rel.custom, False)

        # Test creating relationship (no handle) in layer
        self.assertTrue(Sdf.JustCreateRelationshipInLayer(layer=layer,
            relPath="/just/prim.rel"))
        rel2 = layer.GetRelationshipAtPath('/just/prim.rel')
        self.assertEqual(rel2.name, 'rel')
        prim = layer.GetPrimAtPath('/just/prim')
        self.assertEqual(rel2.owner, prim)
        self.assertTrue(rel2 in prim.properties)
        self.assertTrue(rel2.name in prim.properties)
        self.assertEqual(prim.properties[0], rel2)
        self.assertEqual(prim.properties[rel2.name], rel2)
        self.assertEqual(rel2.variability, Sdf.VariabilityVarying)
        self.assertEqual(prim.properties[0].custom, False)

    def test_ReloadAfterSetIdentifier(self):
        layer = Sdf.Layer.CreateNew('TestReloadAfterSetIdentifier.usda')
        
        # CreateNew creates a new empty layer on disk. Modifying it and
        # then reloading should reset the layer back to its original
        # empty state.
        prim = Sdf.CreatePrimInLayer(layer, '/test')
        self.assertTrue(layer.Reload())
        self.assertFalse(prim)

        # However, changing a layer's identifier does not immediately
        # save the layer under its new filename. Because of that, there's
        # nothing for Reload to reload from, so it does nothing.
        prim = Sdf.CreatePrimInLayer(layer, '/test')
        layer.identifier = 'TestReloadAfterSetIdentifier_renamed.usda'
        self.assertFalse(layer.Reload())
        self.assertTrue(prim)

    def test_DirtinessAfterSetIdentifier(self):
        for ext in ['usda', 'usdc']:
            origName = 'TestDirtinessAfterSetIdentifier.' + ext
            newName = 'TestDirtinessAfterSetIdentifier-renamed.' + ext

            for filename in [origName, newName]:
                if os.path.isfile(filename):
                    os.remove(filename)

            def _TestWithPrim(primPath):
                # Create a new layer with the specified prim and verify that we
                # can save it out to disk.
                layer = Sdf.Layer.CreateNew(origName)
                prim = Sdf.CreatePrimInLayer(layer, primPath)
                self.assertTrue(layer.Save())
                self.assertTrue(os.path.exists(origName))
                self.assertFalse(layer.dirty)

                # Now change the layer's identifier and verify that we can
                # save it out to its new location even though the contents have
                # not changed.
                layer.identifier = newName
                self.assertTrue(layer.dirty)
                self.assertTrue(layer.Save())
                self.assertTrue(os.path.exists(newName))

                self.assertEqual(
                    layer.ExportToString(),
                    Sdf.Layer.OpenAsAnonymous(newName).ExportToString())

            # This function will create a layer with the specified prim, change
            # its identifier, then write the layer out to the new location.
            # The first time through, there will be no file on disk at the
            # new location.
            _TestWithPrim('/test')

            # The layer written out at the new location now exists for the
            # second time through. This verifies that saving the layer still
            # works as expected even if a file already exists at intended
            # location.
            _TestWithPrim('/test_2')

    def test_SaveUnreadContentAfterSetIdentifier(self):
        # A layer whose data streams -- in practice a crate layer -- holds
        # values it has not read yet as offsets into the asset it was opened
        # from. Saving after SetIdentifier() must write those values to the new
        # asset rather than assume the new asset already contains them.
        #
        # The values must be arrays: small scalars and strings are rewritten
        # from memory regardless, so a test using only those passes even when
        # saving is broken.
        arrayValue = Vt.FloatArray([float(1000 + i) for i in range(4000)])
        sampleValue = Vt.FloatArray([float(5000 + i) for i in range(4000)])

        origName = 'TestSaveUnreadContentAfterSetIdentifier.usdc'
        newName = 'TestSaveUnreadContentAfterSetIdentifier-renamed.usdc'

        def _Author(path, primPath, value, sample):
            layer = Sdf.Layer.CreateNew(path)
            prim = Sdf.CreatePrimInLayer(layer, primPath)
            prim.specifier = Sdf.SpecifierDef
            attr = Sdf.AttributeSpec(prim, 'points', Sdf.ValueTypeNames.FloatArray)
            attr.default = value
            if sample is not None:
                layer.SetTimeSample(attr.path, 2.0, sample)
            self.assertTrue(layer.Save())
            del layer

        def _TestWithPrim(primPath, createTarget):
            for filename in [origName, newName]:
                if os.path.isfile(filename):
                    os.remove(filename)

            _Author(origName, primPath, arrayValue, sampleValue)

            if createTarget:
                # Author the target with a much smaller value region, so that
                # saving the offsets from origName into it would read the wrong
                # bytes rather than happening to land on equivalent ones.
                _Author(newName, '/other',
                        Vt.FloatArray([float(7 + i) for i in range(8)]), None)

            # Open the layer fresh so that no value has been read; each is
            # still just an offset into origName.
            layer = Sdf.Layer.FindOrOpen(origName)
            self.assertTrue(layer)
            streamsData = layer.StreamsData()
            isDetached = layer.IsDetached()

            layer.identifier = newName
            self.assertTrue(layer.Save())
            self.assertTrue(os.path.exists(newName))
            self.assertFalse(layer.dirty)

            # Saving moves the backing store but must not change whether the
            # layer streams or is detached.
            self.assertEqual(layer.StreamsData(), streamsData)
            self.assertEqual(layer.IsDetached(), isDetached)

            # Verify the content that landed on disk, reading it through a
            # separate layer so we do not see this layer's in-memory state.
            onDisk = Sdf.Layer.OpenAsAnonymous(newName)
            attrPath = Sdf.Path(primPath).AppendProperty('points')
            self.assertEqual(onDisk.GetAttributeAtPath(attrPath).default,
                             arrayValue)
            self.assertEqual(onDisk.QueryTimeSample(attrPath, 2.0), sampleValue)

        # Nothing exists at the new location.
        _TestWithPrim('/test', createTarget=False)

        # A different layer already exists at the new location. Saving must
        # replace it wholesale rather than write only part of the layer over it.
        _TestWithPrim('/test_2', createTarget=True)

    # Saving a crate layer back to the asset it was read from updates that asset
    # in place, which the filesystem resolver implements by reopening the file
    # "rb+" (TfSafeOutputFile::Update) rather than writing a sibling temporary
    # file and renaming it over the destination (TfSafeOutputFile::Replace).  So
    # the destination's inode is preserved by an incremental save and replaced by
    # a complete rewrite, which is the only externally visible difference between
    # the two -- both produce correct content.
    #
    # This couples the test to the resolver's write modes, so it is only run for
    # a filesystem-backed resolver on a platform where inodes are meaningful.
    @unittest.skipIf(platform.system() == 'Windows', 'inodes are POSIX-specific')
    def test_SaveToBackingAssetIsIncremental(self):
        arrayValue = Vt.FloatArray([float(1000 + i) for i in range(4000)])

        # Both extensions must be covered: a .usd layer reaches crate through
        # SdfUsdFileFormat, which has to forward the in-place save on rather than
        # fall back to writing a complete file.
        for ext in ['usdc', 'usd']:
            path = 'TestSaveToBackingAssetIsIncremental.' + ext
            if os.path.isfile(path):
                os.remove(path)

            layer = Sdf.Layer.CreateNew(path)
            prim = Sdf.CreatePrimInLayer(layer, '/test')
            prim.specifier = Sdf.SpecifierDef
            attr = Sdf.AttributeSpec(prim, 'points',
                                     Sdf.ValueTypeNames.FloatArray)
            attr.default = arrayValue
            self.assertTrue(layer.Save())
            del layer, prim, attr

            # Reopen so the array is still an offset into the file rather than a
            # value we hold in memory, then dirty the layer and save it back to
            # the same asset.
            layer = Sdf.Layer.FindOrOpen(path)
            self.assertTrue(layer)
            inodeBefore = os.stat(path).st_ino

            Sdf.CreatePrimInLayer(layer, '/test2').specifier = Sdf.SpecifierDef
            self.assertTrue(layer.dirty)
            self.assertTrue(layer.Save())
            self.assertFalse(layer.dirty)

            self.assertEqual(os.stat(path).st_ino, inodeBefore,
                             'saving %s back to its own asset rewrote the whole '
                             'file instead of updating it in place' % path)

            # The incremental save must still produce correct content.
            del layer
            onDisk = Sdf.Layer.OpenAsAnonymous(path)
            self.assertTrue(onDisk.GetPrimAtPath('/test2'))
            self.assertEqual(
                onDisk.GetAttributeAtPath('/test.points').default, arrayValue)

    @unittest.skipIf(platform.system() == 'Windows', 'inodes are POSIX-specific')
    def test_SaveAfterSetIdentifierIsCompleteRewrite(self):
        # The complement of test_SaveToBackingAssetIsIncremental: once
        # SetIdentifier has moved the destination away from the asset the layer
        # reads from, the save must write a complete new file. See the comment
        # there for why the inode is what distinguishes the two.
        arrayValue = Vt.FloatArray([float(1000 + i) for i in range(4000)])

        origName = 'TestSaveAfterSetIdentifierRewrite.usdc'
        newName = 'TestSaveAfterSetIdentifierRewrite-renamed.usdc'
        for filename in [origName, newName]:
            if os.path.isfile(filename):
                os.remove(filename)

        def _Author(path, primPath, value):
            layer = Sdf.Layer.CreateNew(path)
            prim = Sdf.CreatePrimInLayer(layer, primPath)
            prim.specifier = Sdf.SpecifierDef
            attr = Sdf.AttributeSpec(prim, 'points',
                                     Sdf.ValueTypeNames.FloatArray)
            attr.default = value
            self.assertTrue(layer.Save())

        _Author(origName, '/test', arrayValue)

        # Pre-create the destination with a much smaller value region. Without
        # this, offsets written from origName could land on equivalent bytes and
        # the content check below would pass even for an in-place save.
        _Author(newName, '/other',
                Vt.FloatArray([float(7 + i) for i in range(8)]))

        layer = Sdf.Layer.FindOrOpen(origName)
        self.assertTrue(layer)
        inodeBefore = os.stat(newName).st_ino

        layer.identifier = newName
        self.assertTrue(layer.Save())

        self.assertNotEqual(os.stat(newName).st_ino, inodeBefore,
                            'saving to a renamed layer updated the destination '
                            'in place instead of replacing it')

        del layer
        onDisk = Sdf.Layer.OpenAsAnonymous(newName)
        self.assertTrue(onDisk.GetPrimAtPath('/test'))
        self.assertFalse(onDisk.GetPrimAtPath('/other'))
        self.assertEqual(
            onDisk.GetAttributeAtPath('/test.points').default, arrayValue)

    def test_SaveStreamingFormatWithoutSaveToFile(self):
        # A streaming format that overrides only WriteToFile inherits
        # SdfFileFormat::SaveToFile, which forwards there, so it writes a
        # complete file on every save. That is correct whether or not the
        # destination is where the layer was read from; only a format that
        # reuses bytes already at the destination has to tell those apart.
        path = 'TestSaveStreamingFormat.test_streaming_format'
        if os.path.isfile(path):
            os.remove(path)

        layer = Sdf.Layer.CreateNew(path)
        self.assertTrue(layer)
        self.assertTrue(layer.StreamsData())
        self.assertTrue(layer.Save(force=True))
        self.assertTrue(os.path.exists(path))

        # Same again once the layer has been read rather than created, and with
        # the destination moved out from under it.
        del layer
        layer = Sdf.Layer.FindOrOpen(path)
        self.assertTrue(layer)

        renamed = 'TestSaveStreamingFormat-renamed.test_streaming_format'
        if os.path.isfile(renamed):
            os.remove(renamed)
        layer.identifier = renamed
        self.assertTrue(layer.Save())
        self.assertTrue(os.path.exists(renamed))

    def test_SetIdentifierCannotChangeFileFormat(self):
        # SetIdentifier does not change the layer's file format, so a Save()
        # afterwards writes the layer's current format under the new name. If
        # the new name would be read as a different format, that file could not
        # be read back, so SetIdentifier rejects it. Export() is the way to
        # write a layer in a different format.
        def _Author(path, args=None):
            layer = (Sdf.Layer.CreateNew(path, args) if args
                     else Sdf.Layer.CreateNew(path))
            Sdf.CreatePrimInLayer(layer, '/test').specifier = Sdf.SpecifierDef
            self.assertTrue(layer.Save())
            return layer

        def _Cleanup(*paths):
            for path in paths:
                if os.path.isfile(path):
                    os.remove(path)

        def _HasTestPrim(path):
            # Hold the layer while querying it: spec handles go dormant once
            # their layer is destroyed, so chaining off OpenAsAnonymous() would
            # report a missing prim even when the file is correct.
            onDisk = Sdf.Layer.OpenAsAnonymous(path)
            return bool(onDisk) and bool(onDisk.GetPrimAtPath('/test'))

        # Text and crate cannot be renamed to each other's extension.
        for fromExt, toExt in [('usda', 'usdc'), ('usdc', 'usda')]:
            src = 'TestSetIdentifierFormat.' + fromExt
            dst = 'TestSetIdentifierFormat-renamed.' + toExt
            _Cleanup(src, dst)

            layer = _Author(src)
            originalIdentifier = layer.identifier
            with self.assertRaises(Tf.ErrorException):
                layer.identifier = dst

            # The layer is unchanged and still saveable under its own name.
            self.assertEqual(layer.identifier, originalIdentifier)
            self.assertEqual(layer.GetFileFormat().formatId, fromExt)
            self.assertTrue(layer.Save(force=True))
            self.assertFalse(os.path.exists(dst))
            del layer

        # .usd reads both text and crate, so retargeting to .usd is allowed in
        # either direction, and the result must be readable.
        for fromExt in ['usda', 'usdc']:
            src = 'TestSetIdentifierToUsd.' + fromExt
            dst = 'TestSetIdentifierToUsd-renamed.usd'
            _Cleanup(src, dst)

            layer = _Author(src)
            layer.identifier = dst
            self.assertTrue(layer.Save())
            self.assertTrue(_HasTestPrim(dst))
            del layer

        # A .usd layer written as text may be retargeted to .usda, but not to
        # .usdc: what matters is the encoding on disk, not the extension.
        src = 'TestSetIdentifierUsdAsText.usd'
        _Cleanup(src, 'TestSetIdentifierUsdAsText-renamed.usda',
                 'TestSetIdentifierUsdAsText-renamed.usdc')

        layer = _Author(src, {'format': 'usda'})
        with self.assertRaises(Tf.ErrorException):
            layer.identifier = 'TestSetIdentifierUsdAsText-renamed.usdc'
        layer.identifier = 'TestSetIdentifierUsdAsText-renamed.usda'
        self.assertTrue(layer.Save())
        self.assertTrue(_HasTestPrim('TestSetIdentifierUsdAsText-renamed.usda'))

        # An anonymous layer has no file to inspect, so the check falls back to
        # the formats' claimed extensions. Giving an anonymous crate layer a
        # .usda identifier would otherwise write crate content to a .usda file
        # and report success.
        _Cleanup('TestSetIdentifierAnonCrate.usda')
        anon = Sdf.Layer.CreateAnonymous('.usdc')
        Sdf.CreatePrimInLayer(anon, '/test').specifier = Sdf.SpecifierDef
        with self.assertRaises(Tf.ErrorException):
            anon.identifier = 'TestSetIdentifierAnonCrate.usda'
        self.assertFalse(os.path.exists('TestSetIdentifierAnonCrate.usda'))

        # Same format is still fine, which is the common case for naming an
        # anonymous layer (see test_SetIdentifierAnonymousLayer).
        _Cleanup('TestSetIdentifierAnonCrate.usdc')
        anon.identifier = 'TestSetIdentifierAnonCrate.usdc'
        self.assertTrue(anon.Save())
        self.assertTrue(_HasTestPrim('TestSetIdentifierAnonCrate.usdc'))

    def test_VariantInertness(self):
        layer = Sdf.Layer.CreateAnonymous(".usda")
        layer.ImportFromString(
'''#usda 1.0
over "test"
{
    variantSet "vars" = {
        "off" {
        }
        "render" (
            payload = @foobar@
        ) {
        }
    }

    variantSet "empty" = {
        "nothing" {
        }
    }
}
''')
        self.assertTrue(layer.GetPrimAtPath('/test{vars=off}').isInert)
        self.assertFalse(layer.GetPrimAtPath('/test{vars=render}').isInert)
        self.assertFalse(layer.GetObjectAtPath('/test{empty=}').isInert)
        self.assertFalse(layer.GetObjectAtPath('/test{vars=}').isInert)

        # XXX this will have to be fixed up when bug PRES-82547 is fixed.
        # Possibly by deleting this case, if we decide that empty variant set
        # specs are not allowed.
        emptySet = layer.GetObjectAtPath('/test{empty=}')
        emptySet.RemoveVariant(layer.GetObjectAtPath('/test{empty=nothing}'))
        self.assertTrue(emptySet.isInert)

    def test_FileFormatTargets(self):
        # Export a dummy layer that we can try to open below.
        Sdf.Layer.CreateAnonymous().Export('dummy.test_target_format')

        # Opening a layer with the primary format target specified should
        # give the same layer as opening the layer with no target specified.
        # Note that the target argument does not show up in the identifier
        # in this case.
        layerA = Sdf.Layer.FindOrOpen(
            'dummy.test_target_format', args={'target':'A'})
        self.assertTrue(layerA)
        self.assertTrue('target=A' not in layerA.identifier)
        self.assertTrue('target' not in layerA.GetFileFormatArguments())
        self.assertEqual(
            layerA.GetFileFormat(),
            Sdf.FileFormat.FindById('test_target_format_A'))

        layerA2 = Sdf.Layer.FindOrOpen('dummy.test_target_format')
        self.assertTrue(layerA2)
        self.assertEqual(layerA, layerA2)

        # Opening a layer with another target specified should yield
        # a different layer, since this is a invoking a different file
        # format.
        layerB = Sdf.Layer.FindOrOpen(
            'dummy.test_target_format', args={'target':'B'})
        self.assertTrue(layerB)
        self.assertTrue('target=B' in layerB.identifier)
        self.assertTrue('target' in layerB.GetFileFormatArguments())
        self.assertEqual(
            layerB.GetFileFormat(),
            Sdf.FileFormat.FindById('test_target_format_B'))
        self.assertNotEqual(layerA, layerB)

        # Saving changes to both layers should be allowed. However, there
        # is no built-in synchronization so if both layers end up writing
        # to the same file they may stomp over each other.
        layerA.documentation = "From layerA"
        self.assertTrue(layerA.Save())

        layerB.documentation = "From layerB"
        self.assertTrue(layerB.Save())

        # Creating a new layer with a file format target should work. Since
        # the specified target is the primary format target, it does not
        # show up in the identifier.
        newLayerA = Sdf.Layer.CreateNew(
            'new_layer.test_target_format', args={'target':'A'})
        self.assertTrue(newLayerA)
        self.assertTrue('target=A' not in newLayerA.identifier)
        self.assertTrue('target' not in newLayerA.GetFileFormatArguments())
        self.assertEqual(
            newLayerA.GetFileFormat(),
            Sdf.FileFormat.FindById('test_target_format_A'))

        # Creating a new layer without specifying a target will fail because
        # the layer we created above has the same identifier.
        with self.assertRaises(Tf.ErrorException):
            newLayerA2 = Sdf.Layer.CreateNew('new_layer.test_target_format')

        # However, creating a layer with a different target should work.
        newLayerB = Sdf.Layer.CreateNew(
            'new_layer.test_target_format', args={'target':'B'})
        self.assertTrue(newLayerB)
        self.assertTrue('target=B' in newLayerB.identifier)
        self.assertTrue('target' in newLayerB.GetFileFormatArguments())
        self.assertEqual(
            newLayerB.GetFileFormat(),
            Sdf.FileFormat.FindById('test_target_format_B'))
        self.assertNotEqual(newLayerA, newLayerB)

        # Looking up these newly-created layers with and without
        # arguments should work as expected.
        self.assertEqual(
            newLayerA, Sdf.Layer.Find('new_layer.test_target_format'))
        self.assertEqual(
            newLayerA,
            Sdf.Layer.Find('new_layer.test_target_format',
                           args={'target':'A'}))
        self.assertEqual(
            newLayerB,
            Sdf.Layer.Find('new_layer.test_target_format',
                           args={'target':'B'}))

    def test_OpenCloseThreadSafety(self):
        import concurrent.futures
        PATH = "testSdfLayer_OpenCloseThreadSafety.usda"
        OPENS = 25
        WORKERS = 16
        ITERATIONS = 10
        layer = Sdf.Layer.CreateNew(PATH)
        layer.Save()
        del layer

        for _ in range(ITERATIONS):
            with (concurrent.futures.ThreadPoolExecutor(
                    max_workers=WORKERS)) as executor:
                futures = [
                    executor.submit(
                        lambda: bool(Sdf.Layer.FindOrOpen(PATH)))
                    for _ in range(OPENS)]
                completed = sum(1 if f.result() else 0 for f in
                                concurrent.futures.as_completed(futures))
            self.assertEqual(completed, OPENS)
    
    def test_DefaultPrim(self):
        layer = Sdf.Layer.CreateAnonymous(".usda")
        
        # Set defaultPrim
        layer.defaultPrim = '/foo'
        self.assertEqual(layer.GetDefaultPrimAsPath(), '/foo')

        # Set the defaultPrim by name, should return path
        layer.defaultPrim = 'bar'
        Sdf.CreatePrimInLayer(layer, '/bar')
        self.assertEqual(layer.GetDefaultPrimAsPath(), '/bar')

        # Set sub-root prims as default, should return path
        layer.defaultPrim = 'foo/bar'
        Sdf.CreatePrimInLayer(layer, '/foo/bar')
        self.assertEqual(layer.GetDefaultPrimAsPath(), '/foo/bar')

        # Set invalid prim path as default, should return empty path
        layer.defaultPrim = 'foo.bar'
        self.assertEqual(layer.GetDefaultPrimAsPath(), '')
        # Set invalid path as default, should return empty path
        layer.defaultPrim = '//'
        self.assertEqual(layer.GetDefaultPrimAsPath(), '')
        layer.defaultPrim = ''
        self.assertEqual(layer.GetDefaultPrimAsPath(), '')

        # Try layer-level authoring API.
        self.assertTrue(layer.HasDefaultPrim())
        layer.ClearDefaultPrim()
        self.assertFalse(layer.HasDefaultPrim())

        # Test static defaultPrim token to path conversion functions
        
        # Absolute path string tokens 
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimTokenToPath('/foo'), 
            Sdf.Path('/foo'))
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimTokenToPath('/foo/bar'), 
            Sdf.Path('/foo/bar'))

        # Relative path string tokens
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimTokenToPath('foo'), 
            Sdf.Path('/foo'))
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimTokenToPath('foo/bar'), 
            Sdf.Path('/foo/bar'))
        
        # Invalid non-prim path tokens
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimTokenToPath('/foo.prop'), 
            Sdf.Path())
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimTokenToPath('/'), 
            Sdf.Path())

        # Test static defaultPrim path to token conversion functions

        # Absolute paths. Roots paths convert to just name token. Non-root
        # paths convert to absolute path token.
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimPathToToken(Sdf.Path('/foo')), 
            'foo')
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimPathToToken(Sdf.Path('/foo/bar')), 
            '/foo/bar')

        # Relative paths. Produce the exact same tokens as absolute paths.
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimPathToToken(Sdf.Path('foo')), 
            'foo')
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimPathToToken(Sdf.Path('foo/bar')), 
            '/foo/bar')
        
        # Non-prim paths produce empty tokens.
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimPathToToken(Sdf.Path('/foo.prop')), 
            '')
        self.assertEqual(
            Sdf.Layer.ConvertDefaultPrimPathToToken(Sdf.Path.absoluteRootPath), 
            '')

if __name__ == "__main__":
    unittest.main()
