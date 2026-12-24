//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdSkelImaging/dataSourceInstancedAnimationSourcesAPI.h"

#include "pxr/usdImaging/usdSkelImaging/instancedAnimationSourcesSchema.h"

#include "pxr/usdImaging/usdImaging/dataSourceAttribute.h"

#include "pxr/usd/usdSkel/instancedAnimationSourcesAPI.h"

PXR_NAMESPACE_OPEN_SCOPE

namespace {

/// A custom data source that evaluates skel:animationSources relationship
/// targets and skel:animationSourceIndices, returning a flattened 
/// VtArray<SdfPath>. We do this custom behavior instead of using 
/// dataSourceMapped to passthrough the skelAnimationSourcesAPI schema attr
/// because this is how animation sources get aggregated for native instances.
/// If we conform point instancer to the same format then downstream scene 
/// indices remains agnostic.
///
class _FlattenedAnimationSourcesDataSource : public HdPathArrayDataSource
{
public:
    HD_DECLARE_DATASOURCE(_FlattenedAnimationSourcesDataSource);

    VtValue GetValue(const Time shutterOffset) override {
        return VtValue(GetTypedValue(shutterOffset));
    }

    VtArray<SdfPath> GetTypedValue(const Time shutterOffset) override {
        if (shutterOffset == 0.0f) {
            return _valueAtZero;
        }
        return _Compute(shutterOffset);
    }

    bool GetContributingSampleTimesForInterval(
        const Time startTime, const Time endTime,
        std::vector<Time>* outSampleTimes) override {
        TRACE_FUNCTION();

        // Indices are not interpolated, but report their samples so motion
        // blur can see a change within the shutter interval. The interval
        // and the returned times are relative to the current frame, like
        // UsdImagingDataSourceAttribute.
        const UsdTimeCode time = _stageGlobals.GetTime();
        if (!_indicesAttr || !time.IsNumeric() ||
            !_indicesAttr.ValueMightBeTimeVarying()) {
            return false;
        }
        // USD attributes return time samples as doubles
        std::vector<double> usdTimeSamples;
        const bool hasSamples = _indicesAttr.GetTimeSamplesInInterval(
            GfInterval(time.GetValue() + startTime,
                       time.GetValue() + endTime),
            &usdTimeSamples);

        if (!hasSamples || usdTimeSamples.empty()) {
            return false;
        }

        if (outSampleTimes) {
            outSampleTimes->reserve(
                outSampleTimes->size() + usdTimeSamples.size());
            for (double t : usdTimeSamples) {
                outSampleTimes->push_back(
                    static_cast<Time>(t - time.GetValue()));
            }
        }
        return true;
    }

private:
    _FlattenedAnimationSourcesDataSource(
        const UsdRelationship& sources,
        const UsdAttribute& indices,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
        : _sourcesRel(sources)
        , _indicesAttr(indices)
        , _stageGlobals(stageGlobals)
        , _valueAtZero(_Compute(0.0f))
    {
    }

    VtArray<SdfPath> _Compute(const Time shutterOffset) {
        TRACE_FUNCTION();

        VtArray<SdfPath> result;

        if (!_sourcesRel || !_indicesAttr) {
            return result;
        }

        SdfPathVector targets;
        _sourcesRel.GetForwardedTargets(&targets);
        const int numTargets = static_cast<int>(targets.size());
        if (numTargets == 0) {
            return result;
        }

        // shutterOffset is relative to the current frame, not a time code.
        UsdTimeCode time = _stageGlobals.GetTime();
        if (time.IsNumeric()) {
            time = UsdTimeCode(time.GetValue() + shutterOffset);
        }
        VtIntArray indices;
        if (!_indicesAttr.Get(&indices, time)) {
            return result;
        }
        const int numIndices = static_cast<int>(indices.size());
        if (numIndices == 0) {
            return result;
        }

        result.resize(
            numIndices,
            [&] (SdfPath* start, SdfPath* end) {
                for (int i = 0; i < numIndices; ++i) {
                    const int idx = indices[i];
                    if (idx >= 0 && idx < numTargets) {
                        new (start + i) SdfPath(targets[idx]);
                    } else {
                        // Fallback for out-of-bounds indices
                        new (start + i) SdfPath(); 
                    }
                }
            });
        return result;
    }

    const UsdRelationship _sourcesRel;
    const UsdAttribute _indicesAttr;
    const UsdImagingDataSourceStageGlobals &_stageGlobals;
    const VtArray<SdfPath> _valueAtZero;
};

class _SchemaDataSource : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_SchemaDataSource);

    TfTokenVector GetNames() override {
        // We explicitly omit sourceIndices, see comment at the top.
        TfTokenVector result;
        if (_HasSourcesDataSource()) {
            result.push_back(
                UsdSkelImagingInstancedAnimationSourcesSchemaTokens->sources);
        }
        if (_HasOffsetsDataSource()) {
            result.push_back(
                UsdSkelImagingInstancedAnimationSourcesSchemaTokens->offsets);
        }
        return result;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override {
        if (name ==
            UsdSkelImagingInstancedAnimationSourcesSchemaTokens->sources &&
            _HasSourcesDataSource()) {
            // The flattened sources vary over time if the indices do. Flag
            // it so a frame change dirties sources, which rebuilds the
            // resolved skeleton and (non-deferred) re-permutes.
            if (_indicesAttr.ValueMightBeTimeVarying()) {
                _stageGlobals.FlagAsTimeVarying(
                    _sceneIndexPath,
                    UsdSkelImagingInstancedAnimationSourcesSchema::
                        GetSourcesLocator());
            }
            return _FlattenedAnimationSourcesDataSource::New(
                _sourcesRel, _indicesAttr, _stageGlobals);
        }
        if (name ==
            UsdSkelImagingInstancedAnimationSourcesSchemaTokens->offsets &&
            _HasOffsetsDataSource()) {
            return UsdImagingDataSourceAttribute<VtArray<GfDuration>>::New(
                _offsetsAttr, _stageGlobals, _sceneIndexPath,
                UsdSkelImagingInstancedAnimationSourcesSchema::
                    GetOffsetsLocator());
        }
        return nullptr;
    }

private:
    _SchemaDataSource(
        const SdfPath &sceneIndexPath,
        const UsdRelationship &sources,
        const UsdAttribute &indices,
        const UsdAttribute &offsets,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
    : _sceneIndexPath(sceneIndexPath)
    , _sourcesRel(sources)
    , _indicesAttr(indices)
    , _offsetsAttr(offsets)
    , _stageGlobals(stageGlobals) {
    }

    bool _HasSourcesDataSource() const {
        return _sourcesRel && _sourcesRel.IsAuthored() && 
            _indicesAttr && _indicesAttr.IsAuthored();
    }

    bool _HasOffsetsDataSource() const {
        return _offsetsAttr && _offsetsAttr.IsAuthored();
    }

    const SdfPath _sceneIndexPath;
    const UsdRelationship _sourcesRel;
    const UsdAttribute _indicesAttr;
    const UsdAttribute _offsetsAttr;
    const UsdImagingDataSourceStageGlobals &_stageGlobals;
};

} // end namespace

UsdSkelImagingDataSourceInstancedAnimationSourcesAPI::
UsdSkelImagingDataSourceInstancedAnimationSourcesAPI(
    const UsdPrim &usdPrim, 
    const UsdImagingDataSourceStageGlobals &stageGlobals)
 : _usdPrim(usdPrim), _stageGlobals(stageGlobals)
{
}

TfTokenVector
UsdSkelImagingDataSourceInstancedAnimationSourcesAPI::GetNames()
{
    static const TfTokenVector result{
        UsdSkelImagingInstancedAnimationSourcesSchema::GetSchemaToken() };
    return result;
}

HdDataSourceBaseHandle
UsdSkelImagingDataSourceInstancedAnimationSourcesAPI::Get(const TfToken & name)
{
    if (name == 
        UsdSkelImagingInstancedAnimationSourcesSchema::GetSchemaToken()) {
        UsdRelationship sourcesRel = 
            _usdPrim.GetRelationship(UsdSkelTokens->skelAnimationSources);
        UsdAttribute indicesAttr = 
            _usdPrim.GetAttribute(UsdSkelTokens->skelAnimationSourceIndices);
        UsdAttribute offsetsAttr = 
            _usdPrim.GetAttribute(UsdSkelTokens->skelAnimationOffsets);
        
        return _SchemaDataSource::New(_usdPrim.GetPath(), 
            sourcesRel, indicesAttr, offsetsAttr, _stageGlobals);
    }
    return nullptr;
}

HdDataSourceLocatorSet
UsdSkelImagingDataSourceInstancedAnimationSourcesAPI::Invalidate(
    const UsdPrim &prim,
    const TfToken &subprim,
    const TfTokenVector &properties,
    const UsdImagingPropertyInvalidationType invalidationType)
{
    TRACE_FUNCTION();

    HdDataSourceLocatorSet locators;

    for (const TfToken &p : properties) {
        // Changing either the targets or the indices invalidates our flattened 
        // sources array
        if (p == UsdSkelTokens->skelAnimationSources ||
            p == UsdSkelTokens->skelAnimationSourceIndices) {
            locators.insert(UsdSkelImagingInstancedAnimationSourcesSchema::
                GetDefaultLocator().Append(
                    UsdSkelImagingInstancedAnimationSourcesSchemaTokens->sources));
        }
        else if (p == UsdSkelTokens->skelAnimationOffsets) {
            locators.insert(UsdSkelImagingInstancedAnimationSourcesSchema::
                GetDefaultLocator().Append(
                    UsdSkelImagingInstancedAnimationSourcesSchemaTokens->offsets));
        }
    }
    return locators;
}

PXR_NAMESPACE_CLOSE_SCOPE
