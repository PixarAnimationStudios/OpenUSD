//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/pxr.h"

#include "pxr/imaging/garch/glApi.h"

#include "pxr/usdImaging/usdImagingGL/unitTestGLDrawing.h"
#include "pxr/imaging/garch/glDebugWindow.h"

#include "pxr/imaging/hdSt/textureUtils.h"
#include "pxr/imaging/hio/image.h"
#include "pxr/imaging/hgi/hgi.h"
#include "pxr/imaging/hgi/texture.h"

#include "pxr/base/arch/attributes.h"
#include "pxr/base/gf/vec2i.h"
#include "pxr/base/trace/collector.h"
#include "pxr/base/trace/reporter.h"

#include "pxr/base/plug/registry.h"
#include "pxr/base/arch/systemInfo.h"
#include "pxr/base/tf/stringUtils.h"

#include "pxr/imaging/hd/dataSource.h"
#include "pxr/imaging/hd/sceneIndex.h"
#include "pxr/imaging/hd/sceneIndexPrimView.h"
#include "pxr/usd/sdf/path.h"

#include <stdio.h>
#include <stdarg.h>

#include <fstream>
#include <memory>
#include <sstream>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE


static void UsdImagingGL_UnitTestHelper_InitPlugins()
{
    // Unfortunately, in order to properly find plugins in our test setup, we
    // need to know where the test is running.
    std::string testDir = TfGetPathName(ArchGetExecutablePath());
    std::string pluginDir = TfStringCatPaths(testDir, 
            "UsdImagingPlugins/lib/UsdImagingTest.framework/Resources");
    printf("registering plugins in: %s\n", pluginDir.c_str());

    PlugRegistry::GetInstance().RegisterPlugins(pluginDir);
}

////////////////////////////////////////////////////////////

// Minimal raw-GL offscreen render target for the client-framebuffer
// present-output modes (-presentComposite / -presentDisabled).
class _OffscreenFramebuffer
{
public:
    _OffscreenFramebuffer()
        : _fbo(0), _colorTexture(0), _depthTexture(0)
        , _restoreReadFramebuffer(0), _restoreDrawFramebuffer(0)
    {}

    void Create(int width, int height) {
        _size = GfVec2i(width, height);

        glGenFramebuffers(1, &_fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, _fbo);

        glGenTextures(1, &_colorTexture);
        glBindTexture(GL_TEXTURE_2D, _colorTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, _size[0], _size[1], 0,
                     GL_RGBA, GL_FLOAT, nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, _colorTexture, 0);

        glGenTextures(1, &_depthTexture);
        glBindTexture(GL_TEXTURE_2D, _depthTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F,
                     _size[0], _size[1], 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                     nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                               GL_TEXTURE_2D, _depthTexture, 0);

        glBindTexture(GL_TEXTURE_2D, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void Destroy() {
        glDeleteTextures(1, &_colorTexture);
        glDeleteTextures(1, &_depthTexture);
        glDeleteFramebuffers(1, &_fbo);
        _colorTexture = _depthTexture = _fbo = 0;
    }

    void Resize(int width, int height) {
        if (GfVec2i(width, height) == _size) {
            return;
        }
        _size = GfVec2i(width, height);

        glBindTexture(GL_TEXTURE_2D, _colorTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, _size[0], _size[1], 0,
                     GL_RGBA, GL_FLOAT, nullptr);

        glBindTexture(GL_TEXTURE_2D, _depthTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F,
                     _size[0], _size[1], 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                     nullptr);

        glBindTexture(GL_TEXTURE_2D, 0);
    }

    void Bind() {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &_restoreReadFramebuffer);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &_restoreDrawFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, _fbo);
    }

    void Unbind() {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, _restoreReadFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, _restoreDrawFramebuffer);
    }

    GLuint   GetFbo()  const { return _fbo; }
    GfVec2i  GetSize() const { return _size; }

private:
    GLuint  _fbo;
    GLuint  _colorTexture;
    GLuint  _depthTexture;
    GfVec2i _size;
    GLint   _restoreReadFramebuffer;
    GLint   _restoreDrawFramebuffer;
};

////////////////////////////////////////////////////////////

class UsdImagingGL_UnitTestWindow : public GarchGLDebugWindow
{
public:
    UsdImagingGL_UnitTestWindow(UsdImagingGL_UnitTestGLDrawing * unitTest,
                                int w, int h);
    ~UsdImagingGL_UnitTestWindow() override;

    void DrawOffscreen();

    bool WriteToFile(std::string const & attachment,
                     std::string const & filename);

    void OnInitializeGL() override;
    void OnUninitializeGL() override;
    void OnPaintGL() override;
    void OnKeyRelease(int key) override;
    void OnMousePress(int button, int x, int y, int modKeys) override;
    void OnMouseRelease(int button, int x, int y, int modKeys) override;
    void OnMouseMove(int x, int y, int modKeys) override;

private:
    void _ClearPresentationOutput();

    UsdImagingGL_UnitTestGLDrawing *_unitTest;
    _OffscreenFramebuffer _offscreenFbo;
    bool _clearedOnce;
};

UsdImagingGL_UnitTestWindow::UsdImagingGL_UnitTestWindow(
    UsdImagingGL_UnitTestGLDrawing * unitTest, int w, int h)
    : GarchGLDebugWindow("UsdImagingGL Test", w, h)
    , _unitTest(unitTest)
    , _clearedOnce(false)
{
}

UsdImagingGL_UnitTestWindow::~UsdImagingGL_UnitTestWindow() = default;

void
UsdImagingGL_UnitTestWindow::_ClearPresentationOutput()
{
    if (!_unitTest->PresentComposite() || !_clearedOnce) {
        GLfloat clearColor[4] = { 0, 0, 0, 0 };
        GLfloat clearDepth[1] = { 1 };

        glClearBufferfv(GL_COLOR, 0, clearColor);
        glClearBufferfv(GL_DEPTH, 0, clearDepth);

        _clearedOnce = true;
    }
}

/* virtual */
void
UsdImagingGL_UnitTestWindow::OnInitializeGL()
{
    GarchGLApiLoad();

    if (_unitTest->IsEnabledTestPresentOutput()) {
        //
        // Create an offscreen framebuffer which is the same size as this
        // widget and initialize the unit test with the framebuffer bound.
        //
        _offscreenFbo.Create(GetWidth(), GetHeight());
        _offscreenFbo.Bind();
    }

    _unitTest->InitTest();

    if (_unitTest->IsEnabledTestPresentOutput()) {
        _offscreenFbo.Unbind();
    }
}

/* virtual */
void
UsdImagingGL_UnitTestWindow::OnUninitializeGL()
{
    if (_unitTest->IsEnabledTestPresentOutput()) {
        _offscreenFbo.Destroy();
    }

    _unitTest->ShutdownTest();
}

/* virtual */
void
UsdImagingGL_UnitTestWindow::OnPaintGL()
{
    //
    // Update the framebuffer's size and execute the unit test with
    // the framebuffer bound.
    //
    int width = GetWidth();
    int height = GetHeight();

    if (_unitTest->IsEnabledTestPresentOutput()) {
        _offscreenFbo.Bind();
        _offscreenFbo.Resize(width, height);
    }

    _ClearPresentationOutput();

    _unitTest->DrawTest(false);

    if (_unitTest->IsEnabledTestPresentOutput()) {
        _offscreenFbo.Unbind();

        //
        // Blit the resulting color buffer to the window (this is a noop
        // if we're drawing offscreen).
        //
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, _offscreenFbo.GetFbo());

        glBlitFramebuffer(0, 0, width, height,
                          0, 0, width, height,
                          GL_COLOR_BUFFER_BIT,
                          GL_NEAREST);

        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    }
}

void
UsdImagingGL_UnitTestWindow::DrawOffscreen()
{
    if (_unitTest->IsEnabledTestPresentOutput()) {
        _offscreenFbo.Bind();
        _offscreenFbo.Resize(GetWidth(), GetHeight());
    }

    _ClearPresentationOutput();

    _unitTest->DrawTest(true);

    if (_unitTest->IsEnabledTestPresentOutput()) {
        _offscreenFbo.Unbind();
    }
}

bool
UsdImagingGL_UnitTestWindow::WriteToFile(std::string const & attachment,
        std::string const & filename)
{
    if (attachment != "color") {
        TF_CODING_ERROR(
            "\"%s\" is not a valid attachment name for this framebuffer",
            attachment.c_str());
        return false;
    }

    GLint restoreReadFramebuffer;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &restoreReadFramebuffer);
    GLint restorePackAlignment;
    glGetIntegerv(GL_PACK_ALIGNMENT, &restorePackAlignment);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, _offscreenFbo.GetFbo());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_COLOR_ATTACHMENT0);

    GfVec2i const fboSize = _offscreenFbo.GetSize();
    size_t const bufferSize =
        (size_t)fboSize[0] * (size_t)fboSize[1] * 4 * sizeof(float);
    std::unique_ptr<char[]> buffer(new char[bufferSize]);
    glReadPixels(0, 0, fboSize[0], fboSize[1], GL_RGBA, GL_FLOAT,
                 buffer.get());

    glPixelStorei(GL_PACK_ALIGNMENT, restorePackAlignment);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, restoreReadFramebuffer);

    HioImage::StorageSpec storage;
    storage.width = fboSize[0];
    storage.height = fboSize[1];
    storage.format = HioFormatFloat32Vec4;
    storage.flipped = true;
    storage.data = buffer.get();

    HioImageSharedPtr const image = HioImage::OpenForWriting(filename);
    bool const writeSuccess = image && image->Write(storage);

    if (!writeSuccess) {
        TF_RUNTIME_ERROR("Failed to write image to %s", filename.c_str());
        return false;
    }

    return true;
}

/* virtual */
void
UsdImagingGL_UnitTestWindow::OnKeyRelease(int key)
{
    switch (key) {
    case 'q':
        ExitApp();
        return;
    }
    _unitTest->KeyRelease(key);
}

/* virtual */
void
UsdImagingGL_UnitTestWindow::OnMousePress(int button,
                                          int x, int y, int modKeys)
{
    _unitTest->MousePress(button, x, y, modKeys);
}

/* virtual */
void
UsdImagingGL_UnitTestWindow::OnMouseRelease(int button,
                                            int x, int y, int modKeys)
{
    _unitTest->MouseRelease(button, x, y, modKeys);
}

/* virtual */
void
UsdImagingGL_UnitTestWindow::OnMouseMove(int x, int y, int modKeys)
{
    _unitTest->MouseMove(x, y, modKeys);
}

////////////////////////////////////////////////////////////

UsdImagingGL_UnitTestGLDrawing::UsdImagingGL_UnitTestGLDrawing()
    : _widget(NULL)
    , _testLighting(false)
    , _sceneLights(false)
    , _cameraLight(false)
    , _enableSceneMaterials(true)
    , _unloadedAsBounds(false)
    , _skipTestPlugins(false)
    , _complexity(1.0f)
    , _drawMode(UsdImagingGLDrawMode::DRAW_SHADED_SMOOTH)
    , _shouldFrameAll(false)
    , _cullStyle(UsdImagingGLCullStyle::CULL_STYLE_NOTHING)
    , _rendererAov(HdAovTokens->color)
    , _sceneIndexDumpMode(SceneIndexDumpMode::PathTypeAndDataSource)
    , _showGuides(UsdImagingGLRenderParams().showGuides)
    , _showRender(UsdImagingGLRenderParams().showRender)
    , _showProxy(UsdImagingGLRenderParams().showProxy)
    , _presentComposite(false)
    , _presentDisabled(false)
    , _numErrorsAllowed(0)
{
}

UsdImagingGL_UnitTestGLDrawing::~UsdImagingGL_UnitTestGLDrawing()
{
    // Runs after the derived test's own members are destroyed, while the GL
    // context is still current. On macOS this detaches the GL drawable from the
    // context.
    delete _widget;
    _widget = nullptr;
}

int
UsdImagingGL_UnitTestGLDrawing::GetWidth() const
{
    return _widget->GetWidth();
}

int
UsdImagingGL_UnitTestGLDrawing::GetHeight() const
{
    return _widget->GetHeight();
}

bool
UsdImagingGL_UnitTestGLDrawing::WriteToFile(
    UsdImagingGLEngine *engine,
    TfToken const &aovName,
    std::string const & filename)
{
    if (IsEnabledTestPresentOutput()) {
        // Write an image from the specified client drawTarget attachment.
        return _widget->WriteToFile(aovName, filename);
    } else {
        // Write an image from the specified engine AOV.
        return UsdImagingGL_UnitTestGLDrawing::WriteAovToFile(
                engine, aovName, filename);
    }
}

bool
UsdImagingGL_UnitTestGLDrawing::WriteAovToFile(
    UsdImagingGLEngine *engine,
    TfToken const &aovName,
    std::string const & filename)
{
    Hgi *hgi = engine->GetHgi();
    HgiTextureHandle const &texture = engine->GetAovTexture(aovName);

    size_t bufferSize = 0;

    using TextureBuffer = HdStTextureUtils::AlignedBuffer<uint16_t>;
    TextureBuffer buffer =
        HdStTextureUtils::HgiTextureReadback<uint16_t>(
            hgi, texture, &bufferSize);

    HgiTextureDesc const textureDesc = texture.Get()->GetDescriptor();

    HioImage::StorageSpec storage;
    storage.width = textureDesc.dimensions[0];
    storage.height = textureDesc.dimensions[1];
    storage.flipped = true;
    storage.data = buffer.get();

    if (textureDesc.format == HgiFormatUNorm8Vec4) {
        storage.format = HioFormatUNorm8Vec4;
    } else if (textureDesc.format == HgiFormatFloat16Vec3) {
        storage.format = HioFormatFloat16Vec3;
    } else if (textureDesc.format == HgiFormatFloat16Vec4) {
        storage.format = HioFormatFloat16Vec4;
    } else if (textureDesc.format == HgiFormatFloat32Vec3) {
        storage.format = HioFormatFloat32Vec3;
    } else if (textureDesc.format == HgiFormatFloat32Vec4) {
        storage.format = HioFormatFloat32Vec4;
    } else {
        TF_CODING_ERROR("Unsupported texture format: %s", filename.c_str());
        return false;
    }

    {
        HioImageSharedPtr const image = HioImage::OpenForWriting(filename);
        bool const writeSuccess = image && image->Write(storage);

        if (!writeSuccess) {
            TF_RUNTIME_ERROR("Failed to write image to %s", filename.c_str());
            return false;
        }
    }

    return true;
}

////////////////////////////////////////////////////////////
// Scene index dump helpers

// Scrub pointer-address literals so the output is stable across runs.
// Recognises "0x[0-9a-fA-F]*" and "@ [0-9a-fA-F]" patterns and replaces
// the hex digits with 'X' padded to 16 characters.
// Adapted from testUsdImagingStageSceneIndexContents.cpp.
static bool
_IsHexChar(char ch)
{
    return (ch >= '0' && ch <= '9')
        || (ch >= 'a' && ch <= 'f')
        || (ch >= 'A' && ch <= 'F')
        || ch == 'x';
}

static std::string
_CleanOutputForDiff(const std::string &inputStr)
{
    enum _Mode { DEFAULT, FOUND_0, FOUND_AT, PTR };

    std::string outputStr;
    size_t numPtrDigits = 0;
    _Mode mode = DEFAULT;

    for (char ch : inputStr) {
        switch (mode) {
        case DEFAULT:
            if (ch == '0')      { mode = FOUND_0; }
            else if (ch == '@') { mode = FOUND_AT; }
            outputStr += ch;
            break;
        case FOUND_0:
            mode = (ch == 'x') ? PTR : DEFAULT;
            outputStr += ch;
            break;
        case FOUND_AT:
            mode = (ch == ' ') ? PTR : DEFAULT;
            outputStr += ch;
            break;
        case PTR:
            if (_IsHexChar(ch)) {
                outputStr += 'X';
                numPtrDigits++;
            } else {
                outputStr.append(16 - numPtrDigits, 'X');
                outputStr += ch;
                numPtrDigits = 0;
                mode = DEFAULT;
            }
            break;
        }
    }
    return outputStr;
}

/* static */ void
UsdImagingGL_UnitTestGLDrawing::WriteSceneIndexToFile(
    UsdImagingGLEngine *engine,
    std::string const &filename,
    SceneIndexDumpMode mode)
{
    HdSceneIndexBaseRefPtr si = engine->_GetTerminalSceneIndex();
    if (!si) {
        TF_WARN("WriteSceneIndexToFile: terminal scene index is null");
        return;
    }

    std::ostringstream ss;

    HdSceneIndexPrimView view(
        si, SdfPath::AbsoluteRootPath(), HdSceneIndexPrimView::Lexicographic);

    // The task controller scene index inserts prims under a manufactured prim
    // that contains the substring "_UsdImaging_", like
    // </_UsdImaging_GL_0x...>. Skip these prims in the scene index dump.
    // See UsdImagingGLEngine::_ComputeControllerPath().
    const std::string controllerNameSubstr = "_UsdImaging_";
    for (auto it = view.begin(); it != view.end(); ++it) {
        const SdfPath &primPath = *it;
        if (TfStringContains(primPath.GetString(), controllerNameSubstr)) {
            continue;
        }

        HdSceneIndexPrim prim = si->GetPrim(primPath);
        ss << "<" << primPath << "> type = " << prim.primType << "\n";
        
        if (mode == SceneIndexDumpMode::PathTypeAndDataSource) {
            HdDebugPrintDataSource(ss, prim.dataSource, 1);
        }
    }

    std::ofstream out(filename);
    if (TF_VERIFY(out.is_open())) {
        out << _CleanOutputForDiff(ss.str());
    }
}

////////////////////////////////////////////////////////////

struct UsdImagingGL_UnitTestGLDrawing::_Args {
    _Args()
      : offscreen(false)
      , shading("smooth")
      , cullStyle("nothing")
      , clearColor{1.0f, 0.5f, 0.1f, 1.0f}
      , translate{0.0f, -1000.0f, -2500.0f}
      , widgetSize{640, 480}
      , pixelAspectRatio(1.0f)
      , dataWindow{0, 0, 0, 0}
      , displayWindow{0.0f, 0.0f, 0.0f, 0.0f}
      , windowPolicy{CameraUtilMatchVertically}
    {
    }

    std::string unresolvedStageFilePath;
    bool offscreen;
    std::string shading;
    std::string cullStyle;
    std::vector<double> clipPlaneCoords;
    std::vector<double> complexities;
    float clearColor[4];
    float translate[3];
    int widgetSize[2];
    float pixelAspectRatio;
    int dataWindow[4];
    float displayWindow[4];
    CameraUtilConformWindowPolicy windowPolicy;
};

static void Die(const char* fmt, ...) ARCH_PRINTF_FUNCTION(1, 2);
static void Die(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fflush(stderr);
    exit(1);
}

static void
ParseError(const char* pname, const char* fmt, ...) ARCH_PRINTF_FUNCTION(2, 3);
static void
ParseError(const char* pname, const char* fmt, ...)
{
    fprintf(stderr, "%s: ", TfGetBaseName(pname).c_str());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, ".  Try '%s -' for help.\n", TfGetBaseName(pname).c_str());
    fflush(stderr);
    exit(1);
}

static void Usage(int argc, char *argv[])
{
    static const char usage[] =
"%s [-stage filePath] [-write filePath]\n"
"                           [-offscreen] [-lighting]\n"
"                           [-disableSceneMaterials]\n"
"                           [-camera pathToCamera]\n"
"                           [-pickCamera pathToPickCamera]\n"
"                           [-complexity complexity]\n"
"                           [-renderer rendererName]\n"
"                           [-shading [flat|smooth|wire|wireOnSurface|points]]\n"
"                           [-frameAll]\n"
"                           [-clipPlane clipPlane1 ... clipPlane4]\n"
"                           [-complexities complexities1 complexities2 ...]\n"
"                           [-times times1 times2 ...] [-cullStyle cullStyle]\n"
"                           [-clear r g b a] [-translate x y z]\n"
"                           [-presentComposite] [-presentDisabled]\n"
"                           [-renderSetting name type value]\n"
"                           [-rendererAov name]\n"
"                           [-perfStatsFile path]\n"
"                           [-traceFile path]\n"
"                           [-writeSceneIndex filePath]\n"
"                           [-writeSceneIndexMode pathAndType|pathTypeAndDataSource]\n"
"                           [-skipTestPlugins] [...]\n"
"\n"
"  usdImaging basic drawing test\n"
"\n"
"options:\n"
"  -stage filePath     name of usd stage to open []\n"
"  -write filePath     name of image file to write (suffix determines type) []\n"
"  -offscreen          execute without mapping a window\n"
"  -lighting           use simple lighting override shader\n"
"  -sceneLights        use in combination with -lighting to utilize the lights \n"
"                      defined in the scene\n"
"  -camLight           use a single camera light\n"
"  -disableSceneMaterials\n"
"                      Disable scene materials\n"
"  -complexity complexity\n"
"                      Set the fallback complexity [1]\n"
"  -renderer rendererName\n"
"                      use the specified renderer plugin []\n"
"  -shading [flat|smooth|wire|wireOnSurface|points]\n"
"                      force specific type of shading\n"
"                      [flat|smooth|wire|wireOnSurface|points] []\n"
"  -frameAll           set the view to frame all root prims on the stage\n"
"  -clipPlane clipPlane1 ... clipPlane4\n"
"                      set an additional camera clipping plane [()]\n"
"  -complexities complexities1 complexities2 ...\n"
"                      One or more complexities, each complexity will\n"
"                      produce an image [()]\n"
"  -times times1 times2 ...\n"
"                      One or more time samples, each time will produce\n"
"                      an image [()]\n"
"  -cullStyle          Set face cull style\n"
"  -clear r g b a      clear color\n"
"  -translate x y z    default camera translation\n"
"  -presentComposite   Use a client framebuffer that is cleared once only\n"
"  -presentDisabled    Use a client framebuffer with present disabled\n"
"  -rendererAov name   Name of AOV to display or write out\n"
"  -perfStatsFile path Path to file performance stats are written to\n"
"  -traceFile path     Path to trace file to write\n"
"  -writeSceneIndex filePath\n"
"                      Dump terminal scene index (geometry prims) to text file\n"
"  -writeSceneIndexMode pathAndType|pathTypeAndDataSource\n"
"                      Controls detail level for -writeSceneIndex;\n"
"                      pathAndType writes path and primType only;\n"
"                      pathTypeAndDataSource also writes the full data source\n"
"                      tree (default: pathTypeAndDataSource)\n"
"  -renderSetting name type value\n"
"                      Specifies a setting with given name, type (such as\n"
"                      float) and value passed to renderer. -renderSetting\n"
"                      can be given multiple times to specify different\n"
"                      settings\n"
"  -guidesPurpose [show|hide]\n"
"                      force prims of purpose 'guide' to be shown or hidden\n"
"  -renderPurpose [show|hide]\n"
"                      force prims of purpose 'render' to be shown or hidden\n"
"  -proxyPurpose [show|hide]\n"
"                      force prims of purpose 'proxy' to be shown or hidden\n"
"  -widgetSize w h     width and height of widget and render buffers\n"
"  -pixelAspectRatio a\n"
"                      width of pixel divided by height of pixel\n"
"  -dataWindow x y width height\n"
"                      Specifies data window for rendering\n"
"  -displayWindow x y width height\n"
"                      Specifies display window for rendering\n"
"  -windowPolicy [matchVertically|matchHorizontally|fit|crop|dontConform]\n"
"                      Forces the window policy\n"
"                      (defaults to matchVertically to match usdview)\n"
"  -numErrorsAllowed n Number of errors allowed before test fails (default 0)\n"
"  -skipTestPlugins    Skip loading the usdImaging test plugins."
;

    Die(usage, TfGetBaseName(argv[0]).c_str());
}

static void CheckForMissingArguments(int i, int n, int argc, char *argv[])
{
    if (i + n >= argc) {
        if (n == 1) {
            ParseError(argv[0], "missing parameter for '%s'", argv[i]);
        }
        else {
            ParseError(argv[0], "argument '%s' requires %d values", argv[i], n);
        }
    }
}

static double ParseDouble(int& i, int argc, char *argv[],
                          bool* invalid = nullptr)
{
    if (i + 1 == argc) {
        if (invalid) {
            *invalid = true;
            return 0.0;
        }
        ParseError(argv[0], "missing parameter for '%s'", argv[i]);
    }
    char* end;
    double result = strtod(argv[i + 1], &end);
    if (end == argv[i + 1] || *end != '\0') {
        if (invalid) {
            *invalid = true;
            return 0.0;
        }
        ParseError(argv[0], "invalid parameter for '%s': %s",
                   argv[i], argv[i + 1]);
    }
    ++i;
    if (invalid) {
        *invalid = false;
    }
    return result;
}


static int ParseInt(int& i, int argc, char *argv[], bool* invalid = nullptr)
{
    if (i + 1 == argc) {
        if (invalid) {
            *invalid = true;
            return 0.0;
        }
        ParseError(argv[0], "missing parameter for '%s'", argv[i]);
    }
    int result = atoi(argv[i + 1]);
    ++i;
    if (invalid) {
        *invalid = false;
    }
    return result;
}

static bool ParseShowHide(int& i, int argc, char *argv[],
                          bool* result)
{
    if (i + 1 == argc) {
        ParseError(argv[0], "missing parameter for '%s'", argv[i]);
        return false;
    }
    if (strcmp(argv[i + 1], "show") == 0) {
        *result = true;
    } else if (strcmp(argv[i + 1], "hide") == 0) {
        *result = false;
    } else {
        ParseError(argv[0], "invalid parameter for '%s': %s. Must be either "
                            "'show' or 'hide'",
                   argv[i], argv[i + 1]);
        return false;
    }

    ++i;
    return true;
}

static const char * ParseString(int &i, int argc, char *argv[],
                                bool* invalid = nullptr)
{
    if (i + 1 == argc) {
        if (invalid) {
            *invalid = true;
            return nullptr;
        }
        ParseError(argv[0], "missing parameter for '%s'", argv[i]);
    }
    const char * const result = argv[i + 1];
    ++i;
    if (invalid) {
        *invalid = false;
    }
    return result;
}

static void
ParseDoubleVector(
    int& i, int argc, char *argv[],
    std::vector<double>* result)
{
    bool invalid = false;
    while (i != argc) {
        const double value = ParseDouble(i, argc, argv, &invalid);
        if (invalid) {
            break;
        }
        result->push_back(value);
    }
}

static bool ParseBool(int& i, int argc, char *argv[])
{
    if (i + 1 == argc) {
        ParseError(argv[0], "missing parameter for '%s'", argv[i]);
        return false;
    }

    bool result = false;
    if (strcmp(argv[i + 1], "true") == 0) {
        result = true;
    } else if (strcmp(argv[i + 1], "false") == 0) {
        result = false;
    } else {
        ParseError(argv[0], "invalid parameter for '%s': %s. Must be either "
                            "'true' or 'false'",
                   argv[i], argv[i + 1]);
    }

    ++i;
    return result;
}

static VtValue ParseVtValue(int &i, int argc, char *argv[])
{
    const char * const typeString = ParseString(i, argc, argv);
    if (strcmp(typeString, "float") == 0) {
        CheckForMissingArguments(i, 1, argc, argv);
        return VtValue(float(ParseDouble(i, argc, argv)));
    } else if (strcmp(typeString, "bool") == 0) {
        CheckForMissingArguments(i, 1, argc, argv);
        return VtValue(ParseBool(i, argc, argv));
    } else {
        ParseError(argv[0], "unknown type '%s'", typeString);
        return VtValue();
    }
}

void
UsdImagingGL_UnitTestGLDrawing::_Parse(int argc, char *argv[], _Args* args)
{
    for (int i = 1; i != argc; ++i) {
        if (strcmp(argv[i], "-") == 0) {
            Usage(argc, argv);
        }
        else if (strcmp(argv[i], "-skipTestPlugins") == 0) {
            _skipTestPlugins = true;
        }
        else if (strcmp(argv[i], "-frameAll") == 0) {
            _shouldFrameAll = true;
        }
        else if (strcmp(argv[i], "-cullStyle") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            args->cullStyle = argv[++i];
        }
        else if (strcmp(argv[i], "-offscreen") == 0) {
            args->offscreen = true;
        }
        else if (strcmp(argv[i], "-lighting") == 0) {
            _testLighting = true;
        }
        else if (strcmp(argv[i], "-sceneLights") == 0) {
            _sceneLights = true;
        }
        else if (strcmp(argv[i], "-camlight") == 0) {
            _cameraLight = true;
        }
        else if (strcmp(argv[i], "-camera") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            _cameraPath = argv[++i];
        }
        else if (strcmp(argv[i], "-pickCamera") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            _pickCameraPath = argv[++i];
        }
        else if (strcmp(argv[i], "-disableSceneMaterials") == 0) {
            _enableSceneMaterials = false;
        }
        else if (strcmp(argv[i], "-unloadedAsBounds") == 0) {
            _unloadedAsBounds = true;
        }
        else if (strcmp(argv[i], "-stage") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            args->unresolvedStageFilePath = argv[++i];
        }
        else if (strcmp(argv[i], "-write") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            _outputFilePath = argv[++i];
        }
        else if (strcmp(argv[i], "-shading") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            args->shading = argv[++i];
        }
        else if (strcmp(argv[i], "-complexity") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            _complexity = ParseDouble(i, argc, argv);
        }
        else if (strcmp(argv[i], "-renderer") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            _renderer = TfToken(argv[++i]);
        }
        else if (strcmp(argv[i], "-rendererAov") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            _rendererAov = TfToken(argv[++i]);
        }
        else if (strcmp(argv[i], "-perfStatsFile") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            _perfStatsFile = argv[++i];
        }
        else if (strcmp(argv[i], "-traceFile") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            _traceFile = argv[++i];
        }
        else if (strcmp(argv[i], "-writeSceneIndex") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            _sceneIndexOutputFilePath = argv[++i];
        }
        else if (strcmp(argv[i], "-writeSceneIndexMode") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            const char *modeStr = argv[++i];
            if (strcmp(modeStr, "pathAndType") == 0) {
                _sceneIndexDumpMode =
                    SceneIndexDumpMode::PathAndType;
            } else if (strcmp(modeStr, "pathTypeAndDataSource") == 0) {
                _sceneIndexDumpMode =
                    SceneIndexDumpMode::PathTypeAndDataSource;
            } else {
                ParseError(argv[0],
                    "unknown -writeSceneIndexMode value '%s'; "
                    "expected pathAndType or pathTypeAndDataSource",
                    modeStr);
            }
        }
        else if (strcmp(argv[i], "-clipPlane") == 0) {
            CheckForMissingArguments(i, 4, argc, argv);
            args->clipPlaneCoords.push_back(ParseDouble(i, argc, argv));
            args->clipPlaneCoords.push_back(ParseDouble(i, argc, argv));
            args->clipPlaneCoords.push_back(ParseDouble(i, argc, argv));
            args->clipPlaneCoords.push_back(ParseDouble(i, argc, argv));
        }
        else if (strcmp(argv[i], "-complexities") == 0) {
            ParseDoubleVector(i, argc, argv, &args->complexities);
        }
        else if (strcmp(argv[i], "-times") == 0) {
            ParseDoubleVector(i, argc, argv, &_times);
        }
        else if (strcmp(argv[i], "-clear") == 0) {
            CheckForMissingArguments(i, 4, argc, argv);
            args->clearColor[0] = (float)ParseDouble(i, argc, argv);
            args->clearColor[1] = (float)ParseDouble(i, argc, argv);
            args->clearColor[2] = (float)ParseDouble(i, argc, argv);
            args->clearColor[3] = (float)ParseDouble(i, argc, argv);
        }
        else if (strcmp(argv[i], "-translate") == 0) {
            CheckForMissingArguments(i, 3, argc, argv);
            args->translate[0] = (float)ParseDouble(i, argc, argv);
            args->translate[1] = (float)ParseDouble(i, argc, argv);
            args->translate[2] = (float)ParseDouble(i, argc, argv);
        }
        else if (strcmp(argv[i], "-widgetSize") == 0) {
            CheckForMissingArguments(i, 2, argc, argv);
            args->widgetSize[0] = (int)ParseDouble(i, argc, argv);
            args->widgetSize[1] = (int)ParseDouble(i, argc, argv);
        }
        else if (strcmp(argv[i], "-pixelAspectRatio") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            args->pixelAspectRatio = (float)ParseDouble(i, argc, argv);
        }
        else if (strcmp(argv[i], "-dataWindow") == 0) {
            CheckForMissingArguments(i, 4, argc, argv);
            args->dataWindow[0] = (int)ParseDouble(i, argc, argv);
            args->dataWindow[1] = (int)ParseDouble(i, argc, argv);
            args->dataWindow[2] = (int)ParseDouble(i, argc, argv);
            args->dataWindow[3] = (int)ParseDouble(i, argc, argv);
        }
        else if (strcmp(argv[i], "-displayWindow") == 0) {
            CheckForMissingArguments(i, 4, argc, argv);
            args->displayWindow[0] = (float)ParseDouble(i, argc, argv);
            args->displayWindow[1] = (float)ParseDouble(i, argc, argv);
            args->displayWindow[2] = (float)ParseDouble(i, argc, argv);
            args->displayWindow[3] = (float)ParseDouble(i, argc, argv);
        }
        else if (strcmp(argv[i], "-windowPolicy") == 0) {
            CheckForMissingArguments(i, 1, argc, argv);
            const char * const policy = ParseString(i, argc, argv);
            if (strcmp(policy, "matchVertically") == 0) {
                args->windowPolicy = CameraUtilMatchVertically;
            }
            else if (strcmp(policy, "matchHorizontally") == 0) {
                args->windowPolicy = CameraUtilMatchHorizontally;
            }
            else if (strcmp(policy, "fit") == 0) {
                args->windowPolicy = CameraUtilFit;
            }
            else if (strcmp(policy, "crop") == 0) {
                args->windowPolicy = CameraUtilCrop;
            }
            else if (strcmp(policy, "dontConform") == 0) {
                args->windowPolicy = CameraUtilDontConform;
            }
            else {
                ParseError(argv[0], "Unknown window policy '%s'", policy);
            }
        }
        else if (strcmp(argv[i], "-renderSetting") == 0) {
            CheckForMissingArguments(i, 2, argc, argv);
            const char * const key = ParseString(i, argc, argv);
            _renderSettings[key] = ParseVtValue(i, argc, argv);
        }
        else if (strcmp(argv[i], "-guidesPurpose") == 0) {
            ParseShowHide(i, argc, argv, &_showGuides);
        }
        else if (strcmp(argv[i], "-renderPurpose") == 0) {
            ParseShowHide(i, argc, argv, &_showRender);
        }
        else if (strcmp(argv[i], "-proxyPurpose") == 0) {
            ParseShowHide(i, argc, argv, &_showProxy);
        }
        else if (strcmp(argv[i], "-presentComposite") == 0) {
            _presentComposite = true;
        }
        else if (strcmp(argv[i], "-presentDisabled") == 0) {
            _presentDisabled = true;
        }
        else if (strcmp(argv[i], "-numErrorsAllowed") == 0) {
            // CheckForMissingArguments(i, 1, argc, argv);
            _numErrorsAllowed = ParseInt(i, argc, argv);
        }
        else {
            ParseError(argv[0], "unknown argument %s", argv[i]);
        }
    }
}

/* virtual */
void
UsdImagingGL_UnitTestGLDrawing::MousePress(int button, int x, int y,
                                           int modKeys)
{
}
/* virtual */
void
UsdImagingGL_UnitTestGLDrawing::MouseRelease(int button, int x, int y,
                                             int modKeys)
{
}
/* virtual */
void
UsdImagingGL_UnitTestGLDrawing::MouseMove(int x, int y, int modKeys)
{
}
/* virtual */
void
UsdImagingGL_UnitTestGLDrawing::KeyRelease(int key)
{
}

void
UsdImagingGL_UnitTestGLDrawing::RunTest(int argc, char *argv[])
{
    _Args args;
    _Parse(argc, argv, &args);

    if (!_traceFile.empty()) {
        TraceCollector::GetInstance().SetEnabled(true);
    }

    if (!_skipTestPlugins) {
        UsdImagingGL_UnitTestHelper_InitPlugins();
    }

    for (size_t i=0; i<args.clipPlaneCoords.size()/4; ++i) {
        _clipPlanes.push_back(GfVec4d(&args.clipPlaneCoords[i*4]));
    }
    _clearColor = GfVec4f(args.clearColor);
    _translate = GfVec3f(args.translate);
    _pixelAspectRatio = args.pixelAspectRatio;
    _displayWindow = GfRange2f(
        GfVec2f(args.displayWindow[0],
                args.displayWindow[1]),
        GfVec2f(args.displayWindow[0] + args.displayWindow[2],
                args.displayWindow[1] + args.displayWindow[3]));
    _dataWindow = GfRect2i(
        GfVec2i(args.dataWindow[0], args.dataWindow[1]),
        args.dataWindow[2], args.dataWindow[3]);
    _windowPolicy = args.windowPolicy;

    _drawMode = UsdImagingGLDrawMode::DRAW_SHADED_SMOOTH;

    if (args.shading.compare("points") == 0 ) {
        _drawMode = UsdImagingGLDrawMode::DRAW_POINTS;
    } else if (args.shading.compare("wire") == 0 ) {
        _drawMode = UsdImagingGLDrawMode::DRAW_WIREFRAME;
    } else if (args.shading.compare("wireOnSurface") == 0) {
        _drawMode = UsdImagingGLDrawMode::DRAW_WIREFRAME_ON_SURFACE;
    } else if (args.shading.compare("flat") == 0 ) {
        _drawMode = UsdImagingGLDrawMode::DRAW_SHADED_FLAT;
    } else if (args.shading.compare("smooth") == 0 ) {
        _drawMode = UsdImagingGLDrawMode::DRAW_SHADED_SMOOTH;
    } else {
        TF_WARN("Shading mode %s not supported!", args.shading.c_str());
    }

    _cullStyle = UsdImagingGLCullStyle::CULL_STYLE_NOTHING;

    if (args.cullStyle.compare("nothing") == 0) {
        _cullStyle = UsdImagingGLCullStyle::CULL_STYLE_NOTHING;
    } else if (args.cullStyle.compare("back") == 0) {
        _cullStyle = UsdImagingGLCullStyle::CULL_STYLE_BACK;
    } else if (args.cullStyle.compare("front") == 0 ) {
        _cullStyle = UsdImagingGLCullStyle::CULL_STYLE_FRONT;
    } else if (args.cullStyle.compare("backUnlessDoubleSided") == 0 ) {
        _cullStyle = UsdImagingGLCullStyle::CULL_STYLE_BACK_UNLESS_DOUBLE_SIDED;
    } else {
        TF_WARN("Cull style %s not supported!", args.cullStyle.c_str());
    }

    if (!args.unresolvedStageFilePath.empty()) {
        _stageFilePath = args.unresolvedStageFilePath;
    }

    _widget = new UsdImagingGL_UnitTestWindow(
        this, args.widgetSize[0], args.widgetSize[1]);
    _widget->Init();

    if (_times.empty()) {
        _times.push_back(-999);
    }

    if (args.complexities.size() > 0) {
        std::string imageFilePath = GetOutputFilePath();

        TF_FOR_ALL(compIt, args.complexities) {
            _complexity = *compIt;
            if (!imageFilePath.empty()) {
                std::stringstream suffix;
                suffix << "_" << _complexity << ".png";
                _outputFilePath = TfStringReplace(imageFilePath, ".png", suffix.str());
            }

            _widget->DrawOffscreen();
        }

    } else if (args.offscreen) {
        _widget->DrawOffscreen();
    } else {
        _widget->Run();
    }
    
    if(!_traceFile.empty()) {
        TraceCollector::GetInstance().SetEnabled(false);

        {
            std::ofstream traceOutFile(_traceFile);
            if (TF_VERIFY(traceOutFile)) {
                TraceReporter::GetGlobalReporter()->Report(traceOutFile);
            }
        }

        TraceCollector::GetInstance().Clear();
        TraceReporter::GetGlobalReporter()->ClearTree();
    }
}

PXR_NAMESPACE_CLOSE_SCOPE
