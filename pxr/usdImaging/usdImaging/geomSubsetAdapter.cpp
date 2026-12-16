//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/geomSubsetAdapter.h"

#include "pxr/usdImaging/usdImaging/dataSourceGeomSubset.h"

#include "pxr/imaging/hd/tokens.h"

#include "pxr/base/tf/registryManager.h"
#include "pxr/base/tf/type.h"

PXR_NAMESPACE_OPEN_SCOPE

TF_REGISTRY_FUNCTION(TfType)
{
    using Adapter = UsdImagingGeomSubsetAdapter;
    TfType t = TfType::Define<Adapter, TfType::Bases<Adapter::BaseAdapter>>();
    t.SetFactory<UsdImagingPrimAdapterFactory<Adapter>>();
}

UsdImagingGeomSubsetAdapter::~UsdImagingGeomSubsetAdapter() = default;

// ---------------------------------------------------------------------- //
/// Scene Index Support
// ---------------------------------------------------------------------- //

TfTokenVector
UsdImagingGeomSubsetAdapter::GetImagingSubprims(const UsdPrim& prim)
{
    return { TfToken() };
}

TfToken
UsdImagingGeomSubsetAdapter::GetImagingSubprimType(
    const UsdPrim& prim,
    const TfToken& subprim)
{
    if (subprim.IsEmpty()) {
        return HdPrimTypeTokens->geomSubset;
    }
    return TfToken();
}

HdContainerDataSourceHandle
UsdImagingGeomSubsetAdapter::GetImagingSubprimData(
    const UsdPrim& prim,
    const TfToken& subprim,
    const UsdImagingDataSourceStageGlobals& stageGlobals)
{
    if (subprim.IsEmpty()) {
        return UsdImagingDataSourceGeomSubsetPrim::New(
            prim.GetPath(), prim, stageGlobals);
    }
    return nullptr;
}

HdDataSourceLocatorSet
UsdImagingGeomSubsetAdapter::InvalidateImagingSubprim(
    const UsdPrim& prim,
    const TfToken& subprim,
    const TfTokenVector& properties,
    UsdImagingPropertyInvalidationType invalidationType)
{
    if (subprim.IsEmpty()) {
        return UsdImagingDataSourceGeomSubsetPrim::Invalidate(
            prim, subprim, properties, invalidationType);
    }
    return HdDataSourceLocatorSet();
}

// ---------------------------------------------------------------------- //
/// Overrides for Pure Virtual Legacy Methods
// ---------------------------------------------------------------------- //

SdfPath
UsdImagingGeomSubsetAdapter::Populate(
    const UsdPrim& prim,
    UsdImagingIndexProxy* index,
    const UsdImagingInstancerContext* instancerCtx)
{
    return SdfPath::EmptyPath();
}

HdDirtyBits
UsdImagingGeomSubsetAdapter::ProcessPropertyChange(
    const UsdPrim& prim,
    const SdfPath& cachePath,
    const TfToken& propertyName)
{
    return HdChangeTracker::Clean;
}

PXR_NAMESPACE_CLOSE_SCOPE
