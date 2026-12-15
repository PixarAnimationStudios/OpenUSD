//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_USD_IMAGING_USD_SKEL_IMAGING_XFORM_RESOLVER_H
#define PXR_USD_IMAGING_USD_SKEL_IMAGING_XFORM_RESOLVER_H

#include "pxr/usdImaging/usdSkelImaging/api.h"

#include "pxr/imaging/hd/dataSourceTypeDefs.h"
#include "pxr/imaging/hd/dataSourceLocator.h"

PXR_NAMESPACE_OPEN_SCOPE

TF_DECLARE_REF_PTRS(HdSceneIndexBase);

/// \class UsdSkelImagingDataSourceXformResolver
///
/// Given a prim, computes transform from prim local space to a space common to
/// all descendants of a skel root.
///
/// Without instancing, the common space is simply world. But if the
/// skel root is inside a ni or pi prototype, the common space is that
/// of the prototype.
///
/// A particular difficulty is presented by the following situation:
/// Consider a prim inside a reference which is inside a skel root.
/// Now author instancable on the reference. This change the topology
/// after the ni prototype propagating scene index and the prim now
/// has an instancer and the xform authored on the reference is now
/// in the instancer's instanceTransforms primvar.
///
/// This class takes these instanceTransforms into account.
///
/// Note that it does not consider instancers instancing the skel root.
///
/// Also note that it assumes that an instancer has only instance.
///
class UsdSkelImagingDataSourceXformResolver
{
public:
    /// Construct from data source of relevant prim.
    ///
    /// If computeAnimationSources is false, the instance animation
    /// sources/offsets are not computed (they're empty). Prims that only need
    /// the transform and instancer paths (e.g. skinned meshes) should pass
    /// false: computing them visits every instance of the instancer.
    UsdSkelImagingDataSourceXformResolver(
        const HdSceneIndexBaseRefPtr &sceneIndex,
        const HdContainerDataSourceHandle &primSource,
        bool computeAnimationSources = true);

    /// Data source for the transform.
    HdMatrixDataSourceHandle GetPrimLocalToCommonSpace() const;

    /// Get the UsdSkelImagingAnimationSourcesSchema sources attribute from the 
    /// immediate instancer.
    const VtArray<SdfPath> &GetInstanceAnimationSources() const {
        return _instanceAnimationSources;
    }
    /// Get the UsdSkelImagingAnimationSourcesSchema offsets attribute from the 
    /// immediate instancer.
    HdDurationArrayDataSourceHandle GetInstanceAnimationOffsets() const {
        return _instanceAnimationOffsets;
    }

    /// Paths of instancer contributing to the transform. They
    /// need to be observed for invalidation.
    const VtArray<SdfPath> &GetInstancerPaths() const {
        return _instancerPaths;
    }

    /// If a dirty message for this prim or any instancer includes
    /// this locator, we need to reconstruct
    /// UsdSkelImagingDataSourceXformResolver.
    static const HdDataSourceLocator &GetInstancedByLocator();
    /// If a dirty message for this prim or any instancer includes
    /// this locator, we need to refetch the transform data source.
    static const HdDataSourceLocator &GetXformLocator();
    /// If a dirty message for any instancer includes this locator,
    /// we need to refetch the transform data source.
    static const HdDataSourceLocator &GetInstanceXformLocator();
    /// If a dirty message for any instancer includes this locator (the
    /// skelInstancedAnimationSources schema, i.e. sources or offsets),
    /// we need to reconstruct UsdSkelImagingDataSourceXformResolver.
    static const HdDataSourceLocator &GetInstanceAnimationSourceLocator();

private:
    /// Helper struct for initializing const VtArray member variables
    struct _InstancerData {
        VtArray<SdfPath> paths;
        VtArray<SdfPath> animSources;
        HdDurationArrayDataSourceHandle animOffsets;

        _InstancerData(
            const HdSceneIndexBaseRefPtr &sceneIndex,
            HdContainerDataSourceHandle primSource,
            bool computeAnimationSources);
    };
    UsdSkelImagingDataSourceXformResolver(
        const HdSceneIndexBaseRefPtr &sceneIndex,
        const HdContainerDataSourceHandle &primSource,
        _InstancerData&& instancerData);

    const HdSceneIndexBaseRefPtr _sceneIndex;
    const HdContainerDataSourceHandle _primSource;

    const VtArray<SdfPath> _instancerPaths;
    const VtArray<SdfPath> _instanceAnimationSources;
    const HdDurationArrayDataSourceHandle _instanceAnimationOffsets;
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif
