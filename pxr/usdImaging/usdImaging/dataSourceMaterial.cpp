//
// Copyright 2022 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/dataSourceMaterial.h"

#include "pxr/usdImaging/usdImaging/dataSourceAttribute.h"
#include "pxr/usdImaging/usdImaging/dataSourceAttributeColorSpace.h"
#include "pxr/usdImaging/usdImaging/dataSourceAttributeTypeName.h"
#include "pxr/usdImaging/usdImaging/tokens.h"

#include "pxr/usd/usdLux/lightAPI.h"
#include "pxr/usd/usdLux/lightFilter.h"

#include "pxr/usd/usdShade/material.h"
#include "pxr/usd/usdShade/materialBindingAPI.h"
#include "pxr/usd/usdShade/nodeDefAPI.h"
#include "pxr/usd/usdShade/utils.h"

#include "pxr/imaging/hd/dataSource.h"
#include "pxr/imaging/hd/lazyContainerDataSource.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/imaging/hd/materialConnectionSchema.h"
#include "pxr/imaging/hd/materialNetworkSchema.h"
#include "pxr/imaging/hd/materialNodeSchema.h"
#include "pxr/imaging/hd/materialNodeParameterSchema.h"
#include "pxr/imaging/hd/materialSchema.h"
#include "pxr/imaging/hd/materialInterfaceSchema.h"
#include "pxr/imaging/hd/materialInterfaceParameterSchema.h"
#include "pxr/imaging/hd/materialInterfaceMappingSchema.h"
#include "pxr/imaging/hd/schemaTypeDefs.h"
#include "pxr/imaging/hd/utils.h"

#include "pxr/base/work/utils.h"
#include "pxr/base/tf/staticTokens.h"

PXR_NAMESPACE_OPEN_SCOPE

namespace
{

// Strip </prefix> from </prefix/path> to yield <path>
SdfPath
_RelativePath(const SdfPath &prefix, const SdfPath &path)
{
    return prefix.IsEmpty() ? path
        : path.ReplacePrefix(prefix, SdfPath::ReflexiveRelativePath());
}

// Extract the renderContext from an output name, ex:
// "outputs:surface" -> ""
// "outputs:ri:surface" -> "ri"
TfToken
_GetRenderContextForShaderOutput(UsdShadeOutput const& output)
{
    TfToken ns = output.GetAttr().GetNamespace();
    if (TfStringStartsWith(ns, UsdShadeTokens->outputs)) {
        return TfToken(ns.GetString().substr(UsdShadeTokens->outputs.size()));
    }
    // Empty namespace, e.g. "outputs:foo" -> ""
    return TfToken();
}

// For the fixed terminal cases (e.g. light, lightFilter, volumeFilter) there are
// no output connections to examine for authored renderContexts. Instead,
// we must examine the nodes for renderContextNodeIdentifiers.
TfTokenVector
_CollectRenderContextsFromNodeIdentifiers(
    UsdPrim const& usdPrim,
    const TfToken& fixedTerminalName)
{
    TRACE_FUNCTION();

    // Always offer the universal render context and the "all nodes"
    // context.
    TfTokenVector result = {
        HdMaterialSchemaTokens->universalRenderContext,
        HdMaterialSchemaTokens->all
    };

    // Determine the appropriate suffix for the shaderId property.
    const std::string shaderIdSuffix =
        ":" + SdfPath::JoinIdentifier(fixedTerminalName, TfToken("shaderId"));

    // Scan contained prims for renderContexts.
    for (TfToken const& propName: usdPrim.GetPropertyNames()) {
        if (!TfStringEndsWith(propName, shaderIdSuffix)) {
            continue;
        }
        // Extract from "{renderContext}:{shaderId}"
        TfToken renderContext(
            propName.GetString()
                .substr(0, propName.size() - shaderIdSuffix.size()));
        // Accumulate unique renderContext values.
        // (Note: we expect property names to be unique, but guard against
        // duplicating the universal or all tokens contexts above.)
        if (std::find(result.begin(), result.end(),
                      renderContext) == result.end()) {
            result.push_back(renderContext);
        }
    }
    return result;
}

bool
_Contains(const TfTokenVector &v, const TfToken &t)
{
    return std::find(v.begin(), v.end(), t) != v.end();
}

TfSmallVector<HdDataSourceBaseHandle, 2>
_GetMappings(
    const UsdShadeMaterial &material,
    const UsdShadeNodeGraph::InterfaceInputConsumersMap &consumerMap,
    const TfToken& parameterName)
{
    const auto it = 
        consumerMap.find(material.GetInput(parameterName));

    if (it == consumerMap.end()) {
        return {};
    }

    const std::vector<UsdShadeInput> &consumers = it->second;
    if (consumers.empty()) {
        return {};
    }

    TfSmallVector<HdDataSourceBaseHandle, 2> consumerContainers;
    consumerContainers.reserve(consumers.size());

    for (const UsdShadeInput &input : consumers) {
        consumerContainers.push_back(
            HdMaterialInterfaceMappingSchema::Builder()
                .SetNodePath(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        _RelativePath(material.GetPrim().GetPath(),
                            input.GetPrim().GetPath()).GetToken()))
                .SetInputName(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        input.GetBaseName()))
                .Build()
        );
    }

    return consumerContainers;
}

HdVectorDataSourceHandle
_GetMappingsDataSource(
    const UsdShadeMaterial &material,
    const UsdShadeNodeGraph::InterfaceInputConsumersMap &consumerMap,
    const TfToken& parameterName)
{
    const TfSmallVector<HdDataSourceBaseHandle, 2> consumerContainers =
        _GetMappings(material, consumerMap, parameterName);

    return HdRetainedSmallVectorDataSource::New(
        consumerContainers.size(), consumerContainers.data()); 
}

HdContainerDataSourceHandle
_BuildMaterialInterfaceParameter(
    const UsdShadeMaterial &material,
    const UsdShadeNodeGraph::InterfaceInputConsumersMap &consumerMap,
    const TfToken& parameterName)
{
    // Need usdInput to identify the displayGroup and displayName
    const UsdShadeInput usdInput = material.GetInput(parameterName);
    
    // Only fetch display name if UsdAttribute isn't expired
    TfToken displayName;
    if (const UsdAttribute usdInputAttr = usdInput.GetAttr()) {
        displayName = TfToken(usdInputAttr.GetDisplayName());
    }        
    
    return HdMaterialInterfaceParameterSchema::Builder()
        .SetDisplayGroup(
            HdRetainedTypedSampledDataSource<TfToken>::New(
                TfToken(usdInput.GetDisplayGroup())))
        .SetDisplayName(
            HdRetainedTypedSampledDataSource<TfToken>::New(
                displayName))
        .SetMappings(
            _GetMappingsDataSource(material, consumerMap, parameterName))
        .Build();
}

class _UsdImagingDataSourceInterfaceParameters : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_UsdImagingDataSourceInterfaceParameters);

    TfTokenVector GetNames() override
    {
        return _consumerMapKeys;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override
    {
        return _BuildMaterialInterfaceParameter(_material, _consumerMap, name);
    }

private:

    _UsdImagingDataSourceInterfaceParameters(const UsdShadeMaterial &material)
    : _material(material)
    {
        _consumerMap = _material.ComputeInterfaceInputConsumersMap(true);

        _consumerMapKeys.reserve(_consumerMap.size());
        for (const auto &nameConsumersPair : _consumerMap) {
            // The interface parameters are only known by their basenames
            _consumerMapKeys.push_back(nameConsumersPair.first.GetBaseName());
        }
    }

    UsdShadeMaterial _material;
    UsdShadeNodeGraph::InterfaceInputConsumersMap _consumerMap;
    TfTokenVector _consumerMapKeys;
};

class _UsdImagingDataSourceShadingNodeParameters : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_UsdImagingDataSourceShadingNodeParameters);

    TfTokenVector GetNames() override
    {
        TfTokenVector result;
        const std::vector<UsdShadeInput> shadeNodeInputs =
            _shaderNode.GetInputs();
        result.reserve(shadeNodeInputs.size());
        for (UsdShadeInput const & input: shadeNodeInputs) {
            for (UsdAttribute const& attr:
                 input.GetValueProducingAttributes()) {
                UsdShadeAttributeType attrType =
                    UsdShadeUtils::GetType(attr.GetName());
                if (attrType == UsdShadeAttributeType::Input) {
                    // Found at least one
                    result.push_back(input.GetBaseName());
                    // Proceed to next input
                    break;
                }
            }
        }
        return result;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override
    {
        UsdShadeInput input = _shaderNode.GetInput(name);
        if (!input.IsDefined()) {
            return nullptr;
        }

        for (UsdAttribute const& attr:
             input.GetValueProducingAttributes()) {
            UsdShadeAttributeType attrType =
                UsdShadeUtils::GetType(attr.GetName());
            if (attrType == UsdShadeAttributeType::Input) {
                // Skip UsdUVTextureNode's inputs:sourceColorSpace as this will
                // be consolidated as the color space on the node's input:file 
                // parameter
                if (attr.GetName() == "inputs:sourceColorSpace") {
                    continue;
                }
                const HdDataSourceLocator paramValueLocator(
                    name, HdMaterialNodeParameterSchemaTokens->value);
                return HdMaterialNodeParameterSchema::Builder()
                    .SetValue(
                        UsdImagingDataSourceAttributeNew(attr, _stageGlobals,
                            _sceneIndexPath,
                            _locatorPrefix.Append(paramValueLocator)))
                    .SetColorSpace(
                        (attr.GetRoleName() == SdfValueRoleNames->Color ||
                         attr.GetTypeName() == SdfValueTypeNames->Asset)
                            ? UsdImagingDataSourceAttributeColorSpace::New(attr)
                            : nullptr)
                    .SetTypeName(
                        UsdImagingDataSourceAttributeTypeName::New(attr))
                    .Build();
            }
        }

        // fallback case for requested but unauthored inputs on lights or
        // light filters -- which will not return a value for
        // GetValueProducingAttributes() but can still provide an attr
        if (_shaderNode.GetPrim().HasAPI<UsdLuxLightAPI>() ||
            _shaderNode.GetPrim().IsA<UsdLuxLightFilter>()) {
            const HdDataSourceLocator paramValueLocator(
                name, HdMaterialNodeParameterSchemaTokens->value);
            return HdMaterialNodeParameterSchema::Builder()
                .SetValue(
                    UsdImagingDataSourceAttributeNew(input, _stageGlobals,
                        _sceneIndexPath,
                        _locatorPrefix.Append(paramValueLocator)))
                .Build();
        }

        return nullptr;
    }

private:
    _UsdImagingDataSourceShadingNodeParameters(
        UsdShadeShader shaderNode,
        const UsdImagingDataSourceStageGlobals &stageGlobals,
        const SdfPath &sceneIndexPath,
        const HdDataSourceLocator &locatorPrefix)
    : _shaderNode(shaderNode)
    , _stageGlobals(stageGlobals)
    , _sceneIndexPath(sceneIndexPath)
    , _locatorPrefix(locatorPrefix)
    {}

    UsdShadeShader _shaderNode;
    const UsdImagingDataSourceStageGlobals &_stageGlobals;
    SdfPath _sceneIndexPath;
    HdDataSourceLocator _locatorPrefix;
};

class _UsdImagingDataSourceShadingNodeInputs : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_UsdImagingDataSourceShadingNodeInputs);

    TfTokenVector GetNames() override
    {
        TfTokenVector result;
        const std::vector<UsdShadeInput> shadeNodeInputs =
            _shaderNode.GetInputs();
        result.reserve(shadeNodeInputs.size());
        for (UsdShadeInput const & input: shadeNodeInputs) {
            for (UsdAttribute const& attr:
                 input.GetValueProducingAttributes()) {
                UsdShadeAttributeType attrType =
                    UsdShadeUtils::GetType(attr.GetName());
                // Connections to inactive nodes are dropped.
                if (attrType == UsdShadeAttributeType::Output &&
                    attr.GetPrim().IsActive()) {
                    // Found at least one connection on this input
                    result.push_back(input.GetBaseName());
                    // Proceed to next input
                    break;
                }
            }
        }
        return result;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override
    {
        UsdShadeInput input = _shaderNode.GetInput(name);
        if (!input.IsDefined()) {
            return nullptr;
        }

        UsdShadeAttributeVector attrs =
            input.GetValueProducingAttributes(/*shaderOutputsOnly =*/ true);

        if (attrs.empty()) {
            return nullptr;
        }

        TfSmallVector<HdDataSourceBaseHandle, 8> elements;
        elements.reserve(attrs.size());

        for (const UsdAttribute &attr : attrs) {
            // Inactive nodes are not part of the network, so neither are
            // connections to them.
            if (!attr.GetPrim().IsActive()) {
                continue;
            }

            const TfToken outputPath(
                _RelativePath(_materialPrefix, attr.GetPrim().GetPath())
                .GetToken());
            const TfToken outputName = UsdShadeOutput(attr).GetBaseName();

            elements.push_back(
                HdMaterialConnectionSchema::Builder()
                    .SetUpstreamNodePath(
                        HdRetainedTypedSampledDataSource<TfToken>::New(
                            outputPath))
                    .SetUpstreamNodeOutputName(
                        HdRetainedTypedSampledDataSource<TfToken>::New(
                            outputName))
                    .Build());
        }

        if (elements.empty()) {
            return nullptr;
        }

        return HdRetainedSmallVectorDataSource::New(
            elements.size(), elements.data());
    }

private:
    _UsdImagingDataSourceShadingNodeInputs(
        UsdShadeShader shaderNode,
        const UsdImagingDataSourceStageGlobals &stageGlobals,
        const SdfPath &materialPrefix)
    : _shaderNode(shaderNode)
    , _stageGlobals(stageGlobals)
    , _materialPrefix(materialPrefix)
    {}

    UsdShadeShader _shaderNode;
    const UsdImagingDataSourceStageGlobals &_stageGlobals;
    const SdfPath _materialPrefix;
};

template <typename T>
class _UsdImagingDataSourceRenderContextIdentifiers
        : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_UsdImagingDataSourceRenderContextIdentifiers);

    TfTokenVector GetNames() override
    {
        TfTokenVector result;
        for (const TfToken &propNameToken : _t.GetPrim().GetPropertyNames()) {
            const std::string &propName = propNameToken.GetString();
            static const std::string suffix =
                ":" + _GetTypedShaderId().GetString();
            if (TfStringEndsWith(propName, suffix)) {
                result.push_back(
                    TfToken(propName.substr(0, propName.size() - suffix.size())));
            }
        }

        return result;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override
    {
        if (UsdAttribute attr = _t.GetShaderIdAttrForRenderContext(name)) {
            TfToken shaderId;
            if (attr.Get(&shaderId)) {
                return HdRetainedTypedSampledDataSource<TfToken>::New(shaderId);
            }
        }

        return nullptr;
    }

private:
    TfToken _GetTypedShaderId();
//    {
//        return TfToken();
//    }

    _UsdImagingDataSourceRenderContextIdentifiers(
        const T &t)
    : _t(t){}

    T _t;
};

template <>
TfToken
_UsdImagingDataSourceRenderContextIdentifiers<UsdLuxLightAPI>::_GetTypedShaderId()
{
    return UsdLuxTokens->lightShaderId;
}

template <>
TfToken
_UsdImagingDataSourceRenderContextIdentifiers<UsdLuxLightFilter>::_GetTypedShaderId()
{
    return UsdLuxTokens->lightFilterShaderId;
}


// Populate the "nodeTypeInfo" of a node using the "info:" attributes and
// the meta data (skipping info:id).
class _UsdImagingNodeTypeInfoSource : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_UsdImagingNodeTypeInfoSource);

    TfTokenVector GetNames() override
    {
        TfTokenVector names;
        names.push_back(UsdShadeTokens->sdrMetadata);
        // Missing metadata:
        // subIdentifier
        for (const TfToken &propNameToken :
                 _shaderNode.GetPrim().GetPropertyNames()) {
            const std::string &propName = propNameToken.GetString();
            if (propNameToken != UsdShadeTokens->infoId &&
                TfStringStartsWith(propName, _GetPrefix())) {
                names.push_back(TfToken(propName.substr(_GetPrefix().size())));
            }
        }
        return names;
    }

    HdDataSourceBaseHandle Get(const TfToken& name) override
    {
        if (name == UsdShadeTokens->sdrMetadata) {
            VtDictionary metadata;
            _shaderNode.GetPrim().GetMetadata(name, &metadata);
            return HdRetainedTypedSampledDataSource<VtDictionary>::New(
                metadata);
        }

        const TfToken attrName(_GetPrefix() + name.GetString());

        if (UsdAttribute attr = _shaderNode.GetPrim().GetAttribute(attrName)) {
            return UsdImagingDataSourceAttributeNew(attr, _stageGlobals);
        }

        return nullptr;
    }

private:
    _UsdImagingNodeTypeInfoSource(
        const UsdShadeShader& shaderNode,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
      : _shaderNode(shaderNode)
      , _stageGlobals(stageGlobals)
    {
    }

    static const std::string &_GetPrefix() {
        static const std::string prefix = "info:";
        return prefix;
    }

    UsdShadeShader _shaderNode;
    const UsdImagingDataSourceStageGlobals &_stageGlobals;
};

class _UsdImagingDataSourceShadingNode : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_UsdImagingDataSourceShadingNode);

    TfTokenVector GetNames() override
    {
        return HdMaterialNodeSchemaTokens->allTokens;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override
    {
        if (name == HdMaterialNodeSchemaTokens->nodeIdentifier) {
            TfToken nodeId;

            // Type dispatch for GetShaderId()
            if (UsdShadeNodeDefAPI nodeDef =
                UsdShadeNodeDefAPI(_shaderNode.GetPrim())) {
                // Run this case after the more specialized API's above
                // to avoid the warning in GetImplementationSource()
                // for cases where info:implementationSource does not exist.
                if (!nodeDef.GetShaderId(&nodeId)) {
                    if (SdrShaderNodeConstPtr sdrNode =
                        nodeDef.GetShaderNodeForSourceType(_renderContext)) {
                        nodeId = sdrNode->GetIdentifier();
                    }
                }
            } else if (UsdLuxLightFilter lightFilter =
                       UsdLuxLightFilter(_shaderNode.GetPrim())) {
                // Light filter
                nodeId = lightFilter.GetShaderId({_renderContext});
            } else if (UsdLuxLightAPI light =
                       UsdLuxLightAPI(_shaderNode.GetPrim())) {
                // Light
                nodeId = light.GetShaderId({_renderContext});
            } else if (UsdShadeNodeGraph nodegraph = 
                       UsdShadeNodeGraph(_shaderNode.GetPrim())) {
                // Shader graph
                nodeId = TfToken();
            }

            return HdRetainedTypedSampledDataSource<TfToken>::New(nodeId);
        }

        if (name == HdMaterialNodeSchemaTokens->renderContextNodeIdentifiers) {
            if (UsdLuxLightAPI light =
                    UsdLuxLightAPI(_shaderNode.GetPrim())) {
                return _UsdImagingDataSourceRenderContextIdentifiers<
                    UsdLuxLightAPI>::New(light);
            }
            if (UsdLuxLightFilter lightFilter =
                    UsdLuxLightFilter(_shaderNode.GetPrim())) {
                return _UsdImagingDataSourceRenderContextIdentifiers<
                    UsdLuxLightFilter>::New(lightFilter);
            }
            return nullptr;
            
        }
        
        if (name == HdMaterialNodeSchemaTokens->nodeTypeInfo) {
            if (_shaderNode.GetImplementationSource() != UsdShadeTokens->id) {
                return _UsdImagingNodeTypeInfoSource::New(
                    _shaderNode, _stageGlobals);
            }
            return nullptr;
        }

        if (name == HdMaterialNodeSchemaTokens->parameters) {
            const TfToken nodeName = 
                _RelativePath(_materialPrefix, _shaderNode.GetPath())
                .GetToken();
            return _UsdImagingDataSourceShadingNodeParameters::New(
                _shaderNode, _stageGlobals, _sceneIndexPath,
                    _locatorPrefix.IsEmpty()
                        ? _locatorPrefix
                        : _locatorPrefix
                            .Append(nodeName)
                            .Append(HdMaterialNodeSchemaTokens->parameters)
                            );

        }

        if (name == HdMaterialNodeSchemaTokens->inputConnections) {
            return _UsdImagingDataSourceShadingNodeInputs::New(
                _shaderNode, _stageGlobals, _materialPrefix);
        }

        return nullptr;
    }

private:
    _UsdImagingDataSourceShadingNode(
        UsdShadeShader shaderNode,
        const UsdImagingDataSourceStageGlobals &stageGlobals,
        const TfToken &renderContext,
        const SdfPath &sceneIndexPath,
        const HdDataSourceLocator &locatorPrefix,
        const SdfPath &materialPrefix)
    : _shaderNode(shaderNode)
    , _stageGlobals(stageGlobals)
    , _renderContext(renderContext)
    , _sceneIndexPath(sceneIndexPath)
    , _locatorPrefix(locatorPrefix)
    , _materialPrefix(materialPrefix)
    {}

    UsdShadeShader _shaderNode;
    const UsdImagingDataSourceStageGlobals &_stageGlobals;
    const TfToken _renderContext;
    SdfPath _sceneIndexPath;
    HdDataSourceLocator _locatorPrefix;
    const SdfPath _materialPrefix;
};


} // namespace anonymous

// ----------------------------------------------------------------------------

UsdImagingDataSourceMaterial::UsdImagingDataSourceMaterial(
    const UsdPrim &usdPrim,
    const UsdImagingDataSourceStageGlobals & stageGlobals,
    const TfToken &fixedTerminalName)
: _usdPrim(usdPrim)
, _stageGlobals(stageGlobals)
, _fixedTerminalName(fixedTerminalName)
{
}

UsdImagingDataSourceMaterial::~UsdImagingDataSourceMaterial()
{
}

TfTokenVector 
UsdImagingDataSourceMaterial::GetNames()
{
    if (!_fixedTerminalName.IsEmpty()) {
        // Fixed terminal materials require scanning the nodes for
        // shaderId attributes providing a renderContext.
        return _CollectRenderContextsFromNodeIdentifiers(_usdPrim, _fixedTerminalName);
    }

    TfTokenVector renderContexts;
    for (const auto& output: UsdShadeNodeGraph(_usdPrim).GetOutputs()) {
        const TfToken renderContext = _GetRenderContextForShaderOutput(output);
        // Only add a renderContext if it has not been added before so
        // we do not have duplicates (there may be multiple outputs for
        // the same renderContext).
        if (!_Contains(renderContexts, renderContext)) {
            renderContexts.push_back(renderContext);
        }
    }

    // Always add the 'all' render context
    // This context is provided to support tools that want to
    // show every node, including disconnected ones.
    renderContexts.push_back(HdMaterialSchemaTokens->all);

    return renderContexts;
}

using _TokenDataSourceMap =
    TfDenseHashMap<TfToken, HdDataSourceBaseHandle, TfHash>;

static void
_WalkGraph(
    UsdShadeConnectableAPI const &shadeNode,
    _TokenDataSourceMap * const outputNodes,
    const UsdImagingDataSourceStageGlobals &stageGlobals,
    const TfToken &renderContext,
    const SdfPath &sceneIndexPath,
    const HdDataSourceLocator &locatorPrefix,
    const SdfPath &materialPrefix = SdfPath())
{
    if (!shadeNode) {
        return;
    }

    // Inactive nodes are excluded from the network and are not walked
    // through to reach their upstream nodes.
    if (!shadeNode.GetPrim().IsActive()) {
        return;
    }

    // Check if path is incorrect
    SdfPath const nodePath = shadeNode.GetPath();
    if (nodePath == SdfPath::EmptyPath()) {
        return;
    }

    TfToken const nodeName = _RelativePath(materialPrefix, nodePath).GetToken();
    if (outputNodes->find(nodeName) != outputNodes->end()) {
        return;
    }

    HdDataSourceBaseHandle nodeValue =
        _UsdImagingDataSourceShadingNode::New(
            shadeNode, stageGlobals, renderContext, sceneIndexPath,
            locatorPrefix, materialPrefix);

    outputNodes->insert({nodeName, nodeValue});

    // Visit inputs of this node to ensure they are emitted first.
    for (UsdShadeInput const & input: shadeNode.GetInputs()) {
        for (const UsdAttribute &attr :
             input.GetValueProducingAttributes(/*shaderOutputsOnly =*/ true)) {
            _WalkGraph(
                UsdShadeConnectableAPI(attr.GetPrim()),
                outputNodes,
                stageGlobals,
                renderContext,
                sceneIndexPath,
                locatorPrefix,
                materialPrefix);
        }
    }
}

static
VtTokenArray
_GetParameterOrder(
    const UsdShadeMaterial &material)
{
    VtTokenArray parameterOrder;

    for (const TfToken& propertyName : 
        material.GetPrim().GetPropertyOrder()) 
    {
        // We only need to transmit inputs (and only their basename too)
        const auto [baseName, attrType] = 
            UsdShadeUtils::GetBaseNameAndType(TfToken(propertyName));

        if (attrType != UsdShadeAttributeType::Input) {
            continue;
        }

        parameterOrder.push_back(baseName);
    }

    return parameterOrder;
}

static
HdTokenArrayDataSourceHandle
_GetParameterOrderDataSource(
    const UsdShadeMaterial &material)
{
    return HdRetainedTypedSampledDataSource<VtTokenArray>::New(
        _GetParameterOrder(material));  
}

static
HdContainerDataSourceHandle
_BuildMaterialInterface(
    const UsdShadeMaterial &material)
{
    return HdMaterialInterfaceSchema::Builder()
        .SetParameters(
            _UsdImagingDataSourceInterfaceParameters::New(material))
        .SetParameterOrder(
            _GetParameterOrderDataSource(material))
        .Build();
}

static
HdDataSourceBaseHandle
_BuildNetwork(
    UsdShadeConnectableAPI const &terminalNode,
    const TfToken &terminalName,
    UsdImagingDataSourceStageGlobals const &stageGlobals,
    TfToken const& renderContext,
    const SdfPath &sceneIndexPath,
    const HdDataSourceLocator &locatorPrefix)
{
    _TokenDataSourceMap nodeDataSources;
    _WalkGraph(terminalNode,
                &nodeDataSources,
                stageGlobals,
                renderContext,
                sceneIndexPath,
                locatorPrefix.IsEmpty()
                    ? locatorPrefix
                    : locatorPrefix.Append(
                        HdMaterialNetworkSchemaTokens->nodes));

    // No nodes found for this renderContext.
    if (nodeDataSources.empty()) {
        return nullptr;
    }

    TfTokenVector nodeNames;
    std::vector<HdDataSourceBaseHandle> nodeValues;
    nodeNames.reserve(nodeDataSources.size());
    nodeValues.reserve(nodeDataSources.size());
    for (const auto &tokenDsPair : nodeDataSources) {
        nodeNames.push_back(tokenDsPair.first);
        nodeValues.push_back(tokenDsPair.second);
    }

    HdContainerDataSourceHandle terminalsDs = 
        HdRetainedContainerDataSource::New(
            terminalName,
            HdMaterialConnectionSchema::Builder()
                .SetUpstreamNodePath(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        terminalNode.GetPrim().GetPath().GetToken()))
                .SetUpstreamNodeOutputName(
                    HdRetainedTypedSampledDataSource<TfToken>::New(
                        terminalName))
                .Build());

    HdContainerDataSourceHandle nodesDs = 
        HdRetainedContainerDataSource::New(
            nodeNames.size(),
            nodeNames.data(),
            nodeValues.data());

    // for capture in the HdLazyContainerDataSource
    UsdShadeMaterial material(terminalNode.GetPrim());

    return HdMaterialNetworkSchema::Builder()
            .SetNodes(nodesDs)
            .SetTerminals(terminalsDs)
            .SetInterface(
                HdLazyContainerDataSource::New([material](){
                    return _BuildMaterialInterface(material);
                }))
            .Build();
}

static
UsdShadeConnectableAPI
_ComputeOutputSource(
    const UsdShadeMaterial &usdMat,
    const TfToken &outputName,
    const TfTokenVector &renderContext,
    UsdShadeConnectionSourceInfo sourceInfo) 
{
    if (outputName == UsdShadeTokens->surface) {
        return UsdShadeConnectableAPI(usdMat.ComputeSurfaceSource(
            renderContext, &sourceInfo.sourceName, &sourceInfo.sourceType));
    }
    if (outputName == UsdShadeTokens->displacement) {
        return UsdShadeConnectableAPI(usdMat.ComputeDisplacementSource(
            renderContext, &sourceInfo.sourceName, &sourceInfo.sourceType));        
    }
    if (outputName == UsdShadeTokens->volume) {
        return UsdShadeConnectableAPI(usdMat.ComputeVolumeSource(
            renderContext, &sourceInfo.sourceName, &sourceInfo.sourceType));        
    }
    return UsdShadeConnectableAPI(sourceInfo.source.GetPrim());
}

static 
HdDataSourceBaseHandle
_BuildMaterial(
    UsdShadeNodeGraph const &usdMat, 
    UsdImagingDataSourceStageGlobals const &stageGlobals,
    TfToken const& renderContext,
    const SdfPath &sceneIndexPath,
    const HdDataSourceLocator &locatorPrefix)
{
    TRACE_FUNCTION();

    TfTokenVector terminalsNames;
    std::vector<HdDataSourceBaseHandle> terminalsValues;
    TfTokenVector nodeNames;
    std::vector<HdDataSourceBaseHandle> nodeValues;

    // Strip the material path prefix from all node names.
    // This makes the network more concise to read, as well
    // as enables the potential to detect duplication as
    // the same network appears under different scene models.
    const SdfPath materialPrefix = usdMat.GetPrim().GetPath();

    _TokenDataSourceMap nodeDataSources;
    for (UsdShadeOutput &output : usdMat.GetOutputs()) {
        // When building a material for a render context other than 'all' skip 
        // terminals from other contexts.
        if (renderContext != HdMaterialSchemaTokens->all) {
            if (_GetRenderContextForShaderOutput(output) != renderContext) {
                continue;
            }
        }

        // E.g. "ri:surface"
        TfToken outputName = output.GetBaseName();

        // When building a material for the 'all' render context do not strip
        // the render context string from the output name, so that outputs for
        // different render contexts can coexist.
        if (renderContext != HdMaterialSchemaTokens->all && 
            !renderContext.IsEmpty()) {
            // Skip the renderContext and subsequent ':'
            outputName = TfToken(
                outputName.GetString().substr(renderContext.size()+1));
        }

        for (const UsdShadeConnectionSourceInfo &sourceInfo :
                output.GetConnectedSources()) {
            if (!sourceInfo.IsValid()) {
                continue;
            }

            const UsdShadeConnectableAPI upstreamShader = _ComputeOutputSource(
                UsdShadeMaterial(usdMat), outputName, {renderContext}, sourceInfo);

            // Skip terminals connected to an inactive node.
            const UsdPrim upstreamPrim = upstreamShader.GetPrim();
            if (upstreamPrim && !upstreamPrim.IsActive()) {
                continue;
            }

            const HdDataSourceLocator nodesLocatorPrefix =
                locatorPrefix.IsEmpty()
                    ? locatorPrefix
                    : locatorPrefix.Append(HdMaterialNetworkSchemaTokens->nodes);

            if (renderContext == HdMaterialSchemaTokens->all) {
                // When building a material for the 'all' render context
                // create data sources for every shader prim underneath it,
                // even if they are not connected to a terminal.
                const UsdPrim usdMaterial = usdMat.GetPrim();
                for (const UsdPrim& child : usdMaterial.GetDescendants()) {
                    const UsdShadeShader usdShader(child);
                    if (!usdShader) {
                        continue;
                    }

                    const SdfPath nodePath = usdShader.GetPath();
                    const TfToken nodeName = 
                        _RelativePath(materialPrefix, nodePath).GetToken();
                    HdDataSourceBaseHandle nodeValue =
                        _UsdImagingDataSourceShadingNode::New(
                            usdShader, stageGlobals, renderContext,
                            sceneIndexPath, nodesLocatorPrefix, materialPrefix);
                    nodeDataSources.insert({nodeName, nodeValue});
                }
            } else {
                // Walk the graph starting from an output and only include 
                // nodes that are connected to it.
                _WalkGraph(upstreamShader,
                    &nodeDataSources,
                    stageGlobals,
                    renderContext,
                    sceneIndexPath,
                    nodesLocatorPrefix,
                    materialPrefix);
            }

            terminalsNames.push_back(outputName);

            // Strip materialPrefix.
            SdfPath upstreamPath =
                _RelativePath(materialPrefix, upstreamShader.GetPath());

            terminalsValues.push_back(
                HdMaterialConnectionSchema::Builder()
                    .SetUpstreamNodePath(
                        HdRetainedTypedSampledDataSource<TfToken>::New(
                            upstreamPath.GetToken()))
                    .SetUpstreamNodeOutputName(
                        HdRetainedTypedSampledDataSource<TfToken>::New(
                            sourceInfo.sourceName))
                    .Build());
        }
    }

    if (terminalsNames.empty()) {
        return nullptr;
    }

    HdContainerDataSourceHandle terminalsDs = 
        HdRetainedContainerDataSource::New(
            terminalsNames.size(),
            terminalsNames.data(),
            terminalsValues.data());

    nodeNames.reserve(nodeDataSources.size());
    nodeValues.reserve(nodeDataSources.size());
    for (const auto &tokenDsPair : nodeDataSources) {
        nodeNames.push_back(tokenDsPair.first);
        nodeValues.push_back(tokenDsPair.second);
    }

    // Collect any 'config' on the Material prim
    TfTokenVector names;
    std::vector<HdDataSourceBaseHandle> values;
    for (const auto& prop : usdMat.GetPrim().GetPropertiesInNamespace(
            UsdImagingTokens->configPrefix)) {
        const auto& attr = prop.As<UsdAttribute>();
        if (!attr) {
            continue;
        }

        const std::string name = attr.GetName().GetString();
        std::pair<std::string, bool> result =
            SdfPath::StripPrefixNamespace(name, UsdImagingTokens->configPrefix);
        names.push_back(TfToken(result.first));

        VtValue value;
        attr.Get(&value);
        values.push_back(HdCreateTypedRetainedDataSource(value));
    }

    HdContainerDataSourceHandle nodesDs = 
        HdRetainedContainerDataSource::New(
            nodeNames.size(),
            nodeNames.data(),
            nodeValues.data());

    HdContainerDataSourceHandle configDefaultContext =
        HdRetainedContainerDataSource::New(
            names.size(), names.data(), values.data());

    return HdMaterialNetworkSchema::Builder()
        .SetNodes(nodesDs)
        .SetTerminals(terminalsDs)
        .SetConfig(configDefaultContext)
        .SetInterface(
            _BuildMaterialInterface(UsdShadeMaterial(usdMat.GetPrim())))
        .Build();
}

HdDataSourceBaseHandle 
UsdImagingDataSourceMaterial::Get(const TfToken &name)
{
    TRACE_FUNCTION();

    // sceneIndexPath and dataSourceLocator are sent along so that discovery
    // of time-varying shader parameters are managed for the hydra material
    // prim and not individual USD shader prims.
    if (_fixedTerminalName.IsEmpty()) {
        return _BuildMaterial(
            UsdShadeNodeGraph(_usdPrim), _stageGlobals, name,
            _usdPrim.GetPath(),
            HdMaterialSchema::GetDefaultLocator().Append(name));
    } else {
        // For fixed terminals, only build a network
        // for render contexts that the prim explicitly supports.
        if (!_Contains(
                _CollectRenderContextsFromNodeIdentifiers(_usdPrim, _fixedTerminalName), name)) {
            return nullptr;
        }
        return _BuildNetwork(
            UsdShadeConnectableAPI(_usdPrim),
            _fixedTerminalName, _stageGlobals, name,
            _usdPrim.GetPath(),
            HdMaterialSchema::GetDefaultLocator().Append(name));
    }
}

UsdImagingDataSourceMaterialPrim::UsdImagingDataSourceMaterialPrim(
    const SdfPath &sceneIndexPath,
    const UsdPrim &usdPrim,
    const UsdImagingDataSourceStageGlobals &stageGlobals)
 : UsdImagingDataSourcePrim(sceneIndexPath, usdPrim, stageGlobals)
{
}

UsdImagingDataSourceMaterialPrim::~UsdImagingDataSourceMaterialPrim() = default;

TfTokenVector
UsdImagingDataSourceMaterialPrim::GetNames()
{
    TfTokenVector result = UsdImagingDataSourcePrim::GetNames();
    result.push_back(HdMaterialSchema::GetSchemaToken());
    return result;
}

HdDataSourceBaseHandle
UsdImagingDataSourceMaterialPrim::Get(const TfToken &name)
{
    if (name == HdMaterialSchema::GetSchemaToken()) {
        return UsdImagingDataSourceMaterial::New(
            _GetUsdPrim(),
            _GetStageGlobals());
    }
    return UsdImagingDataSourcePrim::Get(name);
}

HdDataSourceLocatorSet
UsdImagingDataSourceMaterialPrim::Invalidate(
    UsdPrim const& prim,
    const TfToken &subprim,
    const TfTokenVector &properties,
    const UsdImagingPropertyInvalidationType invalidationType)
{
    HdDataSourceLocatorSet result =
        UsdImagingDataSourcePrim::Invalidate(
            prim, subprim, properties, invalidationType);

    if (subprim.IsEmpty()) {
        UsdShadeMaterial material(prim);
        if (material) {
            // Public interface values changes
            for (const TfToken &propertyName : properties) {
                if (UsdShadeInput::IsInterfaceInputName(
                        propertyName.GetString())) {
                    // TODO, invalidate specifically connected node parameters.
                    // FOR NOW: just dirty the whole material.

                    result.insert(HdMaterialSchema::GetDefaultLocator());
                    break;
                }
            }
        }
    }
    return result;
}

PXR_NAMESPACE_CLOSE_SCOPE
