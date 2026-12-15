//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#ifndef PXR_USD_IMAGING_USD_SKEL_IMAGING_DATA_SOURCE_RESOLVED_SKELETON_PRIM_H
#define PXR_USD_IMAGING_USD_SKEL_IMAGING_DATA_SOURCE_RESOLVED_SKELETON_PRIM_H

#include "pxr/imaging/hd/sceneIndex.h"

#include "pxr/usdImaging/usdSkelImaging/animationSchema.h"
#include "pxr/usdImaging/usdSkelImaging/dataSourceUtils.h"
#include "pxr/usdImaging/usdSkelImaging/skeletonSchema.h"
#include "pxr/usdImaging/usdSkelImaging/xformResolver.h"

PXR_NAMESPACE_OPEN_SCOPE

struct UsdSkelImagingSkelData;
struct UsdSkelImagingSkelGuideData;

/// \class UsdSkelImagingDataSourceResolvedSkeletonPrim
///
/// A data source providing data for the UsdSkelImagingResolvedSkeletonSchema
/// and for drawing the guide as a mesh.
///
/// Used by skeleton resolving scene index.
///
class UsdSkelImagingDataSourceResolvedSkeletonPrim
    : public HdContainerDataSource
    , public std::enable_shared_from_this<
                        UsdSkelImagingDataSourceResolvedSkeletonPrim>
{
public:
    HD_DECLARE_DATASOURCE(UsdSkelImagingDataSourceResolvedSkeletonPrim);

    USDSKELIMAGING_API
    ~UsdSkelImagingDataSourceResolvedSkeletonPrim();

    USDSKELIMAGING_API
    TfTokenVector GetNames() override;

    USDSKELIMAGING_API
    HdDataSourceBaseHandle Get(const TfToken &name) override;

    /// skelAnimation targeted by the skeleton. Used to track dependency
    /// of this prim on the skelAnimation. 
    /// When skinning is deferred, return the animationSource overrides on the 
    /// instancer instead if it exists.
    VtArray<SdfPath> GetAnimationSource() const;

    HdDurationArrayDataSourceHandle GetAnimationOffset() const;

    /// Schema(s) from skelAnimation at GetAnimationSource().
    VtArray<UsdSkelImagingAnimationSchema> GetAnimationSchema() const;

    /// Paths to instancers instancing this prim - not including ones
    /// outside the skel root.
    ///
    /// See UsdSkelImagingDataSourceXformResolver for details.
    ///
    const VtArray<SdfPath> &GetInstancerPaths() const {
        return _xformResolver.GetInstancerPaths();
    }

    /// Transfrom to go from local space of skeleton prim to common
    /// space (as defined by UsdSkelImagingDataSourceXformResolver).
    HdMatrixDataSourceHandle GetSkelLocalToCommonSpace() const;

    /// Skinning transforms.
    /// If UsdImagingIsUsdSkelGLInstancingEnabled() is true, this will 
    /// concatinate all the instanceAnimationSource if there is no bound
    /// AnimationSource.
    HdMatrix4fArrayDataSourceHandle GetSkinningTransforms();

    /// BlendShapes.
    /// Same logic as skinning transforms
    HdTokenArrayDataSourceHandle GetBlendShapes() const;

    /// BlendShape weights.
    /// Same logic as skinning transforms
    HdFloatArrayDataSourceHandle GetBlendShapeWeights() const;

    /// BlendShape ranges.
    /// If UsdImagingIsUsdSkelGLInstancingEnabled() is true, 
    /// We will concatenate all the blendShapes and blendShapeWeights from
    /// instance animation sources and they might be of different sizes so we
    /// need to provide ranges in order to restore them downstream.
    HdVec2iArrayDataSourceHandle GetBlendShapeRanges() const;

    /// (Non-animated) skel data computed from this skeleton and the parts of
    /// skelAnimation relating to the topology/remapping.
    std::shared_ptr<UsdSkelImagingSkelData> GetSkelData() {
        return _skelDataCache.Get();
    }

    /// Some of the (non-animated) data to compute the points and topology
    /// for the mesh guide.
    std::shared_ptr<UsdSkelImagingSkelGuideData> GetSkelGuideData() {
        return _skelGuideDataCache.Get();
    }

    /// Data source locators (on this prim) that this prim depends on.
    ///
    /// That is, if the input scene sends a dirty entry for this prim path
    /// with dirty locators intersecting these data source locators, we need
    /// to call ProcessDirtyLocators.
    ///
    /// (Similar to dependendedOnDataSourceLocator in HdDependencySchema).
    ///
    static const HdDataSourceLocatorSet &
    GetDependendendOnDataSourceLocators();

    /// Dirty internal structures in response to dirty locators for
    /// skeleton prim  (dirtiedPrimType = "skeleton") or the targeted
    /// skelAnimaton prim (dirtiedPrimType = "skelAnimation").
    /// Fills dirtied prim entries with affected locators for this prim
    /// or returns true to indicate that we could not dirty this data
    /// source and need to refetch it.
    ///
    USDSKELIMAGING_API
    bool ProcessDirtyLocators(
        const TfToken &dirtiedPrimType,
        const HdDataSourceLocatorSet &dirtyLocators,
        HdSceneIndexObserver::DirtiedPrimEntries * entries);

private:
    USDSKELIMAGING_API
    UsdSkelImagingDataSourceResolvedSkeletonPrim(
        HdSceneIndexBaseRefPtr const &sceneIndex,
        const SdfPath &primPath,
        HdContainerDataSourceHandle const &primSource);

    bool _ShouldResolveInstanceAnimation() const;

    bool _ProcessSkeletonDirtyLocators(
        const HdDataSourceLocatorSet &dirtyLocators,
        HdDataSourceLocatorSet * newDirtyLocators);

    bool _ProcessSkelAnimationDirtyLocators(
        const HdDataSourceLocatorSet &dirtyLocators,
        HdDataSourceLocatorSet * newDirtyLocators);

    bool _ProcessInstancerDirtyLocators(
        const HdDataSourceLocatorSet &dirtyLocators,
        HdDataSourceLocatorSet * newDirtyLocators);

    // Drops the cached animated data sources.
    void _InvalidateAnimatedDataSources();

    // Path to this skeleton prim.
    const SdfPath _primPath;
    // Input data source for this skeleton prim.
    HdContainerDataSourceHandle const _primSource;
    // Path of skel animation prim.
    const SdfPath _animationSource;
    // Animation schema from the above skel animation prim.
    const UsdSkelImagingAnimationSchema _animationSchema;

    class _SkelDataCache
        : public UsdSkelImagingSharedPtrThunk<UsdSkelImagingSkelData>
    {
    public:
        _SkelDataCache(HdSceneIndexBaseRefPtr const &sceneIndex,
                       const SdfPath &primPath);
    protected:
        Handle _Compute() override;
    private:
        HdSceneIndexBaseRefPtr const _sceneIndex;
        const SdfPath _primPath;
    };
    _SkelDataCache _skelDataCache;

    class _SkelGuideDataCache
        : public UsdSkelImagingSharedPtrThunk<UsdSkelImagingSkelGuideData>
    {
    public:
        _SkelGuideDataCache(
            UsdSkelImagingDataSourceResolvedSkeletonPrim * resolvedSkeleton);
    protected:
        Handle _Compute() override;
    private:
        UsdSkelImagingDataSourceResolvedSkeletonPrim * const _resolvedSkeleton;
    };
    _SkelGuideDataCache _skelGuideDataCache;

    // Number of blend shapes authored on each animation schema from
    // GetAnimationSchema(). blendShapes is declared uniform in the UsdSkel
    // schema, so this is time-invariant and can be shared by every
    // blendShapeRanges computation.
    class _BlendShapeCountsCache
        : public UsdSkelImagingSharedPtrThunk<std::vector<size_t>>
    {
    public:
        _BlendShapeCountsCache(
            UsdSkelImagingDataSourceResolvedSkeletonPrim * resolvedSkeleton);
    protected:
        Handle _Compute() override;
    private:
        UsdSkelImagingDataSourceResolvedSkeletonPrim * const _resolvedSkeleton;
    };
    mutable _BlendShapeCountsCache _blendShapeCountsCache;

    // Converts rest transforms to VtArray<GfMatrix4f>.
    //
    // Note that rest transforms is only needed if there is no animation or the
    // animation is not sparse. Thus, this data source lazily reads it from the
    // skeleton schema.
    //
    class _RestTransformsDataSource;
    std::shared_ptr<_RestTransformsDataSource> const _restTransformsDataSource;

    // Serves GetSkelLocalToWorld - taking instancing into account.
    UsdSkelImagingDataSourceXformResolver _xformResolver;

    // Paths of skel animation prims bound to the instancer and the matching
    // offsets. They came in as sources and offsets attributes on the
    // instancer skelAnimationSources schema.
    //
    // If all instances use the same animation source and the same (not
    // time-varying) offset, we keep a single entry instead of one per
    // instance, so the skinning inputs are computed once, as for a native
    // instance prototype.
    struct _InstanceAnimation
    {
        VtArray<SdfPath> sources;
        HdDurationArrayDataSourceHandle offsets;
    };
    static _InstanceAnimation _ComputeInstanceAnimation(
        const UsdSkelImagingDataSourceXformResolver &xformResolver);
    const _InstanceAnimation _instanceAnimation;
    // Animation schema from the above skel animation prims.
    const VtArray<UsdSkelImagingAnimationSchema> _instanceAnimationSchemas;

    // The animated data sources below are created once per resolved
    // skeleton, not once per call (i.e. per skinned mesh). Invalidated by
    // _InvalidateAnimatedDataSources().
    class _SkinningTransformsCache
        : public UsdSkelImagingSharedPtrThunk<HdMatrix4fArrayDataSource>
    {
    public:
        _SkinningTransformsCache(
            UsdSkelImagingDataSourceResolvedSkeletonPrim * resolvedSkeleton);
    protected:
        Handle _Compute() override;
    private:
        UsdSkelImagingDataSourceResolvedSkeletonPrim * const _resolvedSkeleton;
    };
    _SkinningTransformsCache _skinningTransformsCache;

    class _BlendShapesCache
        : public UsdSkelImagingSharedPtrThunk<HdTokenArrayDataSource>
    {
    public:
        _BlendShapesCache(
            const UsdSkelImagingDataSourceResolvedSkeletonPrim *
                resolvedSkeleton);
    protected:
        Handle _Compute() override;
    private:
        const UsdSkelImagingDataSourceResolvedSkeletonPrim * const
            _resolvedSkeleton;
    };
    mutable _BlendShapesCache _blendShapesCache;

    class _BlendShapeWeightsCache
        : public UsdSkelImagingSharedPtrThunk<HdFloatArrayDataSource>
    {
    public:
        _BlendShapeWeightsCache(
            const UsdSkelImagingDataSourceResolvedSkeletonPrim *
                resolvedSkeleton);
    protected:
        Handle _Compute() override;
    private:
        const UsdSkelImagingDataSourceResolvedSkeletonPrim * const
            _resolvedSkeleton;
    };
    mutable _BlendShapeWeightsCache _blendShapeWeightsCache;

    class _BlendShapeRangesCache
        : public UsdSkelImagingSharedPtrThunk<HdVec2iArrayDataSource>
    {
    public:
        _BlendShapeRangesCache(
            const UsdSkelImagingDataSourceResolvedSkeletonPrim *
                resolvedSkeleton);
    protected:
        Handle _Compute() override;
    private:
        const UsdSkelImagingDataSourceResolvedSkeletonPrim * const
            _resolvedSkeleton;
    };
    mutable _BlendShapeRangesCache _blendShapeRangesCache;
};

HD_DECLARE_DATASOURCE_HANDLES(UsdSkelImagingDataSourceResolvedSkeletonPrim);

PXR_NAMESPACE_CLOSE_SCOPE

#endif
