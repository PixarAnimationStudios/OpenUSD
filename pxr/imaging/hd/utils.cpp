//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/imaging/hd/utils.h"

#include "pxr/imaging/hd/materialConnectionSchema.h"
#include "pxr/imaging/hd/materialNetworkInterface.h"
#include "pxr/imaging/hd/materialNetworkSchema.h"
#include "pxr/imaging/hd/materialNodeSchema.h"
#include "pxr/imaging/hd/materialNodeParameterSchema.h"
#include "pxr/imaging/hd/materialSchema.h"
#include "pxr/imaging/hd/perfLog.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/sceneGlobalsSchema.h"
#include "pxr/imaging/hd/sceneIndex.h"
#include "pxr/imaging/hd/sceneIndexPrimView.h"
#include "pxr/imaging/hd/tokens.h"
#include "pxr/base/work/loops.h"

#include <sstream>
#include <iostream>

PXR_NAMESPACE_OPEN_SCOPE

namespace {

// Scrub pointer-address literals so the output is stable across runs.
// Recognises "0x[0-9a-fA-F]+" and "@ [0-9a-fA-F]+" patterns and replaces
// the hex digits with 'X' padded to 16 characters.
static std::string
_SanitizeForDiff(const std::string &input)
{
    enum _Mode { DEFAULT, FOUND_0, FOUND_AT, PTR };

    std::string output;
    output.reserve(input.size());
    size_t numPtrDigits = 0;
    _Mode mode = DEFAULT;

    for (char ch : input) {
        switch (mode) {
        case DEFAULT:
            if (ch == '0')      { mode = FOUND_0; }
            else if (ch == '@') { mode = FOUND_AT; }
            output += ch;
            break;
        case FOUND_0:
            mode = (ch == 'x') ? PTR : DEFAULT;
            output += ch;
            break;
        case FOUND_AT:
            mode = (ch == ' ') ? PTR : DEFAULT;
            output += ch;
            break;
        case PTR:
            if ((ch >= '0' && ch <= '9')
                    || (ch >= 'a' && ch <= 'f')
                    || (ch >= 'A' && ch <= 'F')
                    || ch == 'x') {
                output += 'X';
                numPtrDigits++;
            } else {
                output.append(16 - numPtrDigits, 'X');
                output += ch;
                numPtrDigits = 0;
                mode = DEFAULT;
            }
            break;
        }
    }
    return output;
}

} // anonymous namespace

namespace HdUtils {

/* static */
bool
HasActiveRenderSettingsPrim(
    const HdSceneIndexBaseRefPtr &si,
    SdfPath *primPath /* = nullptr */)
{
    if (!si) {
        return false;
    }

    HdSceneGlobalsSchema sgSchema =
        HdSceneGlobalsSchema::GetFromSceneIndex(si);

    if (auto pathHandle = sgSchema.GetActiveRenderSettingsPrim()) {
        const SdfPath rspPath = pathHandle->GetTypedValue(0);
        // Validate prim.
        HdSceneIndexPrim prim = si->GetPrim(rspPath);
        if (prim.primType == HdPrimTypeTokens->renderSettings &&
            prim.dataSource) {
            if (primPath) {
                *primPath = rspPath;
            }
            return true;
        }
    }

    return false;
}

/* static */
bool
HasActiveRenderPassPrim(
    const HdSceneIndexBaseRefPtr &si,
    SdfPath *primPath /* = nullptr */)
{
    if (!si) {
        return false;
    }

    HdSceneGlobalsSchema sgSchema =
        HdSceneGlobalsSchema::GetFromSceneIndex(si);

    if (auto pathHandle = sgSchema.GetActiveRenderPassPrim()) {
        const SdfPath rpPath = pathHandle->GetTypedValue(0);
        // Validate prim.
        HdSceneIndexPrim prim = si->GetPrim(rpPath);
        if (prim.primType == HdPrimTypeTokens->renderPass &&
            prim.dataSource) {
            if (primPath) {
                *primPath = rpPath;
            }
            return true;
        }
    }

    return false;
}

/* static */
bool
GetCurrentFrame(const HdSceneIndexBaseRefPtr &si, double *frame)
{
    if (!si) {
        return false;
    }

    HdSceneGlobalsSchema sgSchema = HdSceneGlobalsSchema::GetFromSceneIndex(si);
    if (!sgSchema) {
        return false;
    }

    if (auto frameHandle = sgSchema.GetCurrentFrame()) {
        const double frameValue = frameHandle->GetTypedValue(0);
        if (std::isnan(frameValue)) {
            return false;
        }
        *frame = frameValue;
        return true;
    }

    return false;
}

CameraUtilConformWindowPolicy
ToConformWindowPolicy(const TfToken &token)
{
    if (token == HdAspectRatioConformPolicyTokens->adjustApertureWidth) {
        return CameraUtilMatchVertically;
    }
    if (token == HdAspectRatioConformPolicyTokens->adjustApertureHeight) {
        return CameraUtilMatchHorizontally;
    }
    if (token == HdAspectRatioConformPolicyTokens->expandAperture) {
        return CameraUtilFit;
    }
    if (token == HdAspectRatioConformPolicyTokens->cropAperture) {
        return CameraUtilCrop;
    }
    if (token == HdAspectRatioConformPolicyTokens->adjustPixelAspectRatio) {
        return CameraUtilDontConform;
    }

    TF_WARN(
        "Invalid aspectRatioConformPolicy value '%s', "
        "falling back to expandAperture.", token.GetText());
    
    return CameraUtilFit;
}

void
PrintSceneIndex(
    std::ostream &out,
    const HdSceneIndexBaseRefPtr &si,
    const SdfPath &rootPath /* = SdfPath::AbsoluteRootPath()*/,
    const PrintSceneIndexOptions &options /* = {} */)
{
    // Traverse the scene index to populate a lexicographically ordered path
    // vector.
    std::vector<SdfPath> primPaths;
    HdSceneIndexPrimView view(si, rootPath);
    for (auto it = view.begin(); it != view.end(); ++it) {
        primPaths.push_back(*it);
    }
    std::sort(primPaths.begin(), primPaths.end());

    const HdDebugPrintDataSourceOptions dsOptions {
        options.suppressArrayValues,
        options.sanitizeForDiff,
        options.maxDepth
    };

    // Process prims in batches: parallelize prim and data source queries
    // within each batch, then write and release the formatted output for that
    // batch before starting the next one.
    // This bounds peak memory to batchSize strings rather than all prims.
    static constexpr size_t s_batchSize = 256;
    const size_t n = primPaths.size();

    std::vector<std::string> batchStrings(s_batchSize);

    for (size_t batchStart = 0; batchStart < n; batchStart += s_batchSize) {
        const size_t batchEnd = std::min(batchStart + s_batchSize, n);
        const size_t batchCount = batchEnd - batchStart;

        batchStrings.assign(batchCount, {});

        WorkParallelForN(batchCount, [&](size_t begin, size_t end) {
            for (size_t i = begin; i < end; ++i) {
                const SdfPath &primPath = primPaths[batchStart + i];
                HdSceneIndexPrim prim = si->GetPrim(primPath);
                if (!prim.dataSource) {
                    continue;
                }
                std::ostringstream ss;
                ss << "<" << primPath << "> type = " << prim.primType << "\n";
                HdDebugPrintDataSource(
                    ss, prim.dataSource, /* indent = */1, dsOptions);
                batchStrings[i] = options.sanitizeForDiff
                    ? _SanitizeForDiff(ss.str())
                    : ss.str();
            }
        });

        for (const std::string &s : batchStrings) {
            out << s;
        }
    }
}

HdContainerDataSourceHandle
ConvertHdMaterialNetworkToHdMaterialNetworkSchema(
    const HdMaterialNetworkMap& hdNetworkMap)
{
    HD_TRACE_FUNCTION();

    TfTokenVector terminalsNames;
    std::vector<HdDataSourceBaseHandle> terminalsValues;
    std::vector<TfToken> nodeNames;
    std::vector<HdDataSourceBaseHandle> nodeValues;

    struct ParamData {
        VtValue value;
        TfToken colorSpace;
        TfToken typeName;
    };

    for (auto const &iter: hdNetworkMap.map) {
        const TfToken &terminalName = iter.first;
        const HdMaterialNetwork &hdNetwork = iter.second;

        if (hdNetwork.nodes.empty()) {
            continue;
        }

        terminalsNames.push_back(terminalName);

        // Transfer over individual nodes.
        // Note that the same nodes may be shared by multiple terminals.
        // We simply overwrite them here.
        for (const HdMaterialNode &node : hdNetwork.nodes) {
            std::vector<TfToken> paramsNames;
            std::vector<HdDataSourceBaseHandle> paramsValues;

            // Gather parameter value, colorspace and typename metadata in 
            // paramsInfo, a mapping of the parameter name to its value and 
            // metadata.
            std::map<std::string, ParamData> paramsInfo;
            for (const auto &p : node.parameters) {

                // Colorspace metadata - strip "colorSpace" prefix 
                const std::pair<std::string, bool> csRes = 
                    SdfPath::StripPrefixNamespace(p.first, 
                        HdMaterialNodeParameterSchemaTokens->colorSpace);
                if (csRes.second) {
                    paramsInfo[csRes.first].colorSpace = p.second.Get<TfToken>();
                    continue;
                }

                // TypeName metadata - strip "typeName" prefix 
                const std::pair<std::string, bool> vtRes = 
                    SdfPath::StripPrefixNamespace(p.first, 
                        HdMaterialNodeParameterSchemaTokens->typeName);
                if (vtRes.second) {
                    paramsInfo[vtRes.first].typeName = p.second.Get<TfToken>();
                    continue;
                }

                // Value 
                paramsInfo[p.first].value = p.second.Get<VtValue>();
            }

            // Create and store the HdMaterialNodeParameter DataSource
            for (const auto &item : paramsInfo) {
                paramsNames.push_back(TfToken(item.first));
                paramsValues.push_back(
                    HdMaterialNodeParameterSchema::Builder()
                        .SetValue(
                            HdRetainedTypedSampledDataSource<VtValue>::New(
                                item.second.value))
                        .SetColorSpace(
                            item.second.colorSpace.IsEmpty()
                            ? nullptr
                            : HdRetainedTypedSampledDataSource<TfToken>::New(
                                item.second.colorSpace))
                        .SetTypeName(
                            item.second.typeName.IsEmpty()
                            ? nullptr
                            : HdRetainedTypedSampledDataSource<TfToken>::New(
                                item.second.typeName))
                        .Build()
                );
            }

            // Accumulate array connections to the same input
            TfDenseHashMap<TfToken,
                TfSmallVector<HdDataSourceBaseHandle, 8>, TfToken::HashFunctor> 
                    connectionsMap;

            TfSmallVector<TfToken, 8> cNames;
            TfSmallVector<HdDataSourceBaseHandle, 8> cValues;

            for (const HdMaterialRelationship &rel : hdNetwork.relationships) {
                if (rel.outputId == node.path) {
                    TfToken outputPath = rel.inputId.GetToken(); 
                    TfToken outputName = TfToken(rel.inputName.GetString());

                    HdDataSourceBaseHandle c = 
                        HdMaterialConnectionSchema::Builder()
                            .SetUpstreamNodePath(
                                HdRetainedTypedSampledDataSource<TfToken>::New(
                                    outputPath))
                            .SetUpstreamNodeOutputName(
                                HdRetainedTypedSampledDataSource<TfToken>::New(
                                    outputName))
                            .Build();

                    connectionsMap[
                        TfToken(rel.outputName.GetString())].push_back(c);
                }
            }

            cNames.reserve(connectionsMap.size());
            cValues.reserve(connectionsMap.size());

            // NOTE: not const because HdRetainedSmallVectorDataSource needs
            //       a non-const HdDataSourceBaseHandle*
            for (auto &entryPair : connectionsMap) {
                cNames.push_back(entryPair.first);
                cValues.push_back(
                    HdRetainedSmallVectorDataSource::New(
                        entryPair.second.size(), entryPair.second.data()));
            }

            nodeNames.push_back(node.path.GetToken());
            nodeValues.push_back(
                HdMaterialNodeSchema::Builder()
                    .SetParameters(
                        HdRetainedContainerDataSource::New(
                            paramsNames.size(), 
                            paramsNames.data(),
                            paramsValues.data()))
                    .SetInputConnections(
                        HdRetainedContainerDataSource::New(
                            cNames.size(), 
                            cNames.data(),
                            cValues.data()))
                    .SetNodeIdentifier(
                        HdRetainedTypedSampledDataSource<TfToken>::New(
                            node.identifier))
                    .Build());
        }

        terminalsValues.push_back(
            HdMaterialConnectionSchema::Builder()
                .SetUpstreamNodePath(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        hdNetwork.nodes.back().path.GetToken()))
                .SetUpstreamNodeOutputName(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        terminalsNames.back()))
                .Build());
    }

    HdContainerDataSourceHandle nodesDefaultContext = 
        HdRetainedContainerDataSource::New(
            nodeNames.size(),
            nodeNames.data(),
            nodeValues.data());

    HdContainerDataSourceHandle terminalsDefaultContext = 
        HdRetainedContainerDataSource::New(
            terminalsNames.size(),
            terminalsNames.data(),
            terminalsValues.data());

    HdContainerDataSourceHandle configDefaultContext =
        ConvertVtDictionaryToContainerDS(hdNetworkMap.config);

    return HdMaterialNetworkSchema::Builder()
        .SetNodes(nodesDefaultContext)
        .SetTerminals(terminalsDefaultContext)
        .SetConfig(configDefaultContext)
        .Build();
}

HdContainerDataSourceHandle
ConvertHdMaterialNetworkToHdMaterialSchema(
    const HdMaterialNetworkMap &hdNetworkMap)
{
    // Create the material network, potentially one per network selector
    HdDataSourceBaseHandle network = 
        ConvertHdMaterialNetworkToHdMaterialNetworkSchema(hdNetworkMap);

    TfToken defaultContext = HdMaterialSchemaTokens->universalRenderContext;
    return HdMaterialSchema::BuildRetained(
        1, 
        &defaultContext, 
        &network);
}

HdContainerDataSourceHandle
ConvertVtDictionaryToContainerDS(const VtDictionary &dict)
{
    TfTokenVector names;
    std::vector<HdDataSourceBaseHandle> values;
    const size_t numDictEntries = dict.size();
    names.reserve(numDictEntries);
    values.reserve(numDictEntries);

    for (const auto &pair : dict) {
        names.push_back(TfToken(pair.first));
        values.push_back(HdCreateTypedRetainedDataSource(pair.second));
    }
    return HdRetainedContainerDataSource::New(
        names.size(), names.data(), values.data());
}

}

PXR_NAMESPACE_CLOSE_SCOPE
