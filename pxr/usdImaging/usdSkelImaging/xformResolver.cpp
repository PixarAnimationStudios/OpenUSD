//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdSkelImaging/xformResolver.h"

#include "pxr/usdImaging/usdSkelImaging/bindingSchema.h"
#include "pxr/usdImaging/usdSkelImaging/dataSourceUtils.h"
#include "pxr/usdImaging/usdSkelImaging/instancedAnimationSourcesSchema.h"

#include "pxr/imaging/hd/sceneIndex.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/imaging/hd/instancedBySchema.h"
#include "pxr/imaging/hd/instancerTopologySchema.h"
#include "pxr/imaging/hd/primvarsSchema.h"
#include "pxr/imaging/hd/xformSchema.h"

#include "pxr/usd/usdSkel/tokens.h"

#include "pxr/base/trace/trace.h"

PXR_NAMESPACE_OPEN_SCOPE

namespace
{

/// First matrix from an HdMatrixArrayDataSource.
class _FirstMatrixDataSource : public HdMatrixDataSource
{
public:
    HD_DECLARE_DATASOURCE(_FirstMatrixDataSource);

    VtValue GetValue(const Time shutterOffset) override {
        return VtValue(GetTypedValue(shutterOffset));
    }

    GfMatrix4d GetTypedValue(const Time shutterOffset) override {
        TRACE_FUNCTION();

        const VtArray<GfMatrix4d> matrices =
            _inputSrc->GetTypedValue(shutterOffset);
        if (matrices.empty()) {
            static const GfMatrix4d id(1.0);
            return id;
        }
        return matrices[0];
    }

    bool GetContributingSampleTimesForInterval(
        const HdSampledDataSource::Time startTime,
        const HdSampledDataSource::Time endTime,
        std::vector<float> * const outSampleTimes) override {
        return _inputSrc->GetContributingSampleTimesForInterval(
            startTime, endTime, outSampleTimes);
    }

private:
    _FirstMatrixDataSource(HdMatrixArrayDataSourceHandle inputSrc)
     : _inputSrc(std::move(inputSrc))
    {
    }

    HdMatrixArrayDataSourceHandle const _inputSrc;
};

class _MatrixProductDataSource : public HdMatrixDataSource
{
public:
    HD_DECLARE_DATASOURCE(_MatrixProductDataSource);


    VtValue GetValue(const Time shutterOffset) override {
        return VtValue(GetTypedValue(shutterOffset));
    }

    GfMatrix4d GetTypedValue(const Time shutterOffset) override {
        TRACE_FUNCTION();

        if (_inputSrcs.empty()) {
            static const GfMatrix4d id(1.0);
            return id;
        }
        GfMatrix4d result = _inputSrcs[0]->GetTypedValue(shutterOffset);

        for (size_t i = 1; i < _inputSrcs.size(); ++i) {
            result = result * _inputSrcs[i]->GetTypedValue(shutterOffset);
        }

        return result;
    }

    bool GetContributingSampleTimesForInterval(
        const HdSampledDataSource::Time startTime,
        const HdSampledDataSource::Time endTime,
        std::vector<float> * const outSampleTimes) override {

        TRACE_FUNCTION();

        const std::vector<HdSampledDataSourceHandle> h(
            _inputSrcs.begin(), _inputSrcs.end());

        return HdGetMergedContributingSampleTimesForInterval(
            h.size(), h.data(),
            startTime, endTime, outSampleTimes);
    }

private:
    _MatrixProductDataSource(std::vector<HdMatrixDataSourceHandle> inputSrcs)
     : _inputSrcs(std::move(inputSrcs))
    {
    }

    const std::vector<HdMatrixDataSourceHandle> _inputSrcs;
};

/// Custom data source that provides the per-instance skel animation offset
/// for a particular prototype. Because SkelInstancedAnimationSourcesAPI schema
/// comes in as a flat array of per-instance offsets. We need to compute the 
/// interleaved values of a particular prototype.
class _ComposedProtoAnimOffsetsDataSource: public HdDurationArrayDataSource
{
public:
    HD_DECLARE_DATASOURCE(_ComposedProtoAnimOffsetsDataSource);

    VtValue GetValue(const Time shutterOffset) override {
        return VtValue(GetTypedValue(shutterOffset));
    }

    VtArray<GfDuration> GetTypedValue(Time shutterOffset) override {
        return (shutterOffset == 0.0f) ? _valueAtZero : _Compute(shutterOffset);
    }

    bool GetContributingSampleTimesForInterval(
        const Time startTime, const Time endTime,
        std::vector<Time>* outSampleTimes) override {

        // TODO: we might need to consider samples on
        // _instancerTopologySchema.GetInstanceIndices()
        // because they can be animated.
        const HdDurationArrayDataSourceHandle animOffsetsDs =
            _animSourcesSchema.GetOffsets();
        if (!animOffsetsDs) {
            return false;
        }

        return animOffsetsDs->GetContributingSampleTimesForInterval(
            startTime, endTime, outSampleTimes);
    }

private:
    _ComposedProtoAnimOffsetsDataSource(
        const SdfPath &prototypeRoot,
        const HdInstancerTopologySchema &instancerTopologySchema,
        const UsdSkelImagingInstancedAnimationSourcesSchema &animSourcesSchema)
        : _prototypeRoot(prototypeRoot)
        , _instancerTopologySchema(instancerTopologySchema) 
        , _animSourcesSchema(animSourcesSchema)
        , _valueAtZero(_Compute(0.0f))
    {
    }

    VtArray<GfDuration> _Compute(const Time shutterOffset) {
        TRACE_FUNCTION();
        VtArray<GfDuration> animOffsets;

        // instancer topology can be time-varying.
        const VtIntArray instanceIndices = 
            _instancerTopologySchema.ComputeInstanceIndicesForProto(
                _prototypeRoot);

        if (const HdDurationArrayDataSourceHandle animOffsetsDs = 
            _animSourcesSchema.GetOffsets()) {
            const VtArray<GfDuration> values = 
                animOffsetsDs->GetTypedValue(shutterOffset);
            const int numValues = static_cast<int>(values.size());
            // Keep one entry per instance so the result stays aligned with
            // the per-instance animation sources. Out-of-range instances
            // get no offset.
            animOffsets.reserve(instanceIndices.size());
            for (const int i : instanceIndices) {
                animOffsets.push_back(
                    (i >= 0 && i < numValues) ? values[i] : GfDuration());
            }
        }
        return animOffsets;
    }

    const SdfPath _prototypeRoot;
    HdInstancerTopologySchema _instancerTopologySchema;
    const UsdSkelImagingInstancedAnimationSourcesSchema _animSourcesSchema;
    const VtArray<GfDuration> _valueAtZero;
};

SdfPath
_GetSkelPrototypeRoot(
    const HdSceneIndexBaseRefPtr &sceneIndex,
    const HdInstancedBySchema &schema)
{
    const HdPathArrayDataSourceHandle prototypeRootsDs = 
        schema.GetPrototypeRoots();
    if (!prototypeRootsDs) {
        return {};
    }
    const VtArray<SdfPath> prototypeRoots =
        prototypeRootsDs->GetTypedValue(0.0f);
    if (prototypeRoots.empty()) {
        return {};
    }
    const SdfPath &prototypeRoot = prototypeRoots[0];
    const HdBoolDataSourceHandle hasSkelRootDs =
        UsdSkelImagingBindingSchema::GetFromParent(
                sceneIndex->GetPrim(prototypeRoot).dataSource)
            .GetHasSkelRoot();
    // only if the protypeRoot is a valid skelRoot
    if (hasSkelRootDs && hasSkelRootDs->GetTypedValue(0.0f)) {
        return prototypeRoot;
    }
    return {};
}

SdfPath
_GetInstancerPath(const HdInstancedBySchema &schema)
{
    const HdPathArrayDataSourceHandle pathsDs = schema.GetPaths();
    if (!pathsDs) {
        return {};
    }
    const VtArray<SdfPath> paths = pathsDs->GetTypedValue(0.0f);
    if (paths.empty()) {
        return {};
    }
    return paths[0];
}

}

// Follows the instancedBy schema to find instancers and skelAnimationSource
// schema on them. If the prototype has no skel root (as in the 
// UsdSkelImagingBindingSchema), we stop.
//
UsdSkelImagingDataSourceXformResolver::_InstancerData::_InstancerData(
    const HdSceneIndexBaseRefPtr &sceneIndex,
    HdContainerDataSourceHandle primSource,
    const bool computeAnimationSources)
{
    TRACE_FUNCTION();

    // Whether we already took sources/offsets from an instancer. Tracked
    // separately since a schema may provide neither (e.g. no offsets and
    // all-empty sources), and we still want the closest instancer to win.
    bool foundAnimSourcesSchema = false;

    while(true) {
        const auto instancedBySchema =
            HdInstancedBySchema::GetFromParent(primSource);
        if (!instancedBySchema) {
            break;
        }
        
        const SdfPath prototypeRoot = _GetSkelPrototypeRoot(
            sceneIndex, instancedBySchema);
        if (prototypeRoot.IsEmpty()) {
            break;
        }
        const SdfPath instancerPath = _GetInstancerPath(instancedBySchema);
        if (instancerPath.IsEmpty()) {
            break;
        }
        paths.push_back(instancerPath);
        primSource = sceneIndex->GetPrim(instancerPath).dataSource;

        // For nested instances we traverse the chain up and find the first
        // skelAnimationSourcesSchema available. If we already found one we
        // skip the block below. We also skip it if the caller doesn't need
        // the animation sources.
        if (!computeAnimationSources || foundAnimSourcesSchema) {
            continue;
        }

        const auto& instancerPrimDs = 
            sceneIndex->GetPrim(instancerPath).dataSource;
        if (!instancerPrimDs) {
            continue;
        }

        const UsdSkelImagingInstancedAnimationSourcesSchema animSourcesSchema = 
            UsdSkelImagingInstancedAnimationSourcesSchema::GetFromParent(
                instancerPrimDs);
        if (!animSourcesSchema) {
            continue;
        }

        HdInstancerTopologySchema instancerTopologySchema =
            HdInstancerTopologySchema::GetFromParent(instancerPrimDs);
        if (!instancerTopologySchema) {
            continue;
        }
        foundAnimSourcesSchema = true;
        const VtIntArray instanceIndices = 
            instancerTopologySchema.ComputeInstanceIndicesForProto(
                prototypeRoot);

        // Find and return the animation sources/offsets from the 
        // skelAnimationSourcesSchema that correspond to the prototype that 
        // we're instancing. 
        // In the native instance case there is always only 1 prototype per 
        // instancer so this is primarily for point instancers with 
        // UsdSkelAnimationSourcesAPI applied to override animation source per 
        // instance and that we have multiple UsdSkel prototypes.
        //
        if (const HdPathArrayDataSourceHandle animSourcesDs = 
            animSourcesSchema.GetSources()) {
            const VtArray<SdfPath> values = animSourcesDs->GetTypedValue(0.0f);
            const int numValues = static_cast<int>(values.size());
            // Keep one entry per instance so the result stays aligned with
            // the per-instance offsets and the instancer's instances. An
            // empty path for out-of-range instances means no animation, the
            // same fallback the flattened sources data source uses.
            animSources.reserve(instanceIndices.size());
            for (const int i : instanceIndices) {
                animSources.push_back(
                    (i >= 0 && i < numValues) ? values[i] : SdfPath());
            }
        }

        // Only create the offsets data source if offsets are authored. This
        // is never the case for native instances, where the relocation only
        // provides sources. A null handle means no offsets to consumers.
        if (animSourcesSchema.GetOffsets()) {
            animOffsets = _ComposedProtoAnimOffsetsDataSource::New(
                prototypeRoot, instancerTopologySchema, animSourcesSchema);
        }
    }
}

const HdDataSourceLocator &
UsdSkelImagingDataSourceXformResolver::GetInstancedByLocator()
{
    return HdInstancedBySchema::GetDefaultLocator();
}

const HdDataSourceLocator &
UsdSkelImagingDataSourceXformResolver::GetXformLocator()
{
    return HdXformSchema::GetDefaultLocator();
}

const HdDataSourceLocator &
UsdSkelImagingDataSourceXformResolver::GetInstanceXformLocator()
{
    static const HdDataSourceLocator locator(
        HdPrimvarsSchema::GetDefaultLocator()
            .Append(HdInstancerTokens->instanceTransforms));
    return locator;
}

const HdDataSourceLocator &
UsdSkelImagingDataSourceXformResolver::GetInstanceAnimationSourceLocator()
{
    // Covers both sources and offsets: the resolved skeleton caches both,
    // so a change to either needs to rebuild it.
    return UsdSkelImagingInstancedAnimationSourcesSchema::GetDefaultLocator();
}

UsdSkelImagingDataSourceXformResolver::UsdSkelImagingDataSourceXformResolver(
    const HdSceneIndexBaseRefPtr &sceneIndex,
    const HdContainerDataSourceHandle &primSource,
    const bool computeAnimationSources)
 : UsdSkelImagingDataSourceXformResolver(
    sceneIndex, primSource,
    _InstancerData(sceneIndex, primSource, computeAnimationSources))
{
}

UsdSkelImagingDataSourceXformResolver::UsdSkelImagingDataSourceXformResolver(
    const HdSceneIndexBaseRefPtr &sceneIndex,
    const HdContainerDataSourceHandle &primSource,
    _InstancerData&& instancerData) 
 : _sceneIndex(sceneIndex)
 , _primSource(primSource)
 , _instancerPaths(std::move(instancerData.paths))
 , _instanceAnimationSources(std::move(instancerData.animSources))
 , _instanceAnimationOffsets(std::move(instancerData.animOffsets))
{
}

HdMatrixDataSourceHandle
UsdSkelImagingDataSourceXformResolver::GetPrimLocalToCommonSpace() const
{
    TRACE_FUNCTION();

    // Transform on prim itself.
    HdMatrixDataSourceHandle const primXformSrc =
        HdXformSchema::GetFromParent(_primSource).GetMatrix();

    if (_instancerPaths.empty()) {
        return primXformSrc;
    }

    std::vector<HdMatrixDataSourceHandle> xformSrcs;
    if (primXformSrc) {
        xformSrcs.push_back(primXformSrc);
    }

    for (const SdfPath &instancerPath : _instancerPaths) {
        HdContainerDataSourceHandle const primDs =
            _sceneIndex->GetPrim(instancerPath).dataSource;
        if (const auto instanceXformSrc = HdMatrixArrayDataSource::Cast(
                HdPrimvarsSchema::GetFromParent(primDs)
                    .GetPrimvar(HdInstancerTokens->instanceTransforms)
                    .GetPrimvarValue())) {
            // Add instance transform.
            xformSrcs.push_back(
                _FirstMatrixDataSource::New(
                    instanceXformSrc));
        }
        if (const HdMatrixDataSourceHandle xformSrc =
                HdXformSchema::GetFromParent(primDs).GetMatrix()) {
            // Add instancer's transform.
            xformSrcs.push_back(xformSrc);
        }
    }

    switch(xformSrcs.size()) {
        case 0: return nullptr;
        case 1: return xformSrcs[0];
        default: return _MatrixProductDataSource::New(std::move(xformSrcs));
    };
}


PXR_NAMESPACE_CLOSE_SCOPE
