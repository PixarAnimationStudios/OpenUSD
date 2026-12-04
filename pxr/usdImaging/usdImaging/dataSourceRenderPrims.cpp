//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/dataSourceRenderPrims.h"

#include "pxr/usdImaging/usdImaging/dataSourceAttribute.h"
#include "pxr/usdImaging/usdImaging/dataSourceMapped.h"
#include "pxr/usdImaging/usdImaging/dataSourcePrim.h"
#include "pxr/usdImaging/usdImaging/dataSourceRelationship.h"
#include "pxr/usdImaging/usdImaging/dataSourceStageGlobals.h"
#include "pxr/usdImaging/usdImaging/types.h"
#include "pxr/usdImaging/usdImaging/usdRenderProductSchema.h"
#include "pxr/usdImaging/usdImaging/usdRenderSettingsSchema.h"
#include "pxr/usdImaging/usdImaging/usdRenderVarSchema.h"

#include "pxr/imaging/hd/dataSource.h"
#include "pxr/imaging/hd/dataSourceLocator.h"
#include "pxr/imaging/hd/renderPassSchema.h"

#include "pxr/usd/sdf/path.h"
#include "pxr/usd/usd/attribute.h"
#include "pxr/usd/usd/object.h"
#include "pxr/usd/usd/prim.h"
#include "pxr/usd/usd/property.h"
#include "pxr/usd/usd/relationship.h"
#include "pxr/usd/usdRender/tokens.h"
#include "pxr/usd/usdShade/tokens.h"

#include "pxr/base/tf/token.h"
#include "pxr/base/trace/trace.h"

#include "pxr/pxr.h"

#include <string>
#include <utility>

PXR_NAMESPACE_OPEN_SCOPE

namespace {

/// Returns true if input \p propertyName contains a colon (:), after
/// stripping away leading `outputs:`, if present.
bool
_IsNamespaced(const TfToken& propertyName)
{
    static const std::string outputs = UsdShadeTokens->outputs.GetString();
    static const char sep = UsdObject::GetNamespaceDelimiter();
    const std::string& name = propertyName.GetString();
    const std::string& basename =
        (name.size() > outputs.size() &&
            name.compare(0, outputs.size(), outputs) == 0)
          ? name.substr(outputs.size())
          : name;
    return basename.find(sep) != std::string::npos;
}

// A container data source for "namespacedSettings" that vends each
// namespaced property as a live UsdImagingDataSourceAttribute or
// UsdImagingDataSourceRelationship, preserving time-varying values
// and registering them with the stage globals.
class _DataSourceNamespacedSettings : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_DataSourceNamespacedSettings);

    TfTokenVector GetNames() override
    {
        TfTokenVector names;

        for (const UsdProperty& prop :
            _prim.GetAuthoredProperties(_IsNamespaced)) {
            if (const auto& attr = prop.As<UsdAttribute>()) {
                names.push_back(attr.GetName());
            } else if (const auto& rel = prop.As<UsdRelationship>()) {
                if (rel.HasAuthoredTargets()) {
                    names.push_back(rel.GetName());
                }
            }
        }
        return names;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override
    {
        if (!_IsNamespaced(name)) { return nullptr; }

        const UsdProperty& prop = _prim.GetProperty(name);
        if (!prop) { return nullptr; }

        if (const auto& attr = prop.As<UsdAttribute>()) {
            return UsdImagingDataSourceAttributeNew(
                attr, _stageGlobals, _sceneIndexPath,
                _locatorPrefix.Append(name));
        }

        if (const auto& rel = prop.As<UsdRelationship>()) {
            if (rel.HasAuthoredTargets()) {
                return UsdImagingDataSourceRelationship::New(
                    rel, _stageGlobals);
            }
        }

        return nullptr;
    }

    static
    HdDataSourceLocatorSet
    Invalidate(
        const TfTokenVector& usdNames,
        const HdDataSourceLocator& locatorPrefix
            = HdDataSourceLocator::EmptyLocator())
    {
        HdDataSourceLocatorSet locators;
        for (const TfToken& name : usdNames) {
            if (_IsNamespaced(name)) {
                locators.insert(locatorPrefix.Append(name));
            }
        }
        return locators;
    }

private:
    _DataSourceNamespacedSettings(
        const UsdPrim &prim,
        const SdfPath &sceneIndexPath,
        const UsdImagingDataSourceStageGlobals &stageGlobals,
        const HdDataSourceLocator &locatorPrefix)
      : _prim(prim)
      , _sceneIndexPath(sceneIndexPath)
      , _stageGlobals(stageGlobals)
      , _locatorPrefix(locatorPrefix)
    { }

    UsdPrim _prim;
    SdfPath _sceneIndexPath;
    const UsdImagingDataSourceStageGlobals& _stageGlobals;
    HdDataSourceLocator _locatorPrefix;
};

/// CRTP template implementing a mapped data source plus namespacedSettings. The
/// class implementing the CRTP ( \p BASE ) must implement GetMappings() and a
/// constructor. \p HydraSchema must implement GetNamespacedSettingsLocator().
/// The CRTP template handles everything else.
template <typename BASE, typename HydraSchema>
class _MappedWithNamespacedSettings : public UsdImagingDataSourceMapped
{
public:
    // The CRTP cannot be directly instantiated
    HD_DECLARE_DATASOURCE_ABSTRACT(_MappedWithNamespacedSettings);

    TfTokenVector
    GetNames() final
    {
        TfTokenVector names = UsdImagingDataSourceMapped::GetNames();
        names.push_back(HydraSchema::GetNamespacedSettingsLocator()
            .GetLastElement());
        return names;
    }

    HdDataSourceBaseHandle
    Get(const TfToken& name) final
    {
        if (name == HydraSchema::GetNamespacedSettingsLocator()
            .GetLastElement()) {
            return _DataSourceNamespacedSettings::New(
                _usdPrim,
                _sceneIndexPath,
                _stageGlobals,
                HydraSchema::GetNamespacedSettingsLocator());
        }
        return UsdImagingDataSourceMapped::Get(name);
    }

    static
    HdDataSourceLocatorSet
    Invalidate(const TfTokenVector& usdNames)
    {
        HdDataSourceLocatorSet locators =
            UsdImagingDataSourceMapped::Invalidate(
                usdNames, BASE::GetMappings());
        locators.insert(_DataSourceNamespacedSettings::Invalidate(
            usdNames, HydraSchema::GetNamespacedSettingsLocator()));
        return locators;
    }

protected:
    friend BASE;

private:
    _MappedWithNamespacedSettings(
        const UsdPrim& usdPrim,
        const SdfPath& sceneIndexPath,
        const UsdImagingDataSourceStageGlobals& stageGlobals)
      : UsdImagingDataSourceMapped(
            usdPrim,
            sceneIndexPath,
            BASE::GetMappings(),
            stageGlobals)
    { }

};

// Various helpers to make implementing GetMappings() cleaner

// Shorter type aliases for convenience
using _PropertyMappings = UsdImagingDataSourceMapped::PropertyMappings;
using _AttributeMapping = UsdImagingDataSourceMapped::AttributeMapping;
using _RelationshipMapping = UsdImagingDataSourceMapped::RelationshipMapping;

/// Attribute factory that checks first for an authored value and returns
/// nullptr if there isn't one. Necessary to allow render products to inherit
/// UsdRenderSettingsBase properties from their parent render settings prims.
HdSampledDataSourceHandle
_AuthoredAttributeFactory(
    const UsdAttribute& usdAttr,
    const UsdImagingDataSourceStageGlobals& stageGlobals,
    const SdfPath& sceneIndexPath,
    const HdDataSourceLocator& timeVaryingFlagLocator)
{
    if (!usdAttr.HasAuthoredValue()) {
        return nullptr;
    }
    return UsdImagingDataSourceAttributeNew(
        usdAttr, stageGlobals, sceneIndexPath, timeVaryingFlagLocator);
}

/// Makes an AttributeMapping between the given \p usdName and \p hydraName
_AttributeMapping
_MakeAttributeMapping(
    const TfToken& usdName,
    const TfToken& hydraName,
    const bool authoredOnly = false)
{
    if (authoredOnly) {
        return _AttributeMapping {
            usdName,
            HdDataSourceLocator(hydraName),
            _AuthoredAttributeFactory };
    }
    return _AttributeMapping { usdName, HdDataSourceLocator(hydraName) };
}

/// Makes a RelationshipMapping between the given \p usdName and \p hydraName.
/// If \p single is true, the mapping will use the first non-empty path in the
/// USD relationship path vector, and the resulting data source will be a
/// HdPathDataSource instead of an HdPathArrayDataSource.
_RelationshipMapping
_MakeRelationshipMapping(
    const TfToken& usdName,
    const TfToken& hydraName,
    const bool single = false)
{
    return _RelationshipMapping {
        usdName,
        HdDataSourceLocator(hydraName),
        single
          ? UsdImagingDataSourceMapped
                ::GetPathFromRelationshipDataSourceFactory()
          : UsdImagingDataSourceMapped
                ::GetPathArrayFromRelationshipDataSourceFactory() };
}

} // anonymous namespace

// ----------------------------------------------------------------------------
//                               RENDER PASS
// ----------------------------------------------------------------------------
namespace {

/// A mapped data source for translating between USD RenderPass prims and
/// the HdRenderPassSchema. XXX: Until we add namespaced settings to
/// HdRenderPassSchema, this class is mainly just a convenient home for
/// the mappings. It largely delegates to the UsdImagingDataSourceMapped
/// implementations.
class _DataSourceRenderPass : public UsdImagingDataSourceMapped
{
public:
    HD_DECLARE_DATASOURCE(_DataSourceRenderPass);

    static
    _PropertyMappings
    GetMappings()
    {
        static const _PropertyMappings result({
            _MakeAttributeMapping(UsdRenderTokens->passType,
                HdRenderPassSchemaTokens->passType),
            _MakeRelationshipMapping(UsdRenderTokens->renderSource,
                HdRenderPassSchemaTokens->renderSource, true) },
            HdRenderPassSchema::GetDefaultLocator());
        return result;
    }

    static
    HdDataSourceLocatorSet
    Invalidate(const TfTokenVector& usdNames)
    {
        return UsdImagingDataSourceMapped::Invalidate(usdNames, GetMappings());
    }

private:
    // Private constructor, use static New() instead.
    _DataSourceRenderPass(
        const UsdPrim& usdPrim,
        const SdfPath& sceneIndexPath,
        const UsdImagingDataSourceStageGlobals& stageGlobals)
      : UsdImagingDataSourceMapped(
            usdPrim,
            sceneIndexPath,
            GetMappings(),
            stageGlobals)
    { }
};

} // anonymous namespace

UsdImagingDataSourceRenderPassPrim::UsdImagingDataSourceRenderPassPrim(
    const SdfPath& sceneIndexPath,
    UsdPrim usdPrim,
    const UsdImagingDataSourceStageGlobals& stageGlobals)
  : UsdImagingDataSourcePrim(sceneIndexPath, std::move(usdPrim), stageGlobals)
{ }

TfTokenVector
UsdImagingDataSourceRenderPassPrim::GetNames()
{
    // Note: Skip properties on UsdImagingDataSourcePrim.
    return { HdRenderPassSchema::GetSchemaToken() };
}

HdDataSourceBaseHandle
UsdImagingDataSourceRenderPassPrim::Get(const TfToken & name)
{
    if (name == HdRenderPassSchema::GetSchemaToken()) {
        return _DataSourceRenderPass::New(
            _GetUsdPrim(),
            _GetSceneIndexPath(),
            _GetStageGlobals());
    }

    // Note: Skip properties on UsdImagingDataSourcePrim.
    return nullptr;
}

HdDataSourceLocatorSet
UsdImagingDataSourceRenderPassPrim::Invalidate(
    const UsdPrim& /* prim */,
    const TfToken& /* subprim */,
    const TfTokenVector& properties,
    const UsdImagingPropertyInvalidationType /* invalidationType */)

{
    TRACE_FUNCTION();
    return _DataSourceRenderPass::Invalidate(properties);
}

// ----------------------------------------------------------------------------
//                               RENDER SETTINGS
// ----------------------------------------------------------------------------
namespace {

/// A mapped data source for translating between USD RenderSettings prims and
/// the UsdImagingUsdRenderSettingsSchema.
///
/// XXX: This data source converts from USD to the intermediate, usdImaging
/// schema UsdImagingUsdRenderSettingsSchema, not directly to the final
/// Hydra schema (HdRenderSettingsSchema). A later scene index is responsible
/// for converting UsdImagingUsdRenderSettingsSchema into HdRenderSettingsSchema
/// (see UsdImagingRenderSettingsFlatteningSceneIndex).
class _DataSourceRenderSettings
  : public _MappedWithNamespacedSettings<
        _DataSourceRenderSettings, UsdImagingUsdRenderSettingsSchema>
{
public:
    HD_DECLARE_DATASOURCE(_DataSourceRenderSettings);

    static
    _PropertyMappings
    GetMappings()
    {
        static const _PropertyMappings result({
            _MakeAttributeMapping(UsdRenderTokens->aspectRatioConformPolicy,
                UsdImagingUsdRenderSettingsSchemaTokens->aspectRatioConformPolicy),
            _MakeRelationshipMapping(UsdRenderTokens->camera,
                UsdImagingUsdRenderSettingsSchemaTokens->camera, true),
            _MakeAttributeMapping(UsdRenderTokens->dataWindowNDC,
                UsdImagingUsdRenderSettingsSchemaTokens->dataWindowNDC),
            _MakeAttributeMapping(UsdRenderTokens->disableDepthOfField,
                UsdImagingUsdRenderSettingsSchemaTokens->disableDepthOfField),
            _MakeAttributeMapping(UsdRenderTokens->disableMotionBlur,
                UsdImagingUsdRenderSettingsSchemaTokens->disableMotionBlur),
            _MakeAttributeMapping(UsdRenderTokens->includedPurposes,
                UsdImagingUsdRenderSettingsSchemaTokens->includedPurposes),
            _MakeAttributeMapping(UsdRenderTokens->materialBindingPurposes,
                UsdImagingUsdRenderSettingsSchemaTokens->materialBindingPurposes),
            _MakeAttributeMapping(UsdRenderTokens->pixelAspectRatio,
                UsdImagingUsdRenderSettingsSchemaTokens->pixelAspectRatio),
            _MakeRelationshipMapping(UsdRenderTokens->products,
                UsdImagingUsdRenderSettingsSchemaTokens->products),
            _MakeAttributeMapping(UsdRenderTokens->renderingColorSpace,
                UsdImagingUsdRenderSettingsSchemaTokens->renderingColorSpace),
            _MakeAttributeMapping(UsdRenderTokens->resolution,
                UsdImagingUsdRenderSettingsSchemaTokens->resolution) },
            UsdImagingUsdRenderSettingsSchema::GetDefaultLocator());
        return result;
    }

private:
    // Private constructor, use static New() instead.
    _DataSourceRenderSettings(
        const UsdPrim& usdPrim,
        const SdfPath& sceneIndexPath,
        const UsdImagingDataSourceStageGlobals& stageGlobals)
      : _MappedWithNamespacedSettings(
            usdPrim,
            sceneIndexPath,
            stageGlobals)
    { }
};

} // anonymous namespace

UsdImagingDataSourceRenderSettingsPrim::UsdImagingDataSourceRenderSettingsPrim(
    const SdfPath& sceneIndexPath,
    UsdPrim usdPrim,
    const UsdImagingDataSourceStageGlobals& stageGlobals)
  : UsdImagingDataSourcePrim(sceneIndexPath, std::move(usdPrim), stageGlobals)
{ }

TfTokenVector
UsdImagingDataSourceRenderSettingsPrim::GetNames()
{
    // Note: Skip properties on UsdImagingDataSourcePrim.
    return { UsdImagingUsdRenderSettingsSchema::GetSchemaToken() };
}

HdDataSourceBaseHandle
UsdImagingDataSourceRenderSettingsPrim::Get(const TfToken & name)
{
    if (name == UsdImagingUsdRenderSettingsSchema::GetSchemaToken()) {
        return _DataSourceRenderSettings::New(
            _GetUsdPrim(),
            _GetSceneIndexPath(),
            _GetStageGlobals());
    }

    // Note: Skip properties on UsdImagingDataSourcePrim.
    return nullptr;
}

HdDataSourceLocatorSet
UsdImagingDataSourceRenderSettingsPrim::Invalidate(
    const UsdPrim& /* prim */,
    const TfToken& /* subprim */,
    const TfTokenVector& properties,
    const UsdImagingPropertyInvalidationType /* invalidationType */)

{
    TRACE_FUNCTION();
    return _DataSourceRenderSettings::Invalidate(properties);
}

// ----------------------------------------------------------------------------
//                              RENDER PRODUCT
// ----------------------------------------------------------------------------
namespace {

/// A mapped data source for translating between USD RenderProduct prims and
/// the UsdImagingUsdRenderProductSchema.
///
/// XXX: This data source converts from USD to the intermediate, usdImaging
/// schema UsdImagingUsdRenderProductSchema, not directly to the final
/// Hydra schema (HdRenderProductSchema). A later scene index is responsible
/// for converting UsdImagingUsdRenderProductSchema into HdRenderProductSchema
/// (see UsdImagingRenderSettingsFlatteningSceneIndex).
class _DataSourceRenderProduct
  : public _MappedWithNamespacedSettings<
        _DataSourceRenderProduct, UsdImagingUsdRenderProductSchema>
{
public:
    HD_DECLARE_DATASOURCE(_DataSourceRenderProduct);

    static
    _PropertyMappings
    GetMappings()
    {
        static const _PropertyMappings result({
            _MakeAttributeMapping(UsdRenderTokens->aspectRatioConformPolicy,
                UsdImagingUsdRenderProductSchemaTokens
                    ->aspectRatioConformPolicy, true),
            _MakeRelationshipMapping(UsdRenderTokens->camera,
                UsdImagingUsdRenderProductSchemaTokens->camera, true),
            _MakeAttributeMapping(UsdRenderTokens->dataWindowNDC,
                UsdImagingUsdRenderProductSchemaTokens->dataWindowNDC, true),
            _MakeAttributeMapping(UsdRenderTokens->disableDepthOfField,
                UsdImagingUsdRenderProductSchemaTokens->disableDepthOfField,
                true),
            _MakeAttributeMapping(UsdRenderTokens->disableMotionBlur,
                UsdImagingUsdRenderProductSchemaTokens->disableMotionBlur,
                true),
            _MakeRelationshipMapping(UsdRenderTokens->orderedVars,
                UsdImagingUsdRenderProductSchemaTokens->orderedVars),
            _MakeAttributeMapping(UsdRenderTokens->pixelAspectRatio,
                UsdImagingUsdRenderProductSchemaTokens->pixelAspectRatio, true),
            _MakeAttributeMapping(UsdRenderTokens->productName,
                UsdImagingUsdRenderProductSchemaTokens->productName),
            _MakeAttributeMapping(UsdRenderTokens->productType,
                UsdImagingUsdRenderProductSchemaTokens->productType),
            _MakeAttributeMapping(UsdRenderTokens->resolution,
                UsdImagingUsdRenderProductSchemaTokens->resolution, true) },
            UsdImagingUsdRenderProductSchema::GetDefaultLocator());
        return result;
    }

private:
    // Private constructor, use static New() instead.
    _DataSourceRenderProduct(
        const UsdPrim& usdPrim,
        const SdfPath& sceneIndexPath,
        const UsdImagingDataSourceStageGlobals& stageGlobals)
      : _MappedWithNamespacedSettings(
            usdPrim,
            sceneIndexPath,
            stageGlobals)
    { }
};

} // anonymous namespace

UsdImagingDataSourceRenderProductPrim::UsdImagingDataSourceRenderProductPrim(
    const SdfPath& sceneIndexPath,
    UsdPrim usdPrim,
    const UsdImagingDataSourceStageGlobals& stageGlobals)
  : UsdImagingDataSourcePrim(sceneIndexPath, std::move(usdPrim), stageGlobals)
{ }

TfTokenVector
UsdImagingDataSourceRenderProductPrim::GetNames()
{
    // Note: Skip properties on UsdImagingDataSourcePrim.
    return { UsdImagingUsdRenderProductSchema::GetSchemaToken() };
}

HdDataSourceBaseHandle
UsdImagingDataSourceRenderProductPrim::Get(const TfToken & name)
{
    if (name == UsdImagingUsdRenderProductSchema::GetSchemaToken()) {
        return _DataSourceRenderProduct::New(
            _GetUsdPrim(),
            _GetSceneIndexPath(),
            _GetStageGlobals());
    }

    // Note: Skip properties on UsdImagingDataSourcePrim.
    return nullptr;
}

HdDataSourceLocatorSet
UsdImagingDataSourceRenderProductPrim::Invalidate(
    const UsdPrim& /* prim */,
    const TfToken& /* subprim */,
    const TfTokenVector& properties,
    const UsdImagingPropertyInvalidationType /* invalidationType */)
{
    TRACE_FUNCTION();
    return _DataSourceRenderProduct::Invalidate(properties);
}

// ----------------------------------------------------------------------------
//                               RENDER VAR
// ----------------------------------------------------------------------------

namespace {

///
/// A mapped data source for translating between USD RenderVar prims and
/// the UsdImagingUsdRenderVarSchema.
///
/// XXX: This data source converts from USD to the intermediate, usdImaging
/// schema UsdImagingUsdRenderVarSchema, not directly to the final Hydra schema
/// (HdRenderVarSchema). A later scene index is responsible for converting
/// UsdImagingUsdRenderVarSchema into HdRenderVarSchema (see
/// UsdImagingRenderSettingsFlatteningSceneIndex).
class _DataSourceRenderVar
  : public _MappedWithNamespacedSettings<
        _DataSourceRenderVar, UsdImagingUsdRenderVarSchema>
{
public:
    HD_DECLARE_DATASOURCE(_DataSourceRenderVar);

    static
    _PropertyMappings
    GetMappings()
    {
        static const _PropertyMappings result({
            _MakeAttributeMapping(UsdRenderTokens->dataType,
                UsdImagingUsdRenderVarSchemaTokens->dataType),
            _MakeAttributeMapping(UsdRenderTokens->sourceName,
                UsdImagingUsdRenderVarSchemaTokens->sourceName),
            _MakeAttributeMapping(UsdRenderTokens->sourceType,
                UsdImagingUsdRenderVarSchemaTokens->sourceType)
        }, UsdImagingUsdRenderVarSchema::GetDefaultLocator());
        return result;
    }

private:
    // Private constructor, use static New() instead.
    _DataSourceRenderVar(
        const UsdPrim& usdPrim,
        const SdfPath& sceneIndexPath,
        const UsdImagingDataSourceStageGlobals& stageGlobals)
      : _MappedWithNamespacedSettings(
            usdPrim,
            sceneIndexPath,
            stageGlobals)
    { }
};

} // anonymous namespace

UsdImagingDataSourceRenderVarPrim::UsdImagingDataSourceRenderVarPrim(
    const SdfPath& sceneIndexPath,
    UsdPrim usdPrim,
    const UsdImagingDataSourceStageGlobals& stageGlobals)
  : UsdImagingDataSourcePrim(sceneIndexPath, std::move(usdPrim), stageGlobals)
{ }

TfTokenVector
UsdImagingDataSourceRenderVarPrim::GetNames()
{
    // Note: Skip properties on UsdImagingDataSourcePrim.
    return { UsdImagingUsdRenderVarSchema::GetSchemaToken() };
}

HdDataSourceBaseHandle
UsdImagingDataSourceRenderVarPrim::Get(const TfToken& name)
{
    if (name == UsdImagingUsdRenderVarSchema::GetSchemaToken()) {
        return _DataSourceRenderVar::New(
            _GetUsdPrim(),
            _GetSceneIndexPath(),
            _GetStageGlobals());
    }

    // Note: Skip properties on UsdImagingDataSourcePrim.
    return nullptr;
}

HdDataSourceLocatorSet
UsdImagingDataSourceRenderVarPrim::Invalidate(
    const UsdPrim& /* prim */,
    const TfToken& /* subprim */,
    const TfTokenVector& properties,
    const UsdImagingPropertyInvalidationType /* invalidationType */)
{
    TRACE_FUNCTION();
    return _DataSourceRenderVar::Invalidate(properties);
}

PXR_NAMESPACE_CLOSE_SCOPE
