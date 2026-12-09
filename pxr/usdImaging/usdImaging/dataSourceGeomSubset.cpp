//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/dataSourceGeomSubset.h"

#include "pxr/usdImaging/usdImaging/dataSourceAttribute.h"
#include "pxr/usdImaging/usdImaging/dataSourceMapped.h"

#include "pxr/usd/usdGeom/tokens.h"

#include "pxr/imaging/hd/conversionTypedSampledDataSource.h"
#include "pxr/imaging/hd/geomSubsetSchema.h"

#include "pxr/base/tf/diagnostic.h"

PXR_NAMESPACE_OPEN_SCOPE

namespace {

// Translate UsdGeomSubset's elementType to HdGeomSubsetSchema's type.
TfToken
_ConvertElementType(const TfToken &elementType)
{
    if (elementType == UsdGeomTokens->face) {
        return HdGeomSubsetSchemaTokens->typeFaceSet;
    }
    if (elementType == UsdGeomTokens->point) {
        return HdGeomSubsetSchemaTokens->typePointSet;
    }
    if (elementType == UsdGeomTokens->edge) {
        return HdGeomSubsetSchemaTokens->typeEdgeSet;
    }
    if (elementType == UsdGeomTokens->tetrahedron) {
        // TODO: Add support.
    }
    TF_WARN("Unsupported GeomSubset type: %s", elementType.GetText());
    return TfToken();
}

HdSampledDataSourceHandle
_ElementTypeDataSourceFactory(
    const UsdAttribute &attr,
    const UsdImagingDataSourceStageGlobals &stageGlobals,
    const SdfPath &sceneIndexPath,
    const HdDataSourceLocator &locator)
{
    return HdConvertTypedSampledDataSource<
            TfToken, TfToken, &_ConvertElementType>(
        UsdImagingDataSourceAttribute<TfToken>::New(
            attr, stageGlobals, sceneIndexPath, locator));
}

std::vector<UsdImagingDataSourceMapped::PropertyMapping>
_GetPropertyMappings()
{
    return {
        UsdImagingDataSourceMapped::AttributeMapping{
            { UsdGeomTokens->indices,
              HdDataSourceLocator(HdGeomSubsetSchemaTokens->indices) } },
        UsdImagingDataSourceMapped::AttributeMapping{
            { UsdGeomTokens->elementType,
              HdDataSourceLocator(HdGeomSubsetSchemaTokens->type) },
            _ElementTypeDataSourceFactory }
    };
}

const UsdImagingDataSourceMapped::PropertyMappings &
_GetMappings() {
    static const UsdImagingDataSourceMapped::PropertyMappings result(
        _GetPropertyMappings(), HdGeomSubsetSchema::GetDefaultLocator());
    return result;
}

}

// ----------------------------------------------------------------------------

UsdImagingDataSourceGeomSubsetPrim::UsdImagingDataSourceGeomSubsetPrim(
        const SdfPath &sceneIndexPath,
        UsdPrim usdPrim,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
    : UsdImagingDataSourcePrim(sceneIndexPath, usdPrim, stageGlobals)
{
}

TfTokenVector
UsdImagingDataSourceGeomSubsetPrim::GetNames()
{
    TfTokenVector result = UsdImagingDataSourcePrim::GetNames();
    result.push_back(HdGeomSubsetSchema::GetSchemaToken());
    return result;
}

HdDataSourceBaseHandle
UsdImagingDataSourceGeomSubsetPrim::Get(const TfToken & name)
{
    if (name == HdGeomSubsetSchema::GetSchemaToken()) {
        return
            UsdImagingDataSourceMapped::New(
                _GetUsdPrim(),
                _GetSceneIndexPath(),
                _GetMappings(),
                _GetStageGlobals());
    }

    return UsdImagingDataSourcePrim::Get(name);
}

HdDataSourceLocatorSet
UsdImagingDataSourceGeomSubsetPrim::Invalidate(
    UsdPrim const& prim,
    const TfToken &subprim,
    const TfTokenVector &properties,
    const UsdImagingPropertyInvalidationType invalidationType)
{
    TRACE_FUNCTION();

    HdDataSourceLocatorSet locators =
        UsdImagingDataSourceMapped::Invalidate(
            properties, _GetMappings());

    locators.insert(
        UsdImagingDataSourcePrim::Invalidate(
            prim, subprim, properties, invalidationType));

    return locators;
}

PXR_NAMESPACE_CLOSE_SCOPE
