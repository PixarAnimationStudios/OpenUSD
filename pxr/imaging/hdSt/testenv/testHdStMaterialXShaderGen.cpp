//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hdSt/materialXFilter.h"
#include "pxr/imaging/hdSt/materialXShaderGen.h"
#include "pxr/imaging/hdSt/tokens.h"
#include "pxr/imaging/hdMtlx/hdMtlx.h"
#include "pxr/imaging/hdMtlx/tokens.h"
#include "pxr/imaging/hgi/tokens.h"

#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/errorMark.h"

#include <MaterialXGenShader/Util.h>

#include <iostream>

PXR_NAMESPACE_USING_DIRECTIVE

namespace mx = MaterialX;

// Helpers to determine the Material Tag
// Note that similar helpers live in HdStMaterialXFilter

static bool 
_IsDifferentFrom(mx::InputPtr const& mxInput, float value)
{
    if (!mxInput) {
        return false;
    }

    if (mxInput->hasValue()) {
        const mx::ValuePtr val = mxInput->getValue();
        if (val->isA<float>()) {
            return val->asA<float>() != value;
        }
        return true;
    }

    return mxInput->hasNodeName() || mxInput->hasNodeGraphString() ||
           mxInput->hasOutputString() || mxInput->hasInterfaceName();
}

static TfToken const&
_GetUsdPreviewSurfaceMaterialTag(mx::NodePtr const &terminalNode)
{
    // See https://openusd.org/release/spec_usdpreviewsurface.html
    // and implementation in MaterialX libraries/bxdf/usd_preview_surface.mtlx

    // Non-zero opacityThreshold (or connected) triggers masked mode:
    if (_IsDifferentFrom(terminalNode->getInput("opacityThreshold"), 0.0f)) {
        return HdStMaterialTagTokens->masked;
    }

    // Opacity less than 1.0 (or connected) triggers transparent mode:
    if (_IsDifferentFrom(terminalNode->getInput("opacity"), 1.0f)) {
        return HdStMaterialTagTokens->translucent;
    }

    return HdStMaterialTagTokens->defaultMaterialTag;
}

static TfToken
_GetMaterialTag(mx::DocumentPtr const& mxDoc)
{
    // Find shader element in the mtlx document.
    const mx::NodePtr shaderNode =
        mxDoc->getNode(HdMtlxTokens->surfaceshaderName);
    if (!shaderNode) {
        return HdStMaterialTagTokens->defaultMaterialTag;
    }

    // The custom code to handle masked mode prevents MaterialX from 
    // correctly deducing transparency with mx::isTransparentSurface()
    if (shaderNode->getCategory() == "UsdPreviewSurface") {
        return _GetUsdPreviewSurfaceMaterialTag(shaderNode);
    }

    // XXX: Once other material tests are added (eg. glTf) similar helper 
    // helper functions will need to be added to get the correct MaterialTag
    if (mx::isTransparentSurface(shaderNode)) {
        return HdStMaterialTagTokens->translucent;
    }
    return HdStMaterialTagTokens->defaultMaterialTag;
}

void TestShaderGen(
    const mx::FilePath& mtlxFilename, 
    HdSt_MxShaderGenInfo* mxHdInfo)
{
    // Get Standard Libraries and SearchPaths (for mxDoc and mxShaderGen)
    const mx::DocumentPtr& stdLibraries = HdMtlxStdLibraries();
    const mx::FileSearchPath& searchPaths = HdMtlxSearchPaths();

    // Read the mtlx file
    mx::DocumentPtr mxDoc = mx::createDocument();
    fprintf(stderr, "reading the mtlx file: \n - %s\n", 
            mtlxFilename.asString().c_str());

    try {
        mx::readFromXmlFile(mxDoc, mtlxFilename, searchPaths);
    } catch (const mx::Exception& e) {
        TF_WARN("mx::readFromXmlFile threw an exception: %s", e.what());
        return;
    }

    mxDoc->importLibrary(stdLibraries);

    // Validate the document.
    std::string message;
    if (!mxDoc->validate(&message)) {
        std::cerr << "*** Validation warnings for " 
                  << mtlxFilename.getBaseName() << " ***" << std::endl;
        std::cerr << message;
    }

    // Custom material tags should already be set below through the config arg:
    // --config materialTag:<customTagName>
    if (mxHdInfo->materialTag == HdStMaterialTagTokens->defaultMaterialTag) {
        mxHdInfo->materialTag = _GetMaterialTag(mxDoc);
    }

    // Generate the HdSt MaterialX Shader
    mx::ShaderPtr glslfx = HdSt_GenMaterialXShader(
        mxDoc, stdLibraries, searchPaths, *mxHdInfo, HgiTokens->OpenGL);
    std::cout << glslfx->getSourceCode(mx::Stage::PIXEL);
}

int main(int argc, char *argv[])
{
    TfErrorMark mark;

    HdSt_MxShaderGenInfo mxHdInfo;
    mx::FilePath mtlxFile = "standard_surface_default.mtlx";

    for (int i=0; i<argc; ++i) {
        const std::string arg(argv[i]);

        if (arg == "--filename") {
            mtlxFile = mx::FilePath(argv[++i]);
        }
        if (arg == "--textureName") {
            const std::string textureNameMap(argv[++i]);
            auto const& npos = textureNameMap.find(":");
            // Input is of the form <textureName> or <textureName:UDIM> to 
            // indicate a UDIM texture. When UDIM is present we use the dummy
            // filename 'test.<UDIM>.png' otherwise we use 'test.png'. 
            std::string textureName;
            std::string filename = "test.png";
            if (npos != std::string::npos) {
                textureName = textureNameMap.substr(0, npos);
                const std::string udim = textureNameMap.substr(npos + 1);
                if (udim == "UDIM") {
                    filename = "test.<UDIM>.png";
                }
            }
            else {
                textureName = textureNameMap;
            }
            mxHdInfo.textureNames[textureName] = filename;
        }
        if (arg == "--primvarMap") {
            const std::string primvarMap(argv[++i]);
            auto const& npos = primvarMap.find(":");
            if (npos != std::string::npos) {
                const std::string name = primvarMap.substr(0, npos);
                const std::string type = primvarMap.substr(npos + 1);
                mxHdInfo.primvarMap[name] = type;
            }
            else {
                std::cerr << "primvarMap input not formatted correctly.\n";
                std::cerr << "--primvarMap <PrimvarName>:<PrimvarType>\n";
                return EXIT_FAILURE;
            }
        }
        if (arg == "--bindless") {
            mxHdInfo.bindlessTexturesEnabled = true;
        }
        if (arg == "--config") {
            const std::string config(argv[++i]);
            auto const& npos = config.find(":");
            if (npos != std::string::npos) {
                const std::string name = config.substr(0, npos);
                const std::string tag = config.substr(npos + 1);
                if (name == "materialTag") {
                    mxHdInfo.materialTag = tag;
                }
            }
            else {
                std::cerr << "config input not formatted correctly.\n";
                std::cerr << "ex: '--config materialTag:<materialTagName>'\n";
                return EXIT_FAILURE;
            }
        }
    }
    TestShaderGen(mtlxFile, &mxHdInfo);

    if (mark.IsClean()) {
        return EXIT_SUCCESS;
    } else {
        return EXIT_FAILURE;
    }
}
