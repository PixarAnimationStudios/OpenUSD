//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
///
/// \file usdUtils/assetLocalization.cpp
#include "pxr/pxr.h"
#include "pxr/usd/usdUtils/assetLocalization.h"
#include "pxr/usd/usdUtils/debugCodes.h"

#include "pxr/usd/ar/packageUtils.h"
#include "pxr/usd/ar/resolver.h"
#include "pxr/usd/sdf/assetPath.h"
#include "pxr/usd/sdf/fileFormat.h"
#include "pxr/usd/sdf/layer.h"
#include "pxr/usd/sdf/layerUtils.h"
#include "pxr/usd/sdf/primSpec.h"
#include "pxr/usd/sdf/reference.h"
#include "pxr/usd/sdf/types.h"
#include "pxr/usd/sdf/variantSetSpec.h"
#include "pxr/usd/sdf/variantSpec.h"
#include "pxr/usd/usd/clipsAPI.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/usd/tokens.h"
#include "pxr/usd/usdShade/udimUtils.h"

#include "pxr/base/arch/regex.h"
#include "pxr/base/tf/fileUtils.h"
#include "pxr/base/tf/pathUtils.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/trace/trace.h"

#include <stack>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

bool 
UsdUtils_LocalizationContext::Process(
    const SdfLayerRefPtr &layer)
{
    if (!layer) {
        TF_CODING_ERROR("Unable to process null layer");
        return false;
    }

    _rootLayer = layer;

    _composedExpressionVariables.clear();
    _composedExpressionVariables.emplace_back(layer->GetExpressionVariables());

    _encounteredPaths.insert(_rootLayer->GetIdentifier());
    _ProcessLayer(_rootLayer, 0U);

    while (!_queue.empty()) {
        const QueueItem item = _queue.back();
        _queue.pop_back();
        

        if (!UsdStage::IsSupportedFile(item.anchoredPath)) {
            continue;
        }

        SdfLayerRefPtr layer = SdfLayer::FindOrOpen(item.anchoredPath);
        if (!layer) {
            continue;
        }

        // Depending how this layer was enqueued (i.e. from a reference) we
        // may need to compute the composed set of expression variables.
        size_t expressionVariablesIndex = item.composeExpressionVariables 
            ? _ComposeExpressionVariables(
                item.parentExpressionVariablesIndex, layer) 
            : item.parentExpressionVariablesIndex;

        _ProcessLayer(layer, expressionVariablesIndex);
    }

    return true;
}

void
UsdUtils_LocalizationContext::_EnqueueDependencies(
    const SdfLayerRefPtr layer,
    size_t expressionVariablesIndex,
    const std::vector<std::string> &dependencies,
    bool composeExpressionVariables)
{
    for (const auto &dependency : dependencies) {
        _EnqueueDependency(layer, expressionVariablesIndex, dependency, 
                           composeExpressionVariables);
    }
}

void 
UsdUtils_LocalizationContext::_EnqueueDependency(
    const SdfLayerRefPtr layer,
    size_t expressionVariablesIndex,
    const std::string &assetPath)
{
    _EnqueueDependency(layer, expressionVariablesIndex, assetPath, 
                       /*composeExpressionVariables*/ false);
}

void 
UsdUtils_LocalizationContext::_EnqueueDependency(
    const SdfLayerRefPtr layer,
    size_t expressionVariablesIndex,
    const std::string &assetPath,
    bool composeExpressionVariables) 
{
    if (!_recurseLayerDependencies || assetPath.empty()) {
        return;
    }

    const std::string processedPath = UsdUtils_EvaluateVariableExpressionInPath(
        _composedExpressionVariables[expressionVariablesIndex], assetPath);

    if (processedPath.empty()) {
        return;
    }

    const std::string anchoredPath = 
        SdfComputeAssetPathRelativeToLayer(layer, processedPath);

    if (_encounteredPaths.count(anchoredPath) > 0 || 
        _dependenciesToSkip.count(anchoredPath)) {
        return;
    }

    _encounteredPaths.insert(anchoredPath);

    const std::pair<std::string, std::string> splitIdentifier =
        SdfLayer::SplitIdentifier(anchoredPath);

    if (!_delegate->PathShouldResolve(splitIdentifier.first)) {
        return;
    }

    ArResolvedPath resolvedPath = ArGetResolver().Resolve(
        splitIdentifier.first);
    if (resolvedPath.empty()) {
        TF_WARN("Failed to resolve reference @%s@ with computed asset path "
            "@%s@ found in layer @%s@.",
            processedPath.c_str(),
            anchoredPath.c_str(),
            layer->GetRealPath().c_str());

        return;
    }

    QueueItem& item = _queue.emplace_back();
    item.anchoredPath = anchoredPath;
    item.parentExpressionVariablesIndex = expressionVariablesIndex;
    item.composeExpressionVariables = composeExpressionVariables;
}

void 
UsdUtils_LocalizationContext::_ProcessLayer(
    const SdfLayerRefPtr& layer,
    size_t expressionVariablesIndex) 
{
    _ProcessSublayers(layer, expressionVariablesIndex);

    std::stack<SdfPrimSpecHandle> dfs;
    dfs.push(layer->GetPseudoRoot());

    while (!dfs.empty()) {
        SdfPrimSpecHandle curr = dfs.top();
        dfs.pop();

        if (!curr) {
            TF_WARN("Skipping an invalid prim spec while processing layer @%s@.",
                    layer->GetIdentifier().c_str());
            continue;
        }

        // Metadata is processed even on the pseudoroot, which ensures
        // we process layer metadata properly.
        _ProcessMetadata(layer, expressionVariablesIndex, curr);
        if (curr != layer->GetPseudoRoot()) {
            _ProcessPayloads(layer, expressionVariablesIndex, curr);
            _ProcessProperties(layer, expressionVariablesIndex, curr);
            _ProcessReferences(layer, expressionVariablesIndex, curr);
        }

        // variants "children"
        for (const SdfVariantSetsProxy::value_type& p :
            curr->GetVariantSets()) {
            for (const SdfVariantSpecHandle& variantSpec :
                p.second->GetVariantList()) {
                dfs.push(variantSpec->GetPrimSpec());
            }
        }

        // children
        for (const SdfPrimSpecHandle& child : curr->GetNameChildren()) {
            dfs.push(child);
        }
    }
}

// Computes the new set of expression variables for a layer with respect to
// is parent layer.  In the case that this layer does not have any
// expression variables, we dop not need to do anything here.
size_t 
UsdUtils_LocalizationContext::_ComposeExpressionVariables(
    size_t parentExpressionVarIndex, 
    const SdfLayerRefPtr& layer)
{
    const VtDictionary layerVariables = layer->GetExpressionVariables();
    if (layerVariables.empty()) {
        return parentExpressionVarIndex;
    }

    const size_t index = _composedExpressionVariables.size();
    const VtDictionary& parentVariables = 
        _composedExpressionVariables[parentExpressionVarIndex];
    VtDictionary composedVariables = 
        VtDictionaryOver(layerVariables, parentVariables);

    _composedExpressionVariables.emplace_back(std::move(composedVariables));

    return index;
}

void 
UsdUtils_LocalizationContext::_ProcessSublayers(
    const SdfLayerRefPtr& layer,
    size_t expressionVariablesIndex)
{
    const std::vector<std::string> sublayers = layer->GetSubLayerPaths();

    if (sublayers.empty()) {
        return;
    }

    const VtDictionary& expressionVariables =
        _composedExpressionVariables[expressionVariablesIndex];

    _delegate->BeginProcessingSublayers(layer);

    for (const std::string& sublayerPath : sublayers) {
        const UsdUtilsDependencyInfo info = _delegate->ProcessSublayer(
            layer, expressionVariables, sublayerPath);

        // Do not traverse sublayers that have been removed by the delegate.
        if (info.GetAssetPath().empty()) {
            continue;
        }

        _EnqueueDependency(layer, expressionVariablesIndex, sublayerPath);
        _EnqueueDependency(
            layer, expressionVariablesIndex, info.GetAssetPath());
        _EnqueueDependencies(
            layer, expressionVariablesIndex, info.GetDependencies());
    }

    _delegate->EndProcessingSublayers(layer);
}

static 
std::vector<std::string> 
_GetClipSets(
    const SdfPrimSpecHandle &primSpec)
{
    std::vector<std::string> clipSets;
    VtValue clipsValue = primSpec->GetInfo(UsdTokens->clips);

    if (clipsValue.IsEmpty() || !clipsValue.IsHolding<VtDictionary>()) {
        return clipSets;
    }

    const VtDictionary& clipsDict = clipsValue.UncheckedGet<VtDictionary>();

    for (auto &clipSet : clipsDict) {
        if (clipSet.second.IsHolding<VtDictionary>()) {
            clipSets.emplace_back(clipSet.first);
        }
    }

    return clipSets;
}

static
std::string
_GetTemplateAssetPathForClipSet(
    const SdfPrimSpecHandle &primSpec,
    const std::string &clipSetName)
{
    const VtDictionary clipsDict = 
        primSpec->GetInfo(UsdTokens->clips).UncheckedGet<VtDictionary>();

    const std::string keyPath = 
        clipSetName + ":" + UsdClipsAPIInfoKeys->templateAssetPath.GetString();

    VtValue const * value = clipsDict.GetValueAtPath(keyPath);

    if (value){
        return value->UncheckedGet<std::string>();
    }
    else {
        return {};
    }
}


void
UsdUtils_LocalizationContext::_ProcessMetadata(
    const SdfLayerRefPtr& layer,
    size_t expressionVariablesIndex,
    const SdfPrimSpecHandle &primSpec)
{
    if (_refTypesToInclude == ReferenceType::All) {
        for (const TfToken& infoKey : primSpec->GetMetaDataInfoKeys()) {
            VtValue value = primSpec->GetInfo(infoKey);

            if (!_ValueTypeIsRelevant(value)) {
                continue;
            }

            _delegate->BeginProcessValue(layer, value);

            _ProcessAssetValue(layer, expressionVariablesIndex, infoKey, value, 
                /*processingMetadata*/ true,
                /*processingDictionary*/ false);
            _delegate->EndProcessValue(
                layer, primSpec->GetPath(), infoKey, value);
        }
    }

    // Process clips["templateAssetPath"], which is a string value 
    // containing one or more #'s. See 
    // UsdClipsAPI::GetClipTemplateAssetPath for details.
    auto clipSets = _GetClipSets(primSpec);

    for (const auto& clipSet : clipSets) {
        std::string templatePath = 
            _GetTemplateAssetPathForClipSet(primSpec, clipSet);

        if (templatePath.empty()) {
            continue;
        }

        const std::vector<std::string> clipFiles = 
            _GetTemplatedClips(layer, templatePath);

        const UsdUtilsDependencyInfo info =
            _delegate->ProcessClipTemplateAssetPath(layer, primSpec, clipSet,
                templatePath, clipFiles);

        // Do not traverse clips that have been removed by the delegate.
        if (info.GetAssetPath().empty()) {
            continue;
        }

        _EnqueueDependencies(
            layer, expressionVariablesIndex, info.GetDependencies());
        _EnqueueDependency(
            layer, expressionVariablesIndex, info.GetAssetPath());
    }
}


// XXX: In the future it may be worth investigating if _DeriveClipInfo from
// clipSetDefinition may be leveraged here for a more robust approach.
std::vector<std::string> 
UsdUtils_LocalizationContext::_GetTemplatedClips(
    const SdfLayerRefPtr& layer,
    const std::string &templateAssetPath)
{
    const std::string clipsDir = TfGetPathName(templateAssetPath);
    // Resolve clipsDir relative to this layer. 
    if (clipsDir.empty()) {
        TF_WARN("Invalid template asset path '%s'.",
            templateAssetPath.c_str());
        return std::vector<std::string>();
    }
    const std::string clipsDirAssetPath = 
        SdfComputeAssetPathRelativeToLayer(layer, clipsDir);

    // This acts as a guard against non-filesystem based resolvers
    if (!TfIsDir(clipsDirAssetPath)) {
        TF_WARN("Clips directory '%s' is not a valid directory "
            "on the filesystem.", clipsDirAssetPath.c_str());
        return std::vector<std::string>();
    }

    std::string clipsBaseName = TfGetBaseName(templateAssetPath);
    std::string globPattern = TfStringCatPaths(
            clipsDirAssetPath, TfStringReplace(clipsBaseName, "#", "*"));
    std::vector<std::string> clipAssetRefs = TfGlob(globPattern);

    if (clipAssetRefs.size() == 1 && clipAssetRefs[0] == globPattern) {
        clipAssetRefs.clear();
    }

    const auto fixupRefFunc = 
        [&clipsDirAssetPath, &clipsDir](const std::string & clipAsset) {
            // Reconstruct the raw, unresolved clip reference, for 
            // which the dependency must be processed.
            // 
            // clipsDir contains a '/' in the end, but 
            // clipsDirAssetPath does not. Hence, add a '/' to 
            // clipsDirAssetPath before doing the replace.
            return TfStringReplace(clipAsset, clipsDirAssetPath + '/', clipsDir);
    };

    std::transform(clipAssetRefs.begin(), clipAssetRefs.end(), 
                        clipAssetRefs.begin(), fixupRefFunc);

    return clipAssetRefs;
}


void 
UsdUtils_LocalizationContext::_ProcessPayloads(
    const SdfLayerRefPtr& layer,
    size_t expressionVariablesIndex,
    const SdfPrimSpecHandle &primSpec)
{
    SdfPayloadsProxy payloads = primSpec->GetPayloadList();
    if (!payloads.HasKeys()) {
        return;
    }

    const VtDictionary& expressionVariables =
        _composedExpressionVariables[expressionVariablesIndex];

    _delegate->BeginProcessingPayloads(layer, primSpec);

    for (const SdfPayload& payload : payloads.GetAppliedItems()) {
        // Local payloads refer to this layer and need no processing.
        if (payload.GetAssetPath().empty()) {
            continue;
        }

        const UsdUtilsDependencyInfo info = _delegate->ProcessPayload(
            layer, expressionVariables, payload);

        // Do not traverse payloads that have been removed by the delegate.
        if (info.GetAssetPath().empty()) {
            continue;
        }

        _EnqueueDependency(
            layer, expressionVariablesIndex, payload.GetAssetPath(),
            /*composeExpressionVariables*/ true);
        _EnqueueDependency(
            layer, expressionVariablesIndex, info.GetAssetPath(),
            /*composeExpressionVariables*/ true);
        _EnqueueDependencies(
            layer, expressionVariablesIndex, info.GetDependencies(),
            /*composeExpressionVariables*/ true);
    }

    _delegate->EndProcessingPayloads(layer, expressionVariables, primSpec);
}

void
UsdUtils_LocalizationContext::_ProcessReferences(
    const SdfLayerRefPtr& layer,
    size_t expressionVariablesIndex,
    const SdfPrimSpecHandle &primSpec)
{
    SdfReferencesProxy references = primSpec->GetReferenceList();
    if (!references.HasKeys()) {
        return;
    }

    const VtDictionary& expressionVariables =
        _composedExpressionVariables[expressionVariablesIndex];

    _delegate->BeginProcessingReferences(layer, primSpec);

    for (const SdfReference& reference : references.GetAppliedItems()) {
        // Local references refer to this layer and need no processing.
        if (reference.GetAssetPath().empty()) {
            continue;
        }

        const UsdUtilsDependencyInfo info = _delegate->ProcessReference(
            layer, expressionVariables, reference);

        // Do not traverse references that have been removed by the delegate.
        if (info.GetAssetPath().empty()) {
            continue;
        }

        _EnqueueDependency(
            layer, expressionVariablesIndex, reference.GetAssetPath(),
            /*composeExpressionVariables*/ true);
        _EnqueueDependency(
            layer, expressionVariablesIndex, info.GetAssetPath(),
            /*composeExpressionVariables*/ true);
        _EnqueueDependencies(
            layer, expressionVariablesIndex, info.GetDependencies(),
            /*composeExpressionVariables*/ true);
    }

    _delegate->EndProcessingReferences(layer, expressionVariables, primSpec);
}

void
UsdUtils_LocalizationContext::_ProcessProperties(
    const SdfLayerRefPtr& layer,
    size_t expressionVariablesIndex,
    const SdfPrimSpecHandle &primSpec)
{
    // Include external references in property values and metadata only if 
    // the client is interested in all reference types. i.e. return early if 
    // _refTypesToInclude is CompositionOnly.
    if (_refTypesToInclude == ReferenceType::CompositionOnly)
        return;

    // XXX:2016-04-14 Note that we use the field access API
    // here rather than calling GetAttributes, as creating specs for
    // large numbers of attributes, most of which are *not* asset
    // path-valued and therefore not useful here, is expensive.
    //
    const VtValue propertyNames =
        primSpec->GetField(SdfChildrenKeys->PropertyChildren);

    if (!propertyNames.IsHolding<std::vector<TfToken>>()) {
        return;
    }

    for (const auto& name : propertyNames.UncheckedGet<std::vector<TfToken>>()) {
        // For every property
        // Build an SdfPath to the property
        const SdfPath path = primSpec->GetPath().AppendProperty(name);

        // Check property metadata
        for (const TfToken& infoKey : layer->ListFields(path)) {
            if (infoKey != SdfFieldKeys->Default &&
                infoKey != SdfFieldKeys->TimeSamples) {
                VtValue value = layer->GetField(path, infoKey);

                if (!_ValueTypeIsRelevant(value)) {
                    continue;
                }

                _delegate->BeginProcessValue(layer, value);
                _ProcessAssetValue(layer, expressionVariablesIndex, value);
                _delegate->EndProcessValue(layer, path, infoKey, value);
                
            }
        }

        // Check property existence
        const VtValue vtTypeName =
            layer->GetField(path, SdfFieldKeys->TypeName);
        if (!vtTypeName.IsHolding<TfToken>()) {
            continue;
        }

        const TfToken typeName = vtTypeName.UncheckedGet<TfToken>();
        if (typeName == SdfValueTypeNames->Asset ||
            typeName == SdfValueTypeNames->AssetArray) {

            // Check default value
            VtValue defValue = layer->GetField(path, SdfFieldKeys->Default);

            if (_ValueTypeIsRelevant(defValue)) {
                _delegate->BeginProcessValue(layer, defValue);
                _ProcessAssetValue(layer, expressionVariablesIndex, defValue);
                _delegate->EndProcessValue(
                        layer, path, SdfFieldKeys->Default, defValue);
            }

            // Check timeSample values
            for (double t : layer->ListTimeSamplesForPath(path)) {
                VtValue timeSampleVal;
                if (layer->QueryTimeSample(path, t, &timeSampleVal)) {
                    if (!_ValueTypeIsRelevant(timeSampleVal)) {
                        continue;
                    }

                    _delegate->BeginProcessValue(layer, timeSampleVal);
                    _ProcessAssetValue(
                        layer, expressionVariablesIndex, timeSampleVal);
                    _delegate->EndProcessTimeSampleValue(
                            layer, path, t, timeSampleVal);
                }
            }
        }
    }
}

void 
UsdUtils_LocalizationContext::_ProcessAssetValue(
    const SdfLayerRefPtr& layer,
    size_t expressionVariablesIndex,
    const VtValue &val,
    bool processingMetadata,
    bool processingDictionary)
{
    _ProcessAssetValue(layer, expressionVariablesIndex, std::string(), val,
                       processingMetadata, processingDictionary);
}

void
UsdUtils_LocalizationContext::_ProcessAssetValue(
    const SdfLayerRefPtr& layer,
    size_t expressionVariablesIndex,
    const std::string &keyPath,
    const VtValue &val,
    bool processingMetadata,
    bool processingDictionary)
{
    if (_ShouldFilterAssetPath(keyPath, processingMetadata)) {
        return;
    }

    const VtDictionary& expressionVariables = 
        _composedExpressionVariables[expressionVariablesIndex];

    if (val.IsHolding<SdfAssetPath>()) {
        auto assetPath = val.UncheckedGet<SdfAssetPath>();
        const std::string& rawAssetPath = assetPath.GetAssetPath();

        const std::vector<std::string> dependencies = 
            _GetDependencies(layer, rawAssetPath);

        const UsdUtilsDependencyInfo info =
            _delegate->ProcessValuePath(
                    layer, expressionVariables, keyPath, rawAssetPath,
                    dependencies, processingMetadata, processingDictionary);

        // Do not traverse asset paths that have been removed by the delegate.
        if (!info.GetAssetPath().empty()) {
            _EnqueueDependency(layer, expressionVariablesIndex, rawAssetPath);
            _EnqueueDependencies(
                layer, expressionVariablesIndex, info.GetDependencies());
            _EnqueueDependency(
                layer, expressionVariablesIndex, info.GetAssetPath());
        }
    } else if (val.IsHolding<VtArray<SdfAssetPath>>()) {
        const VtArray<SdfAssetPath>& originalArray = 
            val.UncheckedGet< VtArray<SdfAssetPath> >();
        
        // ensure explicit empty array value is preserved
        if (originalArray.empty()) {
            return;
        }

        for (const SdfAssetPath& assetPath : originalArray) {
            const std::string& rawAssetPath = assetPath.GetAssetPath();
            const std::vector<std::string> dependencies = 
                _GetDependencies(layer, rawAssetPath);

            const UsdUtilsDependencyInfo info =
                _delegate->ProcessValuePathArrayElement(layer,
                        expressionVariables, keyPath, rawAssetPath,
                        dependencies);

            // Do not traverse asset paths that have been removed by the
            // delegate.
            if (info.GetAssetPath().empty()) {
                continue;
            }

            _EnqueueDependency(layer, expressionVariablesIndex, rawAssetPath);
            _EnqueueDependencies(
                layer, expressionVariablesIndex, info.GetDependencies());
            _EnqueueDependency(
                layer, expressionVariablesIndex, info.GetAssetPath());
        }

        _delegate->EndProcessingValuePathArray(layer, keyPath);
    }
    else if (val.IsHolding<VtDictionary>()) {
        const VtDictionary& originalDict = val.UncheckedGet<VtDictionary>();

        // ensure explicit empty dictionary value is preserved
        if (originalDict.empty()) {
            return;
        }

        for (const auto& p : originalDict) {
            const std::string dictKey = 
                keyPath.empty() ? p.first : keyPath + ':' + p.first;
            _ProcessAssetValue(
                layer, expressionVariablesIndex, dictKey, p.second,
                processingMetadata, /*processingDictionary*/true);
        }
    }
}

// XXX: If we are going to add support for automatically processing additional
// dependencies, they should be added here.
std::vector<std::string> 
UsdUtils_LocalizationContext::_GetDependencies(
    const SdfLayerRefPtr& layer,
    const std::string &assetPath)
{
    return _GetUdimTiles(layer, assetPath);
}

std::vector<std::string> 
UsdUtils_LocalizationContext::_GetUdimTiles(
    const SdfLayerRefPtr& layer, 
    const std::string &assetPath)
{
    std::vector<std::string> additionalPaths;

    if (!_resolveUdimPaths || !UsdShadeUdimUtils::IsUdimIdentifier(assetPath)) {
        return additionalPaths;
    }

    const std::string resolvedUdimPath = 
        UsdShadeUdimUtils::ResolveUdimPath(assetPath, layer);

    if (resolvedUdimPath.empty()) {
        return additionalPaths;
    }

    const std::vector<UsdShadeUdimUtils::ResolvedPathAndTile> resolvedPaths =
    UsdShadeUdimUtils::ResolveUdimTilePaths(resolvedUdimPath, SdfLayerHandle());

    for (const auto & udim : resolvedPaths) {
        additionalPaths.emplace_back(
            UsdShadeUdimUtils::ReplaceUdimPattern(assetPath, udim.second));
    }

    return additionalPaths;
}

bool 
UsdUtils_LocalizationContext::_ShouldFilterAssetPath(
    const std::string &key,
    bool processingMetadata) 
{
    if (!processingMetadata || !_metadataFilteringEnabled) {
        return false;
    }

    // We explicitly filter this key when the feature is enabled
    return key == "assetInfo:identifier";
}

bool 
UsdUtils_LocalizationContext::_ValueTypeIsRelevant(
    const VtValue &val)
{
    return  val.IsHolding<SdfAssetPath>() ||
            val.IsHolding<VtArray<SdfAssetPath>>() ||
            val.IsHolding<VtDictionary>();
}

class UsdUtils_ExtractExternalReferencesClient :
    public UsdUtils_ReadOnlyLocalizationClient 
{
protected:
    UsdUtilsDependencyInfo 
    _ProcessDependency (
        const SdfLayerRefPtr &, 
        const UsdUtilsDependencyInfo &depInfo,
        UsdUtils_DependencyType dependencyType) override
    {
        if (depInfo.GetDependencies().empty()) {
            PlaceAsset(depInfo.GetAssetPath(), dependencyType);
        }
        else {
            for (const auto& dependency : depInfo.GetDependencies()) {
                PlaceAsset(dependency, dependencyType);
            }
        }

        return {};
    }

private:
    void PlaceAsset(
        const std::string &dependency, 
        UsdUtils_DependencyType dependencyType)
    {
        switch(dependencyType) {
            case UsdUtils_DependencyType::Sublayer:
                sublayers.emplace_back(dependency);
                break;
            case UsdUtils_DependencyType::Reference:
            case UsdUtils_DependencyType::ClipTemplateAssetPath:
                references.emplace_back(dependency);
                break;
            case UsdUtils_DependencyType::Payload:
                payloads.emplace_back(dependency);
                break;
        }
    }

public:
    void SortAndRemoveDuplicates() {
        std::sort(sublayers.begin(), sublayers.end());
        sublayers.erase(std::unique(sublayers.begin(), sublayers.end()),
            sublayers.end());
        
        std::sort(references.begin(), references.end());
        references.erase(std::unique(references.begin(), references.end()),
            references.end());

        std::sort(payloads.begin(), payloads.end());
        payloads.erase(std::unique(payloads.begin(), payloads.end()),
            payloads.end());
    }

    std::vector<std::string> sublayers, references, payloads;
};

void UsdUtils_ExtractExternalReferences(
    const std::string& filePath,
    const UsdUtils_LocalizationContext::ReferenceType refTypesToInclude,
    std::vector<std::string>* outSublayers,
    std::vector<std::string>* outReferences,
    std::vector<std::string>* outPayloads,
    const UsdUtilsExtractExternalReferencesParams& params)
{
    TRACE_FUNCTION();

    UsdUtils_ExtractExternalReferencesClient client;
    UsdUtils_LocalizationContext context(&client);
    context.SetRefTypesToInclude(refTypesToInclude);
    context.SetRecurseLayerDependencies(false);
    context.SetResolveUdimPaths(params.GetResolveUdimPaths());

    context.Process(SdfLayer::FindOrOpen(filePath));
    client.SortAndRemoveDuplicates();

    if (outSublayers) {
        *outSublayers = std::move(client.sublayers);
    }
    if (outReferences) {
        *outReferences = std::move(client.references);
    }
    if (outPayloads) {
        *outPayloads = std::move(client.payloads);
    }
}

PXR_NAMESPACE_CLOSE_SCOPE
