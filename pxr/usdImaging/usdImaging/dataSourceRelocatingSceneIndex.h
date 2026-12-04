//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_USD_IMAGING_USD_IMAGING_DATASOURCE_RELOCATING_SCENE_INDEX_H
#define PXR_USD_IMAGING_USD_IMAGING_DATASOURCE_RELOCATING_SCENE_INDEX_H

#include "pxr/imaging/hd/containerDataSourceEditor.h"
#include "pxr/imaging/hd/filteringSceneIndex.h"

PXR_NAMESPACE_OPEN_SCOPE

TF_DECLARE_REF_PTRS(UsdImaging_DataSourceRelocatingSceneIndex);

class UsdImaging_DataSourceRelocatingSceneIndex final: 
    public HdSingleInputFilteringSceneIndexBase
{
public:
    static UsdImaging_DataSourceRelocatingSceneIndexRefPtr New(
        const HdSceneIndexBaseRefPtr &inputSceneIndex,
        const HdDataSourceLocator& srcLocator, 
        const HdDataSourceLocator& dstLocator,
        // We will relocate by default if no primFilterFn is given.
        std::function<bool (const HdSceneIndexPrim&)> primFilterFn = nullptr,
        const bool blockSource = true) {
        return TfCreateRefPtr(
            new UsdImaging_DataSourceRelocatingSceneIndex(
                inputSceneIndex, srcLocator, dstLocator, 
                std::move(primFilterFn), 
                blockSource));
    }

    // Prim filter methods.
    static bool IsNativeInstance(const HdSceneIndexPrim& prim);
    static bool IsInstancer(const HdSceneIndexPrim& prim);

protected:
    UsdImaging_DataSourceRelocatingSceneIndex(
        const HdSceneIndexBaseRefPtr &inputSceneIndex,
        const HdDataSourceLocator& srcLocator, 
        const HdDataSourceLocator& dstLocator,
        std::function<bool (const HdSceneIndexPrim&)> primFilterFn,
        const bool blockSource): 
        HdSingleInputFilteringSceneIndexBase(inputSceneIndex),
        _srcLocator(srcLocator), 
        _dstLocator(dstLocator),
        _dirtyDstLocators(
            HdContainerDataSourceEditor::ComputeDirtyLocators({_dstLocator})),
        _primFilterFn(std::move(primFilterFn)),
        _blockSource(blockSource)
        {}

    HdSceneIndexPrim GetPrim(const SdfPath &primPath) const override;

    SdfPathVector GetChildPrimPaths(const SdfPath &primPath) const override {
        return _GetInputSceneIndex()->GetChildPrimPaths(primPath);
    }

    void _PrimsAdded(const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::AddedPrimEntries &entries) override {
        _SendPrimsAdded(entries);
    }

    void _PrimsRemoved(const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::RemovedPrimEntries &entries) override {
        _SendPrimsRemoved(entries);
    }

    void _PrimsDirtied(const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::DirtiedPrimEntries &entries) override;

private:
    const HdDataSourceLocator _srcLocator;
    const HdDataSourceLocator _dstLocator;
    const HdDataSourceLocatorSet _dirtyDstLocators;
    const std::function<bool (const HdSceneIndexPrim&)> _primFilterFn;
    const bool _blockSource;
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif
