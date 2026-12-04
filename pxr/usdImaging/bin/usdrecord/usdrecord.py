#!/pxrpythonsubst
#
# Copyright 2019 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.
#

from pxr import Ar
from pxr import Usd
from pxr import UsdGeom, UsdRender, UsdHydra
from pxr import Sdf
from pxr import UsdUtils, UsdAppUtils
from pxr import Tf

import argparse
import os
import sys


def _Msg(msg):
    sys.stdout.write(msg + '\n')

def _Err(msg):
    sys.stderr.write(msg + '\n')

def _SetupOpenGLContext(width=100, height=100):
    try:
        from PySide6.QtOpenGLWidgets import QOpenGLWidget
        from PySide6.QtOpenGL import QOpenGLFramebufferObject
        from PySide6.QtOpenGL import QOpenGLFramebufferObjectFormat
        from PySide6.QtCore import QSize
        from PySide6.QtGui import QOffscreenSurface
        from PySide6.QtGui import QOpenGLContext
        from PySide6.QtGui import QSurfaceFormat
        from PySide6.QtWidgets import QApplication
        PySideModule = 'PySide6'
    except ImportError:
        from PySide2 import QtOpenGL
        from PySide2.QtWidgets import QApplication
        PySideModule = 'PySide2'

    application = QApplication(sys.argv)

    if PySideModule == 'PySide6':
        glFormat = QSurfaceFormat()
        glFormat.setSamples(4)

        # Create an off-screen surface and bind a gl context to it.
        glWidget = QOffscreenSurface()
        glWidget.setFormat(glFormat)
        glWidget.create()

        glWidget._offscreenContext = QOpenGLContext()
        glWidget._offscreenContext.setFormat(glFormat)
        glWidget._offscreenContext.create()

        glWidget._offscreenContext.makeCurrent(glWidget)

        # Create and bind a framebuffer for the frameRecorder's present task.
        # Since the frameRecorder uses AOVs directly, this is just
        # a 1x1 default format FBO.
        glFBOFormat = QOpenGLFramebufferObjectFormat()
        glWidget._fbo = QOpenGLFramebufferObject(QSize(1, 1), glFBOFormat)
        glWidget._fbo.bind()

    else:
        glFormat = QtOpenGL.QGLFormat()
        glFormat.setSampleBuffers(True)
        glFormat.setSamples(4)
        glWidget = QtOpenGL.QGLWidget(glFormat)

        glWidget.setFixedSize(width, height)

        # note that we need to bind the gl context here, instead of explicitly
        # showing the glWidget. Binding the gl context will make sure
        # framebuffer is ready for gl operations.
        glWidget.makeCurrent()

    return glWidget

class _TraceScope:
    """Context manager for a named trace scope. No-op if collector is None."""
    def __init__(self, name, collector):
        self._name = name
        self._collector = collector
    def __enter__(self):
        if self._collector:
            self._collector.BeginEvent(self._name)
        return self
    def __exit__(self, *args):
        if self._collector:
            self._collector.EndEvent(self._name)
        return False


def _DumpMallocTags(stage, contextStr):
    if not Tf.MallocTag.IsInitialized():
        _Msg("Unable to accumulate memory usage since the Pxr MallocTag "
            "system was not initialized")
        return

    callTree = Tf.MallocTag.GetCallTree()
    memInMb = Tf.MallocTag.GetTotalBytes() / (1024.0 * 1024.0)

    import os.path as path
    import tempfile
    layerName = path.basename(stage.GetRootLayer().identifier)
    # CallTree.Report() gives us the most informative (and processable)
    # form of output, but it only accepts a fileName argument.  So we
    # use NamedTemporaryFile just to get a filename.
    statsFile = tempfile.NamedTemporaryFile(
        prefix=layerName+'.',
        suffix='.mallocTag',
        delete=False)
    statsFile.close()
    reportName = statsFile.name
    callTree.Report(reportName)
    _Msg("Memory consumption of %s for %s is %d Mb" %
        (contextStr, layerName, memInMb))
    _Msg("For detailed analysis, see " + reportName)

def _WriteTraceForPhase(traceCollector, traceFormat, traceToFile, phaseName):
    """Write a trace file for phaseName, then clear the collector and reporter.

    This bounds memory usage when --splitTraces is used: each phase's events
    are flushed to disk and discarded before the next phase starts collecting.
    """
    from pxr import Trace
    traceCollector.enabled = False
    base, ext = os.path.splitext(traceToFile)
    path = '{}.{}{}'.format(base, phaseName, ext)
    if traceFormat == 'trace':
        Trace.Reporter.globalReporter.Report(path)
    elif traceFormat == 'chrome':
        Trace.Reporter.globalReporter.ReportChromeTracingToFile(path)
    Trace.Reporter.globalReporter.ClearTree()
    traceCollector.Clear()
    traceCollector.enabled = True


def _JoinDelegateOptionsValue(argv):
    """
    Returns argv with `--delegate-options "VALUE"` rewritten as
    `--delegate-options="VALUE"`.

    When the string value passed to `--delegate-options` begins with a `-`, it
    may be interpreted by argparse as a top-level option flag instead of a value
    despite being in quotes, having spaces, and being positioned after a flag
    that takes an argument. So we must pre-process the unparsed args to convert
    the `--delegate-options "value"` form into the `--delegate-options="value"`
    form to prevent this kind of mis-parse. (We also handle the abbreviated
    `--delegate` form argparse also accepts.)
    """
    joined = []
    i = 0
    while i < len(argv):
        if argv[i] in ['--delegate-options', '--delegate'] and i + 1 < len(argv):
            joined.append('--delegate-options=' + argv[i + 1])
            i += 2
        else:
            joined.append(argv[i])
            i += 1
    return joined

def main() -> int:
    programName = os.path.basename(sys.argv[0])
    parser = argparse.ArgumentParser(prog=programName,
        description='Generates images from a USD file')

    # Positional (required) arguments.
    parser.add_argument('usdFilePath', action='store', type=str,
        help='USD file to record')
    parser.add_argument('outputImagePath', action='store', type=str,
        help=(
            'Output image path. For frame ranges, the path must contain '
            'exactly one frame number placeholder of the form "###" or '
            '"###.###". Note that the number of hash marks is variable in '
            'each group.'))

    # Optional arguments.
    parser.add_argument('--mask', action='store', type=str,
        dest='populationMask', metavar='PRIMPATH[,PRIMPATH...]',
        help=(
            'Limit stage population to these prims, their descendants and '
            'ancestors. To specify multiple paths, either use commas with no '
            'spaces or quote the argument and separate paths by commas and/or '
            'spaces.'))

    parser.add_argument('--purposes', action='store', type=str,
        dest='purposes', metavar='PURPOSE[,PURPOSE...]', default='proxy',
        help=(
            'Specify which UsdGeomImageable purposes should be included '
            'in the renders.  The "default" purpose is automatically included, '
            'so you need specify only the *additional* purposes.  If you want '
            'more than one extra purpose, either use commas with no spaces or '
            'quote the argument and separate purposes by commas and/or spaces.'))

    parser.add_argument('--sessionLayer', action='store', type=str,
        dest='sessionLayerPath', metavar='SESSIONLAYER',
        help=("If specified, the stage will be opened with the "
              "'sessionLayer' in place of the default anonymous layer."))

    # Note: The argument passed via the command line (disableGpu) is inverted
    # from the variable in which it is stored (gpuEnabled).
    parser.add_argument('--disableGpu', action='store_false',
        dest='gpuEnabled',
        help=(
            'Indicates if the GPU should not be used for rendering. If set '
            'this not only restricts renderers to those which only run on '
            'the CPU, but additionally it will prevent any tasks that require '
            'the GPU from being invoked.'))

    # Note: The argument passed via the command line (disableDrawMode) is
    # inverted from the variable in which it is stored (drawModeEnabled).
    parser.add_argument('--disableDrawMode', action='store_false',
        dest='drawModeEnabled',
        help=(
            "Disables support for USD draw modes. If set, UsdGeomModelAPI's "
            'draw modes will be ignored, and no geometry will be replaced '
            'with a draw mode standin. Everything will render as if '
            'applyDrawMode = false.'))

    # Note: The argument passed via the command line (disableCameraLight)
    # is inverted from the variable in which it is stored (cameraLightEnabled)
    parser.add_argument('--disableCameraLight', action='store_false',
        dest='cameraLightEnabled',
        help=(
            'Indicates if the default camera lights should not be used '
            'for rendering.'))

    parser.add_argument('--resolverContext',
        dest='resolverContext',
        choices=['root', 'inherit'],
        default='root',
        help=(
            'Indicates which resolver context to use. '
            'Choosing "root" will create a resolver based on the '
            'rootLayer. Choosing "inherit" will inherit the '
            'incoming resolver from the environment.'))

    UsdAppUtils.cameraArgs.AddCmdlineArgs(parser)
    UsdAppUtils.framesArgs.AddCmdlineArgs(parser)
    UsdAppUtils.complexityArgs.AddCmdlineArgs(parser)
    UsdAppUtils.colorArgs.AddCmdlineArgs(parser)
    UsdAppUtils.rendererArgs.AddCmdlineArgs(parser)

    parser.add_argument('--imageWidth', '-w', action='store', type=int,
        default=960,
        help=(
            'Width of the output image. The height will be computed from this '
            'value and the camera\'s aspect ratio (default=%(default)s). '
            'Note that this only affects the command-line output image; '
            'it does not affect any render products in scene description.'))

    parser.add_argument('--enableDomeLightVisibility', action='store_true',
        dest='domeLightVisibility',
        help=('Show the dome light background in the rendered output.  '
            'If this option is not included and there is a dome light in '
            'the stage, the IBL from it will be used for lighting but not '
            'drawn into the background.'))

    parser.add_argument('--renderPassPrimPath', '-rp', action='store', 
        type=str, dest='rpPrimPath', 
        help=(
            'Specify the RenderPass prim to use. This overrides any '
            'renderSettingsPrimPath specified in stage metadata.'))

    parser.add_argument('--renderSettingsPrimPath', '-rs', action='store', 
        type=str, dest='rsPrimPath', 
        help=(
            'Specify the RenderSettings prim to use. This overrides any '
            'renderSettingsPrimPath specified in stage metadata.'))

    parser.add_argument('--traceToFile', action='store',
        type=str, dest='traceToFile', default=None,
        help=(
            'Start tracing at application startup and '
            'write --traceFormat specified format output to the '
            'specified trace file when the application quits'))

    parser.add_argument('--traceFormat', action='store',
        type=str, dest='traceFormat', default='chrome',
        choices=['chrome', 'trace'],
        help=(
            'Output format for trace file specified by '
            '--traceToFile. \'chrome\' files can be read in '
            'chrome, \'trace\' files are simple text reports. '
            '(default=%(default)s)'))

    parser.add_argument('--splitTraces', action='store_true',
        dest='splitTraces', default=False,
        help=(
            'When used with --traceToFile, write a separate trace file '
            'for each major phase (stage open, hydra_setup, frame N) instead of one '
            'combined file. The collector is cleared between phases to '
            'bound memory usage. File names are derived from --traceToFile '
            'with the phase name inserted before the extension, e.g. '
            'foo.trace becomes foo.stage_open.trace, foo.hydra_setup.trace and '
            'foo.frame_N.trace.'))

    parser.add_argument('--memstats', action='store_true',
        default=False, dest='memstats',
        help=(
            'Use the Pxr MallocTags memory accounting system to profile '
            'USD, saving results to a tmp file, with a summary to the console. '
            'Will have no effect if MallocTags are not supported in the '
            'USD installation.'))

    parser.add_argument('--abortOnError', action='store_true',
        default=False, dest='abortOnError',
        help=(
            'Abort recording and return a non-zero exit code if a Tf '
            'error is raised during rendering.'))

    parser.add_argument('--delegate-options', action='store',
        type=str, dest='delegateOptions', default='',
        help=(
            'String of command line options to pass directly to the '
            'render delegate. Supported options vary by render delegate and '
            'parsing them is the render delegate\'s responsibility.'))

    args = parser.parse_args(_JoinDelegateOptionsValue(sys.argv[1:]))

    args.imageWidth = max(args.imageWidth, 1)

    purposes = args.purposes.replace(',', ' ').split()

    # Track allocations
    if args.memstats:
        Tf.MallocTag.Initialize()

    # Begin tracing
    traceCollector = None
    if args.traceToFile:
        from pxr import Trace
        traceCollector = Trace.Collector()
        traceCollector.enabled = True

    # Load the root layer.
    with _TraceScope('Open Root Layer', traceCollector):
        rootLayer = Sdf.Layer.FindOrOpen(args.usdFilePath)
    if not rootLayer:
        _Err('Could not open layer: %s' % args.usdFilePath)
        return 1

    # Load the session layer.
    if args.sessionLayerPath:
        sessionLayer = Sdf.Layer.FindOrOpen(args.sessionLayerPath)
        if not sessionLayer:
            _Err('Could not open layer: %s' % args.sessionLayerPath)
            return 1
    else:
        sessionLayer = Sdf.Layer.CreateAnonymous()

    # Create the proper resolver to pass to the usd stage.
    resolver = Ar.GetResolver()
    if args.resolverContext == 'inherit':
        resolverContext = resolver.CreateDefaultContext()
    else:
        resolverContext = resolver.CreateDefaultContextForAsset(args.usdFilePath)

    # Open the USD stage, using a population mask if paths were given.
    with _TraceScope('Open Stage', traceCollector):
        if args.populationMask:
            populationMaskPaths = args.populationMask.replace(',', ' ').split()

            populationMask = Usd.StagePopulationMask()
            for maskPath in populationMaskPaths:
                populationMask.Add(maskPath)

            usdStage = Usd.Stage.OpenMasked(rootLayer, sessionLayer, resolverContext, populationMask)
        else:
            usdStage = Usd.Stage.Open(rootLayer, sessionLayer, resolverContext)

    if not usdStage:
        _Err('Could not open USD stage: %s' % args.usdFilePath)
        return 1

    if traceCollector and args.splitTraces:
        _WriteTraceForPhase(traceCollector, args.traceFormat,
                            args.traceToFile, 'stage_open')

    UsdAppUtils.framesArgs.ValidateCmdlineArgs(parser, args, usdStage,
        frameFormatArgName='outputImagePath')

    # Get the RenderSettings Prim Path.
    # It may be specified directly (--renderSettingsPrimPath),
    # via a render pass (--renderPassPrimPath),
    # or by stage metadata (renderSettingsPrimPath).
    if args.rsPrimPath and args.rpPrimPath:
        _Err('Cannot specify both --renderSettingsPrimPath and '
             '--renderPassPrimPath')
        return 1
    if args.rpPrimPath:
        # A pass was specified, so next we get the associated settings prim.
        renderPass = UsdRender.Pass(usdStage.GetPrimAtPath(args.rpPrimPath))
        if not renderPass:
            _Err('Unknown render pass <{}>'.format(args.rpPrimPath))
            return 1
        sourceRelTargets = renderPass.GetRenderSourceRel().GetTargets()
        if not sourceRelTargets:
            _Err('Render source not authored on {}'.format(args.rpPrimPath))
            return 1
        args.rsPrimPath = sourceRelTargets[0]
        if len(sourceRelTargets) > 1:
            Tf.Warn('Render pass <{}> has multiple targets; using <{}>'.
                format(args.rpPrimPath, args.rsPrimPath))
    if not args.rsPrimPath:
        # Fall back to stage metadata.
        args.rsPrimPath = usdStage.GetMetadata('renderSettingsPrimPath')

    # Get the camera.
    usdCamera = None
    # If a camera was specified directly, use that.
    if args.camera:
        usdCamera = UsdAppUtils.GetCameraAtPath(usdStage, args.camera)
    # If render settings were specified, use the associated camera.
    if not usdCamera and args.rsPrimPath:
        rs = UsdRender.Settings(usdStage.GetPrimAtPath(args.rsPrimPath))
        if rs:
            cameraTargets = rs.GetCameraRel().GetTargets()
            if len(cameraTargets) == 1:
                usdCamera = UsdGeom.Camera(
                    usdStage.GetPrimAtPath(cameraTargets[0]))
    # If no camera has been found, use the pipeline configured default.
    if not usdCamera:
        usdCamera = UsdAppUtils.GetCameraAtPath(usdStage,
            UsdUtils.GetPrimaryCameraName())

    if args.gpuEnabled:
        # UsdAppUtils.FrameRecorder will expect that an OpenGL context has
        # been created and made current if the GPU is enabled.
        #
        # Frame-independent initialization.
        # Note that the size of the widget doesn't actually affect the size of
        # the output image. We just pass it along for cleanliness.
        glWidget = _SetupOpenGLContext(args.imageWidth, args.imageWidth)

    # Determine Hydra renderer plugin to use. 
    rendererName = ''
    if args.rendererPlugin:
        # Renderer plugin was specified on the command-line.
        rendererName = args.rendererPlugin
    elif args.rpPrimPath:
        # Check render pass prim for a renderer plugin name.
        renderPass = UsdRender.Pass(usdStage.GetPrimAtPath(args.rpPrimPath))
        hydraAPI = UsdHydra.RenderPassAPI(renderPass)
        if hydraAPI:
            rendererName = hydraAPI.GetHydraRendererNameAttr().Get()
    rendererPluginId = UsdAppUtils.rendererArgs.GetPluginIdFromArgument(
        rendererName) or ''

    # Initialize FrameRecorder.
    # The trace scope below captures the cost of creating the renderer and
    # the scene index graph. However, because the USD stage isn't provided
    # until the Record() call, it does not capture the cost of processing the
    # USD stage.
    #
    with _TraceScope('Initialize FrameRecorder', traceCollector):
        frameRecorder = UsdAppUtils.FrameRecorder(
            rendererPluginId, args.gpuEnabled, args.drawModeEnabled,
        ["--delegate-options", args.delegateOptions] if args.delegateOptions else [])
        if args.rpPrimPath:
            frameRecorder.SetActiveRenderPassPrimPath(args.rpPrimPath)
        if args.rsPrimPath:
            frameRecorder.SetActiveRenderSettingsPrimPath(args.rsPrimPath)
        frameRecorder.SetImageWidth(args.imageWidth)
        frameRecorder.SetComplexity(args.complexity.value)
        frameRecorder.SetCameraLightEnabled(args.cameraLightEnabled)
        frameRecorder.SetColorCorrectionMode(args.colorCorrectionMode)
        frameRecorder.SetIncludedPurposes(purposes)
        frameRecorder.SetDomeLightVisibility(args.domeLightVisibility)
        frameRecorder.SetPrimaryCameraPrimPath(usdCamera.GetPath())

    if traceCollector and args.splitTraces:
        _WriteTraceForPhase(traceCollector, args.traceFormat,
                            args.traceToFile, 'hydra_setup')

    # XXX Disabled to reduce noise.
    # _Msg('Camera: %s' % usdCamera.GetPath().pathString)
    # _Msg('Renderer plugin: %s' % frameRecorder.GetCurrentRendererId())

    # Record requested frames.
    # The trace scope below captures the the bulk of the work involved:
    # - Traversal of the USD stage to generate Hydra added notices.
    # - Notice processing by scene indexes in the graph.
    # - Renderer execution (syncing prims and rendering).
    #
    for timeCode in args.frames:
        _Msg('Recording time code: %f' % timeCode)
        outputImagePath = args.outputImagePath.format(frame=timeCode)
        try:
            with _TraceScope('Record Frame %s' % timeCode, traceCollector):
                frameRecorder.Record(
                    usdStage, usdCamera, timeCode, outputImagePath)
        except Tf.ErrorException as e:
            if args.abortOnError:
                _Err("Recording aborted due to the following failure at "
                     "time code {0}: {1}".format(timeCode, str(e)))
                return 1
            else:
                # By default just print the errors and contine.
                _Msg("Errors encountered at time code {0}: "
                     "{1}".format(timeCode, str(e)))

        if traceCollector and args.splitTraces:
            _WriteTraceForPhase(traceCollector, args.traceFormat,
                                args.traceToFile,
                                'frame_{:d}'.format(int(timeCode)))

    # End tracing and report results.
    if traceCollector:
        traceCollector.enabled = False
        if not args.splitTraces:
            if args.traceFormat == 'trace':
                Trace.Reporter.globalReporter.Report(
                    args.traceToFile)
            elif args.traceFormat == 'chrome':
                Trace.Reporter.globalReporter.ReportChromeTracingToFile(
                    args.traceToFile)
            else:
                Tf.RaiseCodingError("Invalid trace format option provided: %s -"
                        "trace/chrome are the valid options" %
                        args.traceFormat)
    if args.memstats:
        _DumpMallocTags(usdStage, programName)

    # Release our reference to the frame recorder so it can be deleted before
    # the Qt stuff.
    frameRecorder = None

    return 0


if __name__ == '__main__':
    sys.exit(main())
