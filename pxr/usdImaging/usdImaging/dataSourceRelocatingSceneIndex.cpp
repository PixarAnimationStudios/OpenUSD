//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/dataSourceRelocatingSceneIndex.h"

#include "pxr/usdImaging/usdImaging/usdPrimInfoSchema.h"

#include "pxr/imaging/hd/primvarsSchema.h"
#include <pxr/imaging/hd/tokens.h>

#include "pxr/base/trace/trace.h"

PXR_NAMESPACE_OPEN_SCOPE

static void
_RelocateDataSource(
    HdSceneIndexPrim& prim, 
    const HdDataSourceLocator& srcLocator,
    const HdDataSourceLocator& dstLocator,
    const bool blockSource)
{
    HdDataSourceBaseHandle src = 
        HdContainerDataSource::Get(prim.dataSource, srcLocator);

    if (!src) {
        return;
    }

    if (dstLocator.HasPrefix(HdPrimvarsSchema::GetDefaultLocator()) &&
        !srcLocator.HasPrefix(HdPrimvarsSchema::GetDefaultLocator())) {
        // InstanceProxyPathTranslation will later translate the 
        // instance proxy path in the primvar.
        src = HdPrimvarSchema::BuildRetained(
            /* primvarValue */ HdSampledDataSource::Cast(src),
            /* indexedPrimvarValue */ nullptr,
            /* indices */ nullptr,
            /* interpolation */ 
            HdPrimvarSchema::BuildInterpolationDataSource(
                HdPrimvarSchemaTokens->constant), 
            /* role */ HdPrimvarSchema::BuildRoleDataSource(TfToken()),
            /* colorSpace */ nullptr,
            /* elementSize */ nullptr);
    }
    HdContainerDataSourceEditor editor(prim.dataSource);
    editor.Set(dstLocator, src);
    if (blockSource) {
        editor.Set(srcLocator, HdBlockDataSource::New());
    }
    prim.dataSource = editor.Finish();
}

bool
UsdImaging_DataSourceRelocatingSceneIndex::IsNativeInstance(
    const HdSceneIndexPrim& prim) 
{
    UsdImagingUsdPrimInfoSchema schema = 
        UsdImagingUsdPrimInfoSchema::GetFromParent(prim.dataSource);
    const HdPathDataSourceHandle pathDs = schema.GetNiPrototypePath();
    if (pathDs) {
        return !pathDs->GetTypedValue(0.0f).IsEmpty();
    }
    return false;
}

bool
UsdImaging_DataSourceRelocatingSceneIndex::IsInstancer(
    const HdSceneIndexPrim& prim) 
{
    return prim.primType == HdPrimTypeTokens->instancer;
}

HdSceneIndexPrim 
UsdImaging_DataSourceRelocatingSceneIndex::GetPrim(
    const SdfPath& primPath) const 
{
    TRACE_FUNCTION();

    HdSceneIndexPrim prim = _GetInputSceneIndex()->GetPrim(primPath);
    if (!prim.dataSource) {
        return prim;
    }

    // Relocate by default but if a filter function is given, only relocate 
    // if the filter function returns true.
    if (!_primFilterFn || _primFilterFn(prim)) {
        _RelocateDataSource(prim, _srcLocator, _dstLocator, _blockSource);
    }
    return prim;
}

void 
UsdImaging_DataSourceRelocatingSceneIndex::_PrimsDirtied(
    const HdSceneIndexBase& sender,
    const HdSceneIndexObserver::DirtiedPrimEntries& entries) 
{
    // Fast path: if no entry dirties the source locator, there is nothing to
    // remap, so forward the batch unchanged and avoid copying it. Transform /
    // visibility invalidations (the common case, e.g. from an interactive
    // activate) never touch the source locator, so they hit this path.
    bool anyMatch = false;
    for (const HdSceneIndexObserver::DirtiedPrimEntry& entry : entries) {
        if (entry.dirtyLocators.Intersects(_srcLocator)) {
            anyMatch = true;
            break;
        }
    }
    if (!anyMatch) {
        _SendPrimsDirtied(entries);
        return;
    }

    HdSceneIndexObserver::DirtiedPrimEntries newDirtiedEntries;
    for (const HdSceneIndexObserver::DirtiedPrimEntry& entry : entries) {
        if (entry.dirtyLocators.Intersects(_srcLocator)) {
            newDirtiedEntries.push_back({entry.primPath, _dirtyDstLocators});
        }
        else {
            newDirtiedEntries.push_back(entry);
        }
    }
    _SendPrimsDirtied(newDirtiedEntries);
}

PXR_NAMESPACE_CLOSE_SCOPE
