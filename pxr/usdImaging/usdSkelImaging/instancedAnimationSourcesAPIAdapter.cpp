//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdSkelImaging/instancedAnimationSourcesAPIAdapter.h"

#include "pxr/usdImaging/usdSkelImaging/dataSourceInstancedAnimationSourcesAPI.h"

PXR_NAMESPACE_OPEN_SCOPE

TF_REGISTRY_FUNCTION(TfType)
{
    using Adapter = UsdSkelImagingInstancedAnimationSourcesAPIAdapter;
    TfType t = TfType::Define<Adapter, TfType::Bases<Adapter::BaseAdapter> >();
    t.SetFactory< UsdImagingAPISchemaAdapterFactory<Adapter> >();
}

UsdSkelImagingInstancedAnimationSourcesAPIAdapter::
UsdSkelImagingInstancedAnimationSourcesAPIAdapter() = default;

UsdSkelImagingInstancedAnimationSourcesAPIAdapter::
~UsdSkelImagingInstancedAnimationSourcesAPIAdapter() = default;

HdContainerDataSourceHandle
UsdSkelImagingInstancedAnimationSourcesAPIAdapter::GetImagingSubprimData(
        const UsdPrim &prim,
        const TfToken &subprim,
        const TfToken &appliedInstanceName,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
{
    if (!subprim.IsEmpty() || !appliedInstanceName.IsEmpty()) {
        return nullptr;
    }

    return UsdSkelImagingDataSourceInstancedAnimationSourcesAPI::New(
        prim, stageGlobals);
}

HdDataSourceLocatorSet
UsdSkelImagingInstancedAnimationSourcesAPIAdapter::InvalidateImagingSubprim(
        const UsdPrim &prim,
        const TfToken &subprim,
        const TfToken &appliedInstanceName,
        const TfTokenVector &properties,
        UsdImagingPropertyInvalidationType invalidationType)
{
    if (!subprim.IsEmpty() || !appliedInstanceName.IsEmpty()) {
        return {};
    }

    return UsdSkelImagingDataSourceInstancedAnimationSourcesAPI::Invalidate(
        prim, subprim, properties, invalidationType);
}

PXR_NAMESPACE_CLOSE_SCOPE
